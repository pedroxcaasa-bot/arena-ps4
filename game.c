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
enum{S_IDLE,S_WALK,S_BLOCK,S_PECK,S_DASH,S_KICK,S_LAND,S_HIT,S_KO,S_WIN,S_LOSE,S_ROLL};
typedef struct{
  const Breed *br;int slot,human;int perks[NPERKS];float m[K_N];
  float vs,hw,maxhp,pow,spd,hpStart;
  float x,y,vx,vy;int face;float hp,hpShown;int st;float t,cd,inv,bufA,bufB,stun,landT,aiT,agB;
  int hitDone,bounced,revived,winc,wallB,combo;int il,ir,iu,id;float guard,fat,blockT,comboT,rollCd,bufC;
}F;
static void calc_mods(F *f){
  for(int i=0;i<K_N;i++)f->m[i]=0;
  for(int i=0;i<NPERKS;i++){int l=f->perks[i];if(!l)continue;const Perk *p=&PERKS[i];
    f->m[p->k1]+=p->v1*l;if(p->k2>=0)f->m[p->k2]+=p->v2*l;}
}
static void f_reset(F *f,float x,int face){
  f->x=x;f->y=0;f->vx=0;f->vy=0;f->face=face;f->hp=f->hpStart;f->hpShown=f->hpStart;f->st=S_IDLE;f->t=0;f->cd=0;f->inv=0;
  f->hitDone=0;f->bufA=0;f->bufB=0;f->stun=0;f->landT=0;f->aiT=.6f;f->bounced=0;f->revived=0;f->il=f->ir=f->iu=f->id=0;
  f->guard=100;f->fat=0;f->blockT=0;f->comboT=0;f->combo=0;f->rollCd=0;f->bufC=0;f->wallB=0;
}
static void f_init(F *f,const Breed *br,int slot,int human,const int *perks,float hpMul,float powMul,float spdMul,float vs,float hpStart){
  memset(f,0,sizeof *f);f->br=br;f->slot=slot;f->human=human;
  if(perks)memcpy(f->perks,perks,sizeof f->perks);
  calc_mods(f);f->vs=vs;f->hw=br->hw*vs;
  f->maxhp=floorf(br->hp*hpMul*(1+f->m[K_HP])+.5f);f->pow=br->pow*powMul;f->spd=br->spd*spdMul*(1+f->m[K_SPD]);
  f->hpStart=hpStart>0?(hpStart>f->maxhp?f->maxhp:(hpStart<1?1:hpStart)):f->maxhp;
  f_reset(f,slot?950:330,slot?-1:1);
}
static void f_set(F *f,int st){f->st=st;f->t=0;f->hitDone=0;f->winc=0;f->wallB=0;}

/* ------------------------------------------------------------ game state */
typedef struct{float x,y,vx,vy,a,sp,t;uint32_t col;int on;}Feather;
typedef struct{float x,y,t;char w[24];int big;int on;}Burst;
typedef struct{float x,y,t,size;char w[32];uint32_t col;int on;}Pop;
typedef struct{float x,y,vy,a,sp,ph;uint32_t col;}Conf;
enum{M_CPU,M_ROGUE,M_WORLD,M_PVP};
enum{PH_INTRO,PH_FIGHT,PH_END,PH_PERK,PH_OVER};
enum{SC_MENU,SC_GAME,SC_WORLD};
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
static unsigned prevb=0,prevb2=0;static int pad2=0;static int music_on=1;
static struct{int row,mode,diff,p1,p2;float t;}menu={0,M_CPU,1,0,1,0};
static void new_round(void);
static void world_load(FILE *fp);
static void world_save(FILE *fp);
static void world_duel_result(int winner);
static const int *world_perks(void);

