/* Arena do Galinheiro - portable game core (logic, UI, rendering). No platform calls except fopen for the save file. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"

#ifndef SAVE_PATH
#define SAVE_PATH "arena_galinheiro.sav"
#endif
#define PI 3.14159265f
#define GY 610.f
#define XMIN 80.f
#define XMAX 1200.f
#define BASE 300.f
#define JUMPV 980.f
#define GRAVV 2800.f

/* ------------------------------------------------------------ helpers */
static uint32_t rs=2463534242u;
static float frand(void){rs^=rs<<13;rs^=rs>>17;rs^=rs<<5;return(rs>>8)/16777216.f;}
static float rnd(float a,float b){return a+(b-a)*frand();}
static float clampf(float x,float a,float b){return x<a?a:(x>b?b:x);}
static float c01(float x){return clampf(x,0,1);}
static float sm(float u){u=c01(u);return u*u*(3-2*u);}
static float lerpf(float a,float b,float t){return a+(b-a)*t;}
static int irand(int n){return(int)(frand()*n)%n;}
static void upper(const char *s,char *o,int n){
  int i=0;while(*s&&i<n-2){unsigned char c=*s;
    if(c>='a'&&c<='z'){o[i++]=c-32;s++;}
    else if(c==0xC3&&(unsigned char)s[1]>=0xA0&&(unsigned char)s[1]<=0xBE&&(unsigned char)s[1]!=0xB7){o[i++]=c;o[i++]=(char)((unsigned char)s[1]-0x20);s+=2;}
    else o[i++]=*s++;}
  o[i]=0;
}

/* ------------------------------------------------------------ roguelike powers */
enum{K_PECK,K_DASH,K_KICK,K_HP,K_SPD,K_STUN,K_CD,K_BLOCK,K_THORNS,K_STEAL,K_CRIT,K_DODGE,K_REGEN,K_RAGE,K_REVIVE,K_CHAIN,K_N};
typedef struct{const char *name,*desc;int rar,max;int k1;float v1;int k2;float v2;}Perk;
#define NPERKS 15
static const Perk PERKS[NPERKS]={
 {"Bico Afiado","+20% de dano nas bicadas.",0,5,K_PECK,.2f,-1,0},
 {"Testa de Ferro","+25% de dano na investida de cabeça.",0,5,K_DASH,.25f,-1,0},
 {"Voadora Rasante","+30% de dano na voadora.",0,5,K_KICK,.3f,-1,0},
 {"Penas Grossas","+20% de vida máxima e recupera essa vida na hora.",0,5,K_HP,.2f,-1,0},
 {"Pernas de Mola","+12% de velocidade e pulo mais alto.",0,5,K_SPD,.12f,-1,0},
 {"Pancada Atordoante","Quem você acerta fica 25% mais tempo tonto.",0,3,K_STUN,.25f,-1,0},
 {"Recarga Rápida","A investida recarrega 25% mais rápido.",1,3,K_CD,.25f,-1,0},
 {"Escudo de Penas","A defesa segura mais dano e devolve 3 de dano a quem bate.",1,3,K_BLOCK,1,K_THORNS,3},
 {"Milho Energético","Recupera 7% do dano causado em vida.",1,3,K_STEAL,.07f,-1,0},
 {"Ovo de Ouro","12% de chance de golpe crítico (dano em dobro).",1,4,K_CRIT,.12f,-1,0},
 {"Dancinha","8% de chance de desviar de um golpe.",1,4,K_DODGE,.08f,-1,0},
 {"Chá de Capim","Regenera 1% da vida por segundo durante a luta.",1,4,K_REGEN,.01f,-1,0},
 {"Fúria Final","+30% de dano quando está com menos de 35% de vida.",2,3,K_RAGE,.3f,-1,0},
 {"Última Chance","Uma vez por etapa, sobrevive a um golpe fatal com 1 de vida.",2,1,K_REVIVE,1,-1,0},
 {"Investida Encadeada","Acertar a investida zera a recarga dela.",2,1,K_CHAIN,1,-1,0},
};
static const char *RAR[3]={"COMUM","RARO","ÉPICO"};
static const uint32_t RARCOL[3]={0xcdb3c1,0x8fd3ff,0xffc94a};

/* ------------------------------------------------------------ fighters */
enum{S_IDLE,S_WALK,S_BLOCK,S_PECK,S_DASH,S_KICK,S_LAND,S_HIT,S_KO,S_WIN,S_LOSE};
typedef struct{
  const Breed *br;int slot,human;int perks[NPERKS];float m[K_N];
  float vs,hw,maxhp,pow,spd,hpStart;
  float x,y,vx,vy;int face;float hp,hpShown;int st;float t,cd,inv,bufA,bufB,stun,landT,aiT,agB;
  int hitDone,bounced,revived;int il,ir,iu,id;
}F;
static void calc_mods(F *f){
  for(int i=0;i<K_N;i++)f->m[i]=0;
  for(int i=0;i<NPERKS;i++){int l=f->perks[i];if(!l)continue;const Perk *p=&PERKS[i];
    f->m[p->k1]+=p->v1*l;if(p->k2>=0)f->m[p->k2]+=p->v2*l;}
}
static void f_reset(F *f,float x,int face){
  f->x=x;f->y=0;f->vx=0;f->vy=0;f->face=face;f->hp=f->hpStart;f->hpShown=f->hpStart;f->st=S_IDLE;f->t=0;f->cd=0;f->inv=0;
  f->hitDone=0;f->bufA=0;f->bufB=0;f->stun=0;f->landT=0;f->aiT=.6f;f->bounced=0;f->revived=0;f->il=f->ir=f->iu=f->id=0;
}
static void f_init(F *f,const Breed *br,int slot,int human,const int *perks,float hpMul,float powMul,float spdMul,float vs,float hpStart){
  memset(f,0,sizeof *f);f->br=br;f->slot=slot;f->human=human;
  if(perks)memcpy(f->perks,perks,sizeof f->perks);
  calc_mods(f);f->vs=vs;f->hw=br->hw*vs;
  f->maxhp=floorf(br->hp*hpMul*(1+f->m[K_HP])+.5f);f->pow=br->pow*powMul;f->spd=br->spd*spdMul*(1+f->m[K_SPD]);
  f->hpStart=hpStart>0?(hpStart>f->maxhp?f->maxhp:(hpStart<1?1:hpStart)):f->maxhp;
  f_reset(f,slot?950:330,slot?-1:1);
}
static void f_set(F *f,int st){f->st=st;f->t=0;f->hitDone=0;}

