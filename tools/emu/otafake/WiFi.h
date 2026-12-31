#pragma once
#include "fake.h"
typedef enum { WIFI_MODE_NULL = 0, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA } wifi_mode_t;
#define WIFI_OFF WIFI_MODE_NULL
#define WIFI_STA WIFI_MODE_STA
#define WIFI_AP WIFI_MODE_AP
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED (-2)
typedef enum { WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_CONNECTED = 3, WL_CONNECT_FAILED = 4, WL_DISCONNECTED = 6 } wl_status_t;
struct IPAddress { uint32_t a = 0; };
struct FakeWiFi {
  void persistent(bool) {}
  bool mode(wifi_mode_t m) { W.mode = m; if (m != WIFI_AP) W.ap = false; return true; }
  bool disconnect(bool = false, bool = false, unsigned long = 100) { W.status = 6; return true; }
  int16_t scanNetworks(bool = false) { return -1; }
  int16_t scanComplete() { return (int16_t)W.scan; }
  void scanDelete() {}
  String SSID(uint8_t i) { return String(W.nets[i]); }
  bool softAP(const char *s, const char *p = nullptr) { W.ap = true; W.apName = s; W.apPass = p ? p : ""; return true; }
  bool softAPdisconnect(bool = false) { W.ap = false; return true; }
  IPAddress softAPIP() { return IPAddress(); }
  wl_status_t begin(const char *s, const char *p = nullptr) {
    W.trySsid = s; W.tryPass = p ? p : "";
    W.status = (W.trySsid == W.goodSsid && W.tryPass == W.goodPass) ? 3 : 6;
    return (wl_status_t)W.status;
  }
  wl_status_t status() { return (wl_status_t)W.status; }
};
extern FakeWiFi WiFi;
