#include <math.h>
#include <string.h>
#include <stdio.h>
#include "gfx.h"
#include "font_data.h"

#define MAXPX (1280*720)
static uint32_t BUF[MAXPX],BG[MAXPX];
static int RW=LW,RH=LH;static float KS=1.f;
static float g_alpha=1.f;
typedef struct{float a,b,c,d,tx,ty,ia,ib,ic,id,s;}Mat;
static Mat M;static float OX=0,OY=0;
void gx_origin(float x,float y){OX=x;OY=y;}
static const uint32_t OLC=0x2a1c1e;

void gx_identity(void);
void gx_init(int w,int h){RW=w;RH=h;KS=(float)w/LW;gx_identity();g_alpha=1.f;}
uint32_t *gx_buf(void){return BUF;}
int gx_w(void){return RW;}
int gx_h(void){return RH;}
void gx_store_bg(void){memcpy(BG,BUF,sizeof(uint32_t)*RW*RH);}
void gx_load_bg(void){memcpy(BUF,BG,sizeof(uint32_t)*RW*RH);}
void gx_clear(uint32_t c){for(int i=0;i<RW*RH;i++)BUF[i]=c;}
void gx_alpha(float a){g_alpha=a;}
void gx_mat(float a,float b,float c,float d,float tx,float ty){
  M.a=a;M.b=b;M.c=c;M.d=d;M.tx=tx;M.ty=ty;
  float det=a*d-b*c;if(fabsf(det)<1e-9f)det=1e-9f;
  M.ia=d/det;M.ic=-c/det;M.ib=-b/det;M.id=a/det;M.s=sqrtf(fabsf(det));
}
void gx_identity(void){gx_mat(KS,0,0,KS,OX*KS,OY*KS);}
void gx_bird_mat(float x,float y,float s,int flip,float sy,float rotdeg){
  float r=rotdeg*3.14159265f/180.f,cr=cosf(r),sr=sinf(r),sx=(flip?-1.f:1.f)*s,syy=s*sy;
  float a=sx*cr,c=-sx*sr,b=syy*sr,d=syy*cr;
  float Tx=x,Ty=y-180.f*s*sy;
  float tx=Tx-a*400.f-c*470.f,ty=Ty-b*400.f-d*470.f;
  gx_mat(a*KS,b*KS,c*KS,d*KS,(tx+OX)*KS,(ty+OY)*KS);
}
static inline float cov(float d){float c=.5f-d;return c<0?0:(c>1?1:c);}
static inline void blend(uint32_t *p,uint32_t c,float a){
  a*=g_alpha;if(a<=.002f)return;
  if(a>=.998f){*p=c;return;}
  int ia=(int)(a*256.f);uint32_t d=*p;
  int dr=(d>>16)&255,dg=(d>>8)&255,db=d&255,sr=(c>>16)&255,sg=(c>>8)&255,sb=c&255;
  dr+=((sr-dr)*ia)/256;dg+=((sg-dg)*ia)/256;db+=((sb-db)*ia)/256;
  *p=(uint32_t)(dr<<16|dg<<8|db);
}
static inline void tpt(float x,float y,float *X,float *Y){*X=M.a*x+M.c*y+M.tx;*Y=M.b*x+M.d*y+M.ty;}
typedef struct{int x0,y0,x1,y1;}Box;
static Box box_of(float X0,float Y0,float X1,float Y1,float pad){
  Box b;b.x0=(int)floorf(X0-pad);b.y0=(int)floorf(Y0-pad);b.x1=(int)ceilf(X1+pad);b.y1=(int)ceilf(Y1+pad);
  if(b.x0<0)b.x0=0;if(b.y0<0)b.y0=0;if(b.x1>RW)b.x1=RW;if(b.y1>RH)b.y1=RH;return b;
}

