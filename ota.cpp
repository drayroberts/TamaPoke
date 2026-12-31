#include "ota.h"
#include "otacore.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>

// Where the builds are published (.github/workflows/build.yml). It is compiled
// in: moving it strands every board already out there, so do not rename the
// GitHub account or the repository.
#ifndef OTA_BASE
#define OTA_BASE "https://drayroberts.github.io/TamaPoke/firmware/"
#endif

#define OTA_CONNECT_MS 25000UL
#define OTA_PORTAL_MS 600000UL     // ten minutes to find the phone
#define OTA_SLICE_MS 120UL         // download work per tick, between frames
#define OTA_BUF 4096

static OtaState gState = OTA_IDLE;
static OtaError gErr = OTA_E_NONE;
static uint32_t gSince = 0;        // when gState was entered
static char gRunning[16] = "";
static OtaInfo gInfo;

// The home network. In its own namespace, so EXPORT -- which prints the save
// for people to paste around -- can never contain a password.
static std::string gSsid, gPass;
static std::string gTrySsid, gTryPass;   // typed on the phone, not proven yet
static bool gTrying = false;
static bool gForm = false;               // the phone has sent it...
static uint32_t gFormAt = 0;             // ...at this time

static WebServer *gWeb = nullptr;
static DNSServer *gDns = nullptr;
static char gApName[20] = "", gApPass[12] = "";
static std::string gOptions;             // <option>s for the networks in range

static esp_http_client_handle_t gHttp = nullptr;
static esp_ota_handle_t gOta = 0;
static bool gOtaOpen = false, gShaOpen = false;
static const esp_partition_t *gPart = nullptr;
static mbedtls_sha256_context gSha;
static uint8_t *gBuf = nullptr;
static uint32_t gGot = 0;

// Keep a new version on trial instead of letting the core approve it before
// setup() has even run. See otaConfirmHealthy().
extern "C" bool verifyRollbackLater() { return true; }

static void enter(OtaState s) { gState = s; gSince = millis(); }

static void closeHttp() {
  if (!gHttp) return;
  esp_http_client_close(gHttp);
  esp_http_client_cleanup(gHttp);
  gHttp = nullptr;
}

static void closePortal() {
  if (gDns) { gDns->stop(); delete gDns; gDns = nullptr; }
  if (gWeb) {
    gWeb->stop(); delete gWeb; gWeb = nullptr;
    WiFi.softAPdisconnect(true);
  }
  gOptions.clear();
  gForm = false;
}