/* ------------------------------------------------------------ game state */
typedef struct{float x,y,vx,vy,a,sp,t;uint32_t col;int on;}Feather;
typedef struct{float x,y,t;char w[24];int big;int on;}Burst;
typedef struct{float x,y,t,size;char w[32];uint32_t col;int on;}Pop;
typedef struct{float x,y,vy,a,sp,ph;uint32_t col;}Conf;
enum{M_CPU,M_ROGUE};
enum{PH_INTRO,PH_FIGHT,PH_END,PH_PERK,PH_OVER};
enum{SC_MENU,SC_GAME};
#define NFEA 96
#define NCONF 120
static struct{
  int mode,diff,phase,round,boss,endKind,endWinner,paused,rang;
  F f[2];
  float pt,timer,ts,slow,freeze,shake,time,cheer;
  Feather fea[NFEA];Burst bur[8];Pop pop[10];Conf conf[NCONF];int nconf;
  int stage;int rperks[NPERKS];float rhp;int rlast;
  int choice[3];int psel;
  char name1[16];char name2[16];
}G;
static int screen=SC_MENU,autoplay=0,best_stage=0,norender=0;
static unsigned prevb=0;
static struct{int row,mode,diff,p1,p2;float t;}menu={0,M_CPU,1,0,1,0};
static void new_round(void);

static void load_save(void){
  FILE *fp=fopen(SAVE_PATH,"r");if(!fp)return;
  int b=0,m=0,d=1,p1=0,p2=1;if(fscanf(fp,"%d %d %d %d %d",&b,&m,&d,&p1,&p2)>=1){best_stage=b<0?0:b;
    if(m==0||m==1)menu.mode=m;if(d>=0&&d<=2)menu.diff=d;if(p1>=0&&p1<NBREEDS)menu.p1=p1;if(p2>=0&&p2<=NBREEDS)menu.p2=p2;}
  fclose(fp);
}
static void save_game(void){
  FILE *fp=fopen(SAVE_PATH,"w");if(!fp)return;
  fprintf(fp,"%d %d %d %d %d\n",best_stage,menu.mode,menu.diff,menu.p1,menu.p2);fclose(fp);
}

static void pop(float x,float y,const char *w,float size,uint32_t col){
  for(int i=0;i<10;i++)if(!G.pop[i].on){Pop *p=&G.pop[i];p->on=1;p->x=x;p->y=y;p->t=0;p->size=size;p->col=col;snprintf(p->w,sizeof p->w,"%s",w);return;}
}
static void add_burst(float x,float y,const char *w,int big){
  for(int i=0;i<8;i++)if(!G.bur[i].on){Burst *b=&G.bur[i];b->on=1;b->x=x;b->y=y;b->t=0;b->big=big;snprintf(b->w,sizeof b->w,"%s",w);return;}
}
static void add_feather(float x,float y,float vx,float vy,uint32_t col){
  for(int i=0;i<NFEA;i++)if(!G.fea[i].on){Feather *p=&G.fea[i];p->on=1;p->x=x;p->y=y;p->vx=vx;p->vy=vy;p->a=rnd(0,6.3f);p->sp=rnd(-8,8);p->t=0;p->col=col;return;}
}
static void add_confetti(int n){
  static const uint32_t cc[5]={0xff5a5a,0xffd246,0x5abeff,0x78dc78,0xff96dc};
  for(int i=0;i<n&&G.nconf<NCONF;i++){Conf *c=&G.conf[G.nconf++];c->x=rnd(0,1280);c->y=rnd(-500,-20);c->vy=rnd(110,240);c->a=rnd(0,6.3f);c->sp=rnd(-8,8);c->ph=rnd(0,6);c->col=cc[i%5];}
}

static void lethal(F *D,F *A);
static void hit_check(F *A,F *D){
  if(A->hitDone||D->st==S_KO||G.phase!=PH_FIGHT||D->inv>0)return;
  int kind=A->st;int mk=kind==S_PECK?K_PECK:kind==S_DASH?K_DASH:K_KICK;
  float reach=kind==S_PECK?100:kind==S_DASH?70:80,dx=(D->x-A->x)*A->face;
  if(dx<-D->hw*.4f)return;
  if(dx-D->hw-A->hw*.55f>reach)return;
  if(fabsf(A->y-D->y)>(kind==S_KICK?170:105))return;
  A->hitDone=1;
  float dmg=(kind==S_PECK?7:kind==S_DASH?14:11)*A->pow*(1+A->m[mk])*rnd(.92f,1.08f);
  if(A->m[K_RAGE]>0&&A->hp<A->maxhp*.35f)dmg*=1+A->m[K_RAGE];
  int crit=A->m[K_CRIT]>0&&frand()<A->m[K_CRIT];if(crit)dmg*=2;
  float px=(A->x+D->x)/2+A->face*10,py=GY-120-fmaxf(A->y,D->y)*.6f;
  int blocking=D->st==S_BLOCK&&D->y<=.01f&&D->vy<=0;
  if(D->m[K_DODGE]>0&&frand()<D->m[K_DODGE]&&!blocking){D->inv=.3f;pop(px,py-30,"ESQUIVOU!",36,0xbfe6ff);return;}
  if(blocking){
    D->hp-=dmg*fmaxf(.02f,.12f-.03f*D->m[K_BLOCK]);
    if(D->m[K_THORNS]>0){A->hp=fmaxf(1,A->hp-D->m[K_THORNS]);pop(A->x,GY-200,"AI!",34,0xffb0a0);}
    D->vx=A->face*240.f;D->inv=.15f;A->vx=-A->face*(kind==S_DASH?300.f:100.f);if(kind==S_DASH)f_set(A,S_LAND);
    pop(px,py-30,"BLOQUEOU!",34,0xbfe6ff);G.freeze=.03f;G.shake=fmaxf(G.shake,3);
    if(D->hp<=0)lethal(D,A);
    return;
  }
  D->hp-=dmg;
  if(A->m[K_STEAL]>0)A->hp=fminf(A->maxhp,A->hp+dmg*A->m[K_STEAL]);
  if(crit)pop(px,py-70,"CRÍTICO!",44,0xffe45a);
  if(kind==S_DASH&&A->m[K_CHAIN]>0)A->cd=0;
  float stun=(kind==S_PECK?.26f:kind==S_DASH?.5f:.42f)*(1+D->m[K_STUN]*0+A->m[K_STUN]);
  f_set(D,S_HIT);D->stun=stun;D->vx=A->face*(kind==S_PECK?240.f:kind==S_DASH?620.f:420.f);D->inv=stun+.22f;
  if(kind!=S_PECK){D->vy=fmaxf(D->vy,kind==S_DASH?420.f:300.f);D->y=fmaxf(D->y,.5f);}
  A->vx*=.3f;G.freeze=kind==S_PECK?.045f:.075f;G.shake=fmaxf(G.shake,kind==S_PECK?4:kind==S_DASH?10:7);G.cheer=1;
  static const char *wp[3]={"TOC!","PIC!","BICO!"},*wd[3]={"POW!","BAM!","WHACK!"},*wk[2]={"ZAS!","VOADORA!"};
  add_burst(px,py,kind==S_PECK?wp[irand(3)]:kind==S_DASH?wd[irand(3)]:wk[irand(2)],kind!=S_PECK);
  for(int i=0;i<(kind==S_PECK?6:14);i++)add_feather(px,py,rnd(-380,380)+A->face*120,rnd(-420,40),D->br->col);
  if(D->hp<=0)lethal(D,A);
}
static void end_round(int w,int kind){
  if(G.phase!=PH_FIGHT)return;
  G.phase=PH_END;G.pt=0;G.endKind=kind;G.endWinner=w;
  if(w>=0){F *W=&G.f[w],*L=&G.f[1-w];f_set(W,S_WIN);W->vx=0;if(kind==2){f_set(L,S_LOSE);L->vx=0;}}
  else for(int i=0;i<2;i++){f_set(&G.f[i],S_LOSE);G.f[i].vx=0;}
}
static void ko(F *D,F *A){
  if(G.phase!=PH_FIGHT)return;
  f_set(D,S_KO);D->vx=A->face*520.f;D->vy=900;D->y=fmaxf(D->y,1);D->bounced=0;D->landT=0;
  G.ts=.35f;G.slow=1.1f;G.shake=fmaxf(G.shake,16);G.freeze=.12f;
  end_round(A->slot,1);
}
static void lethal(F *D,F *A){
  if(D->m[K_REVIVE]>0&&!D->revived){D->revived=1;D->hp=1;if(D->hpShown<1)D->hpShown=1;D->inv=1.4f;pop(D->x,GY-260,"ÚLTIMA CHANCE!",44,0xffe45a);return;}
  D->hp=0;ko(D,A);
}

