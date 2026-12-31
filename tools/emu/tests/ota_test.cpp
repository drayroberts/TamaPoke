// The WiFi updater, run for real against a fake radio, web and flash. The thing
// that must hold: whatever goes wrong, the version that boots is the old one.
#include "ota.h"
#include "otacore.h"
#include "fake.h"
#include "WiFi.h"
#include "WebServer.h"
#include "esp_http_client.h"
#include "esp_ota_ops.h"
#include "mbedtls/sha256.h"
#include "Preferences.h"
#include <cstdio>
uint32_t g_seed=3; FakeSerial Serial; FakeESP ESP; FakeWire Wire; FakeWiFi WiFi; FakeWorld W;
WebServer *WebServer::live=nullptr;
int FakeSerial::available(){return 0;} String FakeSerial::readStringUntil(char){return String("");}
void FakeESP::restart(){}
static uint32_t T=1000; uint32_t millis(){return T;}
extern "C" bool verifyRollbackLater();

esp_err_t esp_crt_bundle_attach(void*){return 0;}
static const esp_partition_t *part(){static esp_partition_t p; p.size=(uint32_t)W.partSize; return &p;}
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *c){
  auto *h=new FakeHttp; W.openClients++; W.bundleUsed=c->crt_bundle_attach==esp_crt_bundle_attach;
  auto i=W.web.find(c->url); if(i!=W.web.end()){h->found=true;h->body=i->second;} return h;}
esp_err_t esp_http_client_open(esp_http_client_handle_t,int){return W.tlsBad||W.status!=3?ESP_FAIL:ESP_OK;}
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t h){return (int64_t)h->body.size();}
int esp_http_client_get_status_code(esp_http_client_handle_t h){return h->found?W.http:404;}
int esp_http_client_read(esp_http_client_handle_t h,char*b,int n){
  if(W.dropAt>=0&&(long)h->at>=W.dropAt&&h->body.size()>1000) return -1;
  size_t k=h->body.size()-h->at; if(k>(size_t)n)k=n; if(k>1500)k=1500; memcpy(b,h->body.data()+h->at,k); h->at+=k; T+=5; return (int)k;}
esp_err_t esp_http_client_close(esp_http_client_handle_t){return 0;}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t h){delete h;W.openClients--;return 0;}
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t*){return part();}
const esp_partition_t *esp_ota_get_running_partition(){return part();}
esp_err_t esp_ota_begin(const esp_partition_t*,size_t,esp_ota_handle_t*h){*h=7;W.flash.clear();W.otaOpen=true;return 0;}
esp_err_t esp_ota_write(esp_ota_handle_t,const void*d,size_t n){W.flash.append((const char*)d,n);return 0;}
esp_err_t esp_ota_end(esp_ota_handle_t){W.otaOpen=false;return W.imageOk?0:-1;}
esp_err_t esp_ota_abort(esp_ota_handle_t){W.otaOpen=false;return 0;}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t*){W.bootSet=true;return 0;}
esp_err_t esp_ota_get_state_partition(const esp_partition_t*,esp_ota_img_states_t*s){*s=(esp_ota_img_states_t)W.imgState;return 0;}
esp_err_t esp_ota_mark_app_valid_cancel_rollback(){W.valid=true;return 0;}

static int bad=0;
static void ck(bool ok,const char*w){printf("%s  %s\n",ok?"PASS":"FAIL",w); if(!ok)bad++;}
static void run(uint32_t ms){for(uint32_t e=T+ms;T<e;T+=50) otaTick(T);}
static std::string sha(const std::string&s){mbedtls_sha256_context c;mbedtls_sha256_starts(&c,0);mbedtls_sha256_update(&c,(const unsigned char*)s.data(),s.size());unsigned char d[32];mbedtls_sha256_finish(&c,d);char h[65];for(int i=0;i<32;i++)snprintf(h+i*2,3,"%02x",d[i]);return h;}
static const std::string U="https://drayroberts.github.io/TamaPoke/firmware/";
static std::string app(200000,'x');
static void publish(const char*v,const std::string&s=""){
  char j[300]; snprintf(j,sizeof j,"{\n  \"version\": \"%s\",\n  \"file\": \"app-%s.bin\",\n  \"size\": %zu,\n  \"sha256\": \"%s\"\n}",v,v,app.size(),s.empty()?sha(app).c_str():s.c_str());
  W.web.clear(); W.web[U+"latest.json"]=j; W.web[U+"app-"+v+".bin"]=app; W.bootSet=false; W.http=200; W.dropAt=-1; W.tlsBad=false; W.imageOk=true;}
static bool clean(){return W.openClients==0&&!W.otaOpen&&!W.ap&&W.mode==0;}
static void toReady(){otaStop(); otaCheck(); run(1500);}