void gx_ellipse(float cx,float cy,float rx,float ry,float angdeg,uint32_t fill,float ol){
  float X,Y;tpt(cx,cy,&X,&Y);
  float R=(rx>ry?rx:ry)+ol,e=R*M.s*1.15f;
  Box bx=box_of(X-e,Y-e,X+e,Y+e,2);
  float a=angdeg*3.14159265f/180.f,ca=cosf(a),sa=sinf(a),s=M.s,olw=ol*s,mn=rx<ry?rx:ry;
  float irx2=1.f/(rx*rx),iry2=1.f/(ry*ry);
  int fast=(angdeg==0.f&&M.b==0.f&&M.c==0.f&&M.a==M.d&&M.ib==0.f&&M.ic==0.f);
  for(int y=bx.y0;y<bx.y1;y++){
    float py=y+.5f-M.ty;
    float lx=M.ia*(bx.x0+.5f-M.tx)+M.ic*py,ly=M.ib*(bx.x0+.5f-M.tx)+M.id*py;
    uint32_t *row=BUF+y*RW;
    int xi0=bx.x1,xi1=bx.x1;   /* solid interior span (fast path, axis-aligned only) */
    if(fast){
      float ky=(ly-cy)/ry;float f=1.f-(olw*.5f+2.5f)/(mn*s);
      if(f>0&&fabsf(ky)<f){float hw=rx*sqrtf(f*f-ky*ky)*s;float cxs=M.a*cx+M.tx;xi0=(int)ceilf(cxs-hw);xi1=(int)floorf(cxs+hw);if(xi0<bx.x0)xi0=bx.x0;if(xi1>bx.x1)xi1=bx.x1;if(xi1<=xi0)xi0=xi1=bx.x1;}
    }
    for(int x=bx.x0;x<bx.x1;x++,lx+=M.ia,ly+=M.ib){
      if(x>=xi0&&x<xi1){for(;x<xi1;x++){blend(&row[x],fill,1.f);lx+=M.ia;ly+=M.ib;}x--;lx-=M.ia;ly-=M.ib;continue;}
      float dx=lx-cx,dy=ly-cy,qx=dx*ca+dy*sa,qy=-dx*sa+dy*ca;
      float ux=qx/rx,uy=qy/ry,k=sqrtf(ux*ux+uy*uy),d;
      if(k<1e-3f)d=-mn;else{float gx=qx*irx2,gy=qy*iry2,gl=sqrtf(gx*gx+gy*gy)/k;d=(k-1.f)/(gl>1e-6f?gl:1e-6f);}
      d*=s;
      if(d>olw*.5f+1.f)continue;
      float cf=cov(d);
      if(cf>0)blend(&row[x],fill,cf);
      if(ol>0){float cr=cov(fabsf(d)-olw*.5f);if(cr>0)blend(&row[x],OLC,cr);}
    }
  }
}