static void f_update(F *f,float dt,F *o,int act){
  f->cd=fmaxf(0,f->cd-dt);f->inv=fmaxf(0,f->inv-dt);f->bufA=fmaxf(0,f->bufA-dt);f->bufB=fmaxf(0,f->bufB-dt);
  if(f->hpShown>f->hp)f->hpShown=fmaxf(f->hp,f->hpShown-45*dt);
  f->t+=dt;
  if(act&&f->m[K_REGEN]>0&&f->st!=S_KO)f->hp=fminf(f->maxhp,f->hp+f->maxhp*f->m[K_REGEN]*dt);
  int il=act?f->il:0,ir=act?f->ir:0,iu=act?f->iu:0,id=act?f->id:0;
  int dir=(ir?1:0)-(il?1:0);int gnd=f->y<=.01f&&f->vy<=0;float g=GRAVV;
  switch(f->st){
    case S_IDLE:case S_WALK:case S_BLOCK:
      if(gnd){
        float s=o->x>f->x?1.f:(o->x<f->x?-1.f:(float)f->face);f->face=(int)s;
        if(act&&id){f->st=S_BLOCK;f->vx=0;}else{f->st=dir?S_WALK:S_IDLE;f->vx=dir*BASE*f->spd;}
        if(act&&iu){f->vy=JUMPV*(1+f->m[K_SPD]*.4f);f->y=.5f;f->st=S_IDLE;}
        else if(act&&f->bufA>0){f->bufA=0;f_set(f,S_PECK);f->vx=0;}
        else if(act&&f->bufB>0&&f->cd<=0){f->bufB=0;f_set(f,S_DASH);f->cd=.95f*fmaxf(.2f,1-f->m[K_CD]);f->vx=0;}
      }else{
        if(f->st==S_BLOCK)f->st=S_IDLE;
        f->vx+=(dir*BASE*f->spd*.85f-f->vx)*fminf(1,dt*3.5f);
        if(act&&f->bufA>0){f->bufA=0;f_set(f,S_KICK);f->vx=f->face*540.f;f->vy=fminf(f->vy,-300.f);}
      }break;
    case S_PECK:{
      f->vx=(f->t>.07f&&f->t<.16f)?f->face*90.f:0;
      if(f->t>.07f&&f->t<.17f)hit_check(f,o);
      if(f->t>.32f)f_set(f,S_IDLE);break;}
    case S_DASH:
      if(f->t<.12f)f->vx=0;
      else if(f->t<.38f){f->vx=f->face*(760+80*fminf(1.6f,f->spd));hit_check(f,o);}
      else f->vx*=powf(.0005f,dt);
      if(f->t>.68f)f_set(f,S_IDLE);break;
    case S_KICK:g=GRAVV*1.5f;hit_check(f,o);break;
    case S_LAND:f->vx*=powf(.002f,dt);if(f->t>.22f)f_set(f,S_IDLE);break;
    case S_HIT:f->vx*=powf(.02f,dt);if(f->t>f->stun&&gnd)f_set(f,S_IDLE);break;
    case S_KO:if(gnd){f->vx*=powf(.003f,dt);f->landT+=dt;}break;
    default:if(gnd)f->vx*=powf(.003f,dt);
  }
  f->x=clampf(f->x+f->vx*dt,XMIN,XMAX);
  if(f->y>0||f->vy>0){
    f->vy-=g*dt;f->y+=f->vy*dt;
    if(f->y<=0){f->y=0;float v=f->vy;f->vy=0;
      if(f->st==S_KICK)f_set(f,S_LAND);
      else if(f->st==S_KO&&!f->bounced&&v<-300){f->bounced=1;f->vy=-v*.28f;f->y=1;G.shake=fmaxf(G.shake,6);}}
  }
}

/* ------------------------------------------------------------ AI */
static void ai(F *f,F *o,float dt){
  f->aiT-=dt;if(f->aiT>0)return;
  static const float RA[3]={.32f,.17f,.08f},RB[3]={.5f,.3f,.16f},AG[3]={.3f,.5f,.72f},DF[3]={.12f,.4f,.7f};
  float ag=fminf(.92f,AG[G.diff]+f->agB),df=fminf(.9f,DF[G.diff]+f->agB);
  f->aiT=rnd(RA[G.diff],RB[G.diff]);f->il=f->ir=f->iu=f->id=0;
  float d=fabsf(o->x-f->x);int right=o->x>f->x;
  float reach=95+o->hw+f->hw*.6f-15;
  int oAtk=o->st==S_PECK||o->st==S_DASH||o->st==S_KICK;
  int gnd=f->y<=.01f&&f->vy<=0;
  #define TOWARD (right?(f->ir=1):(f->il=1))
  #define AWAY (right?(f->il=1):(f->ir=1))
  if(!gnd){TOWARD;if(d<300&&frand()<.55f)f->bufA=.2f;return;}
  if(oAtk&&d<330&&frand()<df){f->id=1;f->aiT=rnd(.25f,.4f);return;}
  if(o->st==S_HIT&&d<reach+60){f->bufA=.2f;return;}
  if(d>reach){
    TOWARD;
    if(d<420&&d>230&&f->cd<=0&&frand()<ag*.7f)f->bufB=.2f;
    else if(frand()<.08f&&d<500)f->iu=1;
  }else{
    float r=frand();
    if(r<ag)f->bufA=.2f;
    else if(r<ag+.12f){AWAY;f->aiT=.28f;}
    else if(r<ag+.2f){f->iu=1;TOWARD;}
    else{f->id=1;f->aiT=.25f;}
  }
}
static void separate(F *a,F *b){
  if(a->st==S_KO||b->st==S_KO||fabsf(a->y-b->y)>110)return;
  float mn=(a->hw+b->hw)*.62f,d=b->x-a->x,ad=fabsf(d);
  if(ad<mn){float push=(mn-ad)/2,s=d>=0?1.f:-1.f;a->x=clampf(a->x-s*push,XMIN,XMAX);b->x=clampf(b->x+s*push,XMIN,XMAX);}
}