int main(){
  ck(sha("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","the test's own SHA-256 is right");
  ck(otaVersionCmp("3.12.1","3.12.0")>0&&otaVersionCmp("3.9","3.12")<0&&otaVersionCmp("3.12","3.12.0")==0&&otaVersionCmp("4","3.99.9")>0,"versions compare as numbers");
  OtaInfo o; std::string g64(64,'a');
  ck(!otaParse("",&o)&&!otaParse("<html>404</html>",&o),"a page that is not ours is refused");
  ck(!otaParse("{\"version\":\"9\",\"file\":\"../x.bin\",\"size\":5,\"sha256\":\""+g64+"\"}",&o),"a file outside our folder is refused");
  ck(!otaParse("{\"version\":\"9\",\"file\":\"a.bin\",\"size\":5,\"sha256\":\"zz\"}",&o),"so is a bad checksum field");
  ck(verifyRollbackLater(),"the core leaves a new version on trial");

  otaBegin("3.12.0"); ck(!otaHasWifi()&&otaState()==OTA_IDLE,"starts with no network, doing nothing");
  otaCheck(); ck(otaState()==OTA_IDLE,"and will not check without one");

  // ---- setting the network up from the phone
  W.goodSsid="Bob's <b>\"Net\""; W.goodPass="password1"; W.nets={W.goodSsid,"Cafe",W.goodSsid,""};
  otaSetup(); run(500); ck(otaState()==OTA_SCAN,"setup lists networks first");
  W.scan=4; run(100); ck(otaState()==OTA_PORTAL&&W.ap,"then the hotspot comes up");
  ck(W.apPass.size()==8&&W.apPass==otaApPass()&&W.apName==otaApName(),"with the password shown on screen");
  WebServer*s=WebServer::live; s->hit("/");
  ck(s->body.find("<b>\"")==std::string::npos&&s->body.find("Bob&#39;s &lt;b&gt;")!=std::string::npos,"a hostile network name cannot inject into the page");
  {size_t a=s->body.find("Bob&#39;s"),n=0;while(a!=std::string::npos){n++;a=s->body.find("Bob&#39;s",a+1);} ck(n==2,"a repeated network is listed once");}
  s->hit("/generate_204"); ck(s->code==302,"any other address leads to the page");
  s->args={{"s","Cafe"},{"p","short"}}; s->hit("/save"); run(3000); ck(otaState()==OTA_PORTAL,"a too-short password is sent back");
  s->args={{"s",W.goodSsid},{"p","wrongpass"}}; s->hit("/save"); run(1000); ck(W.ap,"the hotspot waits for the reply to arrive");
  run(30000); ck(otaState()==OTA_FAIL&&otaError()==OTA_E_WIFI&&clean(),"a wrong password is reported");
  ck(!otaHasWifi(),"and never saved");
  publish("3.12.0"); W.scan=4; otaSetup(); run(200); s=WebServer::live;
  s->args={{"s",""},{"o",W.goodSsid},{"p","password1"}}; s->hit("/save"); run(4000);
  ck(otaHasWifi()&&otaState()==OTA_CURRENT,"the right one is saved and checks straight away");
  ck(clean(),"with the radio off afterwards"); ck(W.bundleUsed,"HTTPS certificates are verified");
  otaBegin("3.12.0"); ck(!strcmp(otaSsid(),W.goodSsid.c_str()),"it survives a restart");

  // ---- updating
  publish("3.11.9"); toReady(); ck(otaState()==OTA_CURRENT,"an older version is not offered");
  publish("3.12.1"); toReady(); ck(otaState()==OTA_READY&&!strcmp(otaNewVersion(),"3.12.1"),"a newer one is");
  ck(!W.bootSet&&W.flash.empty(),"and nothing is written until the player says so");
  otaInstall(); run(300); ck(otaState()==OTA_DOWNLOAD,"install starts");
  run(200); ck(otaProgress()>0&&otaProgress()<100,"and reports progress while the screen keeps running");
  run(5000); ck(otaState()==OTA_DONE&&W.bootSet&&W.flash==app&&clean(),"then the exact file is in place and set to boot");

  // ---- everything that can go wrong
  struct{const char*w;std::function<void()>f;}F[]={
    {"the connection drops halfway",[]{W.dropAt=90000;}},
    {"the file does not match its checksum",[]{publish("3.12.1",std::string(64,'0'));}},
    {"the file is the wrong size",[]{W.web[U+"app-3.12.1.bin"].resize(150000);}},
    {"the image is not valid",[]{W.imageOk=false;}},
    {"the file is missing",[]{W.web.erase(U+"app-3.12.1.bin");}},
    {"the certificate is refused",[]{W.tlsBad=true;}},
    {"it is too big for the slot",[]{W.partSize=1000;}},
  };
  for(auto&c:F){publish("3.12.1"); c.f(); 
    if(W.tlsBad){W.tlsBad=false;toReady();W.tlsBad=true;} else toReady();
    otaInstall(); run(8000); bool ok=otaState()==OTA_FAIL&&!W.bootSet&&clean(); if(!ok)printf("state %d err %d\n",otaState(),otaError()); ck(ok,c.w); W.partSize=0x300000;}
  publish("3.12.1"); W.http=503; toReady(); ck(otaState()==OTA_FAIL&&otaError()==OTA_E_NET&&clean(),"the site is down");
  W.goodPass="changed!!"; publish("3.12.1"); otaStop(); otaCheck(); run(30000); ck(otaState()==OTA_FAIL&&otaError()==OTA_E_WIFI&&otaHasWifi(),"home WiFi unreachable: reported, and the network is kept");
  W.goodPass="password1"; toReady(); ck(otaState()==OTA_READY,"and it recovers from all of that");
  otaInstall(); run(400); otaStop(); ck(otaState()==OTA_IDLE&&clean()&&!W.bootSet,"stopping halfway leaves nothing behind");
  W.scan=0; otaSetup(); run(200); ck(otaState()==OTA_PORTAL,"no networks in range still opens the page"); run(601000); ck(otaState()==OTA_IDLE&&clean(),"an unused hotspot closes by itself");

  W.imgState=1; W.valid=false; otaConfirmHealthy(); ck(W.valid,"a version on trial is kept once it proves itself");
  W.imgState=2; W.valid=false; otaConfirmHealthy(); ck(!W.valid,"and an approved one is left alone");
  otaForget(); otaBegin("3.12.0"); ck(!otaHasWifi(),"forget really forgets");
  printf("%s\n",bad?"FAILURES":"all good"); return bad?1:0;
}
