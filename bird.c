#include <math.h>
#include "game.h"

#define E gx_ellipse
static void LN2(float a,float b,float c,float d,uint32_t col,float w){gx_line(a,b,c,d,w,col);}
static void LN3(float a,float b,float c,float d,float e,float f,uint32_t col,float w){float p[6]={a,b,c,d,e,f};gx_lines(p,3,col,w);}
static uint32_t rng_s;
static float rn(void){rng_s=rng_s*1664525u+1013904223u;return((rng_s>>8)&0xFFFF)/65536.f;}
static void Spots(float cx,float cy,float rx,float ry,float ang,int n,uint32_t seed,uint32_t col,float rad,int ring,uint32_t ringc){
  rng_s=seed*2654435761u+12345u;float a=ang*3.14159265f/180.f,ca=cosf(a),sa=sinf(a);
  for(int i=0;i<n;i++){
    float rr=sqrtf(rn())*.88f,th=rn()*6.2831853f,x=rr*cosf(th)*rx,y=rr*sinf(th)*ry,px=cx+x*ca-y*sa,py=cy+x*sa+y*ca;
    if(ring)E(px,py,rad+2.5f,rad+2.5f,0,ringc,0);
    E(px,py,rad,rad,0,col,0);
  }
}
static void Bars(float cx,float cy,float rx,float ry,float ang,uint32_t col,float gap,float w){
  for(float x=cx-rx-30;x<cx+rx+30;x+=gap)gx_stripe(x+30,cy-ry-10,x-30,cy+ry+10,w,col,cx,cy,rx,ry,ang);
}
static const uint32_t OLC=0x2a1c1e;
static void eye(float x,float y,int s,float r){
  if(s==EYE_NORMAL||s==EYE_ANGRY){
    E(x,y,r,r,0,0xffffff,3);E(x+r*.28f,y+1,r*.55f,r*.55f,0,0x140f0f,0);E(x+r*.45f,y-r*.2f,r*.18f,r*.18f,0,0xffffff,0);
    if(s==EYE_ANGRY)LN2(x-r*1.5f,y-r*1.5f,x+r*1.5f,y-r*.45f,OLC,5);
  }else if(s==EYE_X){
    E(x,y,r,r,0,0xffffff,3);LN2(x-r*.6f,y-r*.6f,x+r*.6f,y+r*.6f,OLC,4);LN2(x-r*.6f,y+r*.6f,x+r*.6f,y-r*.6f,OLC,4);
  }else if(s==EYE_DIZZY){
    E(x,y,r,r,0,0xffffff,3);E(x,y,r*.72f,r*.72f,0,0x1e1919,0);E(x,y,r*.5f,r*.5f,0,0xffffff,0);E(x,y,r*.28f,r*.28f,0,0x1e1919,0);
  }else{
    float p[26];for(int i=0;i<13;i++){float a=3.14159265f*(1+i/12.f);p[i*2]=x+cosf(a)*r;p[i*2+1]=y+4+sinf(a)*r*.9f;}
    gx_lines(p,13,OLC,5);
  }
}
static void legs(const float *hips,int nh,float hy,const Pose *p,uint32_t col,float w,int feather){
  for(int k=0;k<nh;k++){
    float hx=hips[k],s=p->phase+k*3.14159265f;
    float fx=hx+sinf(s)*34*p->walk,fy=650-fmaxf(0,cosf(s))*26*p->walk-p->tuck*55;
    if(p->tuck!=0)fx+=(k?-14:14)*p->tuck;
    LN2(hx,hy,fx,fy,col,w);
    if(feather)E((hx+fx)/2+4,(hy+fy)/2+10,w*1.9f,fmaxf(10,(fy-hy)*.42f),0,0xf2f0ea,2.5f);
    LN2(fx-12,fy,fx+26,fy,col,w*.75f);LN2(fx+8,fy-4,fx+26,fy+5,col,w*.6f);
  }
}
typedef void(*WingDecor)(float cx,float cy,float ang);
static void wing(float sx,float sy,float len,float rx,float ry,const Pose *p,uint32_t fill,int kind,uint32_t dc,float dr,int dn,int seed){
  float th=(190+p->flap*50)*3.14159265f/180.f,cx=sx+cosf(th)*len,cy=sy+sinf(th)*len,a=th*180.f/3.14159265f;
  E(cx,cy,rx,ry,a,fill,4);
  if(kind==1)Spots(cx,cy,rx,ry,a,dn,seed,dc,dr,0,0);
  else if(kind==2)Bars(cx,cy,rx,ry,a,dc,dr,6);
  else if(kind==3)Spots(cx,cy,rx,ry,a,dn,seed,dc,dr,1,OLC);
}
static void beak(float hx,float hy,float m,uint32_t up,uint32_t lo,float len){
  float l[6]={hx+28,hy+12,hx+28+len*.85f,hy+22+m*16,hx+28,hy+26+m*4};
  float u[6]={hx+28,hy-8-m*4,hx+28+len*1.06f,hy+12,hx+28,hy+14};
  gx_poly(l,3,lo,3);gx_poly(u,3,up,3);
}