/* ------------------------------------------------------------ match flow */
static void new_round(void){
  f_reset(&G.f[0],330,1);f_reset(&G.f[1],950,-1);
  if(G.mode==M_ROGUE&&G.rhp>0){G.f[0].hp=G.f[0].hpShown=G.rhp;}
  G.phase=PH_INTRO;G.pt=0;G.timer=45;G.ts=1;G.slow=0;G.nconf=0;G.rang=0;
  memset(G.fea,0,sizeof G.fea);memset(G.bur,0,sizeof G.bur);memset(G.pop,0,sizeof G.pop);
}
static void start_classic(int p1,int p2,int diff){
  memset(&G,0,sizeof G);G.mode=M_CPU;G.diff=diff;G.round=1;
  const Breed *b1=&BREEDS[p1],*b2=&BREEDS[p2>=NBREEDS?irand(NBREEDS):p2];
  f_init(&G.f[0],b1,0,1,0,1,1,1,1,0);f_init(&G.f[1],b2,1,0,0,1,1,1,1,0);
  snprintf(G.name1,sizeof G.name1,"VOCÊ");snprintf(G.name2,sizeof G.name2,"CPU");
  new_round();screen=SC_GAME;
}
static void make_stage(void){
  int n=G.stage,boss=n%5==0,k=n-1;G.boss=boss;
  int bi;do{bi=irand(NBREEDS);}while(bi==G.rlast);G.rlast=bi;
  int ep[NPERKS];memset(ep,0,sizeof ep);
  int pts=(n-1)/2+(boss?2:0);
  for(int i=0;i<pts;i++){int cand[NPERKS],nc=0;for(int j=0;j<NPERKS;j++)if(ep[j]<PERKS[j].max&&(j!=13||n>=8))cand[nc++]=j;if(!nc)break;ep[cand[irand(nc)]]++;}
  float hpm=1+.14f*k,pwm=1+.06f*k,spm=fminf(1.4f,1+.02f*k),vs=1;
  if(boss){hpm*=1.5f;pwm*=1.15f;vs=1.18f;}
  f_init(&G.f[1],&BREEDS[bi],1,0,ep,hpm,pwm,spm,vs,0);G.f[1].agB=clampf(k*.015f,0,.2f);
  f_init(&G.f[0],&BREEDS[menu.p1],0,1,G.rperks,1,1,1,1,G.rhp);
  G.diff=n<=2?0:n<=6?1:2;
  snprintf(G.name1,sizeof G.name1,"VOCÊ");snprintf(G.name2,sizeof G.name2,"%s",boss?"CHEFE":"CPU");
}
static void start_rogue(void){
  memset(&G,0,sizeof G);G.mode=M_ROGUE;G.stage=1;G.rlast=-1;G.rhp=0;G.round=1;
  make_stage();new_round();screen=SC_GAME;
}
static void pick_choices(void){
  int pool[NPERKS],n=0;for(int i=0;i<NPERKS;i++)if(G.rperks[i]<PERKS[i].max)pool[n++]=i;
  for(int c=0;c<3;c++){
    if(!n){G.choice[c]=-1;continue;}
    float tot=0;for(int i=0;i<n;i++){int r=PERKS[pool[i]].rar;tot+=r==0?6.f:r==1?3.f:1.f+G.stage/3;}
    float r=frand()*tot;int i=0;
    for(;i<n;i++){int rr=PERKS[pool[i]].rar;r-=rr==0?6.f:rr==1?3.f:1.f+G.stage/3;if(r<=0)break;}
    if(i>=n)i=n-1;
    G.choice[c]=pool[i];pool[i]=pool[--n];
  }
  G.psel=0;
}
static void stage_won(void){
  F *p=&G.f[0];G.phase=PH_PERK;G.pt=0;
  G.rhp=fminf(p->maxhp,p->hp+p->maxhp*.25f);
  pick_choices();add_confetti(60);
}
static void take_perk(void){
  int id=G.choice[G.psel];if(id<0)return;
  F *p=&G.f[0];float old=p->maxhp;
  G.rperks[id]++;
  float nm=floorf(p->br->hp*(1+G.rperks[3]*.2f)+.5f);
  if(id==3)G.rhp=fminf(nm,G.rhp+(nm-old));
  G.stage++;make_stage();new_round();
}
static void run_over(void){
  int cleared=G.stage-1;G.phase=PH_OVER;G.pt=0;
  if(cleared>best_stage)best_stage=cleared;
  save_game();
}
static void time_up(void){
  float pa=G.f[0].hp/G.f[0].maxhp,pb=G.f[1].hp/G.f[1].maxhp;
  end_round(fabsf(pa-pb)<.005f?-1:(pa>pb?0:1),2);
}

static void update_fx(float dt){
  G.shake*=powf(.02f,dt);if(G.shake<.2f)G.shake=0;G.cheer=fmaxf(0,G.cheer-dt*1.5f);
  for(int i=0;i<NFEA;i++){Feather *p=&G.fea[i];if(!p->on)continue;p->t+=dt;p->x+=p->vx*dt*(1-p->t*.3f);p->vy+=420*dt;p->y+=p->vy*dt;p->a+=p->sp*dt;if(p->t>=1.5f)p->on=0;}
  for(int i=0;i<8;i++){if(G.bur[i].on&&(G.bur[i].t+=dt)>=.55f)G.bur[i].on=0;}
  for(int i=0;i<10;i++){if(G.pop[i].on&&(G.pop[i].t+=dt)>=.8f)G.pop[i].on=0;}
  for(int i=0;i<G.nconf;i++){Conf *c=&G.conf[i];c->y+=c->vy*dt;c->a+=c->sp*dt;if(c->y>740)c->y-=1260;}
}