static void closeAll() {
  closeHttp();
  if (gOtaOpen) { esp_ota_abort(gOta); gOtaOpen = false; }
  if (gShaOpen) { mbedtls_sha256_free(&gSha); gShaOpen = false; }
  if (gBuf) { free(gBuf); gBuf = nullptr; }
  closePortal();
  gTrying = false;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

static void fail(OtaError e, const char *why, int code = 0) {
  Serial.printf("OTA: failed: %s (%d)\n", why, code);
  closeAll();
  gErr = e;
  enter(OTA_FAIL);
}

OtaState otaState() { return gState; }
OtaError otaError() { return gErr; }
bool otaBusy() {
  return gState == OTA_SCAN || gState == OTA_PORTAL || gState == OTA_CONNECT ||
         gState == OTA_CHECK || gState == OTA_DOWNLOAD || gState == OTA_DONE;
}
bool otaHasWifi() { return !gSsid.empty(); }
const char *otaSsid() { return gSsid.c_str(); }
const char *otaApName() { return gApName; }
const char *otaApPass() { return gApPass; }
const char *otaNewVersion() { return gInfo.version; }
uint8_t otaProgress() { return gInfo.size ? (uint8_t)((uint64_t)gGot * 100 / gInfo.size) : 0; }

void otaBegin(const char *version) {
  strncpy(gRunning, version, sizeof(gRunning) - 1);
  WiFi.persistent(false);          // we keep the network ourselves
  Preferences p;
  char b[65] = "";
  p.begin("tkwifi", false);
  if (p.isKey("ssid")) { p.getString("ssid", b, sizeof(b)); gSsid = b; }
  b[0] = 0;
  if (p.isKey("pass")) { p.getString("pass", b, sizeof(b)); gPass = b; }
  p.end();
}

static void rememberWifi() {
  Preferences p;
  p.begin("tkwifi", false);
  p.putString("ssid", gSsid.c_str());
  p.putString("pass", gPass.c_str());
  p.end();
}

void otaForget() {
  Preferences p;
  p.begin("tkwifi", false);
  p.clear();
  p.end();
  gSsid.clear();
  gPass.clear();
}

void otaStop() {
  if (gState == OTA_IDLE) return;
  // nothing to close once it has settled, bar the radio kept up for READY
  closeAll();
  gErr = OTA_E_NONE;
  enter(OTA_IDLE);
}

// ---------- the phone page ----------

static void sendPage() {
  std::string h =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>TamaPoke WiFi</title><style>"
    "body{font:18px system-ui,sans-serif;max-width:24em;margin:0 auto;padding:1.2em;"
    "background:#f2efe1;color:#2a2a36}label{display:block;margin:1em 0 .3em}"
    "select,input,button{font:inherit;width:100%;box-sizing:border-box;padding:.7em;"
    "border:2px solid #2a2a36;border-radius:10px;background:#fff}"
    "button{margin-top:1.4em;background:#58b868;color:#fff;font-weight:700}"
    "</style></head><body><h2>TamaPoke WiFi</h2>"
    "<form method=post action=/save><label for=s>Your home WiFi</label>"
    "<select id=s name=s>";
  h += gOptions;
  h += "<option value=''>Other (type it below)</option></select>"
    "<label for=o>Other network name</label>"
    "<input id=o name=o maxlength=32 autocapitalize=none autocorrect=off>"
    "<label for=p>Password</label>"
    "<input id=p name=p type=password maxlength=63>"
    "<button>Connect</button></form>"
    "<p>It is only used to look for updates, and only stored on the device. "
    "It needs a 2.4 GHz network.</p></body></html>";
  gWeb->sendHeader("Cache-Control", "no-store");
  gWeb->send(200, "text/html", h.c_str());
}

static void takeForm() {
  std::string s = gWeb->arg("o").c_str();
  if (s.empty()) s = gWeb->arg("s").c_str();
  std::string p = gWeb->arg("p").c_str();
  if (s.empty() || s.size() > 32 || p.size() > 63 || (!p.empty() && p.size() < 8)) {
    gWeb->send(200, "text/html",
      "<meta name=viewport content='width=device-width'><h2>Check the details</h2>"
      "<p>Pick a network, and use its full password (8 characters or more).</p>"
      "<p><a href=/>Back</a></p>");
    return;
  }
  gTrySsid = s;
  gTryPass = p;
  gWeb->send(200, "text/html",
    "<meta name=viewport content='width=device-width'><h2>Thanks!</h2>"
    "<p>Look at the TamaPoke: it is connecting now. This page can be closed.</p>");
  gForm = true;
  gFormAt = millis();           // torn down from the tick, never inside a handler
}

static void startPortal(int found) {
  // strongest first (the scan is sorted), without repeats
  std::string seen = "\n";
  for (int i = 0; i < found && i < 24; i++) {
    std::string s = WiFi.SSID(i).c_str();
    if (s.empty() || seen.find("\n" + s + "\n") != std::string::npos) continue;
    seen += s + "\n";
    std::string e = otaHtmlEscape(s);
    gOptions += "<option value=\"" + e + "\">" + e + "</option>";
  }
  WiFi.scanDelete();

  // A password on the hotspot, shown on our screen: the home WiFi password
  // crosses this link, and on an open one the whole street could read it.
  uint32_t r = esp_random();
  snprintf(gApName, sizeof(gApName), "TamaPoke-%02u", (unsigned)(r % 90 + 10));
  snprintf(gApPass, sizeof(gApPass), "%08u", (unsigned)(esp_random() % 100000000UL));
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(gApName, gApPass)) { fail(OTA_E_WIFI, "hotspot"); return; }

  gWeb = new WebServer(80);
  gWeb->on("/", sendPage);
  gWeb->on("/save", HTTP_POST, takeForm);
  // every other address, which is what makes phones pop the page up themselves
  gWeb->onNotFound([]() {
    gWeb->sendHeader("Location", "http://192.168.4.1/", true);
    gWeb->send(302, "text/plain", "");
  });
  gWeb->begin();
  gDns = new DNSServer();
  gDns->start(53, "*", WiFi.softAPIP());
  enter(OTA_PORTAL);
}

void otaSetup() {
  if (otaBusy()) return;
  closeAll();
  gErr = OTA_E_NONE;
  WiFi.mode(WIFI_STA);
  WiFi.scanNetworks(true);
  enter(OTA_SCAN);
}

static void connectTo(const std::string &s, const std::string &p) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(s.c_str(), p.empty() ? nullptr : p.c_str());
  enter(OTA_CONNECT);
}

void otaCheck() {
  if (otaBusy() || !otaHasWifi()) return;
  closeAll();
  gErr = OTA_E_NONE;
  connectTo(gSsid, gPass);
}

// ---------- the update itself ----------

// Opens a GET and returns the length, or -1. HTTPS is verified against the
// usual root certificates: without that, anyone on the same WiFi could hand the
// board a firmware of their own.
static int64_t openUrl(const char *file) {
  std::string url = std::string(OTA_BASE) + file;
  esp_http_client_config_t c = {};
  c.url = url.c_str();
  c.timeout_ms = 10000;
  c.buffer_size = 2048;
  c.crt_bundle_attach = esp_crt_bundle_attach;
  gHttp = esp_http_client_init(&c);
  if (!gHttp) return -1;
  esp_err_t e = esp_http_client_open(gHttp, 0);
  if (e != ESP_OK) { Serial.printf("OTA: open %d\n", (int)e); closeHttp(); return -1; }
  int64_t len = esp_http_client_fetch_headers(gHttp);
  int st = esp_http_client_get_status_code(gHttp);
  if (st != 200) { Serial.printf("OTA: http %d\n", st); closeHttp(); return -1; }
  return len;
}

