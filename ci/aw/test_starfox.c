// The test of pnl_starfox.c (test_starfox.sh): a run as the game logs it, each page written as a picture, then with a number: touches at random
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pnl_starfox.c"
#include "game_area.h"
#include <assert.h>
static game_area A; 
void nxhost_game_area(char *b, size_t n){ game_area_text(&A,b,n); }
int pn_ft_read(float *o,int n){ int k=n<120?n:120; for(int i=0;i<k;i++)o[i]=16.7f; return k; }
static uint32_t px[1240*1080];
static void shot(const char*n){ for(int i=0;i<30;i++){ pnl_starfox_frame(px,1240,1080); usleep(16000);} usleep(700000); pnl_starfox_frame(px,1240,1080); usleep(260000); U.dirty=1; U.anim=0; pnl_starfox_frame(px,1240,1080);
  char p[99]; snprintf(p,99,"%s.ppm",n); FILE*f=fopen(p,"wb"); fprintf(f,"P6 1240 1080 255\n"); for(int i=0;i<1240*1080;i++){ fputc(px[i]>>16,f);fputc(px[i]>>8,f);fputc(px[i],f);} fclose(f);}
static void tap(int act,int arg){ U.dirty=1; pnl_starfox_frame(px,1240,1080); for(int i=0;i<U.nh;i++) if(U.hit[i].act==act&&U.hit[i].arg==arg){ float x=U.hit[i].x+U.hit[i].w/2,y=U.hit[i].y+U.hit[i].h/2; pnl_starfox_touch(1,x,y); pnl_starfox_frame(px,1240,1080); pnl_starfox_touch(0,x,y); pnl_starfox_frame(px,1240,1080); return;} printf("no target %d %d\n",act,arg); abort(); }
static void say(const char*s){ char b[400]; snprintf(b,400,"game-0-package: Loading /out/ship_data/x/data/eclipse/%s.level.package_list (1)",s); assert(game_area_line(&A,b,strlen(b))); usleep(260000); pnl_starfox_frame(px,1240,1080);}
#define STAGE(s) say("environments/" s "/map_" s)
#define RES(s) say("ui/mission_results/mission_results_location_" s)
#define NEXT(s) say("cinematics/x/" s "_cin")
static int same(const run_t *a, const run_t *b) {   // (field by field: the padding between them is not kept)
  if (a->at != b->at || a->mode != b->mode || a->n != b->n) return 0;
  for (int i = 0; i < a->n; i++) if (a->m[i].stage != b->m[i].stage || a->m[i].hits != b->m[i].hits || a->m[i].next != b->m[i].next || memcmp(a->m[i].back, b->m[i].back, 3)) return 0;
  return 1; }
static int fuzz(int seed) {   // touches anywhere, in any order, with the game's events between them
  static const char *const st[] = {"corneria", "sector_y", "aquas", "zoness", "venom", "nowhere"}; srand((unsigned)seed); int down = 0;
  for (int i = 0; i < 2500; i++) {
    if (rand() % 3 == 0) down = !down;
    pnl_starfox_touch(down, (float)(rand() % 1240), (float)(rand() % 1080)); if (rand() % 60 == 0) G.seen = 0;
    if (rand() % 40 == 0) { char b[200]; snprintf(b, sizeof b, rand() & 1 ? "%u level environments/%s/map_%s" : "%u result %s", G.seen + 1, st[rand() % 6], st[rand() % 6]); follow(b); }
    if (i % 5 == 0) { pnl_starfox_frame(px, 1240, 1080); assert(U.tab >= 0 && U.tab < TABS && G.nrun <= KEEP); }
  }
  printf("fuzz %d ok\n", seed); return 0; }
int main(int c, char **v){
  if (c > 1) { assert(pnl_starfox_init()); return fuzz(atoi(v[1])); }
  assert(pnl_starfox_init()); double t=now_s(); pnl_starfox_frame(px,1240,1080); printf("first %.0f ms\n",(now_s()-t)*1e3);
  shot("0-empty");
  say("environments/frontend/frontend"); assert(G.area==-1);
  STAGE("corneria"); assert(G.area==CORNERIA&&U.tab==T_MISSION&&G.nrun==1); usleep(600000); shot("1-corneria");
  tap(A_SEG,1); tap(A_GOAL,2); tap(A_GOAL,7); assert(G.goals[0]==(4|128)); shot("2-goals");
  RES("corneria"); assert(U.report); for(int i=0;i<16;i++) tap(A_STEP,10); assert(U.hits==160&&won_now()); shot("3-report"); tap(A_BACK,2); shot("3b"); tap(A_BACK,2);
  NEXT("corneria_debrief_to_sector_y"); assert(U.report&&U.picked==SECTOR_Y); tap(A_SAVE,0); assert(G.medal[0]==1&&U.tab==T_MAP); shot("4-map");
  STAGE("sector_y"); RES("sector_y"); tap(A_DIAL,0); tap(A_STEP,1); tap(A_BACK,0); tap(A_SAVE,0); NEXT("sectory_debrief_to_aquas");
  STAGE("aquas"); RES("aquas"); NEXT("aquas_debrief_to_zoness"); tap(A_DROP,0); assert(run_last(run_now())->next==ZONESS);
  STAGE("zoness"); STAGE("zoness"); assert(run_now()->n==4); RES("zoness"); tap(A_STEP,10); tap(A_SAVE,0); NEXT("zoness_debrief_to_sector_z"); STAGE("sector_z"); NEXT("sectorz_debrief_to_area6"); STAGE("area_6"); NEXT("area6_debrief_to_venom"); assert(U.picked==VENOM_2);
  STAGE("venom"); assert(G.area==VENOM_2&&run_now()->n==7); shot("5-venom2"); say("enemies/andross/levels/map_andross"); assert(G.area==VENOM_2&&run_now()->n==7); assert(G.nrun==1);
  tap(A_TAB,T_MAP); shot("6-map");
  STAGE("corneria"); assert(G.nrun==2&&run_now()->n==1); say("mp/corneria/map_corneria"); assert(G.area==-1);
  tap(A_TAB,T_RECORDS); shot("7-records"); pnl_starfox_touch(1,600,900); pnl_starfox_frame(px,1240,1080); usleep(20000); pnl_starfox_touch(1,600,300); pnl_starfox_frame(px,1240,1080); pnl_starfox_touch(0,600,300); pnl_starfox_frame(px,1240,1080); assert(U.tab==T_RECORDS&&U.scroll>0); shot("8-scrolled");
  tap(A_TAB,T_OPTIONS); tap(A_MODE,2); assert(G.mode==EXPERT); shot("9-options");
  open_stage(SECTOR_X); shot("a-sectorx"); open_stage(TITANIA); shot("b-titania"); open_stage(KATINA); shot("c-katina");
  run_t k=G.run[0]; int nr=G.nrun; unsigned md=G.medal[0]; memset(&G,0,sizeof G); load(); assert(G.nrun==nr&&same(&k,&G.run[0])&&G.medal[0]==md&&G.mode==EXPERT&&G.goals[0]==132);
  t=now_s(); for(int i=0;i<40;i++){U.dirty=1; if(i==20)open_tab(T_MAP); draw();} printf("draw %.1f ms\n",(now_s()-t)*1e3/40);
  puts("ok"); return 0; }