static void game_step(const Input *in,unsigned pr,float dt){
  G.time+=dt;update_fx(dt);
  /* pause handling */
  if(G.phase!=PH_PERK&&G.phase!=PH_OVER){
    if(pr&B_OPTIONS)G.paused=!G.paused;
    if(G.paused){if(pr&B_CIRCLE){G.paused=0;screen=SC_MENU;save_game();}return;}
  }
  /* player input */
  F *pl=&G.f[0];
  if(pl->human&&!autoplay){
    pl->il=(in->buttons&B_LEFT)||in->lx<-.4f;pl->ir=(in->buttons&B_RIGHT)||in->lx>.4f;
    pl->iu=(in->buttons&(B_UP|B_CROSS))||in->ly<-.6f;
    pl->id=(in->buttons&(B_DOWN|B_L1|B_L2))||in->ly>.6f;
    if(pr&(B_SQUARE|B_TRIANGLE))pl->bufA=.18f;
    if(pr&(B_CIRCLE|B_R1|B_R2))pl->bufB=.18f;
  }
  G.pt+=dt;
  float sdt;
  if(G.freeze>0){G.freeze-=dt;sdt=0;}else sdt=dt*G.ts;
  if(G.slow>0){G.slow-=dt;if(G.slow<=0)G.ts=1;}
  F *a=&G.f[0],*b=&G.f[1];
  if(G.phase==PH_INTRO){if(G.pt>.95f)G.rang=1;if(G.pt>1.4f)G.phase=PH_FIGHT;}
  int act=G.phase==PH_FIGHT;
  if(act){G.timer-=sdt;if(G.timer<=0){G.timer=0;time_up();}}
  if(sdt>0){
    if(act){if(!a->human||autoplay)ai(a,b,sdt);if(!b->human)ai(b,a,sdt);}
    f_update(a,sdt,b,act);f_update(b,sdt,a,act);separate(a,b);
  }
  if(G.phase==PH_END&&G.pt>3.1f){
    if(G.mode==M_ROGUE){if(G.endWinner==0)stage_won();else if(G.endWinner==1)run_over();else new_round();}
    else{
      if(G.endWinner>=0){/* classic: first to 2 round wins; track in stage field */}
      /* classic wins counter stored in rperks[0..1] */
      if(G.endWinner>=0)G.rperks[G.endWinner]++;
      if(G.rperks[0]>=2||G.rperks[1]>=2){G.phase=PH_OVER;G.pt=0;G.endKind=3;add_confetti(120);}
      else{if(G.endWinner>=0)G.round++;new_round();}
    }
  }
  if(G.phase==PH_PERK){
    if((pr&B_LEFT)&&G.psel>0)G.psel--;
    if((pr&B_RIGHT)&&G.psel<2&&G.choice[G.psel+1]>=0)G.psel++;
    if((pr&B_CROSS)&&G.pt>.5f)take_perk();
  }
  if(G.phase==PH_OVER&&G.pt>.6f){
    if(pr&B_CROSS){if(G.mode==M_ROGUE)start_rogue();else start_classic(menu.p1,menu.p2,menu.diff);}
    else if(pr&B_CIRCLE){screen=SC_MENU;}
  }
}

/* ------------------------------------------------------------ drawing: world */
static void background(void){
  int w=gx_w(),h=gx_h();uint32_t *px=gx_buf();float ks=(float)w/LW;
  int skyEnd=(int)((GY-160)*ks);
  for(int y=0;y<h;y++){
    float u=c01((float)y/skyEnd);
    int r=255,g=(int)(150+(214-150)*u),bl=(int)(110+(154-110)*u);
    uint32_t c=(uint32_t)(r<<16|g<<8|bl);for(int x=0;x<w;x++)px[y*w+x]=c;
  }
  gx_identity();
  gx_ellipse(970,160,90,90,0,0xffeeaa,0);
  gx_ellipse(200,540,400,160,0,0x78965a,0);gx_ellipse(850,560,450,160,0,0x648a50,0);
  gx_fillrect(60,300,190,170,0xaa342c,1);
  {float r[6]={40,305,155,215,270,305};gx_poly(r,3,0x82261f,0);}
  gx_fillrect(125,380,60,90,0xf0e8d7,1);gx_line(125,380,185,470,4,0xaa342c);gx_line(185,380,125,470,4,0xaa342c);
  gx_fillrect(0,470,1280,250,0x78aa50,1);gx_fillrect(0,500,1280,220,0xc49660,1);
  rs=2u*7919u+1;
  for(int i=0;i<260;i++){float x=rnd(0,1280),y=505+rnd(0,215),r=2+rnd(0,4);gx_ellipse(x,y,r,r*.5f,0,0xb08250,0);}
  for(int i=0;i<90;i++){float x=rnd(0,1280),y=520+rnd(0,200);gx_line(x,y,x+rnd(-14,14),y+3,2,0xe4c46e);}
  for(int x=0;x<1320;x+=46)gx_fillrect((float)x,420,14,50,0x96683f,1);
  gx_fillrect(0,432,1280,10,0xa67a4c,1);
  gx_fillrect(11,410,18,150,0xc83232,1);gx_fillrect(1251,410,18,150,0xc83232,1);
  gx_line(20,445,1260,445,7,0xfaf5eb);gx_line(20,490,1260,490,7,0xd23c3c);gx_line(20,535,1260,535,7,0xfaf5eb);
}

