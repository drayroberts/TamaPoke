// Asking a waiting egg for a species by Pokedex number, driven through the same
// taps a finger makes. The rules that matter: it is optional, it lasts one egg,
// it cannot be used to re-roll the random one, and it refuses what cannot draw.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "noart.h"
#include "i18n.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
uint32_t g_seed=11; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX=0,g_touchY=0; volatile bool g_touchDown=false;
void FakeESP::restart(){exit(0);}
int FakeSerial::available(){return 0;}
String FakeSerial::readStringUntil(char){return String("");}
void setup(); void loop(); void render();
void onTap(int16_t x, int16_t y); void onSwipe(int); void onSwipeV(int);
void uiEggPillRect(int*,int*,int*,int*,bool);
void uiEggNumRect(int*,int*,int*,int*,bool);
void uiEggPadKey(int i, int *x, int *y);
extern Pet pet; extern bool eggPadOpen, screenOff; extern char eggPadBuf[4];
extern Arduino_Canvas *gfx;

static int bad=0;
static void ck(bool ok,const char*w){printf("%s  %s\n",ok?"PASS":"FAIL",w); if(!ok)bad++;}
static void key(int i){int x,y; uiEggPadKey(i,&x,&y); onTap(x,y);}
static void num(){int x,y,w,h; uiEggNumRect(&x,&y,&w,&h,false); onTap(x+w/2,y+h/2);}
static void type(const char *s){for(;*s;s++) key(*s=='0'?10:*s-'1');}
static void ask(const char *s){num(); while(eggPadBuf[0]) key(9); type(s); key(11);}
static void crack(){for(int i=0;i<3;i++) onTap(233,200);}
static void shot(const char *n){
  const char *d=getenv("SHOTS"); if(!d) return;
  render(); char p[256]; snprintf(p,sizeof(p),"%s/%s.ppm",d,n);
  FILE *f=fopen(p,"wb"); fprintf(f,"P6 466 466 255\n");
  uint16_t *b=(uint16_t*)gfx->buffer();
  for(int i=0;i<466*466;i++){uint16_t c=b[i]; int X=i%466-233,Y=i/466-233; bool in=X*X+Y*Y<=233*233;
    unsigned char o[3]={(unsigned char)((c>>11)*255/31),(unsigned char)(((c>>5)&63)*255/63),(unsigned char)((c&31)*255/31)};
    if(!in) o[0]=o[1]=o[2]=90; fwrite(o,1,3,f);} fclose(f);
}

