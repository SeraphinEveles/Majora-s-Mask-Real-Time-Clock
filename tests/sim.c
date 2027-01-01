// Runs the mod against the game's own clock and day-transition code, with a simulated PC clock.
// Scenes, cutscenes, the day title screen and the moon crash are modelled just closely enough to drive that code.
#ifndef TRACE
#define TRACE -1
#endif
#include "global.h"
#include "overlays/actors/ovl_En_Test4/z_en_test4.h"
#include "overlays/actors/ovl_Obj_Um/z_obj_um.h"
extern int printf(const char*, ...); extern void exit(int); extern void* memset(void*, int, unsigned);

static unsigned now_ms_hi; static unsigned long long now_ms; // ms since 2020-01-01 local
static unsigned cfg_skips, cfg_moon, cfg_hud = 2;
SaveContext gSaveContext; static RegEditor reg; RegEditor* gRegEditor = &reg;
static PlayState P; static Player player; static EnTest4 T4; static int t4_alive;
static int cs_id = -1, cs_frames, queued, has_cs = 1, in_csmode, title, crash, telops, bells, dawns, verbose;
u8 gSceneSeqState, gWeatherMode, gHorseIsMounted; u16 gSkyboxNumStars;
extern ActorProfile En_Test4_Profile;
// --- recomp API
u32 recomp_get_config_u32(const char* k){ return k[0]=='t'?cfg_skips:k[0]=='m'?cfg_moon:cfg_hud; }
u32 realtime_local_seconds(void){ return now_ms/1000; }
// --- game stubs
s32 FrameAdvance_IsEnabled(PlayState*p){return 0;} s16 CutsceneManager_GetCurrentCsId(void){return cs_id;}
bool Play_InCsMode(PlayState*p){return in_csmode || cs_id>=0;}
s16 CutsceneManager_IsNext(s16 id){return queued;} void CutsceneManager_Queue(s16 id){queued=1;}
s16 CutsceneManager_Start(s16 id, Actor*a){cs_id=id;queued=0;return id;} s16 CutsceneManager_Stop(s16 id){cs_id=-1;return 0;}
static CutsceneEntry ce; CutsceneEntry* CutsceneManager_GetCutsceneEntry(s16 id){ce.additionalCsId=6;return &ce;}
void Message_DisplaySceneTitleCard(PlayState*p,u16 id){title=id;}
void Interface_NewDay(PlayState*p,s32 d){dawns++;} void Environment_NewDay(EnvironmentContext*e){} void Environment_PlaySceneSequence(PlayState*p){}
void Audio_PlaySfx(u16 s){} void Audio_PlaySfx_2(u16 s){} void Audio_PlaySfx_BigBells(Vec3f*p,u8 v){bells++;}
s32 Play_IsDebugCamEnabled(void){return 0;} void Play_SetRespawnData(PlayState*p,s32 a,u16 b,s32 c,s32 d,Vec3f*e,s16 f){}
u16 Entrance_CreateFromSpawn(s32 s){return 0;}
void func_80169EFC(PlayState*p){p->transitionTrigger=TRANS_TRIGGER_START;} void func_80169FDC(PlayState*p){}
void Actor_Kill(Actor*a){a->update=0;t4_alive=0;} void Interface_SetHudVisibility(u16 v){} 
void Interface_StartMoonCrash(PlayState*p){crash++;gSaveContext.save.day=4;gSaveContext.save.eventDayCount=4;gSaveContext.save.time=CLOCK_TIME(6,0)+10;p->transitionTrigger=TRANS_TRIGGER_START;}
u32 Environment_GetStormState(PlayState*p){return 0;} void Environment_PlayStormNatureAmbience(PlayState*p){} void Environment_StopStormNatureAmbience(PlayState*p){}
void DayTelop_Init(GameState*g){}
// unused by the tests
void GfxPrint_Init(GfxPrint*a){} void GfxPrint_Open(GfxPrint*a,Gfx*b){} Gfx* GfxPrint_Close(GfxPrint*a){return 0;} void GfxPrint_Destroy(GfxPrint*a){}
void GfxPrint_SetColor(GfxPrint*a,u32 r,u32 g,u32 b,u32 c){} void GfxPrint_SetPosPx(GfxPrint*a,s32 x,s32 y){} s32 GfxPrint_Printf(GfxPrint*a,const char*f,...){return 0;} void Gfx_SetupDL39_Overlay(GraphicsContext*g){}
// --- mod entry points
void realtime_before_update_time(PlayState*,EnvironmentContext*,PauseContext*,MessageContext*,GameOverContext*); void realtime_after_update_time(void);
void realtime_on_play_update(PlayState*); void realtime_after_play_update(PlayState*); void realtime_on_play_init(PlayState*); void realtime_after_play_init(PlayState*);
void realtime_after_load_save(struct FileSelectState*,SramContext*); void realtime_on_end_of_cycle(PlayState*); void realtime_before_wagon_update(Actor*,PlayState*);