static void pose_of(const F *f,Pose *p,float *rot,float *sy,float *hop){
  float t=f->t;int air=f->y>6;
  p->phase=f->x/24;p->walk=0;p->tuck=0;p->flap=.05f;p->peck=.08f*sinf(G.time*6+f->slot*2);p->mouth=0;p->eye=G.phase==PH_INTRO?EYE_NORMAL:EYE_ANGRY;
  *rot=0;*sy=1;*hop=0;
  switch(f->st){
    case S_WALK:p->walk=c01(fabsf(f->vx)/220);p->flap=.12f;break;
    case S_BLOCK:p->peck=-.3f;p->flap=.55f;*sy=.88f;*rot=-4;break;
    case S_PECK:p->peck=t<.07f?-.2f*(t/.07f):t<.16f?lerpf(-.2f,1,(t-.07f)/.09f):lerpf(1,0,(t-.16f)/.16f);p->mouth=p->peck>.4f?1.f:0.f;*rot=p->peck*8;break;
    case S_DASH:
      if(t<.12f){p->peck=-.35f;p->flap=.7f;*rot=-10;*sy=.94f;}
      else if(t<.38f){p->peck=1;p->flap=.85f;*rot=16;p->mouth=1;}
      else{float u=c01((t-.38f)/.3f);p->peck=lerpf(1,0,u);*rot=lerpf(16,0,u);}
      break;
    case S_KICK:p->peck=1;p->flap=1;*rot=30;p->tuck=1;p->mouth=1;break;
    case S_LAND:p->peck=.3f;*rot=lerpf(12,0,c01(t/.22f));*sy=.9f;break;
    case S_HIT:p->peck=-.3f;p->flap=.9f+.3f*sinf(G.time*30);*rot=-24*(1-c01(t/f->stun));p->eye=EYE_DIZZY;p->mouth=1;p->tuck=air?1.f:0.f;break;
    case S_KO:*rot=-540*sm(t/1);p->flap=air?.8f+.3f*sinf(G.time*30):.1f;p->eye=EYE_X;p->tuck=air?1.f:0.f;if(!air&&f->landT>0)p->walk=.9f*(.5f+.5f*sinf(G.time*14));break;
    case S_WIN:p->eye=EYE_HAPPY;p->flap=1+.45f*sinf(G.time*22);p->mouth=.8f;*hop=fabsf(sinf(t*6.5f))*38;break;
    case S_LOSE:p->peck=.5f;p->eye=EYE_DIZZY;p->flap=0;break;
    default:break;
  }
  if(air&&(f->st==S_IDLE||f->st==S_WALK)){p->tuck=1;p->flap=.9f;}
}
static void star5(float cx,float cy,float r,float rot){gx_star(cx,cy,r,5,rot,0xffe03c,0xa06e0a);}
static void draw_fighter(const F *f){
  Pose p;float rot,sy,hop;pose_of(f,&p,&rot,&sy,&hop);int air=f->y>6;
  float lie=(f->st==S_KO&&!air&&f->landT>0)?f->br->lie*f->vs*sm(f->landT/.2f):0;
  draw_bird(f->br,f->x,GY-f->y-hop+lie,f->face<0,rot,sy,&p,f->br->sc*f->vs);
  if(f->st==S_HIT&&f->stun>.3f&&f->t<f->stun)for(int k=0;k<3;k++){float a=G.time*7+k*2.1f;star5(f->x+cosf(a)*50,GY-f->br->sc*f->vs*430-f->y+sinf(a)*12,13,a);}
  if(f->st==S_KO&&f->landT>.2f&&f->landT<1.2f)for(int k=0;k<3;k++){float a=G.time*7+k*2.1f;star5(f->x+cosf(a)*60,GY-110+sinf(a)*16,13,a);}
  if(f->st==S_DASH&&f->t>=.12f&&f->t<.38f){
    gx_alpha(.65f);
    for(int k=0;k<6;k++){float y=GY-f->y-50-k*30,x0=f->x-f->face*(f->hw+10+k*5);gx_line(x0,y,x0-f->face*110,y,5,0xffffff);}
    gx_alpha(1);
  }
  if(f->m[K_REVIVE]>0&&!f->revived&&f->human){gx_alpha(.5f);gx_ellipse(f->x,GY-f->y-f->br->sc*f->vs*470-30,8,8,0,0xffe45a,0);gx_alpha(1);}
}
static uint32_t drs=1;
static float drand_(void){drs^=drs<<13;drs^=drs>>17;drs^=drs<<5;return(drs>>8)/16777216.f;}
static void draw_world(void){
  gx_load_bg();gx_identity();
  drs=5u*7919u+1;
  for(int k=0;k<14;k++){
    float cx=40+k*90+(drand_()*20-10),bob=fabsf(sinf(G.time*6+k))*(4+G.cheer*14+((G.phase==PH_END||G.phase==PH_OVER||G.phase==PH_PERK)?10:0)),cy=470-bob;
    gx_ellipse(cx,cy,16,16,0,0xffd646,3);gx_ellipse(cx+5,cy-3,3,3,0,0x1e1414,0);
    float bk[6]={cx+12,cy-2,cx+24,cy+2,cx+12,cy+5};gx_poly(bk,3,0xf08c32,0);
  }
  for(int i=0;i<2;i++){const F *f=&G.f[i];float gap=c01(f->y/250);gx_alpha(.35f*(1-.5f*gap));gx_ellipse(f->x,GY+2,f->hw*1.5f*(1-.35f*gap),12,0,0x28140a,0);gx_alpha(1);}
  int h0=G.f[0].st==S_KO||G.f[0].st==S_HIT;
  if(h0){draw_fighter(&G.f[0]);draw_fighter(&G.f[1]);}else{draw_fighter(&G.f[1]);draw_fighter(&G.f[0]);}
  for(int i=0;i<NFEA;i++){const Feather *p=&G.fea[i];if(!p->on)continue;gx_alpha(c01(1-p->t/1.5f));gx_ellipse(p->x,p->y,9,3.5f,p->a*57.3f,p->col,0);}
  gx_alpha(1);
  for(int i=0;i<8;i++){const Burst *b=&G.bur[i];if(!b->on)continue;
    float u=b->t/.55f,sc=1+.5f*c01(1-u*5);gx_alpha(c01(2-u*2));
    gx_star(b->x,b->y-10,(b->big?95.f:70.f)*sc,9,b->t*40,0xffe45a,0xe0551e);
    gx_text(b->w,b->x,b->y-10,(b->big?46.f:34.f)*sc,0xffffff,0x6a1e10,7,0);}
  gx_alpha(1);
  for(int i=0;i<10;i++){const Pop *p=&G.pop[i];if(!p->on)continue;float u=p->t/.8f;gx_alpha(c01(2-u*2));gx_text(p->w,p->x,p->y-u*60,p->size,p->col,0x1c1424,7,0);}
  gx_alpha(1);
}
static void draw_confetti(void){
  for(int i=0;i<G.nconf;i++){const Conf *c=&G.conf[i];float fl=fabsf(cosf(c->a+c->ph));gx_ellipse(c->x+sinf(c->ph+G.time*2)*20,c->y,7,3+4*fl,c->a*57.3f,c->col,0);}
}

/* ------------------------------------------------------------ drawing: HUD & screens */
static void bar(float x,float y,float w,float h,float frac,float trail,int right,uint32_t col){
  gx_rrect(x-4,y-4,w+8,h+8,10,0x2a1c28,0,0);
  float r=h*.5f;
  float tw=w*c01(trail),fw=w*c01(frac);
  if(tw>2*r){gx_rrect(right?x+w-tw:x,y,tw,h,r,0xf2e8ee,0,0);}
  if(fw>2*r){gx_rrect(right?x+w-fw:x,y,fw,h,r,col,0,0);}
}
static uint32_t hpcol(float f){return f>.5f?0x5ed15e:f>.25f?0xf2c53a:0xe5483c;}
static void bigtext(const char *s,float x,float y,float size,uint32_t fill,uint32_t stroke){gx_text(s,x,y,size,fill,stroke,size*.14f,0);}
static void dim(float a){gx_fillrect(0,0,LW,LH,0x120a1a,a);}