void gx_line(float x0,float y0,float x1,float y1,float w,uint32_t col){
  float X0,Y0,X1,Y1;tpt(x0,y0,&X0,&Y0);tpt(x1,y1,&X1,&Y1);
  float pad=w*.5f*M.s+2;
  Box bx=box_of(fminf(X0,X1),fminf(Y0,Y1),fmaxf(X0,X1),fmaxf(Y0,Y1),pad);
  float vx=x1-x0,vy=y1-y0,l2=vx*vx+vy*vy;if(l2<1e-6f)l2=1e-6f;float hw=w*.5f,s=M.s;
  for(int y=bx.y0;y<bx.y1;y++){
    float py=y+.5f-M.ty;
    float lx=M.ia*(bx.x0+.5f-M.tx)+M.ic*py,ly=M.ib*(bx.x0+.5f-M.tx)+M.id*py;
    uint32_t *row=BUF+y*RW;
    for(int x=bx.x0;x<bx.x1;x++,lx+=M.ia,ly+=M.ib){
      float t=((lx-x0)*vx+(ly-y0)*vy)/l2;t=t<0?0:(t>1?1:t);
      float dx=lx-(x0+t*vx),dy=ly-(y0+t*vy);
      float d=(sqrtf(dx*dx+dy*dy)-hw)*s;
      if(d>1.f)continue;
      blend(&row[x],col,cov(d));
    }
  }
}
void gx_lines(const float *p,int n,uint32_t col,float w){for(int i=0;i+1<n;i++)gx_line(p[i*2],p[i*2+1],p[i*2+2],p[i*2+3],w,col);}
void gx_quad(float x0,float y0,float cx,float cy,float x1,float y1,uint32_t col,float w){
  float px=x0,py=y0;
  for(int i=1;i<=14;i++){float t=i/14.f,u=1-t,x=u*u*x0+2*u*t*cx+t*t*x1,y=u*u*y0+2*u*t*cy+t*t*y1;gx_line(px,py,x,y,w,col);px=x;py=y;}
}
void gx_stripe(float x0,float y0,float x1,float y1,float w,uint32_t col,float ex,float ey,float erx,float ery,float eang){
  float X0,Y0,X1,Y1;tpt(x0,y0,&X0,&Y0);tpt(x1,y1,&X1,&Y1);
  float pad=w*.5f*M.s+2;
  Box bx=box_of(fminf(X0,X1),fminf(Y0,Y1),fmaxf(X0,X1),fmaxf(Y0,Y1),pad);
  float vx=x1-x0,vy=y1-y0,l2=vx*vx+vy*vy;if(l2<1e-6f)l2=1e-6f;float hw=w*.5f,s=M.s;
  float a=eang*3.14159265f/180.f,ca=cosf(a),sa=sinf(a),irx2=1.f/(erx*erx),iry2=1.f/(ery*ery);
  for(int y=bx.y0;y<bx.y1;y++){
    float py=y+.5f-M.ty;
    float lx=M.ia*(bx.x0+.5f-M.tx)+M.ic*py,ly=M.ib*(bx.x0+.5f-M.tx)+M.id*py;
    uint32_t *row=BUF+y*RW;
    for(int x=bx.x0;x<bx.x1;x++,lx+=M.ia,ly+=M.ib){
      float dx=lx-ex,dy=ly-ey,qx=dx*ca+dy*sa,qy=-dx*sa+dy*ca;
      float ux=qx/erx,uy=qy/ery,k=sqrtf(ux*ux+uy*uy);
      if(k>1.3f)continue;
      float gx=qx*irx2,gy=qy*iry2,gl=sqrtf(gx*gx+gy*gy)/(k>1e-3f?k:1e-3f);
      float de=((k-1.f)/(gl>1e-6f?gl:1e-6f))*s;
      float ce=cov(de);if(ce<=0)continue;
      float t=((lx-x0)*vx+(ly-y0)*vy)/l2;t=t<0?0:(t>1?1:t);
      float ddx=lx-(x0+t*vx),ddy=ly-(y0+t*vy);
      float d=(sqrtf(ddx*ddx+ddy*ddy)-hw)*s;
      if(d>1.f)continue;
      blend(&row[x],col,cov(d)*ce);
    }
  }
}

void gx_poly(const float *pts,int n,uint32_t fill,float ol){
  if(n<3||n>16)return;
  float nx[16],ny[16],ex[16],ey[16];
  float area=0;for(int i=0;i<n;i++){int j=(i+1)%n;area+=pts[i*2]*pts[j*2+1]-pts[j*2]*pts[i*2+1];}
  float sg=area>0?1.f:-1.f;
  float minx=1e9f,miny=1e9f,maxx=-1e9f,maxy=-1e9f;
  for(int i=0;i<n;i++){
    int j=(i+1)%n;float dx=pts[j*2]-pts[i*2],dy=pts[j*2+1]-pts[i*2+1],l=sqrtf(dx*dx+dy*dy);if(l<1e-6f)l=1e-6f;
    nx[i]=sg*dy/l;ny[i]=-sg*dx/l;ex[i]=pts[i*2];ey[i]=pts[i*2+1];
    float X,Y;tpt(pts[i*2],pts[i*2+1],&X,&Y);if(X<minx)minx=X;if(X>maxx)maxx=X;if(Y<miny)miny=Y;if(Y>maxy)maxy=Y;
  }
  float s=M.s,olw=ol*s;
  Box bx=box_of(minx,miny,maxx,maxy,olw+2);
  for(int y=bx.y0;y<bx.y1;y++){
    float py=y+.5f-M.ty;
    float lx=M.ia*(bx.x0+.5f-M.tx)+M.ic*py,ly=M.ib*(bx.x0+.5f-M.tx)+M.id*py;
    uint32_t *row=BUF+y*RW;
    for(int x=bx.x0;x<bx.x1;x++,lx+=M.ia,ly+=M.ib){
      float d=-1e9f;
      for(int i=0;i<n;i++){float v=nx[i]*(lx-ex[i])+ny[i]*(ly-ey[i]);if(v>d)d=v;}
      d*=s;
      if(d>olw*.5f+1.f)continue;
      float cf=cov(d);if(cf>0)blend(&row[x],fill,cf);
      if(ol>0){float cr=cov(fabsf(d)-olw*.5f);if(cr>0)blend(&row[x],OLC,cr);}
    }
  }
}