void Environment_UpdateTime(PlayState*,EnvironmentContext*,PauseContext*,MessageContext*,GameOverContext*);
static int fails;
#define CHECK(c, ...) do{ if(!(c)){fails++; printf("  FAIL line %d: %s  ",__LINE__,#c); printf(__VA_ARGS__); printf(" | day %d time %02d:%02d t4=%d idx=%d\n",gSaveContext.save.day,gSaveContext.save.time*24/65536,(gSaveContext.save.time*1440/65536)%60,t4_alive,T4.daytimeIndex);} }while(0)
#define DAY_MS 86400000ull
static void set_now(int day,int h,int m){ now_ms = (2558ull+day)*DAY_MS + (h*60ull+m)*60000ull; } // some day in Jan 2027
static int real_minutes(void){ return (now_ms%DAY_MS)/60000; }
static int game_minutes(void){ return (gSaveContext.save.time*1440u)>>16; }
static int err_minutes(void){ int d=game_minutes()-real_minutes(); if(d>720)d-=1440; if(d<-720)d+=1440; return d; }

static int scene_has_t4 = 1, scene_speed = 3;
static void play_init(void){
again:
  memset(&P,0,sizeof P);
  realtime_on_play_init(&P);
  if(CHECK_EVENTINF(EVENTINF_TRIGGER_DAYTELOP)){ CLEAR_EVENTINF(EVENTINF_TRIGGER_DAYTELOP);
telop: telops++; Sram_IncrementDay(); gSaveContext.save.time=CLOCK_TIME(6,0); now_ms+=5000; gSaveContext.respawnFlag=0; 
    memset(&P,0,sizeof P); realtime_on_play_init(&P); }
  if(gSaveContext.nextDayTime!=NEXT_TIME_NONE) {}
  gSaveContext.save.isNight = gSaveContext.save.time>=CLOCK_TIME(18,0)||gSaveContext.save.time<CLOCK_TIME(6,30);
  R_TIME_SPEED=scene_speed; cs_id=-1; queued=0; t4_alive=0; P.actorCtx.actorLists[ACTORCAT_PLAYER].first=(Actor*)&player; player.stateFlags1=0;
  // z_en_test4's "already loaded" flag is cleared with the overlay
  extern void test_reset_loaded(void); test_reset_loaded();
  if(scene_has_t4){ memset(&T4,0,sizeof T4); T4.actor.id=ACTOR_EN_TEST4; T4.actor.update=En_Test4_Profile.update; T4.actor.csId=has_cs?5:-1;
    T4.actor.params = 1<<5; P.actorCtx.actorLists[ACTORCAT_SWITCH].first=(Actor*)&T4; t4_alive=1;
    int d0=gSaveContext.save.day; En_Test4_Profile.init(&T4.actor,&P); if(d0==0&&!t4_alive) goto telop; }
  realtime_after_play_init(&P);
}
static int ms_per_frame=50;
static void frame(void){
  realtime_on_play_update(&P);
  if(t4_alive) T4.actor.update(&T4.actor,&P);
  realtime_before_update_time(&P,&P.envCtx,&P.pauseCtx,&P.msgCtx,&P.gameOverCtx);
  Environment_UpdateTime(&P,&P.envCtx,&P.pauseCtx,&P.msgCtx,&P.gameOverCtx);
  { s8 idx=T4.daytimeIndex; u16 t=gSaveContext.save.time; int mid=t4_alive&&T4.transitionCsTimer>0&&T4.transitionCsTimer<60; realtime_after_update_time();
    if(mid) CHECK(T4.daytimeIndex==idx,"index changed during transition"); }
  realtime_after_play_update(&P);
  now_ms+=ms_per_frame;
  if(P.transitionTrigger!=0 && !crash) play_init();
}
static void run(int seconds){ int n=seconds*1000/ms_per_frame; while(n-- && !crash) frame(); }
static void reset(void){ memset(&gSaveContext,0,sizeof gSaveContext); gSaveContext.gameMode=GAMEMODE_NORMAL; gSaveContext.nextDayTime=NEXT_TIME_NONE; gSaveContext.nextCutsceneIndex=0xFFEF;
  cfg_skips=cfg_moon=0; has_cs=1; scene_has_t4=1; scene_speed=3; crash=telops=bells=dawns=title=in_csmode=0; ms_per_frame=50; memset(&player,0,sizeof player); }