static void draw_hud(void){
  const F *a=&G.f[0],*b=&G.f[1];char nb[64],up[64];
  bar(48,34,520,26,a->hp/a->maxhp,a->hpShown/a->maxhp,0,hpcol(a->hp/a->maxhp));
  bar(712,34,520,26,b->hp/b->maxhp,b->hpShown/b->maxhp,1,hpcol(b->hp/b->maxhp));
  snprintf(nb,sizeof nb,"%s · %s",G.name1,a->br->name);upper(nb,up,sizeof up);gx_text(up,48,82,22,0xffffff,0x2a1c28,5,1);
  snprintf(nb,sizeof nb,"%s · %s",G.name2,b->br->name);upper(nb,up,sizeof up);gx_text(up,1232,82,22,0xffffff,0x2a1c28,5,2);
  snprintf(nb,sizeof nb,"%d",(int)ceilf(G.timer));
  bigtext(nb,640,46,50,G.timer<10?0xff7a6a:0xffffff,0x2a1c28);
  if(G.mode==M_ROGUE){snprintf(nb,sizeof nb,G.boss?"ETAPA %d · CHEFE":"ETAPA %d",G.stage);gx_text(nb,640,86,22,0xffe45a,0x2a1c28,5,0);}
  else{
    snprintf(nb,sizeof nb,"RODADA %d",G.round);gx_text(nb,640,86,22,0xffe45a,0x2a1c28,5,0);
    for(int i=0;i<2;i++)for(int k=0;k<G.rperks[i];k++)gx_star(i?1232-k*30.f:48+k*30.f,112,11,5,-90,0xffe03c,0xa06e0a);
  }
  if(G.mode==M_ROGUE){
    char buf[400];buf[0]=0;int n=0;
    for(int i=0;i<NPERKS;i++)if(G.rperks[i]){char t[48];if(PERKS[i].max>1)snprintf(t,sizeof t,"%s%s %d",n?"  ·  ":"",PERKS[i].name,G.rperks[i]);else snprintf(t,sizeof t,"%s%s",n?"  ·  ":"",PERKS[i].name);
      if(strlen(buf)+strlen(t)<sizeof buf-1)strcat(buf,t);n++;}
    if(n){gx_fillrect(0,664,LW,56,0x120a1a,.55f);gx_text_wrap(buf,24,684,1232,20,24,0xffe9a8,1);}
  }else if(G.phase==PH_INTRO||G.time<9){
    gx_fillrect(0,682,LW,38,0x120a1a,.5f);
    gx_text("Direcional: mover   X: pular   Quadrado/Triângulo: bicada   Bolinha/R1: investida   L1/Baixo: defender   Options: pausa",640,701,19,0xffffff,0,0,0);
  }
}
static void draw_banners(void){
  char nb[64];
  if(G.phase==PH_INTRO){
    if(!G.rang){
      if(G.mode==M_ROGUE)snprintf(nb,sizeof nb,G.boss?"CHEFE DA ETAPA %d!":"ETAPA %d",G.stage);else snprintf(nb,sizeof nb,"RODADA %d",G.round);
      float s=1+.3f*c01(1-G.pt*6);bigtext(nb,640,270,84*s,0xffffff,0x3a1f4a);
    }else{float s=1+.5f*c01(1-(G.pt-.95f)*6);bigtext("LUTAR!",640,270,110*s,0xff5a4a,0x3a1f4a);}
  }
  if(G.phase==PH_END){
    float u=c01(G.pt*5);
    if(G.endKind==1)bigtext("K.O.!",640,250,150*(1+.4f*(1-u)),0xffe45a,0x7a1e10);
    else bigtext("TEMPO ESGOTADO",640,250,80,0xffffff,0x3a1f4a);
    if(G.pt>.9f){
      if(G.endWinner<0)snprintf(nb,sizeof nb,"EMPATE");
      else if(G.endWinner==0)snprintf(nb,sizeof nb,"VOCÊ VENCEU A RODADA!");
      else snprintf(nb,sizeof nb,G.mode==M_ROGUE?"VOCÊ PERDEU...":"A CPU VENCEU A RODADA");
      bigtext(nb,640,370,46,G.endWinner==0?0x9bff9b:0xffffff,0x3a1f4a);
    }
  }
}
static void draw_perk(void){
  dim(.62f);draw_confetti();
  char nb[96];
  snprintf(nb,sizeof nb,"ETAPA %d CONCLUÍDA!",G.stage);bigtext(nb,640,66,56,0xffe45a,0x3a1f4a);
  gx_text("Escolha um poder para a próxima luta. Os adversários ficam mais fortes!",640,118,24,0xffffff,0,0,0);
  const float cw=360,ch=390,gap=40,x0=(LW-3*cw-2*gap)/2,y0=160;
  for(int i=0;i<3;i++){
    int id=G.choice[i];if(id<0)continue;const Perk *p=&PERKS[id];int sel=i==G.psel;
    float x=x0+i*(cw+gap),y=y0-(sel?12:0),pop_=sel?1.f:0.f;(void)pop_;
    uint32_t rc=RARCOL[p->rar];
    gx_rrect(x,y,cw,ch,22,sel?0x4a3260:0x2b1f33,sel?8:4,sel?0xffffff:rc);
    gx_fillrect(x+14,y+14,cw-28,8,rc,1);
    gx_text(RAR[p->rar],x+cw/2,y+52,22,rc,0,0,0);
    char up[64];upper(p->name,up,sizeof up);
    gx_wrap_align(0);gx_text_wrap(up,x+cw/2,y+110,cw-40,34,38,0xffffff,1);
    gx_text_wrap(p->desc,x+cw/2,y+200,cw-50,24,30,0xe6dcf0,1);gx_wrap_align(1);
    snprintf(nb,sizeof nb,"Nível %d de %d",G.rperks[id]+1,p->max);
    gx_text(nb,x+cw/2,y+ch-36,22,rc,0,0,0);
  }
  gx_text("Esquerda/Direita: escolher        X: confirmar",640,610,26,0xffffff,0,0,0);
  gx_text("Você recupera 25% da vida entre as etapas.",640,648,22,0xbfe6ff,0,0,0);
}
static void draw_over(void){
  dim(.62f);
  char nb[96];
  if(G.mode==M_ROGUE){
    bigtext("FIM DA SUBIDA",640,150,84,0xffe45a,0x3a1f4a);
    snprintf(nb,sizeof nb,"Etapas vencidas: %d",G.stage-1);gx_text(nb,640,270,44,0xffffff,0x3a1f4a,6,0);
    snprintf(nb,sizeof nb,"Seu recorde: %d",best_stage);gx_text(nb,640,330,32,0xbfe6ff,0,0,0);
    int n=0;for(int i=0;i<NPERKS;i++)n+=G.rperks[i];
    snprintf(nb,sizeof nb,"Poderes conquistados: %d",n);gx_text(nb,640,380,28,0xe6dcf0,0,0,0);
    gx_text("X: tentar de novo        Bolinha: menu",640,520,30,0xffffff,0,0,0);
  }else{
    int win=G.rperks[0]>=2;
    bigtext(win?"VOCÊ VENCEU!":"VOCÊ PERDEU",640,170,96,win?0x9bff9b:0xff9a8a,0x3a1f4a);
    snprintf(nb,sizeof nb,"Placar: %d x %d",G.rperks[0],G.rperks[1]);gx_text(nb,640,290,44,0xffffff,0x3a1f4a,6,0);
    gx_text("X: revanche        Bolinha: menu",640,470,30,0xffffff,0,0,0);
    if(win)draw_confetti();
  }
}