static void doCheck() {
  if (openUrl("latest.json") < 0) { fail(OTA_E_NET, "latest.json"); return; }
  std::string j;
  char b[128];
  int n;
  while ((n = esp_http_client_read(gHttp, b, sizeof(b))) > 0 && j.size() < 1024) j.append(b, n);
  closeHttp();
  if (!otaParse(j, &gInfo)) { fail(OTA_E_NET, "latest.json is not ours"); return; }
  Serial.printf("OTA: running %s, published %s\n", gRunning, gInfo.version);
  if (otaVersionCmp(gInfo.version, gRunning) > 0) { enter(OTA_READY); return; }
  closeAll();
  enter(OTA_CURRENT);
}

void otaInstall() {
  if (gState != OTA_READY) return;
  gGot = 0;
  gPart = esp_ota_get_next_update_partition(nullptr);
  if (!gPart || gInfo.size > gPart->size) { fail(OTA_E_BAD, "no room"); return; }
  enter(OTA_DOWNLOAD);         // the first tick opens it, after a frame is drawn
}

static void startDownload() {
  int64_t len = openUrl(gInfo.file);
  if (len != (int64_t)gInfo.size) { fail(OTA_E_NET, "app size", (int)len); return; }
  gBuf = (uint8_t *)malloc(OTA_BUF);
  if (!gBuf) { fail(OTA_E_BAD, "memory"); return; }
  esp_err_t e = esp_ota_begin(gPart, OTA_WITH_SEQUENTIAL_WRITES, &gOta);
  if (e != ESP_OK) { fail(OTA_E_BAD, "ota begin", e); return; }
  gOtaOpen = true;
  mbedtls_sha256_init(&gSha);
  mbedtls_sha256_starts(&gSha, 0);
  gShaOpen = true;
}

// All of these must hold before the new version is made the one that boots, so
// whatever goes wrong up to here leaves the old one in charge.
static void finishDownload() {
  uint8_t d[32];
  char hex[65];
  mbedtls_sha256_finish(&gSha, d);
  for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", d[i]);
  if (strcmp(hex, gInfo.sha256) != 0) { fail(OTA_E_BAD, "checksum"); return; }
  gOtaOpen = false;            // end() frees the handle whether or not it likes it
  esp_err_t e = esp_ota_end(gOta);
  if (e != ESP_OK) { fail(OTA_E_BAD, "image", e); return; }
  e = esp_ota_set_boot_partition(gPart);
  if (e != ESP_OK) { fail(OTA_E_BAD, "boot slot", e); return; }
  closeAll();
  Serial.printf("OTA: installed %s\n", gInfo.version);
  enter(OTA_DONE);
}

static void downloadSlice() {
  uint32_t t0 = millis();
  do {
    uint32_t want = gInfo.size - gGot;
    if (want > OTA_BUF) want = OTA_BUF;
    int n = esp_http_client_read(gHttp, (char *)gBuf, (int)want);
    if (n <= 0) { fail(OTA_E_BAD, "connection dropped", n); return; }
    esp_err_t e = esp_ota_write(gOta, gBuf, (size_t)n);
    if (e != ESP_OK) { fail(OTA_E_BAD, "flash", e); return; }
    mbedtls_sha256_update(&gSha, gBuf, (size_t)n);
    gGot += (uint32_t)n;
    if (gGot >= gInfo.size) { finishDownload(); return; }
  } while (millis() - t0 < OTA_SLICE_MS);
}

void otaTick(uint32_t now) {
  uint32_t in = millis() - gSince;
  (void)now;
  switch (gState) {
    case OTA_SCAN: {
      int n = WiFi.scanComplete();
      // a failed scan still gets the page: the name can be typed
      if (n >= 0 || (n == WIFI_SCAN_FAILED && in > 1000) || in > 15000) startPortal(n > 0 ? n : 0);
      break;
    }
    case OTA_PORTAL:
      gDns->processNextRequest();
      gWeb->handleClient();
      if (gForm && millis() - gFormAt > 1500) {   // let the reply reach the phone
        closePortal();
        gTrying = true;
        connectTo(gTrySsid, gTryPass);
      } else if (!gForm && in > OTA_PORTAL_MS) {
        otaStop();
      }
      break;
    case OTA_CONNECT:
      if (WiFi.status() == WL_CONNECTED) {
        if (gTrying) {           // proven: only now does it replace the old one
          gSsid = gTrySsid;
          gPass = gTryPass;
          gTrying = false;
          rememberWifi();
        }
        enter(OTA_CHECK);
      } else if (in > OTA_CONNECT_MS) {
        fail(OTA_E_WIFI, "connect", (int)WiFi.status());
      }
      break;
    case OTA_CHECK:
      if (in > 250) doCheck();   // after the screen has had a frame to say so
      break;
    case OTA_DOWNLOAD:
      if (in < 250) break;
      if (!gHttp) startDownload();
      else downloadSlice();
      break;
    default:
      break;
  }
}

void otaConfirmHealthy() {
  esp_ota_img_states_t st;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
      st == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.println("OTA: this version works, keeping it");
  }
}
