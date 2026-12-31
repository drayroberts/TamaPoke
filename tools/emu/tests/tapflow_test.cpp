// Taps through the REAL loop: finger down, finger up, handleTouch(), dimming and
// all. The other suites call onTap() directly, which is how screens that closed
// themselves one frame after opening passed every test and failed on the board.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "ota.h"
#include <cstdio>
#include <chrono>
#include <thread>
uint32_t g_seed=11; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX=0,g_touchY=0; volatile bool g_touchDown=false;
void FakeESP::restart(){}
int FakeSerial::available(){return 0;}
String FakeSerial::readStringUntil(char){return String("");}
void setup(); void loop(); void openClock(); void uiEggNumRect(int*,int*,int*,int*,bool);
extern Pet pet; extern bool otaOpen, clockOpen, eggPadOpen; extern uint8_t dimStage; extern uint8_t g_emuOta;
static int bad=0, dimmed=0;
static void ck(bool ok,const char*w){printf("%s  %s\n",ok?"PASS":"FAIL",w); if(!ok)bad++;}
static void run(int ms){auto e=std::chrono::steady_clock::now()+std::chrono::milliseconds(ms);
  while(std::chrono::steady_clock::now()<e){loop(); if(dimStage) dimmed++; std::this_thread::sleep_for(std::chrono::milliseconds(1));}}
static void tap(int x,int y){g_touchX=x;g_touchY=y;g_touchDown=true;emuFireInterrupt();run(80);g_touchDown=false;emuFireInterrupt();run(150);}
int main(){
  setup(); if(pet.awaitingStarter()) pet.chooseStarter(4); run(50);
  int x,y,w,h; uiEggNumRect(&x,&y,&w,&h,false);
  int shut=0; for(int i=0;i<8;i++){ tap(x+w/2,y+h/2); if(!eggPadOpen) shut++; eggPadOpen=false; }
  ck(shut==0,"the egg's number pad stays open after a real tap"); if(shut) printf("      closed itself %d of 8 times\n",shut);
  shut=0; for(int i=0;i<8;i++){ openClock(); tap(320,365); if(!otaOpen) shut++; otaOpen=false; clockOpen=false; }
  ck(shut==0,"the update screen stays open after a real tap"); if(shut) printf("      closed itself %d of 8 times\n",shut);
  openClock(); tap(320,365); tap(233,300); ck(otaOpen&&otaState()!=OTA_IDLE,"and its button works through the loop");
  ck(dimmed==0,"touching the screen never counts as five minutes of idling");
  printf("%s\n",bad?"FAILURES":"all good"); return bad?1:0;
}