/* rounded rectangle in logical coordinates (ignores the bird matrix) */
void gx_rrect(float x,float y,float w,float h,float r,uint32_t fill,float ol,uint32_t olcol){
  Mat sv=M;gx_identity();x+=OX;y+=OY;
  float X0=x*KS,Y0=y*KS,X1=(x+w)*KS,Y1=(y+h)*KS,pad=(ol+2)*KS;
  Box bx=box_of(X0,Y0,X1,Y1,pad);
  float cx=(X0+X1)*.5f,cy=(Y0+Y1)*.5f,hx=(X1-X0)*.5f,hy=(Y1-Y0)*.5f,rr=r*KS,olw=ol*KS;
  for(int py=bx.y0;py<bx.y1;py++){
    uint32_t *row=BUF+py*RW;
    for(int px=bx.x0;px<bx.x1;px++){
      float qx=fabsf(px+.5f-cx)-(hx-rr),qy=fabsf(py+.5f-cy)-(hy-rr);
      float ox=qx>0?qx:0,oy=qy>0?qy:0,d=sqrtf(ox*ox+oy*oy)+fminf(fmaxf(qx,qy),0.f)-rr;
      if(d>olw*.5f+1.f)continue;
      float cf=cov(d);if(cf>0)blend(&row[px],fill,cf);
      if(ol>0){float cr=cov(fabsf(d)-olw*.5f);if(cr>0)blend(&row[px],olcol,cr);}
    }
  }
  M=sv;
}
void gx_fillrect(float x,float y,float w,float h,uint32_t col,float alpha){
  x+=OX;y+=OY;
  int x0=(int)(x*KS),y0=(int)(y*KS),x1=(int)((x+w)*KS),y1=(int)((y+h)*KS);
  if(x0<0)x0=0;if(y0<0)y0=0;if(x1>RW)x1=RW;if(y1>RH)y1=RH;
  float sv=g_alpha;g_alpha=1.f;
  for(int py=y0;py<y1;py++){uint32_t *row=BUF+py*RW;for(int px=x0;px<x1;px++)blend(&row[px],col,alpha*sv);}
  g_alpha=sv;
}
/* spiky starburst: inner polygon + one triangle per spike, then an outline */
void gx_star(float cx,float cy,float R,int sp,float rot,uint32_t fill,uint32_t olc){
  Mat sv=M;gx_identity();
  float in[32],ptsx[32],ptsy[32];
  for(int i=0;i<sp*2;i++){float r=(i&1)?R*.55f:R,a=rot+3.14159265f*i/sp;ptsx[i]=cx+cosf(a)*r;ptsy[i]=cy+sinf(a)*r;}
  int n=0;for(int i=1;i<sp*2;i+=2){in[n*2]=cx+(ptsx[i]-cx)*1.03f;in[n*2+1]=cy+(ptsy[i]-cy)*1.03f;n++;}
  if(n>16)n=16;
  gx_poly(in,n,fill,0);
  for(int i=0;i<sp;i++){
    int a=(2*i+sp*2-1)%(sp*2),b=2*i,c=(2*i+1)%(sp*2);
    float t[6]={ptsx[a],ptsy[a],ptsx[b],ptsy[b],ptsx[c],ptsy[c]};
    gx_poly(t,3,fill,0);
  }
  for(int i=0;i<sp*2;i++){int j=(i+1)%(sp*2);gx_line(ptsx[i],ptsy[i],ptsx[j],ptsy[j],4,olc);}
  M=sv;
}