/* ------------------------------------------------------------ menu */
static const char *DIFFN[3]={"Fácil","Normal","Difícil"};
static int row_ok(int r){return !(menu.mode==M_ROGUE&&(r==1||r==3));}
static void menu_update(unsigned pr){
  if(pr&B_DOWN){do{menu.row=(menu.row+1)%5;}while(!row_ok(menu.row));}
  if(pr&B_UP){do{menu.row=(menu.row+4)%5;}while(!row_ok(menu.row));}
  int d=((pr&B_RIGHT)?1:0)-((pr&B_LEFT)?1:0);
  if(d){
    switch(menu.row){
      case 0:menu.mode=(menu.mode+1)%2;break;
      case 1:menu.diff=(menu.diff+3+d)%3;break;
      case 2:menu.p1=(menu.p1+NBREEDS+d)%NBREEDS;break;
      case 3:menu.p2=(menu.p2+NBREEDS+1+d)%(NBREEDS+1);break;
    }
    if(!row_ok(menu.row))menu.row=0;
  }
  if((pr&(B_CROSS|B_OPTIONS))&&(menu.row==4||(pr&B_OPTIONS))){save_game();if(menu.mode==M_ROGUE)start_rogue();else start_classic(menu.p1,menu.p2,menu.diff);}
  else if((pr&B_CROSS)&&menu.row!=4){menu.row=4;}
}
static void draw_menu(void){
  gx_load_bg();dim(.5f);gx_identity();
  bigtext("ARENA DO GALINHEIRO",640,70,70,0xffe45a,0x3a1f4a);
  char v[64];
  const char *lab[5]={"Modo","Dificuldade","Sua galinha","Adversário",""};
  snprintf(v,sizeof v,"< %s >",menu.mode==M_CPU?"Clássico vs CPU":"Subida da Arena");
  char val[5][64];snprintf(val[0],64,"%s",v);
  snprintf(val[1],64,"< %s >",DIFFN[menu.diff]);
  snprintf(val[2],64,"< %s >",BREEDS[menu.p1].name);
  snprintf(val[3],64,"< %s >",menu.p2>=NBREEDS?"Aleatório":BREEDS[menu.p2].name);
  snprintf(val[4],64,"COMEÇAR");
  for(int r=0;r<5;r++){
    float y=150+r*76;int sel=r==menu.row,ok=row_ok(r);
    gx_alpha(ok?1.f:.35f);
    gx_rrect(50,y,600,64,16,sel?0x4a3260:0x2b1f33,sel?6:3,sel?0xffc94a:0x6a5478);
    if(r<4){gx_text(lab[r],74,y+32,22,0xcdb3c1,0,0,1);gx_text(val[r],626,y+32,30,0xffffff,0,0,2);}
    else gx_text(val[r],350,y+32,36,0xffe45a,0,0,0);
    gx_alpha(1);
  }
  const Breed *br=&BREEDS[menu.p1];
  Pose p={0};p.peck=.08f*sinf(G.time*3);p.flap=.1f;p.eye=EYE_NORMAL;
  gx_ellipse(970,470,120,16,0,0x28140a,0);
  draw_bird(br,970,462+3*sinf(G.time*5),1,0,1,&p,br->sc*.95f);
  char up[64];upper(br->name,up,sizeof up);
  bigtext(up,970,132,44,0xffffff,0x3a1f4a);
  gx_wrap_align(0);gx_text_wrap(br->blurb,970,190,480,24,30,0xe6dcf0,1);gx_wrap_align(1);
  const char *sn[3]={"Vida","Velocidade","Força"};
  float sv[3]={br->hp/140.f,br->spd/1.3f,br->pow/1.2f};
  for(int i=0;i<3;i++){float y=510+i*38;gx_text(sn[i],730,y,20,0xcdb3c1,0,0,1);gx_rrect(850,y-9,340,18,9,0x2a1c28,0,0);gx_rrect(850,y-9,fmaxf(20.f,340*c01(sv[i])),18,9,0xffc94a,0,0);}
  if(best_stage>0){snprintf(v,sizeof v,"Recorde da Subida da Arena: etapa %d",best_stage);gx_text(v,640,656,22,0xbfe6ff,0,0,0);}
  gx_text("Cima/Baixo: escolher   Esquerda/Direita: mudar   X: confirmar",640,696,20,0xffffff,0,0,0);
}
static void draw_pause(void){
  dim(.6f);bigtext("PAUSA",640,250,100,0xffffff,0x3a1f4a);
  gx_text("Options: continuar        Bolinha: sair para o menu",640,380,30,0xffffff,0,0,0);
}
static void draw_game(void){
  gx_origin(G.shake>0?rnd(-1,1)*G.shake:0,G.shake>0?rnd(-1,1)*G.shake:0);
  draw_world();
  gx_origin(0,0);gx_identity();
  if(G.phase!=PH_PERK&&G.phase!=PH_OVER){draw_hud();draw_banners();}
  if(G.phase==PH_PERK)draw_perk();
  if(G.phase==PH_OVER)draw_over();
  if(G.paused)draw_pause();
}

/* ------------------------------------------------------------ public API */
void game_init(void){
  bird_init();gx_init(gx_w(),gx_h());
  load_save();
  gx_identity();background();gx_store_bg();
  memset(&G,0,sizeof G);
  screen=SC_MENU;prevb=0;
}
void game_set_autoplay(int on){autoplay=on;}
void game_set_render(int on){norender=!on;}
void game_debug_start(int mode,int p1,int p2,int diff){
  menu.mode=mode;menu.p1=p1;menu.p2=p2;menu.diff=diff;
  if(mode==M_ROGUE)start_rogue();else start_classic(p1,p2,diff);
}
void game_debug_weaken(void){G.f[1].hp=1;}
int game_debug_phase(void){return screen==SC_MENU?-1:G.phase;}
int game_debug_stage(void){return G.mode==M_ROGUE?G.stage:G.round;}
void game_frame(const Input *in,float dt){
  if(dt>.05f)dt=.05f;if(dt<0)dt=0;
  Input cur=*in;
  if(in->lx<-.5f)cur.buttons|=B_LEFT;if(in->lx>.5f)cur.buttons|=B_RIGHT;
  if(in->ly<-.5f)cur.buttons|=B_UP;if(in->ly>.5f)cur.buttons|=B_DOWN;
  unsigned pr=cur.buttons&~prevb;prevb=cur.buttons;
  if(screen==SC_MENU){G.time+=dt;menu_update(pr);if(screen==SC_MENU){if(!norender)draw_menu();return;}}
  if(screen==SC_GAME){
    if(autoplay&&G.phase==PH_PERK&&G.pt>.8f){G.psel=irand(3);if(G.choice[G.psel]<0)G.psel=0;pr|=B_CROSS;}
    game_step(&cur,pr,dt);
    if(!norender){if(screen==SC_GAME)draw_game();else draw_menu();}
  }
}