static void new_cycle(void){ realtime_on_end_of_cycle(&P); gSaveContext.save.day=0; gSaveContext.save.eventDayCount=0; gSaveContext.save.time=CLOCK_TIME(6,0)-1; play_init(); }
static void load(int day,int h,int m){ gSaveContext.save.day=gSaveContext.save.eventDayCount=day; gSaveContext.save.time=CLOCK_TIME(h,m); gSaveContext.save.isOwlSave=0; gSaveContext.save.entrance=0xD800; realtime_after_load_save(0,0); play_init(); }
static void reload(void){ gSaveContext.save.isOwlSave=0; gSaveContext.save.entrance=0xD800; realtime_after_load_save(0,0); play_init(); }
#define T(name) printf("%s\n",name)

int main(void){
  int i,h;
  for(has_cs=1;has_cs>=0;has_cs--){ int keep=has_cs; reset(); has_cs=keep;
    T(has_cs?"Full 72 hours, started at dawn (town)":"Full 72 hours, started at dawn (scene without transition cutscenes)");
    set_now(0,6,0); new_cycle(); run(30);
    for(h=0;h<72*60 && !crash;h++){ run(60); int ph=(now_ms-(2558ull*DAY_MS)-6*3600000ull)/DAY_MS; 
      if(!crash){ CHECK(err_minutes()>=-1&&err_minutes()<=2,"off by %d min at real %02d:%02d",err_minutes(),real_minutes()/60,real_minutes()%60); if((real_minutes()%1440)>362||real_minutes()<355) CHECK(gSaveContext.save.day==ph+1,"expected day %d",ph+1); }
      if(fails>8) exit(1); }
    printf("  crash after %d min; telops %d dawns %d bells %d\n",h,telops,dawns,bells);
    CHECK(crash==1,"crash"); CHECK(h>=4318&&h<=4321,"%d min",h); if(has_cs) CHECK(telops==3,"telops"); CHECK(bells>40,"bells"); has_cs=keep; }

  T("New cycle at every half hour: settles on real time, still day 1");
  for(i=0;i<48;i++){ reset(); set_now(3,i/2,(i%2)*30); new_cycle(); CHECK(gSaveContext.save.day==1,""); if(i!=12){CHECK(err_minutes()==0||err_minutes()==-1,"first frame, start %d:%02d",i/2,i%2*30); CHECK(dawns==1,"");} title=0; if(i!=11){run(20); CHECK(title==0,"no dusk replay");} run(60); CHECK(gSaveContext.save.day==1,"start %d:%02d",i/2,i%2*30); if(i!=11)CHECK(err_minutes()>=-1&&err_minutes()<=2,"start %d:%02d err %d",i/2,i%2*30,err_minutes()); CHECK(!crash,"");
     CHECK((T4.daytimeIndex==0)==(real_minutes()>=1080||real_minutes()<360),"half at %d:%02d",i/2,i%2*30); }

  T("Two cycles in a row: the second starts on day 1 again");
  reset(); set_now(0,12,0); new_cycle(); run(60); set_now(2,13,0); run(120); CHECK(gSaveContext.save.day==3,"reach day 3"); CHECK(err_minutes()>=-1&&err_minutes()<=2,"%d",err_minutes()); new_cycle(); run(60); CHECK(gSaveContext.save.day==1,"restart"); CHECK(err_minutes()>=-1&&err_minutes()<=2,"");

  T("Existing save, mod newly installed: keeps its day");
  for(i=1;i<=3;i++){ reset(); set_now(5,15,24); load(i,22,10); run(5); CHECK(gSaveContext.save.day==i,""); CHECK(err_minutes()==0||err_minutes()==-1,"%d",err_minutes()); CHECK(T4.daytimeIndex==1,""); }

  T("Save and come back later");
  { struct{int dd,h,m,day;} c[]={{0,23,0,1},{1,2,0,1},{1,5,59,1},{1,6,0,2},{1,6,1,2},{1,19,0,2},{2,5,0,2},{2,12,0,3},{3,5,30,3},{3,7,0,3},{9,20,15,3}};
    for(i=0;i<11;i++){ reset(); set_now(0,20,0); load(1,9,0); run(10); set_now(c[i].dd,c[i].h,c[i].m); reload(); CHECK(gSaveContext.save.day==c[i].day&&gSaveContext.save.eventDayCount==c[i].day,"case %d want %d",i,c[i].day); run(20); if(i!=2){CHECK(err_minutes()>=-1&&err_minutes()<=2,"case %d err %d",i,err_minutes()); CHECK(gSaveContext.save.day==c[i].day,"case %d after run",i);} CHECK(!crash,"case %d",i);} }

  T("Away past the end with 'Falls': moon crashes on return");
  reset(); cfg_moon=1; set_now(0,20,0); load(1,9,0); run(10); set_now(3,7,0); reload(); CHECK(gSaveContext.save.day==3,""); run(10); CHECK(crash==1,"");

  T("PC asleep with the game open over the final dawn: moon waits; playing through it: moon falls");
  reset(); set_now(0,20,0); load(3,20,0); run(10); set_now(1,9,0); run(90); CHECK(!crash,""); CHECK(gSaveContext.save.day==3,""); CHECK(err_minutes()>=-1&&err_minutes()<=2,"%d",err_minutes());
  reset(); set_now(0,5,50); load(3,5,0); run(300); CHECK(!crash,"early"); run(330); CHECK(crash==1,"");

  T("PC asleep for 1.5 days mid-cycle: every dawn and dusk is played");
  reset(); set_now(0,12,0); load(1,12,0); run(10); set_now(1,20,0); run(120); CHECK(gSaveContext.save.day==2&&telops==1,"telops %d",telops); CHECK(err_minutes()>=-1&&err_minutes()<=2,"");

  T("PC clock moved back an hour / a week");
  reset(); set_now(0,15,0); load(2,15,0); run(10); set_now(0,14,0); run(5); CHECK(gSaveContext.save.day==2&&err_minutes()>=-1&&err_minutes()<=0,"");
  set_now(-7,13,0); run(5); CHECK(gSaveContext.save.day==2&&err_minutes()>=-1&&err_minutes()<=0,""); set_now(-9,23,0); reload(); run(5); CHECK(gSaveContext.save.day==2&&err_minutes()>=-1&&err_minutes()<=0,"");

  T("Paused for 40 minutes, then caught up");
  reset(); set_now(0,15,0); load(2,15,0); run(5); P.pauseCtx.state=6; i=gSaveContext.save.time; run(2400); CHECK(gSaveContext.save.time==i,""); P.pauseCtx.state=0; run(1); CHECK(err_minutes()==0||err_minutes()==-1,"%d",err_minutes());

  T("Scene where time stands still, across dusk");
  reset(); set_now(0,17,50); load(2,15,0); run(5); scene_speed=0; play_init(); i=gSaveContext.save.time; run(1800); CHECK(gSaveContext.save.time==i,""); scene_speed=3; play_init(); run(60); CHECK(err_minutes()>=-1&&err_minutes()<=2&&T4.daytimeIndex==0,"");

  T("Scene without the day/night actor, across dusk and dawn");
  reset(); scene_has_t4=0; set_now(0,17,50); load(2,15,0); run(1200); CHECK(err_minutes()>=-1&&err_minutes()<=2,""); set_now(1,6,10); run(5); CHECK(gSaveContext.save.day==2&&game_minutes()==359,""); scene_has_t4=1; play_init(); run(60); CHECK(gSaveContext.save.day==3&&telops==1&&!crash,""); CHECK(err_minutes()>=-1&&err_minutes()<=2,"%d",err_minutes());

  T("Races and telescope can't run the clock at vanilla speed; wagon sees a running clock");
  reset(); set_now(0,15,0); load(2,15,0); run(5); { ObjUm um; int moved=0,n=1200; for(i=0;i<n;i++){ realtime_on_play_update(&P); realtime_before_wagon_update((Actor*)&um,&P); moved+=(um.lastTime!=gSaveContext.save.time); T4.actor.update(&T4.actor,&P); in_csmode=1; gSaveContext.save.time+=3; realtime_before_update_time(&P,&P.envCtx,&P.pauseCtx,&P.msgCtx,&P.gameOverCtx); Environment_UpdateTime(&P,&P.envCtx,&P.pauseCtx,&P.msgCtx,&P.gameOverCtx); realtime_after_update_time(); realtime_after_play_update(&P); now_ms+=50;} in_csmode=0; CHECK(moved>=n-2,"moved %d",moved); run(1); CHECK(err_minutes()>=-1&&err_minutes()<=0,"%d",err_minutes());
    moved=0; for(i=0;i<200;i++){frame(); realtime_before_wagon_update((Actor*)&um,&P);} P.pauseCtx.state=6; frame(); frame(); realtime_on_play_update(&P); realtime_before_wagon_update((Actor*)&um,&P); CHECK(um.lastTime==gSaveContext.save.time,"wagon should stop"); }

  T("Songs: blocked by default");
  reset(); set_now(0,15,0); load(2,15,0); gSaveContext.save.timeSpeedOffset=-2; run(1); CHECK(P.interfaceCtx.restrictions.songOfDoubleTime&&P.interfaceCtx.restrictions.invSongOfTime&&gSaveContext.save.timeSpeedOffset==0,"");

  T("Scarecrow dance, skips off: to night returns to real time, to dawn costs a day");
  reset(); set_now(0,15,0); load(1,15,0); run(5); gSaveContext.save.time=CLOCK_TIME(18,0); P.transitionTrigger=1; run(1800); CHECK(gSaveContext.save.day==1&&err_minutes()>=-1&&err_minutes()<=1&&T4.daytimeIndex==1,"%d",err_minutes());
  reset(); set_now(0,22,0); load(1,22,0); run(5); gSaveContext.save.time=CLOCK_TIME(6,0); SET_EVENTINF(EVENTINF_TRIGGER_DAYTELOP); P.transitionTrigger=1; run(60); CHECK(gSaveContext.save.day==2&&err_minutes()>=-1&&err_minutes()<=2,"%d",err_minutes());

  T("Skips on: double time holds, runs at real speed, survives save/load, resets with the cycle");
  reset(); cfg_skips=1; set_now(0,15,0); load(1,15,0); run(5); gSaveContext.save.time=CLOCK_TIME(18,0); title=0; play_init(); run(60); CHECK(title==0x1BB4,"night card"); CHECK(gSaveContext.save.day==1&&game_minutes()>=1080&&game_minutes()<=1082&&T4.daytimeIndex==0,"%d",game_minutes()); run(3600); CHECK(game_minutes()>=1140&&game_minutes()<=1142,"%d",game_minutes());
  gSaveContext.save.time=CLOCK_TIME(6,0); SET_EVENTINF(EVENTINF_TRIGGER_DAYTELOP); P.transitionTrigger=1; run(60); CHECK(gSaveContext.save.day==2&&game_minutes()>=360&&game_minutes()<=362,"%d",game_minutes()); now_ms+=3*3600000; reload(); run(5); CHECK(gSaveContext.save.day==2&&game_minutes()>=540&&game_minutes()<=542,"%d",game_minutes());
  new_cycle(); run(60); CHECK(gSaveContext.save.day==1&&err_minutes()>=-1&&err_minutes()<=2,"%d",err_minutes());

  T("Random doors, cutscenes and scene types around 6:00 and 18:00");
  { unsigned r=12345; int k; 
#define RND(n) ((r=r*1103515245u+12345u,(r>>16)&0x7fff)%(n))
    int shown=0; int trace=TRACE;
    for(k=0;k<3000;k++){ int dusk=RND(2), d=1+RND(3), replay=0, f, tr=0, cs=0, swaps=0, last; unsigned seed=r; reset(); has_cs=RND(2); scene_has_t4=RND(8)!=0; set_now(0,dusk?17:5,59); now_ms+=40000; load(d,12,0); telops=0; last=gSaveContext.save.day*2+!dusk;
      for(f=0;f<3600;f++){ 
        if(tr){ if(--tr==0){ has_cs=RND(2); scene_has_t4=RND(8)!=0; play_init(); } }
        else if(RND(60)==0&&cs_id<0&&!CHECK_EVENTINF(EVENTINF_TRIGGER_DAYTELOP)){ tr=5+RND(30); }
        P.transitionMode=tr?1:0; if(cs){ if(--cs==0) in_csmode=0; } else if(RND(200)==0){cs=1+RND(80);in_csmode=1;}
        frame(); { int h=gSaveContext.save.day*2+(gSaveContext.save.time>=CLOCK_TIME(18,0)||gSaveContext.save.time<CLOCK_TIME(6,0)); if(h!=last){swaps++; last=h; if(k==trace)printf("   f%d day %d %04x real %d:%02d:%02d t4=%d cs=%d idx=%d tr=%d\n",f,gSaveContext.save.day,gSaveContext.save.time,real_minutes()/60,real_minutes()%60,(int)(now_ms/1000%60),t4_alive,has_cs,T4.daytimeIndex,tr);} } if(!dusk&&gSaveContext.save.time>=CLOCK_TIME(6,10)) replay++; if(crash)break; }
      tr=0; in_csmode=0; P.transitionMode=0; scene_has_t4=1; if(!crash) { play_init(); run(20);}
      if((!dusk&&d==3)?!crash:(crash||replay||telops>1||(dusk&&swaps!=1)||gSaveContext.save.day!=d+(dusk?0:1)||err_minutes()<-1||err_minutes()>2)){ if(shown++<6){ fails++; printf("  FAIL case %d %s day %d -> day %d %02d:%02d, %d half-day changes, %d telops, crash %d\n",k,dusk?"dusk":"dawn",d,gSaveContext.save.day,game_minutes()/60,game_minutes()%60,swaps,telops,crash);} }
    } printf("  %d of 3000 cases wrong\n",shown); }

  T("Random doors plus random PC clock changes: always settles on the real time, days never run away");
  { unsigned r=777; int k,wrong=0;
    for(k=0;k<300;k++){ int f,tr=0,c; reset(); set_now(0,RND(24),RND(60)); load(1+RND(2),12,0);
      for(c=0;c<6&&!crash;c++){ int day=gSaveContext.save.day, night=!T4.daytimeIndex&&t4_alive, back=0, lim; unsigned long long old=now_ms;
        int dd=RND(3)-1; set_now(dd,RND(24),RND(60)); back=now_ms<old; telops=0; dawns=0;
        for(f=0;f<2400&&!crash;f++){ if(tr){ if(--tr==0){ has_cs=RND(2); scene_has_t4=RND(8)!=0; play_init(); } } else if(RND(50)==0&&cs_id<0&&!CHECK_EVENTINF(EVENTINF_TRIGGER_DAYTELOP)) tr=5+RND(30); P.transitionMode=tr?1:0; frame(); }
        if(crash)break; tr=0; scene_has_t4=1; P.transitionMode=0; play_init(); run(25); if(crash)break;
        if(err_minutes()<-1||err_minutes()>(back?10:2)||telops>2||(back&&gSaveContext.save.day>day+1)){ if(wrong++<5){fails++; printf("  FAIL %d.%d back=%d day %d -> %d, err %d, telops %d\n",k,c,back,day,gSaveContext.save.day,err_minutes(),telops);} } } }
    printf("  %d wrong\n",wrong); }

  printf(fails?"%d FAILURES\n":"ALL PASSED\n",fails); return fails!=0;
}