static void d_codorna(const Pose *p){
  float h[2]={385,440};legs(h,2,600,p,0xe1965a,9,0);
  E(305,520,48,28,-25,0x6e4e32,3);E(410,525,108,86,-8,0x9e7248,4);E(420,560,80,52,-8,0xdebe8c,0);
  Spots(410,525,100,78,-8,22,11,0x5f3e28,5,0,0);
  float pk=p->peck,hx=505+pk*55,hy=440+pk*42;
  E(480,485,40,40,0,0x9e7248,0);
  LN3(hx-22,hy-32,hx-36,hy-70,hx-28,hy-98,OLC,6);E(hx-26,hy-98,8,8,0,OLC,0);
  E(hx,hy,42,40,0,0x845c3c,4);E(hx+8,hy+16,28,18,0,0xf0e4cd,0);LN2(hx-20,hy-14,hx+36,hy-26,0xf8eed7,8);
  float m=p->mouth;
  float u[6]={hx+34,hy-2-m*3,hx+62,hy+7,hx+34,hy+8},l[6]={hx+34,hy+8,hx+56,hy+12+m*8,hx+34,hy+16};
  gx_poly(u,3,0x5a4637,3);gx_poly(l,3,0x503c32,3);
  eye(hx+15,hy-6,p->eye,11);
  wing(372,505,66,72,40,p,0x704c32,1,0xc8a06e,4,8,4);
}
static void d_angola(const Pose *p){
  float h[2]={365,440};legs(h,2,570,p,0xd76e46,12,0);
  E(275,450,80,52,-32,0x3c4256,4);E(400,470,175,118,-12,0x464c62,4);Spots(400,470,175,118,-12,46,3,0xe8ecf5,5.5f,0,0);
  float pk=p->peck,hx=570+pk*95,hy=295+pk*70;
  LN2(500,430,hx-12,hy+28,0x7692b2,50);E(505,425,62,50,-20,0x3c4256,3);Spots(505,425,62,50,-20,8,5,0xe8ecf5,5,0,0);
  E(hx-16,hy-34,14,25,25,0xdcb469,3);E(hx,hy,42,39,0,0x96bada,4);E(hx+4,hy+10,24,17,0,0xeef2f8,0);E(hx+26,hy+34,10,16,0,0xd6343e,2);
  beak(hx,hy,p->mouth,0xf5d769,0xeecd5f,50);eye(hx+14,hy-10,p->eye,12);
  wing(345,438,92,108,56,p,0x606884,1,0xe8ecf5,5,18,8);
}
static void d_galo(const Pose *p){
  float h[2]={372,440};legs(h,2,570,p,0xe3b94a,13,0);
  gx_quad(300,450,110,450,100,230,0x1d3a36,28);gx_quad(300,455,150,480,160,290,0x8a4a24,20);gx_quad(305,440,170,400,200,200,0x2c5a4f,22);gx_quad(300,450,110,450,100,230,0x3f8f7a,8);
  E(400,470,162,108,-10,0xb9babf,4);Bars(400,470,162,108,-10,0x4a4a52,26,9);
  float pk=p->peck,hx=575+pk*85,hy=255+pk*70;
  LN2(500,420,hx-8,hy+30,0xb9babf,58);E(505,400,52,48,-30,0xd9a05a,3);Bars(505,400,52,48,-30,0x9c5a28,11,4);
  E(hx,hy,36,34,0,0xd83a3a,4);
  for(int i=0;i<4;i++)E(hx-20+i*13,hy-36-((i==1||i==2)?7:0),9,13,0,0xe03030,3);
  E(hx+22,hy+32,11,20,0,0xe03a3a,3);E(hx-2,hy+8,9,7,0,0xf5f0f0,0);
  beak(hx,hy,p->mouth,0xf5d36b,0xe8c25a,40);eye(hx+12,hy-6,p->eye,11);
  wing(350,440,90,100,52,p,0x8f5a3a,2,0x5e3822,22,0,0);
}
static void d_polonesa(const Pose *p){
  float h[2]={372,440};legs(h,2,572,p,0x6f7d88,11,0);
  E(300,430,70,28,-48,0x222230,3);E(288,458,72,26,-26,0x2a2a38,3);
  E(400,478,148,105,-8,0x23232e,4);gx_alpha(.32f);E(380,440,92,38,-8,0x828cd2,0);gx_alpha(1.f);
  float pk=p->peck,hx=555+pk*80,hy=335+pk*60;
  LN2(490,430,hx-6,hy+34,0x23232e,54);
  E(hx,hy,34,32,0,0x2a2a36,4);
  E(hx-8,hy-46,52,38,0,0xfafafa,4);E(hx-44,hy-34,24,22,0,0xffffff,3);E(hx-34,hy-66,26,22,0,0xffffff,3);E(hx,hy-82,26,22,0,0xffffff,3);E(hx+32,hy-64,22,20,0,0xffffff,3);E(hx+36,hy-34,18,16,0,0xffffff,3);E(hx-8,hy-48,44,34,0,0xfafafa,0);
  E(hx+22,hy+28,8,12,0,0xdd3333,2);
  beak(hx,hy,p->mouth,0x9aa2aa,0x8c949c,36);eye(hx+14,hy-2,p->eye,10);
  wing(345,448,86,96,50,p,0x2f2f3c,1,0xcfd3ee,3.5f,10,9);
}
static void d_garnise(const Pose *p){
  float h[2]={378,436};legs(h,2,585,p,0x7d93ad,9,0);
  static const float dg[5]={200,218,236,252,268};
  for(int i=0;i<5;i++){float t=dg[i]*3.14159265f/180.f,x=300+cosf(t)*74,y=480+sinf(t)*74;E(x,y,70,24,dg[i],0xc88a3e,3);E(x,y,52,12,dg[i],0xe6b25c,0);}
  E(400,490,140,100,-8,0xd89a46,4);Spots(400,490,128,90,-8,44,21,0xeab55e,8,1,0x3a2a1e);
  float pk=p->peck,hx=555+pk*80,hy=335+pk*60;
  LN2(490,448,hx-8,hy+28,0xd89a46,56);
  E(hx,hy,36,34,0,0xe0a650,4);
  E(hx-6,hy-38,20,14,0,0xee3333,3);E(hx-18,hy-34,10,10,0,0xee3333,3);E(hx+8,hy-35,10,10,0,0xee3333,3);
  E(hx+20,hy+30,9,14,0,0xee3333,2);
  beak(hx,hy,p->mouth,0x4b3a30,0x3b2d26,38);eye(hx+13,hy-8,p->eye,11);
  wing(350,478,80,88,48,p,0xc07e34,3,0xe0a850,6,12,6);
}
static void d_brahma(const Pose *p){
  float h[2]={360,445};legs(h,2,585,p,0xe2b24a,14,1);
  E(268,462,86,54,-18,0x4a4c56,4);E(262,428,60,30,-40,0xd8d8d4,4);
  E(400,480,188,126,-6,0xdcdcd6,4);Bars(400,480,188,126,-6,0xb4b4b0,16,4);
  float pk=p->peck,hx=570+pk*90,hy=320+pk*70;
  LN2(510,430,hx-8,hy+32,0xdcdcd6,66);E(500,420,66,56,-20,0xefefea,3);Bars(500,420,66,56,-20,0x62626c,12,5);
  E(hx,hy,42,38,0,0xe8e8e2,4);E(hx+10,hy-22,26,10,0,0xd3d3cc,0);
  E(hx-2,hy-40,8,10,0,0xd93a3a,2);E(hx+10,hy-42,8,10,0,0xd93a3a,2);E(hx+22,hy-38,7,9,0,0xd93a3a,2);
  E(hx+24,hy+30,8,12,0,0xdd3333,2);
  beak(hx,hy,p->mouth,0xf0c860,0xe5b850,44);eye(hx+16,hy-8,p->eye,12);
  wing(345,448,100,116,60,p,0xc8c8c2,1,0x8a8a90,4,14,5);
}