static void load_save(void){
  FILE *fp=fopen(SAVE_PATH,"r");if(!fp)return;
  int b=0,m=0,d=1,p1=0,p2=1;if(fscanf(fp,"%d %d %d %d %d",&b,&m,&d,&p1,&p2)>=1){best_stage=b<0?0:b;
    if(m>=0&&m<=3)menu.mode=m;if(d>=0&&d<=2)menu.diff=d;if(p1>=0&&p1<NBREEDS)menu.p1=p1;if(p2>=0&&p2<=NBREEDS)menu.p2=p2;world_load(fp);}
  fclose(fp);
}
static void save_game(void){
  FILE *fp=fopen(SAVE_PATH,"w");if(!fp)return;
  fprintf(fp,"%d %d %d %d %d\n",best_stage,menu.mode,menu.diff,menu.p1,menu.p2);world_save(fp);fclose(fp);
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
    if(D->blockT<.2f){   /* defesa perfeita: o atacante fica tonto */
      f_set(A,S_HIT);A->stun=.65f;A->vx=-A->face*280.f;A->inv=.2f;D->inv=.35f;D->guard=fminf(100,D->guard+25);
      pop(px,py-40,"PERFEITO!",44,0xffe45a);G.freeze=.09f;G.shake=fmaxf(G.shake,8);
      for(int i=0;i<10;i++)add_feather(px,py,rnd(-300,300),rnd(-300,0),0xfff2a0);
      return;
    }
    D->hp-=dmg*fmaxf(.02f,.12f-.03f*D->m[K_BLOCK]);D->guard-=dmg*1.9f;
    if(D->m[K_THORNS]>0){A->hp=fmaxf(1,A->hp-D->m[K_THORNS]);pop(A->x,GY-200,"AI!",34,0xffb0a0);}
    D->vx=A->face*240.f;D->inv=.15f;A->vx=-A->face*(kind==S_DASH?300.f:100.f);if(kind==S_DASH)f_set(A,S_LAND);
    pop(px,py-30,"BLOQUEOU!",34,0xbfe6ff);G.freeze=.03f;G.shake=fmaxf(G.shake,3);
    if(D->guard<=0){D->guard=0;f_set(D,S_HIT);D->stun=.9f;D->vx=A->face*320.f;D->inv=1.1f;pop(D->x,GY-250,"GUARDA QUEBRADA!",36,0xff9a8a);G.shake=fmaxf(G.shake,9);}
    if(D->hp<=0)lethal(D,A);
    return;
  }
  if(D->comboT>0)D->combo++;else D->combo=1;
  D->comboT=1.4f;
  dmg*=powf(.8f,(float)(D->combo-1));
  int cornered=(A->face<0&&D->x<XMIN+130)||(A->face>0&&D->x>XMAX-130);
  int escape=D->combo>=3||(cornered&&D->combo>=2);
  D->hp-=dmg;
  if(A->m[K_STEAL]>0)A->hp=fminf(A->maxhp,A->hp+dmg*A->m[K_STEAL]);
  if(crit)pop(px,py-70,"CRÍTICO!",44,0xffe45a);
  if(kind==S_DASH&&A->m[K_CHAIN]>0)A->cd=0;
  float stun=(kind==S_PECK?.26f:kind==S_DASH?.5f:.42f)*(1+D->m[K_STUN]*0+A->m[K_STUN]);
  f_set(D,S_HIT);D->stun=stun;D->vx=A->face*(kind==S_PECK?240.f:kind==S_DASH?620.f:420.f);D->inv=stun+.22f;
  if(kind!=S_PECK){D->vy=fmaxf(D->vy,kind==S_DASH?420.f:300.f);D->y=fmaxf(D->y,.5f);}
  if(escape){   /* quebra de combo: o golpeado voa por cima do atacante, saindo do canto */
    D->combo=0;D->comboT=0;D->stun=.5f;D->vx=-A->face*520.f;D->vy=900;D->y=.5f;D->inv=1.0f;
    pop(D->x,GY-260,"ESCAPOU!",40,0xbfe6ff);A->vx=-A->face*160.f;
  }else if(cornered)A->vx=-A->face*340.f;   /* quem encosta o outro na parede é empurrado para trás */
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
  f->bufC=fmaxf(0,f->bufC-dt);f->rollCd=fmaxf(0,f->rollCd-dt);
  if(f->comboT>0&&(f->comboT-=dt)<=0)f->combo=0;
  {float pf=f->fat;f->fat=fmaxf(0,f->fat-1.5f*dt);if(f->st!=S_BLOCK)f->guard=fminf(100,f->guard+20*dt);(void)pf;}
  if(f->hpShown>f->hp)f->hpShown=fmaxf(f->hp,f->hpShown-45*dt);
  f->t+=dt;
  if(act&&f->m[K_REGEN]>0&&f->st!=S_KO)f->hp=fminf(f->maxhp,f->hp+f->maxhp*f->m[K_REGEN]*dt);
  int il=act?f->il:0,ir=act?f->ir:0,iu=act?f->iu:0,id=act?f->id:0;
  int dir=(ir?1:0)-(il?1:0);int gnd=f->y<=.01f&&f->vy<=0;float g=GRAVV;
  switch(f->st){
    case S_IDLE:case S_WALK:case S_BLOCK:
      if(gnd){
        float s=o->x>f->x?1.f:(o->x<f->x?-1.f:(float)f->face);f->face=(int)s;
        if(act&&id&&f->guard>0){if(f->st!=S_BLOCK)f->blockT=0;f->st=S_BLOCK;f->vx=0;f->blockT+=dt;f->guard-=7*dt;}
        else{f->st=dir?S_WALK:S_IDLE;f->vx=dir*BASE*f->spd;}
        if(act&&f->bufC>0&&f->rollCd<=0){
          int rd=dir?dir:-f->face;f->bufC=0;f_set(f,S_ROLL);f->rollCd=.85f;f->vx=rd*700.f;f->inv=fmaxf(f->inv,.26f);
          for(int i=0;i<5;i++)add_feather(f->x,GY-20,rnd(-80,80)-rd*160,rnd(-120,-10),0xd8c8a8);
        }
        else if(act&&iu){f->vy=JUMPV*(1+f->m[K_SPD]*.4f);f->y=.5f;f->st=S_IDLE;}
        else if(act&&f->bufA>0){f->bufA=0;f_set(f,S_PECK);f->vx=0;f->fat+=1.f;if(f->fat>3.2f){f->t=-fminf(.2f,.06f*(f->fat-3.2f));if(f->fat<4.2f)pop(f->x,GY-270,"CANSOU!",28,0xffb0a0);}}
        else if(act&&f->bufB>0&&f->cd<=0){f->bufB=0;f->fat+=1.5f;f_set(f,S_DASH);f->cd=.95f*fmaxf(.2f,1-f->m[K_CD]);f->vx=0;}
      }else{
        if(f->st==S_BLOCK)f->st=S_IDLE;
        f->vx+=(dir*BASE*f->spd*.85f-f->vx)*fminf(1,dt*3.5f);
        if(act&&f->bufA>0){f->bufA=0;f_set(f,S_KICK);f->vx=f->face*540.f;f->vy=fminf(f->vy,-300.f);}
      }break;
    case S_PECK:{
      f->vx=(f->t>.07f&&f->t<.16f)?f->face*90.f:0;
      if(f->t>.07f&&f->t<.17f)hit_check(f,o);
      if(f->t>.32f+(f->hitDone?0.f:.14f))f_set(f,S_IDLE);break;}
    case S_ROLL:f->vx*=powf(.012f,dt);if(f->t>.36f)f_set(f,S_IDLE);break;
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
  if(f->st==S_HIT&&!f->wallB&&fabsf(f->vx)>320&&((f->x+f->vx*dt<XMIN&&f->vx<0)||(f->x+f->vx*dt>XMAX&&f->vx>0))){
    f->wallB=1;f->vx=-f->vx*.6f;f->vy=fmaxf(f->vy,420);f->y=fmaxf(f->y,.5f);f->stun+=.12f;G.shake=fmaxf(G.shake,9);
    pop(f->x,GY-230,"BATEU!",34,0xffd9a0);for(int i=0;i<8;i++)add_feather(f->x,GY-100,rnd(-200,200),rnd(-300,0),f->br->col);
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
  int cornered=f->x<XMIN+140||f->x>XMAX-140;
  if(oAtk&&d<330&&frand()<df){
    float r=frand();
    if(f->rollCd<=0&&(cornered?r<.55f:r<.3f)){f->bufC=.2f;if(cornered)TOWARD;else AWAY;f->aiT=rnd(.25f,.4f);}   /* esquiva (pelo lado de dentro se estiver no canto) */
    else{f->id=1;f->aiT=rnd(.25f,.4f);}
    return;}
  if(f->fat>3.f&&frand()<.7f){if(cornered){f->iu=1;TOWARD;}else AWAY;f->aiT=rnd(.3f,.5f);return;}   /* cansado: recua em vez de spammar */
  if(o->st==S_HIT&&d<reach+60){f->bufA=.2f;return;}
  if(cornered&&d<reach+30&&frand()<.35f){f->iu=1;TOWARD;f->aiT=.3f;return;}   /* pula por cima para sair do canto */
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
  if(a->st==S_KO||b->st==S_KO||a->st==S_ROLL||b->st==S_ROLL||fabsf(a->y-b->y)>110)return;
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
static void start_pvp(int p1,int p2){
  memset(&G,0,sizeof G);G.mode=M_PVP;G.diff=1;G.round=1;
  if(p2>=NBREEDS)p2=NBREEDS-1;
  f_init(&G.f[0],&BREEDS[p1],0,1,0,1,1,1,1,0);f_init(&G.f[1],&BREEDS[p2],1,1,0,1,1,1,1,0);
  snprintf(G.name1,sizeof G.name1,"JOGADOR 1");snprintf(G.name2,sizeof G.name2,"JOGADOR 2");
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

static void apply_input(F *f,const Input *in,unsigned pr){
  f->il=(in->buttons&B_LEFT)||in->lx<-.4f;f->ir=(in->buttons&B_RIGHT)||in->lx>.4f;
  f->iu=(in->buttons&(B_UP|B_CROSS))||in->ly<-.6f;
  f->id=(in->buttons&(B_DOWN|B_L2))||in->ly>.6f;
  if(pr&(B_SQUARE|B_TRIANGLE))f->bufA=.18f;
  if(pr&(B_CIRCLE|B_R1|B_R2))f->bufB=.18f;
  if(pr&B_L1)f->bufC=.18f;
}
static void game_step(const Input *in1,const Input *in2,unsigned pr1,unsigned pr2,float dt){
  unsigned prc=pr1|pr2;
  G.time+=dt;update_fx(dt);
  if(G.phase!=PH_PERK&&G.phase!=PH_OVER){
    if(prc&B_OPTIONS)G.paused=!G.paused;
    if(G.paused){if(prc&B_CIRCLE){G.paused=0;if(G.mode==M_WORLD)screen=SC_WORLD;else{screen=SC_MENU;}save_game();}return;}
  }
  if(G.f[0].human&&!autoplay)apply_input(&G.f[0],in1,pr1);
  if(G.mode==M_PVP&&!autoplay)apply_input(&G.f[1],in2,pr2);
  G.pt+=dt;
  float sdt;
  if(G.freeze>0){G.freeze-=dt;sdt=0;}else sdt=dt*G.ts;
  if(G.slow>0){G.slow-=dt;if(G.slow<=0)G.ts=1;}
  F *a=&G.f[0],*b=&G.f[1];
  if(G.phase==PH_INTRO){if(G.pt>.95f)G.rang=1;if(G.pt>1.4f)G.phase=PH_FIGHT;}
  int act=G.phase==PH_FIGHT;
  if(act){G.timer-=sdt;if(G.timer<=0){G.timer=0;time_up();}}
  if(sdt>0){
    if(act){if(!a->human||autoplay)ai(a,b,sdt);if(!b->human||(autoplay&&G.mode==M_PVP))ai(b,a,sdt);}
    f_update(a,sdt,b,act);f_update(b,sdt,a,act);separate(a,b);
    for(int i=0;i<2;i++){F *f=&G.f[i];
      if(f->st==S_WIN&&f->br==&BREEDS[5]){float c=fmodf(f->t,1.3f);int k=(int)(f->t/1.3f);
        if(c>=.7f&&f->winc<=k){f->winc=k+1;G.shake=fmaxf(G.shake,14);for(int j=0;j<10;j++)add_feather(f->x,GY-10,rnd(-300,300),rnd(-220,-20),0xd8c8a8);}}
    }
  }
  if(G.phase==PH_END&&G.pt>3.6f){
    if(G.mode==M_WORLD){world_duel_result(G.endWinner);return;}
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
    if((prc&B_LEFT)&&G.psel>0)G.psel--;
    if((prc&B_RIGHT)&&G.psel<2&&G.choice[G.psel+1]>=0)G.psel++;
    if((prc&B_CROSS)&&G.pt>.5f)take_perk();
  }
  if(G.phase==PH_OVER&&G.pt>.6f){
    if(prc&B_CROSS){if(G.mode==M_ROGUE)start_rogue();else if(G.mode==M_PVP)start_pvp(menu.p1,menu.p2);else start_classic(menu.p1,menu.p2,menu.diff);}
    else if(prc&B_CIRCLE){screen=SC_MENU;}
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
    case S_ROLL:p->tuck=1;p->flap=.8f;p->eye=EYE_NORMAL;*rot=-(f->vx>0?1.f:-1.f)*(f->face>0?1.f:-1.f)*360*c01(t/.34f);*sy=.82f;break;
    case S_LAND:p->peck=.3f;*rot=lerpf(12,0,c01(t/.22f));*sy=.9f;break;
    case S_HIT:p->peck=-.3f;p->flap=.9f+.3f*sinf(G.time*30);*rot=-24*(1-c01(t/f->stun));p->eye=EYE_DIZZY;p->mouth=1;p->tuck=air?1.f:0.f;break;
    case S_KO:*rot=-540*sm(t/1);p->flap=air?.8f+.3f*sinf(G.time*30):.1f;p->eye=EYE_X;p->tuck=air?1.f:0.f;if(!air&&f->landT>0)p->walk=.9f*(.5f+.5f*sinf(G.time*14));break;
    case S_WIN:{
      int bid=(int)(f->br-BREEDS);p->eye=EYE_HAPPY;p->mouth=.8f;p->flap=1+.4f*sinf(t*22);
      switch(bid){
        case 0:{float u=fmodf(t,1.1f)/1.1f;*hop=sinf(u*PI)*115;*rot=-360*sm(u);p->tuck=*hop>25?1.f:0.f;p->mouth=1;break;}               /* codorna: piruetas no ar */
        case 1:p->peck=-.55f+.12f*sinf(t*16);p->mouth=sinf(t*16)>0?1.f:.2f;p->flap=1;*rot=-8+3*sinf(t*16);*hop=fabsf(sinf(t*4))*12;break; /* angola: "to-fraco" */
        case 2:p->peck=-.75f;*rot=-14*sm(t/.4f);p->mouth=fmodf(t,1.5f)<1.05f?1.f:0.f;p->flap=.5f+.15f*sinf(t*9);*sy=1+.04f*sinf(t*8);break; /* galo: canta */
        case 3:*rot=9*sinf(t*5);p->peck=.12f*sinf(t*5);*hop=fabsf(sinf(t*3.2f))*22;p->flap=.5f+.3f*sinf(t*6);p->mouth=.2f;break;             /* polonesa: diva */
        case 4:*hop=fabsf(sinf(t*12))*48;p->peck=sinf(t*24)>0?.9f:-.2f;p->flap=1.2f;*rot=6*sinf(t*12);*sy=1+.06f*sinf(t*24);break;           /* garnise: soquinho */
        default:{float c=fmodf(t,1.3f);if(c<.7f){float u=c/.7f;*hop=sm(u)*48;*sy=1+.08f*u;*rot=-6*u;p->flap=.9f*u;}
          else{*hop=fmaxf(0.f,48*(1-(c-.7f)/.11f));*sy=lerpf(.82f,1.f,sm((c-.8f)/.45f));p->flap=.3f;}break;}                            /* brahma: pisada */
      }
      break;}
    case S_LOSE:p->peck=.5f;p->eye=EYE_DIZZY;p->flap=0;break;
    default:break;
  }
  if(air&&(f->st==S_IDLE||f->st==S_WALK)){p->tuck=1;p->flap=.9f;}
}
static void star5(float cx,float cy,float r,float rot){gx_star(cx,cy,r,5,rot,0xffe03c,0xa06e0a);}
static void head_pos(const F *f,float hop,float *x,float *y){
  static const float HL[6][2]={{505,440},{570,295},{575,255},{555,335},{555,335},{570,320}};
  int b=(int)(f->br-BREEDS);float s=f->br->sc*f->vs;
  *x=f->x+(f->face<0?-1.f:1.f)*(HL[b][0]-400)*s;*y=GY-f->y-hop-(650-HL[b][1])*s;
}
static void utf8_prefix(const char *s,int n,char *o,int cap){
  int i=0;while(*s&&n>0&&i<cap-3){unsigned char c=*s;int l=c<0x80?1:c<0xE0?2:3;for(int k=0;k<l&&*s;k++)o[i++]=*s++;n--;}
  o[i]=0;
}
static void win_fx_back(const F *f){
  if(f->st!=S_WIN||f->br!=&BREEDS[2])return;
  float t=f->t,cx=f->x+f->face*30,cy=GY-250;gx_alpha(c01(t*3)*.4f);
  for(int k=0;k<14;k++){float a=k*(2*PI/14)+t*.4f,r1=120,r2=330+50*sinf(t*5+k);gx_line(cx+cosf(a)*r1,cy+sinf(a)*r1,cx+cosf(a)*r2,cy+sinf(a)*r2,16,0xffe9a0);}
  gx_alpha(1);
}
static void win_fx(const F *f,float hop){
  if(f->st!=S_WIN)return;
  int bid=(int)(f->br-BREEDS);float t=f->t,hx,hy;head_pos(f,hop,&hx,&hy);
  float bx=f->x,by=GY-f->y-hop-130*f->br->sc/.75f,fc=(float)f->face;
  switch(bid){
    case 0:
      for(int k=0;k<4;k++){float a=t*6+k*1.57f;gx_star(bx+cosf(a)*95,by+sinf(a)*45,10,4,a*57,0xffe45a,0xa06e0a);}
      gx_text(fmodf(t,.8f)<.4f?"PIU!":"PIU PIU!",hx,hy-75-6*sinf(t*9),34,0xffe9a8,0x3a1f4a,6,0);break;
    case 1:
      for(int k=0;k<3;k++){float r=45+fmodf(t*110+k*38,114),al=1-(r-45)/114,pts[18];
        for(int j=0;j<9;j++){float a=(-40+j*10)*PI/180;pts[j*2]=hx+fc*cosf(a)*r+fc*35;pts[j*2+1]=hy-15+sinf(a)*r;}
        gx_alpha(al);gx_lines(pts,9,0xffffff,6);}
      gx_alpha(1);
      gx_text(((int)(t*2.5f))&1?"TÔ FRACO!":"TÔ-FRA-CO!",hx,hy-85,38,0xffffff,0x3a1f4a,6,0);break;
    case 2:{char w[32];utf8_prefix("CÓ-CÓ-RI-CÓÓÓ!",(int)(t*9)+1,w,sizeof w);gx_text(w,hx+fc*30,hy-100,44,0xffe45a,0x7a1e10,7,0);break;}
    case 3:
      for(int k=0;k<8;k++){float a=k*.785f+t*1.5f,r=115+30*sinf(t*3+k),sz=7+7*fabsf(sinf(t*6+k*1.3f));gx_star(bx+cosf(a)*r,by-15+sinf(a)*r*.7f,sz,4,a*57,0xffffff,0xe58ad8);}
      gx_text("DIVA!",hx,hy-95,40,0xffd6f4,0x6a2a5a,7,0);break;
    case 4:
      for(int k=0;k<10;k++){float a=k*.628f+t*8,r1=105,r2=105+34*fabsf(sinf(t*20+k));gx_line(bx+cosf(a)*r1,by+sinf(a)*r1*.8f,bx+cosf(a)*r2,by+sinf(a)*r2*.8f,5,0xffd84a);}
      gx_text("VAMOS!!",hx+3*sinf(t*40),hy-80,42,0xffffff,0xc0391e,7,0);break;
    default:{
      float c=fmodf(t,1.3f);
      if(c>=.7f){float u=(c-.7f)/.6f;gx_alpha(c01(1-u)*.55f);gx_ellipse(bx,GY+4,40+u*340,8+u*24,0,0xd8c8a8,0);gx_alpha(1);
        if(c<1.15f)gx_text("TREME!",hx,hy-70,44*(1+.35f*(1-(c-.7f)/.45f)),0xffffff,0x5a3a1e,7,0);}
      break;}
  }
}
static void draw_fighter(const F *f){
  Pose p;float rot,sy,hop;pose_of(f,&p,&rot,&sy,&hop);int air=f->y>6;
  float lie=(f->st==S_KO&&!air&&f->landT>0)?f->br->lie*f->vs*sm(f->landT/.2f):0;
  win_fx_back(f);
  draw_bird(f->br,f->x,GY-f->y-hop+lie,f->face<0,rot,sy,&p,f->br->sc*f->vs);
  win_fx(f,hop);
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
  else if(G.mode==M_WORLD){snprintf(nb,sizeof nb,G.boss?"CHEFÃO · NÍVEL %d":"NÍVEL %d",G.stage);gx_text(nb,640,86,22,0xffe45a,0x2a1c28,5,0);}
  else{
    snprintf(nb,sizeof nb,"RODADA %d",G.round);gx_text(nb,640,86,22,0xffe45a,0x2a1c28,5,0);
    for(int i=0;i<2;i++)for(int k=0;k<G.rperks[i];k++)gx_star(i?1232-k*30.f:48+k*30.f,112,11,5,-90,0xffe03c,0xa06e0a);
  }
  if(G.mode==M_ROGUE||(G.mode==M_WORLD&&G.time>=9)){
    const int *pk=G.mode==M_ROGUE?G.rperks:world_perks();
    char buf[400];buf[0]=0;int n=0;
    for(int i=0;i<NPERKS;i++)if(pk[i]){char t[48];if(PERKS[i].max>1)snprintf(t,sizeof t,"%s%s %d",n?"  ·  ":"",PERKS[i].name,pk[i]);else snprintf(t,sizeof t,"%s%s",n?"  ·  ":"",PERKS[i].name);
      if(strlen(buf)+strlen(t)<sizeof buf-1)strcat(buf,t);n++;}
    if(n){gx_fillrect(0,664,LW,56,0x120a1a,.55f);gx_text_wrap(buf,24,684,1232,20,24,0xffe9a8,1);}
  }else if(G.phase==PH_INTRO||G.time<9){
    gx_fillrect(0,682,LW,38,0x120a1a,.5f);
    gx_text(G.mode==M_PVP?"Cada jogador no seu controle:  Direcional mover · X pular · Quadrado bicar · Bolinha investida · Baixo defender · L1 esquiva":"Direcional: mover   X: pular   Quadrado/Triângulo: bicada   Bolinha/R1: investida   Baixo/L2: defender   L1: esquiva   Options: pausa",640,701,19,0xffffff,0,0,0);
  }
}
static void draw_banners(void){
  char nb[64];
  if(G.phase==PH_INTRO){
    if(!G.rang){
      if(G.mode==M_ROGUE)snprintf(nb,sizeof nb,G.boss?"CHEFE DA ETAPA %d!":"ETAPA %d",G.stage);
      else if(G.mode==M_WORLD)snprintf(nb,sizeof nb,G.boss?"O GALO SUPREMO!":"DUELO!");
      else snprintf(nb,sizeof nb,"RODADA %d",G.round);
      float s=1+.3f*c01(1-G.pt*6);bigtext(nb,640,270,84*s,0xffffff,0x3a1f4a);
    }else{float s=1+.5f*c01(1-(G.pt-.95f)*6);bigtext("LUTAR!",640,270,110*s,0xff5a4a,0x3a1f4a);}
  }
  if(G.phase==PH_END){
    float u=c01(G.pt*5),u2=sm((G.pt-1.1f)/.5f);
    if(G.endKind==1)bigtext("K.O.!",640,lerpf(250,120,u2),lerpf(150,84,u2)*(1+.4f*(1-u)),0xffe45a,0x7a1e10);
    else bigtext("TEMPO ESGOTADO",640,lerpf(250,120,u2),lerpf(80,56,u2),0xffffff,0x3a1f4a);
    if(G.pt>.9f){
      if(G.endWinner<0)snprintf(nb,sizeof nb,"EMPATE");
      else if(G.mode==M_PVP)snprintf(nb,sizeof nb,G.endWinner==0?"JOGADOR 1 VENCEU A RODADA!":"JOGADOR 2 VENCEU A RODADA!");
      else if(G.endWinner==0)snprintf(nb,sizeof nb,G.mode==M_WORLD?"VOCÊ VENCEU O DUELO!":"VOCÊ VENCEU A RODADA!");
      else snprintf(nb,sizeof nb,G.mode==M_ROGUE||G.mode==M_WORLD?"VOCÊ PERDEU...":"A CPU VENCEU A RODADA");
      bigtext(nb,640,lerpf(370,192,u2),lerpf(46,38,u2),(G.endWinner==0||G.mode==M_PVP)?0x9bff9b:0xffffff,0x3a1f4a);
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
    if(G.mode==M_PVP)bigtext(win?"JOGADOR 1 VENCEU!":"JOGADOR 2 VENCEU!",640,170,88,0x9bff9b,0x3a1f4a);
    else bigtext(win?"VOCÊ VENCEU!":"VOCÊ PERDEU",640,170,96,win?0x9bff9b:0xff9a8a,0x3a1f4a);
    snprintf(nb,sizeof nb,"Placar: %d x %d",G.rperks[0],G.rperks[1]);gx_text(nb,640,290,44,0xffffff,0x3a1f4a,6,0);
    gx_text("X: revanche        Bolinha: menu",640,470,30,0xffffff,0,0,0);
    if(win||G.mode==M_PVP)draw_confetti();
  }
}

/* ------------------------------------------------------------ menu */
static const char *DIFFN[3]={"Fácil","Normal","Difícil"};
static const char *MODEN[4]={"Clássico vs CPU","Subida da Arena","Mundo Aberto","2 Jogadores"};
static const char *MODED[4]={"Melhor de 3 rodadas contra a CPU.","Suba a arena: a cada vitória escolha um poder; os rivais ficam mais fortes.","Explore o mundo, lute, converse, compre poderes e construa seu império de galinheiros.","Dois jogadores, dois controles. Melhor de 3 rodadas."};
static char menu_msg[96];static float menu_msgT=0;
static int row_ok(int r){return !(((menu.mode==M_ROGUE||menu.mode==M_WORLD)&&(r==1||r==3))||(menu.mode==M_PVP&&r==1));}
static void world_start(void);
static void menu_start(void){
  if(menu.mode==M_PVP&&!pad2){snprintf(menu_msg,sizeof menu_msg,"Controle 2 não detectado! Ligue o 2º controle e escolha um usuário.");menu_msgT=4;return;}
  save_game();
  if(menu.mode==M_ROGUE)start_rogue();
  else if(menu.mode==M_WORLD)world_start();
  else if(menu.mode==M_PVP)start_pvp(menu.p1,menu.p2>=NBREEDS?NBREEDS-1:menu.p2);
  else start_classic(menu.p1,menu.p2,menu.diff);
}
static void menu_update(unsigned pr){
  if(pr&B_DOWN){do{menu.row=(menu.row+1)%5;}while(!row_ok(menu.row));}
  if(pr&B_UP){do{menu.row=(menu.row+4)%5;}while(!row_ok(menu.row));}
  int d=((pr&B_RIGHT)?1:0)-((pr&B_LEFT)?1:0);
  if(d){
    switch(menu.row){
      case 0:menu.mode=(menu.mode+4+d)%4;break;
      case 1:menu.diff=(menu.diff+3+d)%3;break;
      case 2:menu.p1=(menu.p1+NBREEDS+d)%NBREEDS;break;
      case 3:if(menu.mode==M_PVP){if(menu.p2>=NBREEDS)menu.p2=1;menu.p2=(menu.p2+NBREEDS+d)%NBREEDS;}else menu.p2=(menu.p2+NBREEDS+1+d)%(NBREEDS+1);break;
    }
    if(!row_ok(menu.row))menu.row=0;
  }
  if((pr&(B_CROSS|B_OPTIONS))&&(menu.row==4||(pr&B_OPTIONS)))menu_start();
  else if((pr&B_CROSS)&&menu.row!=4){menu.row=4;}
}
static void draw_menu(void){
  gx_load_bg();dim(.5f);gx_identity();
  bigtext("ARENA DO GALINHEIRO",640,70,70,0xffe45a,0x3a1f4a);
  char v[96];
  const char *lab[5]={"Modo","Dificuldade","Sua galinha","Adversário",""};
  if(menu.mode==M_PVP){lab[2]="Galinha do J1";lab[3]="Galinha do J2";}
  char val[5][64];
  snprintf(val[0],64,"< %s >",MODEN[menu.mode]);
  snprintf(val[1],64,"< %s >",DIFFN[menu.diff]);
  snprintf(val[2],64,"< %s >",BREEDS[menu.p1].name);
  snprintf(val[3],64,"< %s >",menu.p2>=NBREEDS?"Aleatório":BREEDS[menu.p2].name);
  snprintf(val[4],64,"%s",menu.mode==M_WORLD?"ENTRAR NO MUNDO":"COMEÇAR");
  for(int r=0;r<5;r++){
    float y=150+r*76;int sel=r==menu.row,ok=row_ok(r);
    gx_alpha(ok?1.f:.35f);
    gx_rrect(50,y,600,64,16,sel?0x4a3260:0x2b1f33,sel?6:3,sel?0xffc94a:0x6a5478);
    if(r<4){gx_text(lab[r],74,y+32,22,0xcdb3c1,0,0,1);gx_text(val[r],626,y+32,30,0xffffff,0,0,2);}
    else gx_text(val[r],350,y+32,36,0xffe45a,0,0,0);
    gx_alpha(1);
  }
  gx_text_wrap(MODED[menu.mode],50,560,600,22,28,0xffe9a8,1);
  if(menu.mode==M_PVP){gx_text(pad2?"Controle 2: conectado":"Controle 2: NÃO detectado",50,634,22,pad2?0x9bff9b:0xff9a8a,0x1c1424,5,1);}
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
  if(best_stage>0&&menu.mode==M_ROGUE){snprintf(v,sizeof v,"Recorde da Subida da Arena: etapa %d",best_stage);gx_text(v,640,666,22,0xbfe6ff,0,0,0);}
  if(menu_msgT>0){gx_fillrect(0,640,LW,34,0x120a1a,.7f);gx_text(menu_msg,640,657,22,0xffb0a0,0,0,0);}
  gx_text(music_on?"Cima/Baixo: escolher   Esquerda/Direita: mudar   X: confirmar   Triângulo: música ligada":"Cima/Baixo: escolher   Esquerda/Direita: mudar   X: confirmar   Triângulo: música desligada",640,700,20,0xffffff,0,0,0);
}
static void draw_pause(void){
  dim(.6f);bigtext("PAUSA",640,250,100,0xffffff,0x3a1f4a);
  gx_text(G.mode==M_WORLD?"Options: continuar        Bolinha: fugir do duelo":"Options: continuar        Bolinha: sair para o menu",640,380,30,0xffffff,0,0,0);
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

/* ------------------------------------------------------------ open world */
#define WORLD_W 3840.f
#define WORLD_H 2560.f
#define NNPC 14
#define NRING 4
#define MAXROST 12
#define HQ_X 480.f
#define HQ_Y 1560.f
#define SHOP_X 2250.f
#define SHOP_Y 1830.f
#define BOSS_X 3300.f
#define BOSS_Y 430.f
#define RING_Y 1900.f
static const float RING_X[NRING]={560,880,1200,1520};
static const int RING_COST[NRING]={200,500,1000,2000};
static const int STAND_COST[3]={0,300,800};
enum{WM_WALK,WM_DIALOG,WM_SHOP,WM_COOP};
enum{O_TALK,O_FIGHT,O_LEAVE,O_RECRUIT,O_SHOP};
typedef struct{int breed,lvl,xp;}Chick;
typedef struct{float x,y,home,homey,dx,dy,t,dir,wait,respawn;int breed,lvl,pers,name,face,state,boss,merchant;}NPC;   /* state 0 normal, 1 beaten, 2 gone */
static struct{
  int init,active,wm;
  float x,y,vx,vy;int face;float t,saveT,clock;int day;
  int coins,earned,till,fights,bossDown;
  int perks[NPERKS];
  struct{int built,lvl,fighter,spar;float prog,popT;int popV;}ring[NRING];
  Chick rost[MAXROST];int nrost;
  NPC npc[NNPC];
  int cur;char line[200];int opt[4],nopt,dsel;
  int shopSel,coopSel;
  char msg[96];float msgT;
}WD;
static const int *world_perks(void){return WD.perks;}
static const char *NAMES[14]={"Seu Milho","Dona Penha","Tia Cacareca","Pintadinha","Capitão Bico","Zé Esporão","Madame Pluma","Frango Júnior","Mestre Canjica","Valentina","Sargento Biquinho","Pipoca","Fofão","Galo Supremo"};
static const char *LN[4][5]={
 {"Bom dia! Já provou o milho do Seu Milho? É de primeira.","Dizem que o Galo Supremo nunca perdeu uma briga... mas todo galo um dia canta mais fino.","Estou só passeando, mas se quiser treinar comigo, eu aceito!","Ouvi falar de uma galinha no lago que bica mais rápido que o vento.","Meu sonho é ter um galinheiro só meu. Quem sabe o seu?"},
 {"Tem coragem de andar por aqui? Hmpf!","Tá olhando o quê? Vai encarar?","Já derrubei muita galinha metida a valente.","Se quer passar, vai ter que me vencer!","Penas grossas e bico duro, é assim que eu sou."},
 {"Psiu... dizem que quem tem muitos ringues no galinheiro fica rico!","A Dona Penha contratou três lutadoras e agora só vive de moedas.","Escutei que a loja vende um tal de Ovo de Ouro. Dá sorte!","O Galo Supremo mora na arena, lá no fim do mapa. Ninguém volta sem uma pena a menos.","Sabia que galinha vencida pode ser contratada? É só chegar com moedas!"},
 {"Treine devagar, a vitória vem com paciência.","Defender na hora certa vale mais que bicar mil vezes.","Quem investe no galinheiro colhe moedas até dormindo.","Poder se compra com moedas, mas se aprende com derrota.","Volte ao galinheiro de vez em quando: a cada ringue o império cresce."}};
static const char *LSHOP[3]={"Bem-vindo à Loja! Milho fresco e poderes novinhos.","Compre poderes e fique mais forte pra próxima luta!","Preço bom só aqui! Moedas na mão, poder no bico."};
static const char *LBEAT[2]={"Você é forte! Se me contratar, eu luto no seu galinheiro.","Ai, meu bico... Mas gostei de você. Quer me contratar?"};

/* ---- top-down world geometry (Stardew style): 60x40 tiles of 64 px, trees by hashed grid cells */
static uint32_t hsh(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;}
static uint32_t mixc(uint32_t a,uint32_t b,float t){
  int ar=a>>16&255,ag=a>>8&255,ab=a&255,br=b>>16&255,bg=b>>8&255,bb=b&255;
  return(uint32_t)(((int)(ar+(br-ar)*t)<<16)|((int)(ag+(bg-ag)*t)<<8)|(int)(ab+(bb-ab)*t));
}
static const float PATHS[][4]={{1700,2000,2250,2000},{2250,1830,2250,2000},{2250,2000,2500,1500},{2500,1500,2500,1150},{2500,1150,2700,900},
  {2700,900,3000,700},{3000,700,3300,520},{2250,2000,2900,2000},{2900,2000,3000,1850},{2500,1150,1900,1000},{1900,1000,1700,950},{1700,950,1000,700},{1900,1000,1900,450}};
#define NPATH ((int)(sizeof PATHS/sizeof PATHS[0]))
static const float NPCP[12][2]={{900,2320},{1700,2150},{2150,2300},{2650,2050},{2640,2330},{3250,1790},{2450,1250},{1700,880},{1000,640},{1900,420},{2800,1000},{3000,640}};
static const float HOUSE[3][2]={{1950,1700},{2550,1650},{1850,2230}};
static const float RECTS[][4]={{360,1500,600,1565},{418,1872,702,1902},{738,1872,1022,1902},{1058,1872,1342,1902},{1378,1872,1662,1902},
  {2130,1785,2370,1830},{1865,1660,2035,1700},{2465,1610,2635,1650},{1765,2190,1935,2230},{3080,340,3120,440},{3480,340,3520,440}};
#define NRECT ((int)(sizeof RECTS/sizeof RECTS[0]))
static float dseg(float px,float py,float x0,float y0,float x1,float y1){
  float vx=x1-x0,vy=y1-y0,l=vx*vx+vy*vy,t=l>0?((px-x0)*vx+(py-y0)*vy)/l:0;t=c01(t);
  float dx=px-(x0+t*vx),dy=py-(y0+t*vy);return sqrtf(dx*dx+dy*dy);
}
static float path_dist(float x,float y){float m=1e9f;for(int i=0;i<NPATH;i++){float d=dseg(x,y,PATHS[i][0],PATHS[i][1],PATHS[i][2],PATHS[i][3]);if(d<m)m=d;}return m;}
enum{T_GRASS,T_PATH,T_YARD,T_WATER,T_SAND,T_STONE};
static int tile_type(int tx,int ty){
  float x=tx*64.f+32,y=ty*64.f+32,lx=(x-3250)/520,ly=(y-2180)/240,q=lx*lx+ly*ly;
  if(q<1)return T_WATER;if(q<1.3f)return T_SAND;
  if(x>=220&&x<=1780&&y>=1430&&y<=2080)return T_YARD;
  {float ax=x-3300,ay=y-470;if(ax*ax+ay*ay<300*300)return T_STONE;}
  if(path_dist(x,y)<44)return T_PATH;
  return T_GRASS;
}
static int zone_of(float x,float y){return(x>2750&&y<950)?4:y<1200?3:(x>2700&&y>1750)?2:x>1750?1:0;}
static const char *ZN[5]={"Seu Galinheiro","Vila das Penas","Lago Cacarejo","Floresta Sombria","Arena do Galo Supremo"};
static int tree_clear(float x,float y){
  if(x>=200&&x<=1800&&y>=1410&&y<=2100)return 1;
  {float ax=x-3300,ay=y-470;if(ax*ax+ay*ay<340*340)return 1;}
  {float lx=(x-3250)/520,ly=(y-2180)/240;if(lx*lx+ly*ly<1.6f)return 1;}
  if(path_dist(x,y)<75)return 1;
  for(int i=0;i<12;i++){float dx=x-NPCP[i][0],dy=y-NPCP[i][1];if(dx*dx+dy*dy<150*150)return 1;}
  {float dx=x-2250,dy=y-1900;if(dx*dx+dy*dy<280*280)return 1;}
  for(int i=0;i<3;i++){float dx=x-HOUSE[i][0],dy=y-HOUSE[i][1];if(dx*dx+dy*dy<150*150)return 1;}
  {float dx=x-3300,dy=y-430;if(dx*dx+dy*dy<200*200)return 1;}
  return 0;
}
static int tree_get(int cx,int cy,float *ox,float *oy,float *os,int *kind){
  uint32_t h=hsh((uint32_t)(cx*73856093)^(uint32_t)(cy*19349663)^0x9e37u);
  float x=cx*128.f+16+((h&255)/255.f)*96,y=cy*128.f+16+(((h>>8)&255)/255.f)*96;
  float pr=((h>>16)&0xffff)/65535.f;
  int z=zone_of(x,y);
  float dens=z==3?.5f:z==1?.10f:z==2?.12f:z==4?.08f:.07f;
  if(x<260||x>WORLD_W-260||y<300||y>WORLD_H-200)dens=.85f;
  if(pr>dens)return 0;
  if(tree_clear(x,y))return 0;
  *ox=x;*oy=y;*os=.8f+((h>>24)&31)/80.f;*kind=z;return 1;
}
static int blocked(float x,float y,float r){
  if(x<120||x>WORLD_W-120||y<170||y>WORLD_H-90)return 1;
  const float off[5][2]={{0,0},{r,0},{-r,0},{0,r*.6f},{0,-r*.6f}};
  for(int k=0;k<5;k++)if(tile_type((int)floorf((x+off[k][0])/64.f),(int)floorf((y+off[k][1])/64.f))==T_WATER)return 1;
  for(int i=0;i<NRECT;i++)if(x>RECTS[i][0]-r&&x<RECTS[i][2]+r&&y>RECTS[i][1]-r*.5f&&y<RECTS[i][3]+r*.5f)return 1;
  for(int cy=(int)floorf((y-40)/128.f);cy<=(int)floorf((y+40)/128.f);cy++)for(int cx=(int)floorf((x-40)/128.f);cx<=(int)floorf((x+40)/128.f);cx++){
    float tx,ty,ts;int tk;if(tree_get(cx,cy,&tx,&ty,&ts,&tk)){float dx=x-tx,dy=y-ty;if(dx*dx+dy*dy<(r+16*ts)*(r+16*ts))return 1;}}
  return 0;
}
static int perk_price(int i){int base=PERKS[i].rar==0?60:PERKS[i].rar==1?140:320;return base*(5+4*WD.perks[i])/5;}
static int ref_power(void){int s=0;for(int i=0;i<NPERKS;i++)s+=WD.perks[i];return 1+(int)(s*.6f);}
static const char *fame_title(void){
  int e=WD.earned;
  return e<300?"Galinheiro Humilde":e<1000?"Rinha do Bairro":e<3000?"Arena Regional":e<8000?"Grande Circo das Penas":"Império Galináceo";
}
static void wmsg(const char *m){snprintf(WD.msg,sizeof WD.msg,"%s",m);WD.msgT=3.2f;}
static void npc_spawn(int i,int respawn){
  NPC *n=&WD.npc[i];float kx=n->x,ky=n->y;
  memset(n,0,sizeof *n);
  if(i==0){n->merchant=1;n->x=n->home=SHOP_X+90;n->y=n->homey=SHOP_Y+70;n->breed=5;n->lvl=1;n->name=0;n->face=-1;n->pers=3;return;}
  if(i==13){n->boss=1;n->x=n->home=BOSS_X;n->y=n->homey=BOSS_Y;n->breed=2;n->lvl=16;n->name=13;n->face=-1;n->pers=1;return;}
  n->home=n->x=NPCP[i-1][0];n->homey=n->y=NPCP[i-1][1];if(respawn){n->x=kx;n->y=ky;}
  n->lvl=i;
  n->breed=irand(NBREEDS);n->name=1+((i-1)%12);n->pers=irand(3);n->face=irand(2)?1:-1;n->wait=rnd(.5f,3);
}
static void world_defaults(void){
  memset(&WD,0,sizeof WD);WD.init=1;WD.coins=50;for(int i=0;i<NRING;i++){WD.ring[i].lvl=1;WD.ring[i].fighter=-1;WD.ring[i].spar=-1;}
}
static void world_save(FILE *fp){
  if(!WD.init)return;
  fprintf(fp,"W %d %d %d %d %d %d\n",WD.coins,WD.earned,WD.till,WD.fights,WD.bossDown,WD.nrost);
  for(int i=0;i<NPERKS;i++)fprintf(fp,"%d ",WD.perks[i]);fprintf(fp,"\n");
  for(int i=0;i<NRING;i++)fprintf(fp,"%d %d %d ",WD.ring[i].built,WD.ring[i].lvl,WD.ring[i].fighter);fprintf(fp,"\n");
  for(int i=0;i<WD.nrost;i++)fprintf(fp,"%d %d %d\n",WD.rost[i].breed,WD.rost[i].lvl,WD.rost[i].xp);
}
static void world_load(FILE *fp){
  char tag[4];int a,b,c,d,e,n;
  if(fscanf(fp," %3s %d %d %d %d %d %d",tag,&a,&b,&c,&d,&e,&n)!=7||tag[0]!='W')return;
  world_defaults();
  WD.coins=a<0?0:a;WD.earned=b;WD.till=c<0?0:c;WD.fights=d;WD.bossDown=e;WD.nrost=n<0?0:(n>MAXROST?MAXROST:n);
  for(int i=0;i<NPERKS;i++){int v=0;if(fscanf(fp,"%d",&v)!=1)break;WD.perks[i]=v<0?0:(v>PERKS[i].max?PERKS[i].max:v);}
  for(int i=0;i<NRING;i++){int bu=0,lv=1,fi=-1;if(fscanf(fp,"%d %d %d",&bu,&lv,&fi)!=3)break;WD.ring[i].built=bu!=0;WD.ring[i].lvl=lv<1?1:(lv>3?3:lv);WD.ring[i].fighter=(fi>=-1&&fi<WD.nrost)?fi:-1;}
  for(int i=0;i<WD.nrost;i++){int br=0,lv=1,xp=0;if(fscanf(fp,"%d %d %d",&br,&lv,&xp)!=3){WD.nrost=i;break;}
    WD.rost[i].breed=(br>=0&&br<NBREEDS)?br:0;WD.rost[i].lvl=lv<1?1:(lv>12?12:lv);WD.rost[i].xp=xp<0?0:xp;}
}
static void world_start(void){
  if(!WD.init)world_defaults();
  WD.active=1;WD.wm=WM_WALK;WD.x=HQ_X;WD.y=HQ_Y+110;WD.vx=WD.vy=0;WD.face=1;WD.msgT=0;WD.saveT=0;WD.clock=480;WD.day=1;
  for(int i=0;i<NNPC;i++)npc_spawn(i,0);
  if(WD.bossDown)WD.npc[13].state=1;
  screen=SC_WORLD;
}
static int ring_cap(void){int s=1;for(int i=0;i<NRING;i++)if(WD.ring[i].built)s+=WD.ring[i].lvl;return 300*s;}
static int fighter_free(int idx,int except_ring){for(int i=0;i<NRING;i++)if(i!=except_ring&&WD.ring[i].built&&WD.ring[i].fighter==idx)return 0;return 1;}
static void world_tick(float dt){
  if(!WD.active)return;
  WD.t+=dt;if(WD.msgT>0)WD.msgT-=dt;
  WD.clock+=dt*1.6667f;if(WD.clock>=1440){WD.clock-=1440;WD.day++;}
  for(int i=0;i<NRING;i++){
    if(WD.ring[i].popT>0)WD.ring[i].popT-=dt;
    if(!WD.ring[i].built||WD.ring[i].fighter<0)continue;
    float period=14.f/(1+.25f*(WD.ring[i].lvl-1));
    WD.ring[i].prog+=dt;
    if(WD.ring[i].prog>=period){
      WD.ring[i].prog=0;Chick *c=&WD.rost[WD.ring[i].fighter];
      int inc=(10+6*c->lvl)*WD.ring[i].lvl;int cap=ring_cap();
      if(WD.till+inc>cap)inc=cap-WD.till;if(inc<0)inc=0;
      WD.till+=inc;WD.ring[i].popV=inc;WD.ring[i].popT=1.6f;
      WD.ring[i].spar=irand(NBREEDS);
      c->xp++;if(c->xp>=3+c->lvl*2&&c->lvl<12){c->lvl++;c->xp=0;}
    }
  }
  WD.saveT+=dt;if(WD.saveT>45){WD.saveT=0;save_game();}
}
static void open_dialog(int ni){
  NPC *n=&WD.npc[ni];WD.cur=ni;WD.wm=WM_DIALOG;WD.dsel=0;n->face=WD.x>n->x?1:-1;
  if(n->boss&&WD.bossDown)snprintf(WD.line,sizeof WD.line,"Cocó... você venceu o Galo Supremo! Agora o mundo todo é seu, campeã! Campeão!");
  else if(n->boss)snprintf(WD.line,sizeof WD.line,irand(2)?"Cocoricó! Você ousa entrar na minha arena?":"Poucos chegaram até aqui. Nenhum saiu de pé!");
  else if(n->merchant)snprintf(WD.line,sizeof WD.line,"%s",LSHOP[irand(3)]);
  else if(n->state==1)snprintf(WD.line,sizeof WD.line,"%s",LBEAT[irand(2)]);
  else snprintf(WD.line,sizeof WD.line,"%s",LN[n->pers][irand(5)]);
  WD.nopt=0;
  if(n->merchant){WD.opt[WD.nopt++]=O_SHOP;WD.opt[WD.nopt++]=O_TALK;WD.opt[WD.nopt++]=O_LEAVE;}
  else if(n->boss&&WD.bossDown){WD.opt[WD.nopt++]=O_LEAVE;}
  else if(n->state==1){WD.opt[WD.nopt++]=O_RECRUIT;WD.opt[WD.nopt++]=O_LEAVE;}
  else{WD.opt[WD.nopt++]=O_TALK;WD.opt[WD.nopt++]=O_FIGHT;WD.opt[WD.nopt++]=O_LEAVE;}
}
static void start_world_duel(int ni){
  NPC *n=&WD.npc[ni];int k=n->lvl-1,boss=n->boss;
  memset(&G,0,sizeof G);G.mode=M_WORLD;G.round=1;G.stage=n->lvl;G.boss=boss;
  int ep[NPERKS];memset(ep,0,sizeof ep);
  int pts=k/2+(boss?3:0);
  for(int i=0;i<pts;i++){int cand[NPERKS],nc=0;for(int j=0;j<NPERKS;j++)if(ep[j]<PERKS[j].max&&(j!=13||n->lvl>=8))cand[nc++]=j;if(!nc)break;ep[cand[irand(nc)]]++;}
  float hpm=1+.12f*k,pwm=1+.045f*k,spm=fminf(1.35f,1+.015f*k),vs=boss?1.15f:1;
  if(boss){hpm*=1.4f;pwm*=1.1f;}
  f_init(&G.f[1],&BREEDS[n->breed],1,0,ep,hpm,pwm,spm,vs,0);G.f[1].agB=clampf(k*.012f,0,.2f);
  f_init(&G.f[0],&BREEDS[menu.p1],0,1,WD.perks,1,1,1,1,0);
  G.diff=n->lvl<=2?0:n->lvl<=7?1:2;
  snprintf(G.name1,sizeof G.name1,"VOCÊ");snprintf(G.name2,sizeof G.name2,"%s",boss?"CHEFÃO":"CPU");
  new_round();screen=SC_GAME;
}
static void world_duel_result(int winner){
  NPC *n=&WD.npc[WD.cur];
  if(winner<0){new_round();return;}
  screen=SC_WORLD;
  if(winner==0){
    int rew=n->boss?3000:30+18*n->lvl;WD.coins+=rew;WD.earned+=rew;WD.fights++;
    char m[96];snprintf(m,sizeof m,"Vitória! +%d moedas",rew);wmsg(m);
    if(n->boss){WD.bossDown=1;}
    n->state=1;n->respawn=n->boss?0:70;
    open_dialog(WD.cur);
    save_game();
  }else{
    int lost=WD.coins/10;WD.coins-=lost;WD.x=HQ_X;WD.y=HQ_Y+110;WD.wm=WM_WALK;
    char m[96];snprintf(m,sizeof m,"Você desmaiou e perdeu %d moedas. Acordou no galinheiro.",lost);wmsg(m);
    save_game();
  }
}
static int near_target(void){
  float best=125;int t=-1;
  {float dx=WD.x-HQ_X,dy=WD.y-(HQ_Y+50),d=sqrtf(dx*dx+dy*dy);if(d<115){best=d;t=100;}}
  for(int i=0;i<NNPC;i++){NPC *n=&WD.npc[i];if(n->state==2)continue;float dx=WD.x-n->x,dy=WD.y-n->y,d=sqrtf(dx*dx+dy*dy);if(d<best){best=d;t=i;}}
  return t;
}
static void world_step(const Input *in,unsigned pr,float dt){
  world_tick(dt);
  for(int i=0;i<NNPC;i++){NPC *n=&WD.npc[i];
    if(n->state==1&&n->respawn>0&&(n->respawn-=dt)<=0&&!(WD.wm==WM_DIALOG&&WD.cur==i))npc_spawn(i,1);
    if(n->state==2){n->respawn-=dt;if(n->respawn<-3)npc_spawn(i,0);continue;}
    if(n->state||n->merchant||n->boss)continue;
    n->t+=dt;n->wait-=dt;
    if(n->wait<=0){int k=irand(9);n->dx=k%3-1.f;n->dy=k/3-1.f;float l=sqrtf(n->dx*n->dx+n->dy*n->dy);if(l>0){n->dx/=l;n->dy/=l;}n->dir=l>0;n->wait=rnd(1,3.5f);}
    if(WD.wm==WM_DIALOG&&WD.cur==i){n->dx=n->dy=0;n->dir=0;}
    if(n->dx||n->dy){float nx=n->x+n->dx*45*dt,ny=n->y+n->dy*45*dt;
      if(fabsf(nx-n->home)<=130&&fabsf(ny-n->homey)<=130&&!blocked(nx,ny,14)){n->x=nx;n->y=ny;}else{n->dx=n->dy=0;n->dir=0;}
      if(n->dx)n->face=n->dx>0?1:-1;}
  }
  if(WD.wm==WM_WALK){
    float ax=0,ay=0;if(in->buttons&B_LEFT)ax-=1;if(in->buttons&B_RIGHT)ax+=1;if(in->buttons&B_UP)ay-=1;if(in->buttons&B_DOWN)ay+=1;
    if(in->lx<-.3f||in->lx>.3f)ax=in->lx;if(in->ly<-.3f||in->ly>.3f)ay=in->ly;
    {float l=sqrtf(ax*ax+ay*ay);if(l>1){ax/=l;ay/=l;}}
    float spd=300;WD.vx+=(ax*spd-WD.vx)*fminf(1,dt*12);WD.vy+=(ay*spd-WD.vy)*fminf(1,dt*12);
    {float nx=WD.x+WD.vx*dt;if(!blocked(nx,WD.y,14))WD.x=nx;else WD.vx=0;}
    {float ny=WD.y+WD.vy*dt;if(!blocked(WD.x,ny,14))WD.y=ny;else WD.vy=0;}
    if(ax)WD.face=ax>0?1:-1;
    if(pr&B_OPTIONS){save_game();screen=SC_MENU;return;}
    if(pr&B_CROSS){int t=near_target();
      if(t==100){WD.wm=WM_COOP;WD.coopSel=0;}
      else if(t>=0)open_dialog(t);}
  }else if(WD.wm==WM_DIALOG){
    NPC *n=&WD.npc[WD.cur];
    if((pr&B_LEFT)&&WD.dsel>0)WD.dsel--;
    if((pr&B_RIGHT)&&WD.dsel<WD.nopt-1)WD.dsel++;
    if(pr&B_CIRCLE){WD.wm=WM_WALK;}
    else if(pr&B_CROSS){
      int o=WD.opt[WD.dsel];
      if(o==O_TALK){int pe=n->merchant?3:n->pers;snprintf(WD.line,sizeof WD.line,"%s",n->merchant?LSHOP[irand(3)]:LN[pe][irand(5)]);}
      else if(o==O_FIGHT)start_world_duel(WD.cur);
      else if(o==O_LEAVE)WD.wm=WM_WALK;
      else if(o==O_SHOP){WD.wm=WM_SHOP;WD.shopSel=0;}
      else if(o==O_RECRUIT){
        int cost=50+40*n->lvl;
        if(WD.nrost>=MAXROST)snprintf(WD.line,sizeof WD.line,"Seu galinheiro já está lotado!");
        else if(WD.coins<cost){snprintf(WD.line,sizeof WD.line,"Preciso de %d moedas para me mudar. Volte quando tiver!",cost);}
        else if(n->boss)snprintf(WD.line,sizeof WD.line,"O Galo Supremo não se muda por dinheiro nenhum!");
        else{WD.coins-=cost;Chick *c=&WD.rost[WD.nrost++];c->breed=n->breed;c->lvl=n->lvl>8?8:n->lvl;c->xp=0;
          char m[96];snprintf(m,sizeof m,"%s agora trabalha no seu galinheiro!",BREEDS[n->breed].name);wmsg(m);
          n->state=2;n->respawn=0;WD.wm=WM_WALK;save_game();}
      }
    }
  }else if(WD.wm==WM_SHOP){
    if((pr&B_DOWN)&&WD.shopSel<NPERKS-1)WD.shopSel++;
    if((pr&B_UP)&&WD.shopSel>0)WD.shopSel--;
    if(pr&B_CIRCLE){WD.wm=WM_DIALOG;save_game();}
    if(pr&B_CROSS){int i=WD.shopSel;
      if(WD.perks[i]>=PERKS[i].max)wmsg("Esse poder já está no máximo!");
      else if(WD.coins<perk_price(i))wmsg("Moedas insuficientes.");
      else{WD.coins-=perk_price(i);WD.perks[i]++;wmsg("Poder comprado!");}
    }
  }else if(WD.wm==WM_COOP){
    int r=WD.coopSel;
    if((pr&B_DOWN)&&r<5)WD.coopSel++;
    if((pr&B_UP)&&r>0)WD.coopSel--;
    r=WD.coopSel;
    if(pr&B_CIRCLE){WD.wm=WM_WALK;save_game();}
    if(r>=1&&r<=4){int ri=r-1;
      if(WD.ring[ri].built){
        int d=((pr&B_RIGHT)?1:0)-((pr&B_LEFT)?1:0);
        if(d){int cur=WD.ring[ri].fighter;
          for(int tries=0;tries<=WD.nrost+1;tries++){cur+=d;if(cur>=WD.nrost)cur=-1;if(cur<-1)cur=WD.nrost-1;
            if(cur==-1||fighter_free(cur,ri))break;}
          WD.ring[ri].fighter=cur;WD.ring[ri].prog=0;}
      }
      if(pr&B_CROSS){
        if(!WD.ring[ri].built){
          if(ri>0&&!WD.ring[ri-1].built)wmsg("Construa o ringue anterior primeiro.");
          else if(WD.coins<RING_COST[ri])wmsg("Moedas insuficientes.");
          else{WD.coins-=RING_COST[ri];WD.ring[ri].built=1;WD.ring[ri].lvl=1;wmsg("Ringue construído! Contrate uma galinha para lutar nele.");}
        }else if(WD.ring[ri].lvl<3){int c=STAND_COST[WD.ring[ri].lvl];
          if(WD.coins<c)wmsg("Moedas insuficientes.");else{WD.coins-=c;WD.ring[ri].lvl++;wmsg("Arquibancada melhorada!");}
        }else wmsg("Esse ringue já está no máximo.");
      }
    }
    if((pr&B_CROSS)&&r==0){if(WD.till>0){char m[64];snprintf(m,sizeof m,"Você coletou %d moedas!",WD.till);WD.coins+=WD.till;WD.earned+=WD.till;WD.till=0;wmsg(m);}else wmsg("O cofre está vazio.");}
    if((pr&B_CROSS)&&r==5){WD.wm=WM_WALK;save_game();}
  }
}

/* ---- world drawing (top-down, y-sorted) */
static float camx=0,camy=0;
static const uint32_t ZG[5]={0x7fae55,0x8cbf5a,0x9ac97a,0x4f7d45,0x6a6258};
static const float ZCX[5]={900,2250,3250,1900,3300},ZCY[5]={1900,1850,2150,700,450};
static uint32_t grass_col(float x,float y){
  float w[5],tot=0,r=0,g=0,b=0;
  for(int k=0;k<5;k++){float dx=x-ZCX[k],dy=y-ZCY[k],d2=dx*dx+dy*dy+4e4f;w[k]=1.f/(d2*d2)*1e12f;tot+=w[k];}
  for(int k=0;k<5;k++){float q=w[k]/tot;r+=q*(ZG[k]>>16&255);g+=q*(ZG[k]>>8&255);b+=q*(ZG[k]&255);}
  return(uint32_t)(((int)r<<16)|((int)g<<8)|(int)b);
}
static uint32_t shade(uint32_t c,int d){
  int r=(int)(c>>16&255)+d,g=(int)(c>>8&255)+d,b=(int)(c&255)+d;
  r=r<0?0:r>255?255:r;g=g<0?0:g>255?255:g;b=b<0?0:b>255?255:b;return(uint32_t)(r<<16|g<<8|b);
}
static void draw_barn(float sx){
  gx_fillrect(sx-120,430,240,165,0xaa342c,1);{float r[6]={sx-140,430,sx,330,sx+140,430};gx_poly(r,3,0x82261f,0);}
  gx_fillrect(sx-35,500,70,95,0xf0e8d7,1);gx_line(sx-35,500,sx+35,595,5,0xaa342c);gx_line(sx+35,500,sx-35,595,5,0xaa342c);
  gx_rrect(sx-92,462,184,30,6,0xf3e2b0,3,0x5a3a1e);gx_text("ESCRITÓRIO",sx,477,20,0x5a3a1e,0,0,0);
}
static void draw_shop(float sx){
  gx_fillrect(sx-110,500,220,95,0x8a5a32,1);gx_fillrect(sx-120,490,240,16,0xa8743c,1);
  gx_fillrect(sx-105,400,12,100,0x6a4424,1);gx_fillrect(sx+93,400,12,100,0x6a4424,1);
  {float aw[8]={sx-130,400,sx+130,400,sx+110,440,sx-110,440};gx_poly(aw,4,0xe8e0d0,3);}
  for(int k=0;k<6;k++){float x=sx-130+k*43.3f;if(k%2==0){float q[8]={x,400,x+43.3f,400,x+38,440,x+5,440};gx_poly(q,4,0xd23c3c,0);}}
  gx_rrect(sx-60,360,120,34,8,0xf3e2b0,3,0x5a3a1e);gx_text("LOJA",sx,377,26,0x5a3a1e,0,0,0);
  for(int k=0;k<4;k++){gx_ellipse(sx-70+k*30,484,12,10,0,0xf2c53a,2);}
}
static void draw_house(float sx,int v){
  static const uint32_t RF[3]={0x3a6aa8,0x8a4a8a,0xb86a2a},WL[3]={0xefe2c4,0xe8d4d4,0xd8e8d0};
  gx_fillrect(sx-85,490,170,105,WL[v],1);{float r[6]={sx-108,490,sx,408,sx+108,490};gx_poly(r,3,RF[v],2);}
  gx_fillrect(sx+50,420,18,44,0x7a4a3a,1);
  gx_fillrect(sx-18,535,36,60,0x5a3a1e,1);gx_ellipse(sx+10,566,3,3,0,0xf2c53a,0);
  gx_rrect(sx-72,515,34,32,4,0xbfe6ff,3,0x5a3a1e);gx_rrect(sx+38,515,34,32,4,0xbfe6ff,3,0x5a3a1e);
}
static void draw_gate(float bx){
  gx_fillrect(bx-220,330,40,270,0x3a2a3a,1);gx_fillrect(bx+180,330,40,270,0x3a2a3a,1);
  gx_rrect(bx-220,320,440,60,10,0x5a2a4a,4,0xffc94a);gx_text("ARENA DO CHEFÃO",bx,350,30,0xffe45a,0x2a1424,6,0);
}
static void draw_ring_back(int i,float sx){
  float cx=sx;
  gx_ellipse(cx,606,150,24,0,0xd9c9a0,3);
  if(!WD.ring[i].built){
    gx_rrect(cx-90,500,180,44,8,0xf3e2b0,3,0x5a3a1e);
    char b[40];snprintf(b,sizeof b,"RINGUE %d · %d",i+1,RING_COST[i]);gx_text(b,cx,522,20,0x5a3a1e,0,0,0);
    gx_fillrect(cx-4,544,8,58,0x6a4424,1);return;
  }
  int lv=WD.ring[i].lvl;
  static const uint32_t AC[6]={0xe05a5a,0x5aa0e0,0xe0c85a,0x78c878,0xc878c8,0xe09050};
  for(int r=0;r<lv;r++)for(int k=0;k<9;k++){float x=cx-125+k*31.f+(r&1)*10,y=548-r*30;gx_ellipse(x,y,12,12,0,AC[(k+r*2+i)%6],2);gx_ellipse(x+3,y-3,2.5f,2.5f,0,0x1e1414,0);}
  gx_fillrect(cx-135,566,270,10,0x8a5a32,1);
  gx_fillrect(cx-130,520,8,86,0xc83232,1);gx_fillrect(cx+122,520,8,86,0xc83232,1);
  gx_line(cx-130,540,cx+130,540,4,0xfaf5eb);gx_line(cx-130,562,cx+130,562,4,0xd23c3c);
}
static void draw_ring_front(int i,float sx){
  if(!WD.ring[i].built)return;
  float cx=sx;
  gx_fillrect(cx-142,520,8,96,0xc83232,1);gx_fillrect(cx+134,520,8,96,0xc83232,1);
  gx_line(cx-138,582,cx+138,582,4,0xfaf5eb);gx_line(cx-138,600,cx+138,600,4,0xd23c3c);
  if(WD.ring[i].popT>0&&WD.ring[i].popV>0){float u=1-WD.ring[i].popT/1.6f;char b[16];snprintf(b,sizeof b,"+%d",WD.ring[i].popV);gx_alpha(c01(2-u*2));gx_text(b,cx,500-u*50,28,0xffe45a,0x3a1f4a,6,0);gx_alpha(1);}
}
static void draw_ring_birds(int i,float sx){
  if(!WD.ring[i].built)return;
  int fi=WD.ring[i].fighter;
  if(fi<0){gx_text("VAGO",sx,470,22,0xffffff,0x3a1f4a,5,0);return;}
  const Chick *c=&WD.rost[fi];const Breed *a=&BREEDS[c->breed];
  int sp=WD.ring[i].spar;if(sp<0||sp==c->breed)sp=(c->breed+1+i)%NBREEDS;const Breed *b=&BREEDS[sp];
  float t=WD.t*1.6f+i*1.3f;float ca=sinf(t*3),cb=sinf(t*3+3.1f);
  Pose pa={0},pb={0};pa.eye=pb.eye=EYE_ANGRY;pa.flap=.2f;pb.flap=.2f;
  pa.peck=ca>0?.9f*ca:0;pb.peck=cb>0?.9f*cb:0;pa.mouth=pa.peck>.4f;pb.mouth=pb.peck>.4f;
  float sa=a->sc*.38f,sb=b->sc*.38f;
  draw_bird(b,sx+42,606,1,0,1,&pb,sb);
  draw_bird(a,sx-42,606,0,0,1,&pa,sa);
  char nb[40];snprintf(nb,sizeof nb,"%s · Nv %d",a->name,c->lvl);gx_text(nb,sx,455,18,0xffffff,0x3a1f4a,4,0);
}
static void draw_npc_at(const NPC *n,int idx,float sx,float sy){
  if(n->state==2)return;
  const Breed *br=&BREEDS[n->breed];float s=br->sc*(n->boss?.4f:.27f);
  Pose p={0};p.phase=n->x/24+n->y/24;p.walk=(n->state==0&&n->dir!=0)?.8f:0;p.flap=.05f;p.peck=.06f*sinf(WD.t*5+idx);p.eye=EYE_NORMAL;
  if(n->state==1){p.eye=EYE_DIZZY;p.peck=.4f;p.flap=0;}
  if(n->boss&&!WD.bossDown)p.eye=EYE_ANGRY;
  if(n->merchant||(WD.wm==WM_DIALOG&&WD.cur==idx))p.mouth=.4f+.4f*sinf(WD.t*12)>.4f?1.f:0.f;
  gx_origin(0,sy-GY);gx_identity();
  gx_alpha(.3f);gx_ellipse(sx,GY+2,br->hw*s*1.3f,10,0,0x28140a,0);gx_alpha(1);
  draw_bird(br,sx,GY,n->face<0,0,1,&p,s);
  char lb[64];if(n->merchant)snprintf(lb,sizeof lb,"%s · Loja",NAMES[n->name]);else snprintf(lb,sizeof lb,"%s · Nv %d",NAMES[n->name],n->lvl);
  float ly=GY-s*480-8;float w=gx_text_w(lb,20)+22;
  uint32_t col=0xffffff;
  if(!n->merchant){int r=ref_power();col=n->state==1?0xbfe6ff:(n->lvl<=r+1?0x9bff9b:n->lvl<=r+3?0xffe45a:0xff9a8a);}
  gx_rrect(sx-w/2,ly-14,w,28,10,0x1e1426,0,0);gx_text(lb,sx,ly,20,col,0,0,0);
  gx_origin(0,0);gx_identity();
}
static void draw_player_at(float sx,float sy){
  const Breed *br=&BREEDS[menu.p1];Pose p={0};
  float sp=sqrtf(WD.vx*WD.vx+WD.vy*WD.vy);
  p.phase=(WD.x+WD.y)/24;p.walk=c01(sp/240);p.flap=.05f+.1f*p.walk;p.peck=.06f*sinf(WD.t*5);p.eye=EYE_NORMAL;
  float s=br->sc*.27f;
  gx_origin(0,sy-GY);gx_identity();
  gx_alpha(.3f);gx_ellipse(sx,GY+2,br->hw*s*1.3f,10,0,0x28140a,0);gx_alpha(1);
  draw_bird(br,sx,GY,WD.face<0,0,1,&p,s);
  gx_rrect(sx-34,GY-s*480-22,68,26,10,0x4a3260,2,0xffc94a);gx_text("VOCÊ",sx,GY-s*480-9,18,0xffffff,0,0,0);
  gx_origin(0,0);gx_identity();
}
static void draw_tree(float sx,float sy,float s,int zone){
  uint32_t dk=zone==3?0x2f5a30:0x4f8f45,md=zone==3?0x3a6a38:0x5a9f4f,lt=zone==3?0x4a8048:0x6cb25c;
  gx_alpha(.28f);gx_ellipse(sx,sy+4,44*s,12*s,0,0x20300f,0);gx_alpha(1);
  gx_fillrect(sx-8*s,sy-72*s,16*s,72*s,0x5a3a22,1);
  gx_ellipse(sx,sy-98*s,54*s,48*s,0,dk,0);
  gx_ellipse(sx-28*s,sy-72*s,36*s,30*s,0,md,0);gx_ellipse(sx+30*s,sy-74*s,34*s,28*s,0,md,0);
  gx_ellipse(sx-10*s,sy-112*s,26*s,18*s,0,lt,0);
}
typedef struct{float y,x,s;int kind,id;}DI;
static int di_cmp(const void *a,const void *b){float d=((const DI*)a)->y-((const DI*)b)->y;return d<0?-1:d>0?1:0;}
static void draw_ground(void){
  int tx0=(int)floorf(camx/64),tx1=(int)floorf((camx+1279)/64),ty0=(int)floorf(camy/64),ty1=(int)floorf((camy+719)/64);
  for(int ty=ty0;ty<=ty1;ty++)for(int tx=tx0;tx<=tx1;tx++){
    uint32_t h=hsh((uint32_t)(tx*2654435761u)^(uint32_t)(ty*40503u)),col;int tt=tile_type(tx,ty);float wx=tx*64.f+32,wy=ty*64.f+32;
    int jit=(int)(h%9)-4;
    switch(tt){
      case T_WATER:col=((tx+ty+(int)(WD.t*1.4f))%5==0)?0x66b9f0:0x4aa8e8;break;
      case T_SAND:col=shade(0xe5d49a,jit);break;
      case T_YARD:col=shade(0xc49660,jit);break;
      case T_STONE:col=shade(((tx+ty)&1)?0x8a7a78:0x7e6f6d,jit);break;
      case T_PATH:col=shade(mixc(grass_col(wx,wy),0xd2b07a,.85f),jit);break;
      default:col=shade(grass_col(wx,wy),jit+(((tx^ty)&1)?3:-3));
    }
    float sx=tx*64.f-camx,sy=ty*64.f-camy;
    gx_fillrect(sx,sy,65,65,col,1);
    if(tt==T_GRASS){
      if(h%11==0){for(int f=0;f<3;f++){float fx=sx+14+(h>>(4+f*3)&31)+f*8,fy=sy+14+(h>>(7+f*3)&31);gx_line(fx,fy+7,fx,fy,2,0x3f7a40);gx_ellipse(fx,fy-2,4,4,0,((h>>f)&1)?0xff7ab0:0xffe45a,0);}}
      else if(h%7==1){float fx=sx+10+(h>>8&31),fy=sy+34+(h>>13&15);for(int k=0;k<3;k++)gx_line(fx+k*5,fy,fx+k*5+2,fy-9,2,shade(col,-26));}
      else if(h%29==3){gx_ellipse(sx+30,sy+40,13,8,0,0x9a9aa2,2);}
    }else if(tt==T_YARD&&h%9==0){gx_line(sx+12,sy+20,sx+30,sy+16,2,0xd8b878);gx_line(sx+34,sy+46,sx+50,sy+42,2,0xd8b878);}
    else if(tt==T_SAND&&h%8==0){gx_ellipse(sx+30,sy+30,5,3,0,0xf3e8bd,0);}
  }
}
static void draw_night(void){
  float h=WD.clock/60.f,a;
  if(h<5||h>=21)a=.55f;else if(h<7.5f)a=.55f*(7.5f-h)/2.5f;else if(h<18)a=0;else a=.55f*(h-18)/3.f;
  if(a>.01f)gx_fillrect(0,0,LW,LH,0x0b1038,a);
  if(h>=17&&h<19.5f){float u=1-fabsf(h-18.2f)/1.3f;if(u>0)gx_fillrect(0,0,LW,LH,0xff8a3a,.14f*u);}
}
static void draw_minimap(void){
  float k=240.f/WORLD_W,mx=1016,my=534;
  gx_rrect(mx-6,my-6,252,172,10,0x1e1426,2,0x8fd3ff);
  gx_fillrect(mx,my,240,160,0x7fae55,1);
  gx_fillrect(mx,my,WORLD_W*k,1200*k,0x4f7d45,1);
  gx_fillrect(mx+2750*k,my,(WORLD_W-2750)*k,950*k,0x6a6258,1);
  gx_fillrect(mx+1750*k,my+1200*k,950*k,(WORLD_H-1200)*k,0x8cbf5a,1);
  gx_fillrect(mx+220*k,my+1430*k,1560*k,650*k,0xc49660,1);
  gx_ellipse(mx+3250*k,my+2180*k,520*k,240*k,0,0x4aa8e8,0);
  for(int i=0;i<NPATH;i++)gx_line(mx+PATHS[i][0]*k,my+PATHS[i][1]*k,mx+PATHS[i][2]*k,my+PATHS[i][3]*k,2,0xd2b07a);
  gx_fillrect(mx+HQ_X*k-3,my+HQ_Y*k-3,7,7,0xc83232,1);
  gx_fillrect(mx+SHOP_X*k-3,my+SHOP_Y*k-3,7,7,0xffd23a,1);
  gx_star(mx+BOSS_X*k,my+BOSS_Y*k,7,5,0,0xb050e0,0x2a1424);
  if(((int)(WD.t*3))&1)gx_ellipse(mx+WD.x*k,my+WD.y*k,4,4,0,0xffffff,1.5f);else gx_ellipse(mx+WD.x*k,my+WD.y*k,4,4,0,0xffe45a,1.5f);
}
static void draw_world_screen(void){
  gx_origin(0,0);gx_identity();
  camx=floorf(clampf(WD.x-640,0,WORLD_W-1280));camy=floorf(clampf(WD.y-380,0,WORLD_H-720));
  draw_ground();
  /* y-sorted scene */
  static DI di[400];int nd=0;
  {int cx0=(int)floorf((camx-80)/128.f),cx1=(int)floorf((camx+1280+80)/128.f),cy0=(int)floorf(camy/128.f),cy1=(int)floorf((camy+720+190)/128.f);
   for(int cy=cy0;cy<=cy1;cy++)for(int cx=cx0;cx<=cx1&&nd<380;cx++){float x,y,s;int k;if(tree_get(cx,cy,&x,&y,&s,&k)){di[nd].y=y;di[nd].x=x;di[nd].s=s;di[nd].kind=6;di[nd].id=k;nd++;}}}
  di[nd].y=HQ_Y;di[nd].x=HQ_X;di[nd].kind=0;di[nd++].id=0;
  for(int i=0;i<NRING;i++){di[nd].y=RING_Y;di[nd].x=RING_X[i];di[nd].kind=1;di[nd++].id=i;}
  di[nd].y=SHOP_Y;di[nd].x=SHOP_X;di[nd].kind=2;di[nd++].id=0;
  for(int i=0;i<3;i++){di[nd].y=HOUSE[i][1];di[nd].x=HOUSE[i][0];di[nd].kind=3;di[nd++].id=i;}
  di[nd].y=BOSS_Y+10;di[nd].x=BOSS_X;di[nd].kind=7;di[nd++].id=0;
  for(int i=0;i<NNPC;i++)if(WD.npc[i].state!=2){di[nd].y=WD.npc[i].y;di[nd].x=WD.npc[i].x;di[nd].kind=4;di[nd++].id=i;}
  di[nd].y=WD.y;di[nd].x=WD.x;di[nd].kind=5;di[nd++].id=0;
  qsort(di,nd,sizeof(DI),di_cmp);
  for(int i=0;i<nd;i++){
    float sx=di[i].x-camx,sy=di[i].y-camy;
    if(sx<-420||sx>1700||sy<-60||sy>980)continue;
    switch(di[i].kind){
      case 6:draw_tree(sx,sy,di[i].s,di[i].id);break;
      case 0:gx_origin(0,sy-595);gx_identity();draw_barn(sx);gx_origin(0,0);gx_identity();break;
      case 1:gx_origin(0,sy-606);gx_identity();draw_ring_back(di[i].id,sx);draw_ring_birds(di[i].id,sx);draw_ring_front(di[i].id,sx);gx_origin(0,0);gx_identity();break;
      case 2:gx_origin(0,sy-595);gx_identity();draw_shop(sx);gx_origin(0,0);gx_identity();break;
      case 3:gx_origin(0,sy-595);gx_identity();draw_house(sx,di[i].id);gx_origin(0,0);gx_identity();break;
      case 7:gx_origin(0,sy-600);gx_identity();draw_gate(sx);gx_origin(0,0);gx_identity();break;
      case 4:draw_npc_at(&WD.npc[di[i].id],di[i].id,sx,sy);break;
      case 5:draw_player_at(sx,sy);break;
    }
  }
  draw_night();
  /* HUD */
  char b[96];
  gx_rrect(24,20,300,50,14,0x1e1426,2,0xffc94a);gx_ellipse(52,45,14,14,0,0xffd23a,3);snprintf(b,sizeof b,"%d",WD.coins);gx_text(b,76,45,30,0xffffff,0,0,1);
  if(WD.till>0){snprintf(b,sizeof b,"Cofre: %d",WD.till);gx_text(b,336,45,22,0xffe9a8,0x1e1426,5,1);}
  gx_rrect(900,20,356,50,14,0x1e1426,2,0x8fd3ff);gx_text(fame_title(),1078,45,22,0xffffff,0,0,0);
  {int hh=(int)(WD.clock/60)%24,mm=((int)WD.clock%60)/10*10;snprintf(b,sizeof b,"Dia %d · %02d:%02d",WD.day,hh,mm);
   gx_rrect(24,80,190,38,12,0x1e1426,2,0x8fd3ff);gx_text(b,119,99,22,0xffffff,0,0,0);}
  gx_text(ZN[zone_of(WD.x,WD.y)],640,48,24,0xffffff,0x1e1426,5,0);
  if(WD.wm==WM_WALK)draw_minimap();
  if(WD.msgT>0){gx_alpha(c01(WD.msgT*2));gx_rrect(240,150,800,46,14,0x1e1426,2,0xffe45a);gx_text(WD.msg,640,173,24,0xffe9a8,0,0,0);gx_alpha(1);}
  if(WD.wm==WM_WALK){
    int t=near_target();
    if(t>=0){const char *tx=t==100?"X: entrar no escritório":WD.npc[t].merchant?"X: falar com o vendedor":WD.npc[t].state==1?"X: conversar":"X: falar / desafiar";
      float w=gx_text_w(tx,22)+40;gx_rrect(640-w/2,640,w,40,12,0x1e1426,2,0xffffff);gx_text(tx,640,660,22,0xffffff,0,0,0);}
    else gx_text(music_on?"Direcional: andar · Triângulo: música (ligada) · Options: menu":"Direcional: andar · Triângulo: música (desligada) · Options: menu",500,700,20,0xffffff,0x1e1426,5,0);
  }
  /* dialog */
  if(WD.wm==WM_DIALOG){
    const NPC *n=&WD.npc[WD.cur];
    gx_rrect(60,130,1160,250,22,0x2b1f33,4,0xffc94a);
    char nm[64];snprintf(nm,sizeof nm,"%s",NAMES[n->name]);gx_text(nm,92,168,32,0xffe45a,0,0,1);
    snprintf(nm,sizeof nm,"%s%s",BREEDS[n->breed].name,n->boss?" · Chefão":n->merchant?"":"");gx_text(nm,1190,168,20,0xcdb3c1,0,0,2);
    gx_text_wrap(WD.line,92,222,1090,28,36,0xffffff,1);
    float bx=92;
    for(int i=0;i<WD.nopt;i++){
      const char *lb=WD.opt[i]==O_TALK?"Conversar":WD.opt[i]==O_FIGHT?"Lutar":WD.opt[i]==O_LEAVE?"Sair":WD.opt[i]==O_SHOP?"Ver a loja":"Contratar";
      char ob[48];if(WD.opt[i]==O_RECRUIT)snprintf(ob,sizeof ob,"Contratar (%d)",50+40*n->lvl);else snprintf(ob,sizeof ob,"%s",lb);
      float w=gx_text_w(ob,26)+50;int sel=i==WD.dsel;
      gx_rrect(bx,318,w,48,14,sel?0x6a4a8a:0x3a2a44,sel?4:2,sel?0xffffff:0x8a7a98);gx_text(ob,bx+w/2,342,26,0xffffff,0,0,0);bx+=w+20;
    }
    gx_text("Esquerda/Direita: escolher · X: confirmar · Bolinha: sair",1190,700,18,0xffffff,0x1e1426,4,2);
  }
}
static void draw_shop_ui(void){
  draw_world_screen();dim(.78f);
  gx_rrect(110,40,1060,640,24,0x2b1f33,4,0xffc94a);
  bigtext("LOJA DO SEU MILHO",640,86,48,0xffe45a,0x3a1f4a);
  char b[96];gx_ellipse(990,86,14,14,0,0xffd23a,3);snprintf(b,sizeof b,"%d",WD.coins);gx_text(b,1014,86,30,0xffffff,0,0,1);
  int vis=6,top=WD.shopSel-vis/2;if(top<0)top=0;if(top>NPERKS-vis)top=NPERKS-vis;
  for(int r=0;r<vis;r++){
    int i=top+r;float y=130+r*84;int sel=i==WD.shopSel;const Perk *p=&PERKS[i];
    gx_rrect(140,y,1000,76,16,sel?0x4a3260:0x352640,sel?5:2,sel?0xffffff:RARCOL[p->rar]);
    char up[64];upper(p->name,up,sizeof up);gx_text(up,164,y+24,26,0xffffff,0,0,1);
    gx_text(RAR[p->rar],164+gx_text_w(up,26)+16,y+24,18,RARCOL[p->rar],0,0,1);
    gx_text(p->desc,164,y+54,19,0xe6dcf0,0,0,1);
    snprintf(b,sizeof b,"Nv %d/%d",WD.perks[i],p->max);gx_text(b,1116,y+22,20,0xcdb3c1,0,0,2);
    if(WD.perks[i]>=p->max)gx_text("MÁXIMO",1116,y+54,24,0xbfe6ff,0,0,2);
    else{snprintf(b,sizeof b,"%d moedas",perk_price(i));gx_text(b,1116,y+54,24,WD.coins>=perk_price(i)?0x9bff9b:0xff9a8a,0,0,2);}
  }
  if(top>0)gx_text("mais acima",1100,118,18,0xbfe6ff,0,0,2);
  if(top<NPERKS-vis)gx_text("mais abaixo",1100,646,18,0xbfe6ff,0,0,2);
  gx_text("Cima/Baixo: escolher    X: comprar    Bolinha: voltar",520,660,20,0xffffff,0,0,0);
  if(WD.msgT>0){gx_alpha(c01(WD.msgT*2));gx_rrect(340,590,600,44,14,0x1e1426,2,0xffe45a);gx_text(WD.msg,640,612,24,0xffe9a8,0,0,0);gx_alpha(1);}
}
static void draw_coop_ui(void){
  draw_world_screen();dim(.78f);
  gx_rrect(60,36,1160,650,24,0x2b1f33,4,0xffc94a);
  bigtext("ESCRITÓRIO DO GALINHEIRO",450,80,40,0xffe45a,0x3a1f4a);
  char b[128];
  snprintf(b,sizeof b,"%s · %d moedas",fame_title(),WD.coins);gx_text(b,100,126,22,0xbfe6ff,0,0,1);
  for(int r=0;r<6;r++){
    float y=150+r*76;int sel=r==WD.coopSel;
    gx_rrect(90,y,700,66,16,sel?0x4a3260:0x352640,sel?5:2,sel?0xffffff:0x6a5478);
    if(r==0){snprintf(b,sizeof b,"Cofre: %d / %d moedas",WD.till,ring_cap());gx_text(b,114,y+22,26,0xffffff,0,0,1);gx_text("X: coletar tudo",114,y+48,19,0xcdb3c1,0,0,1);}
    else if(r==5){gx_text("Voltar ao mundo",440,y+33,26,0xffffff,0,0,0);}
    else{int ri=r-1;
      if(!WD.ring[ri].built){snprintf(b,sizeof b,"Ringue %d · não construído",ri+1);gx_text(b,114,y+22,26,0xffffff,0,0,1);
        snprintf(b,sizeof b,"X: construir por %d moedas",RING_COST[ri]);gx_text(b,114,y+48,19,WD.coins>=RING_COST[ri]?0x9bff9b:0xff9a8a,0,0,1);}
      else{snprintf(b,sizeof b,"Ringue %d · arquibancada Nv %d",ri+1,WD.ring[ri].lvl);gx_text(b,114,y+22,24,0xffffff,0,0,1);
        int fi=WD.ring[ri].fighter;if(fi<0)snprintf(b,sizeof b,"< sem lutador >");else snprintf(b,sizeof b,"< %s Nv %d >",BREEDS[WD.rost[fi].breed].name,WD.rost[fi].lvl);
        gx_text(b,114,y+48,20,0xffe9a8,0,0,1);
        if(WD.ring[ri].lvl<3){snprintf(b,sizeof b,"X: melhorar (%d)",STAND_COST[WD.ring[ri].lvl]);gx_text(b,770,y+48,19,WD.coins>=STAND_COST[WD.ring[ri].lvl]?0x9bff9b:0xff9a8a,0,0,2);}
        else gx_text("arquibancada máxima",770,y+48,19,0xbfe6ff,0,0,2);
        if(fi>=0){const Chick *c=&WD.rost[fi];snprintf(b,sizeof b,"renda %d por luta",(10+6*c->lvl)*WD.ring[ri].lvl);gx_text(b,770,y+22,19,0xcdb3c1,0,0,2);}
      }}
  }
  gx_text("GALINHAS CONTRATADAS",1000,126,22,0xffc94a,0,0,0);
  if(!WD.nrost)gx_text_wrap("Vença galinhas no mundo e contrate-as pelo diálogo para elas lutarem nos seus ringues.",830,180,360,20,26,0xcdb3c1,1);
  for(int i=0;i<WD.nrost;i++){const Chick *c=&WD.rost[i];int busy=!fighter_free(i,-1);
    snprintf(b,sizeof b,"%s · Nv %d%s",BREEDS[c->breed].name,c->lvl,busy?"  (lutando)":"");gx_text(b,830,162+i*34,20,busy?0x9bff9b:0xffffff,0,0,1);}
  gx_text("Cima/Baixo: escolher · Esquerda/Direita: trocar lutador · X: confirmar · Bolinha: sair",640,676,18,0xffffff,0,0,0);
  if(WD.msgT>0){gx_alpha(c01(WD.msgT*2));gx_rrect(240,610,800,44,14,0x1e1426,2,0xffe45a);gx_text(WD.msg,640,632,22,0xffe9a8,0,0,0);gx_alpha(1);}
}
static void draw_world_all(void){
  if(WD.wm==WM_SHOP)draw_shop_ui();else if(WD.wm==WM_COOP)draw_coop_ui();else draw_world_screen();
}

/* ------------------------------------------------------------ public API */
void game_init(void){
  bird_init();gx_init(gx_w(),gx_h());
  load_save();
  gx_identity();background();gx_store_bg();
  memset(&G,0,sizeof G);
  screen=SC_MENU;prevb=prevb2=0;
}
void game_set_autoplay(int on){autoplay=on;}
int game_music_track(void){return !music_on?-1:(screen==SC_GAME?1:0);}
void game_set_render(int on){norender=!on;}
void game_debug_start(int mode,int p1,int p2,int diff){
  menu.mode=mode;menu.p1=p1;menu.p2=p2;menu.diff=diff;pad2=1;
  if(mode==M_ROGUE)start_rogue();else if(mode==M_PVP)start_pvp(p1,p2);else if(mode==M_WORLD)world_start();else start_classic(p1,p2,diff);
}
void game_debug_weaken(void){G.f[1].hp=1;}
int game_debug_phase(void){return screen==SC_MENU?-1:screen==SC_WORLD?10+WD.wm:G.phase;}
int game_debug_stage(void){return G.mode==M_ROGUE?G.stage:G.round;}
/* debug: 0 coins+=a, 1 teleport x=a, 2 recruit breed a, 3 build rings up to a, 4 assign fighters, 5 give all perks, 6 set wm=a, 7 shop sel=a, 8 coop sel=a, 9 open dialog npc a, 10 start duel npc a */
void game_debug_cmd(int cmd,int a){
  switch(cmd){
    case 0:WD.coins+=a;break;
    case 1:WD.x=(float)a;break;
    case 20:WD.y=(float)a;break;
    case 2:if(WD.nrost<MAXROST){WD.rost[WD.nrost].breed=a%NBREEDS;WD.rost[WD.nrost].lvl=3;WD.rost[WD.nrost].xp=0;WD.nrost++;}break;
    case 3:for(int i=0;i<a&&i<NRING;i++){WD.ring[i].built=1;if(i<WD.nrost)WD.ring[i].fighter=i;}break;
    case 5:for(int i=0;i<NPERKS;i++)WD.perks[i]=a<PERKS[i].max?a:PERKS[i].max;break;
    case 6:WD.wm=a;break;
    case 7:WD.shopSel=a;break;
    case 8:WD.coopSel=a;break;
    case 9:open_dialog(a);break;
    case 10:start_world_duel(a);break;
    case 11:WD.till=a;break;
    case 12:WD.ring[a].lvl=3;break;
  }
}
static void norm_input(Input *c){
  if(c->lx<-.5f)c->buttons|=B_LEFT;if(c->lx>.5f)c->buttons|=B_RIGHT;
  if(c->ly<-.5f)c->buttons|=B_UP;if(c->ly>.5f)c->buttons|=B_DOWN;
}
/* Adaptive resolution: if the console cannot hold ~60 fps at 1280x720, drop the internal resolution to 960x540 (upscaled 2x). */
static float dtAvg=.0167f,lowT=0;static int lowres=0;
static void apply_res(void){int w=lowres?960:1280;gx_init(w,w*9/16);gx_identity();background();gx_store_bg();}
static void adapt_res(float rawdt){
  if(rawdt>.25f)return;
  dtAvg+=(rawdt-dtAvg)*.06f;
  if(lowres||screen==SC_MENU){lowT=0;return;}
  if(dtAvg>.0215f)lowT+=rawdt;else lowT=fmaxf(0,lowT-rawdt);
  if(lowT>1.5f){lowres=1;apply_res();}
}
void game_frame(const Input *in1,const Input *in2,float dt){
  adapt_res(dt);
  if(dt>.05f)dt=.05f;if(dt<0)dt=0;
  Input c1=*in1,c2;memset(&c2,0,sizeof c2);if(in2)c2=*in2;
  norm_input(&c1);norm_input(&c2);
  unsigned pr1=c1.buttons&~prevb,pr2=c2.buttons&~prevb2;prevb=c1.buttons;prevb2=c2.buttons;
  pad2=c2.connected;
  if((pr1&B_TRIANGLE)&&screen!=SC_GAME&&!(screen==SC_WORLD&&WD.wm!=WM_WALK))music_on=!music_on;
  if(menu_msgT>0)menu_msgT-=dt;
  if(WD.active&&screen!=SC_WORLD)world_tick(dt);
  if(screen==SC_MENU){
    G.time+=dt;menu_update(pr1|pr2);
    if(screen==SC_MENU){if(!norender)draw_menu();}
    return;
  }
  if(screen==SC_WORLD){
    world_step(&c1,pr1,dt);
    if(!norender){if(screen==SC_WORLD)draw_world_all();else draw_menu();}
    return;
  }
  if(screen==SC_GAME){
    if(autoplay&&G.phase==PH_PERK&&G.pt>.8f){G.psel=irand(3);if(G.choice[G.psel]<0)G.psel=0;pr1|=B_CROSS;}
    game_step(&c1,&c2,pr1,pr2,dt);
    if(!norender){if(screen==SC_GAME)draw_game();else if(screen==SC_WORLD)draw_world_all();else draw_menu();}
  }
}
float game_debug_x(int slot){return G.f[slot].x;}
float game_debug_hp(int slot){return G.f[slot].hp/G.f[slot].maxhp;}
int game_debug_st(int slot){return G.f[slot].st;}
int game_debug_blocked(float x,float y){return blocked(x,y,14);}
float game_debug_npc(int i,int c){return c==0?WD.npc[i].x:WD.npc[i].y;}