int main(){
  setLang(LANG_EN);
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  crack();
  ck(!pet.isEgg() && pet.speciesId==4, "untouched, the feature changes nothing");

  // ---- random and back is the same creature
  pet.newEgg(); int16_t rolled=pet.eggPeek(); uint8_t tier=pet.eggRarity();
  shot("1_egg_random");
  num(); ck(eggPadOpen, "the second pill opens the pad"); ck(pet.isEgg(), "without cracking the egg");
  shot("2_pad_empty");
  type("172"); shot("3_pad_172");
  key(11);
  ck(!eggPadOpen && pet.eggPeek()==172, "172 OK asks for PICHU"); shot("4_egg_172");
  ck(pet.eggRarity()==tier, "the granted rarity is untouched by the pick");
  num(); key(12);
  ck(!eggPadOpen && pet.eggPeek()==rolled, "RANDOM returns the same hidden creature, not a new roll");

  // ---- it hatches, once
  ask("147"); crack();
  ck(pet.speciesId==147, "the egg hatches what was asked for");
  ck(pet.isRegistered(147), "and registers it");
  pet.newEgg(); ck(pet.eggPick==0, "the next egg is random again");

  // ---- every legal number hatches as itself; every other one is refused
  int wrong=0, let=0, legal=0, evo=0, leg=0;
  bool target[DEX_COUNT+1]={false};
  for (int d=1; d<=DEX_COUNT; d++) if (DEX_TBL[d].evolvesTo) target[DEX_TBL[d].evolvesTo]=true;
  for (int e : EEVEE_EVOS) target[e]=true;
  for (int d=1; d<=DEX_COUNT; d++) {
    pet.newEgg(); int16_t was=pet.eggPeek(); char s[8]; snprintf(s,sizeof(s),"%d",d);
    ask(s);
    bool isLeg=DEX_TBL[d].rarity==R_LEGENDARIO;
    if (target[d]) evo++; else if (isLeg) leg++;
    if (!speciesHasArt(d) || target[d]) { if (pet.eggPeek()!=was || !eggPadOpen) let++; eggPadOpen=false; continue; }
    legal++; crack(); if (pet.speciesId!=d) wrong++;
    while (pet.hasLearnOffer()) pet.declineLearn();
  }
  ck(wrong==0, "every first stage with art hatches as itself, legendaries included");
  printf("      %d allowed, %d evolved, %d of the allowed are legendary\n",legal,evo,leg);
  ck(legal>400 && evo>300 && leg>50, "and that swept a real number of each");
  ck(let==0, "evolutions and species without art are all refused");
  pet.newEgg(); int16_t was=pet.eggPeek();
  ask("0");   ck(eggPadOpen && pet.eggPeek()==was, "0 is refused"); eggPadOpen=false;
  ask("810"); ck(eggPadOpen && pet.eggPeek()==was, "one past the dex is refused"); shot("5_pad_810"); eggPadOpen=false;
  ask("999"); ck(eggPadOpen && pet.eggPeek()==was, "999 is refused"); eggPadOpen=false;
  ask("6"); shot("6_pad_evo"); ck(eggPickCheck(6)==EGGPICK_NOHATCH,"CHARIZARD: cannot be hatched"); eggPadOpen=false;
  num(); while(eggPadBuf[0]) key(9); type("150"); shot("6b_pad_legend"); key(11); ck(!eggPadOpen && pet.eggPeek()==150,"MEWTWO can be asked for");
  int shut=0; for (int e : {107,182,186,199,237,268,292,368,414,475,478,792,809}) { char s[8]; snprintf(s,sizeof(s),"%d",e); ask(s); if (eggPadOpen || pet.eggPeek()!=e) shut++; eggPadOpen=false; }
  ck(shut==0,"the 13 split branches nothing evolves into can be asked for"); pet.pickEgg(0);
  ck(eggPickCheck(668)==EGGPICK_NOHATCH && eggPickCheck(538)==EGGPICK_NOART,"an evolution without art gives the reason that hides its name");
  num(); while(eggPadBuf[0]) key(9); key(11);
  ck(eggPadOpen, "OK on an empty pad is refused");
  type("1234"); ck(!strcmp(eggPadBuf,"4"), "a fourth digit starts over rather than overflowing");
  eggPadOpen=false;
  ask("007"); ck(pet.eggPeek()==7, "leading zeros are fine");

  // ---- a region whose pack is missing
  uint16_t art=gRegionArt; pet.newEgg(); was=pet.eggPeek(); gRegionArt=1;
  ask("258"); ck(eggPadOpen && pet.eggPick==0, "a species whose pack is missing is refused"); shot("7_pad_nopack");
  eggPadOpen=false; ask("4"); ck(pet.eggPeek()==4, "one whose pack is present is not");
  gRegionArt=art;

  // ---- region pill after a pick
  pet.newEgg(); rolled=pet.eggPeek(); uint8_t r0=pet.region; ask("147");
  {int x,y,w,h; uiEggPillRect(&x,&y,&w,&h,false); onTap(x+w/2,y+h/2);}
  ck(pet.region!=r0 && pet.eggPick==0, "changing region drops the pick");
  bool leaked=false; for(int i=0;i<REGION_COUNT;i++) if(pet.eggByRegion[i]==147 && rolled!=147) leaked=true;
  ck(!leaked, "and the pick never enters the per-region memory");
  pet.setRegion(r0); ck(pet.eggPeek()==rolled, "so the original region still holds its own creature");

  // ---- cancelling
  ask("172"); num(); type("1"); onSwipeV(-1); ck(!eggPadOpen && pet.eggPeek()==172, "a vertical swipe cancels");
  num(); onSwipe(1); ck(!eggPadOpen && pet.eggPeek()==172, "a horizontal swipe cancels");

  // ---- survives power-off
  {Pet again; again.begin(); ck(again.isEgg() && again.eggPeek()==172, "a pick survives a restart");}

  // ---- the three-minute self-hatch waits for the pad
  pet.newEgg(); num();
  loop(); ck(pet.isEgg() && eggPadOpen && pet.eggHold, "loop() holds the egg while the pad is up");
  screenOff=true; loop(); ck(!eggPadOpen && !pet.eggHold, "and lets go when the screen is turned off");
  screenOff=false;

  // ---- geometry
  int ax,ay,aw,ah,bx,by,bw,bh; uiEggPillRect(&ax,&ay,&aw,&ah,true); uiEggNumRect(&bx,&by,&bw,&bh,true);
  ck(ax+aw<=bx, "the two pills' hit areas do not overlap"); ck(bh>=44&&bw>=44, "the new one is finger sized");
  pet.newEgg(); bool ok=true;
  for(int i=0;i<6;i++){onTap(bx+bw/2,by+bh+5); onTap(bx+bw+5,by+bh/2); if(!pet.isEgg()||eggPadOpen) ok=false;}
  ck(ok, "a near miss does nothing");

  // Last, because it runs this Pet's clock past the real one: ten minutes of
  // ticks with the pad up, then one more after it is put away.
  pet.newEgg(); uint32_t t=millis(); pet.eggHold=true;
  pet.update(t+10*PET_TICK_MS); ck(pet.isEgg(), "ten minutes on the pad do not hatch the egg");
  pet.pickEgg(172); pet.eggHold=false;
  pet.update(t+12*PET_TICK_MS); ck(pet.speciesId==172, "and afterwards it hatches by itself into the pick");
  printf("%s\n",bad?"FAILURES":"all good"); return bad?1:0;
}