Breed BREEDS[NBREEDS]={
 {"Codorna","Pequena, veloz e teimosa. Escapa de tudo, mas aguenta pouco.",78,1.3f,1.05f,.66f,48,86,0,0x9e7248,d_codorna,{2,5,3}},
 {"Galinha-d'Angola","Barulhenta e durona. Um pouco de tudo.",105,1.f,1.f,.75f,76,118,0,0x464c62,d_angola,{4,3,3}},
 {"Galo Carijó","Orgulho e esporão. Bate forte e anda sem pressa.",115,.95f,1.2f,.78f,78,108,0,0xb9babf,d_galo,{4,3,5}},
 {"Polonesa","O topete atrapalha a vista, mas ela é ligeira.",95,1.1f,.95f,.72f,66,105,0,0x2f2f3c,d_polonesa,{3,4,3}},
 {"Garnisé Dourado","Mini, brava e cheia de pulinhos. Bico rápido.",88,1.2f,.95f,.64f,52,100,0,0xd89a46,d_garnise,{3,4,2}},
 {"Brahma","Gigante calma. Lenta, mas cada pancada pesa.",140,.72f,1.15f,.84f,92,126,0,0xdcdcd6,d_brahma,{5,1,4}},
};
void bird_init(void){for(int i=0;i<NBREEDS;i++)BREEDS[i].lie=(180-BREEDS[i].ry)*BREEDS[i].sc;}
void draw_bird(const Breed *b,float x,float y,int flip,float rot,float sy,const Pose *p,float scale){
  gx_bird_mat(x,y,scale>0?scale:b->sc,flip,sy,rot);
  b->draw(p);
  gx_identity();
}