/* ------------------------------ text ------------------------------ */
static int utf8(const char **p){
  const unsigned char *s=(const unsigned char*)*p;int c=s[0];
  if(c<0x80){*p+=1;return c;}
  if((c&0xE0)==0xC0&&s[1]){*p+=2;return((c&0x1F)<<6)|(s[1]&0x3F);}
  if((c&0xF0)==0xE0&&s[1]&&s[2]){*p+=3;return((c&0x0F)<<12)|((s[1]&0x3F)<<6)|(s[2]&0x3F);}
  *p+=1;return '?';
}
static const FontGlyph *glyph(int cp){
  if(cp>=32&&cp<127)return &font_glyphs[cp-32];
  for(int i=95;i<FONT_NGLYPHS;i++)if(font_glyphs[i].cp==cp)return &font_glyphs[i];
  return &font_glyphs['?'-32];
}
float gx_text_w(const char *s,float size){
  float f=size/FONT_PX,w=0;
  while(*s){const FontGlyph *g=glyph(utf8(&s));w+=g->adv16/16.f*f;}
  return w;
}
static void glyph_pass(const FontGlyph *g,float ox,float oy,float f,uint32_t col,int fast){
  /* ox,oy: baseline origin in buffer pixels; f: buffer px per atlas px */
  if(g->w<=0||g->h<=0)return;
  float gx0=ox+g->bx*f,gy0=oy+g->by*f,gx1=gx0+g->w*f,gy1=gy0+g->h*f;
  int x0=(int)floorf(gx0),y0=(int)floorf(gy0),x1=(int)ceilf(gx1),y1=(int)ceilf(gy1);
  if(x0<0)x0=0;if(y0<0)y0=0;if(x1>RW)x1=RW;if(y1>RH)y1=RH;
  const unsigned char *src=font_px+g->off;float inv=1.f/f;
  for(int y=y0;y<y1;y++){
    float v=(y+.5f-gy0)*inv-.5f;int vi=(int)floorf(v);float vf=v-vi;
    uint32_t *row=BUF+y*RW;
    for(int x=x0;x<x1;x++){
      float u=(x+.5f-gx0)*inv-.5f;int ui=(int)floorf(u);float uf=u-ui;
      float a=0;
      if(fast){int sx=(int)floorf(u+.5f),sy=(int)floorf(v+.5f);if(sx>=0&&sx<g->w&&sy>=0&&sy<g->h)a=src[sy*g->w+sx];}
      else for(int j=0;j<2;j++)for(int i=0;i<2;i++){
        int sx=ui+i,sy=vi+j;float wgt=(i?uf:1-uf)*(j?vf:1-vf);
        if(sx>=0&&sx<g->w&&sy>=0&&sy<g->h)a+=src[sy*g->w+sx]*wgt;
      }
      a*=1.f/255.f;if(a>0.004f)blend(&row[x],col,a);
    }
  }
}
void gx_text(const char *s,float x,float y,float size,uint32_t fill,uint32_t stroke,float sw,int align){
  float f=size*KS/FONT_PX,w=gx_text_w(s,size)*KS;
  float ox=(x+OX)*KS,oy=(y+OY)*KS+size*KS*0.36f;
  if(align==0)ox-=w*.5f;else if(align==2)ox-=w;
  int passes=sw>0?7:0;
  for(int pass=0;pass<=passes;pass++){
    float dx=0,dy=0;uint32_t col=fill;
    if(pass<passes){float a=6.2831853f*pass/passes;dx=cosf(a)*sw*.5f*KS;dy=sinf(a)*sw*.5f*KS;col=stroke;}
    float cx=ox+dx;const char *p=s;
    while(*p){const FontGlyph *g=glyph(utf8(&p));glyph_pass(g,cx,oy+dy,f,col,pass<passes&&size<60);cx+=g->adv16/16.f*f;}
  }
}
/* word wrap; returns number of lines. draw=0 only measures. */
static int wrap_al=1;
void gx_wrap_align(int a){wrap_al=a;}
int gx_text_wrap(const char *s,float x,float y,float maxw,float size,float lineh,uint32_t fill,int draw){
  char line[256];line[0]=0;int ll=0,lines=0;const char *p=s;
  while(*p){
    const char *q=p;while(*q&&*q!=' ')q++;
    int wl=(int)(q-p);char word[96];if(wl>94)wl=94;memcpy(word,p,wl);word[wl]=0;
    char test[400];snprintf(test,sizeof test,"%s%s%s",line,ll?" ":"",word);
    if(ll&&gx_text_w(test,size)>maxw){
      if(draw)gx_text(line,x,y+lines*lineh,size,fill,0,0,wrap_al);
      lines++;snprintf(line,sizeof line,"%s",word);ll=(int)strlen(line);
    }else{snprintf(line,sizeof line,"%s",test);ll=(int)strlen(line);}
    p=q;while(*p==' ')p++;
  }
  if(ll){if(draw)gx_text(line,x,y+lines*lineh,size,fill,0,0,wrap_al);lines++;}
  return lines;
}
