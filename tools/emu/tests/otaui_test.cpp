// The update screen: reached from the settings, one meaning per button, and no
// way to walk out of it while the new version is being written.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "ota.h"
#include "i18n.h"
#include <cstdio>
#include <cstdlib>
uint32_t g_seed=11; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX=0,g_touchY=0; volatile bool g_touchDown=false;
static int restarts=0; void FakeESP::restart(){restarts++;}
int FakeSerial::available(){return 0;}
String FakeSerial::readStringUntil(char){return String("");}
void setup(); void loop(); void render();
void onTap(int16_t x,int16_t y); void onSwipe(int); void onSwipeV(int);
void uiOtaButtonAt(int i,int*x,int*y); uint8_t uiOtaButton(int i); void openClock();
extern Pet pet; extern bool otaOpen, clockOpen, g_emuOtaWifi, g_emuUsb; extern int g_emuBat;
extern uint8_t g_emuOta, g_emuOtaErr, g_emuOtaPct; extern Arduino_Canvas *gfx;
static int bad=0;
static void ck(bool ok,const char*w){printf("%s  %s\n",ok?"PASS":"FAIL",w); if(!ok)bad++;}
static void press(int i){int x,y; uiOtaButtonAt(i,&x,&y); onTap(x,y);}
// Every lit pixel must be on the glass: text over the round edge is unreadable.
static int spill(){render(); uint16_t*b=(uint16_t*)gfx->buffer(); int n=0;
  for(int i=0;i<466*466;i++){int X=i%466-233,Y=i/466-233; if(X*X+Y*Y>232*232&&b[i]!=0) n++;} return n;}
static void shot(const char*n){
  const char*d=getenv("SHOTS"); if(!d) return; render(); char p[256]; snprintf(p,sizeof p,"%s/%s.ppm",d,n);
  FILE*f=fopen(p,"wb"); fprintf(f,"P6 466 466 255\n"); uint16_t*b=(uint16_t*)gfx->buffer();
  for(int i=0;i<466*466;i++){uint16_t c=b[i]; int X=i%466-233,Y=i/466-233; unsigned char o[3]={(unsigned char)((c>>11)*255/31),(unsigned char)(((c>>5)&63)*255/63),(unsigned char)((c&31)*255/31)};
    if(X*X+Y*Y>233*233&&!c) o[0]=o[1]=o[2]=90; fwrite(o,1,3,f);} fclose(f);}
int main(){
  setLang(LANG_EN); setup(); if(pet.awaitingStarter()) pet.chooseStarter(4);
  openClock(); shot("o1_settings");
  int h=pet.lastSeenEpoch; onTap(146,365); ck(!clockOpen&&!otaOpen,"OK on the settings still just closes them"); (void)h;
  openClock(); onTap(320,365); ck(otaOpen&&!clockOpen,"UPDATE opens the update screen");
  ck(uiOtaButton(1)==0,"with no network the only offer is to set one up"); shot("o2_first");
  press(0); ck(otaState()==OTA_PORTAL,"which starts the hotspot"); shot("o3_portal");
  press(0); press(1); ck(otaState()==OTA_PORTAL,"no hidden buttons while it is up");
  g_emuOtaWifi=true; onSwipeV(-1); ck(!otaOpen&&otaState()==OTA_IDLE,"a swipe leaves and stops the radio");
  // reported from a board: a tap meant for UPDATE closed the settings instead
  { int wrong=0; for(int y=338;y<=420;y+=2) for(int x=245;x<=395;x+=5){ otaOpen=false; openClock(); onTap(x,y); if(!otaOpen) wrong++; } ck(wrong==0,"no tap on or just under UPDATE can close the settings"); otaOpen=false; }
  { int y=0,x; for(int i=0;i<2;i++){ int q; uiOtaButtonAt(i,&x,&q); if(q>y) y=q; } ck(y<=370,"and its own buttons keep off the bottom edge"); }
  openClock(); onTap(320,365); shot("o4_home"); press(0); ck(otaState()==OTA_CURRENT,"with a network the first button checks"); shot("o5_current");
  g_emuOta=OTA_READY; shot("o6_ready");
  g_emuUsb=false; g_emuBat=20; press(0); ck(otaState()==OTA_READY,"no install on a low battery"); shot("o7_low");
  g_emuUsb=true; press(0); ck(otaState()==OTA_DOWNLOAD,"plugged in, it goes ahead");
  g_emuOtaPct=43; shot("o8_busy"); onSwipe(1); onSwipeV(1); onSwipeV(-1); press(0); press(1);
  ck(otaOpen&&otaState()==OTA_DOWNLOAD,"and nothing can walk out of it");
  g_emuOta=OTA_DONE; loop(); ck(restarts==1,"when done it restarts by itself"); shot("o9_done");
  g_emuOta=OTA_FAIL; g_emuOtaErr=OTA_E_WIFI; shot("o10_fail");
  int over=0; for(int l=0;l<LANG_COUNT;l++){ setLang((Lang)l);
    for(int s=0;s<=OTA_FAIL;s++) for(int e=1;e<=3;e++){ g_emuOta=s; g_emuOtaErr=e; if(spill()){over++; printf("      lang %d state %d err %d\n",l,s,e);} }
    otaOpen=false; openClock(); if(spill()){over++; printf("      lang %d settings\n",l);} clockOpen=false; otaOpen=true; }
  ck(over==0,"nothing runs over the round edge in any language");
  g_emuOta=OTA_PORTAL; setLang(LANG_DE); shot("o11_portal_de"); setLang(LANG_EN);
  printf("%s\n",bad?"FAILURES":"all good"); return bad?1:0;
}
