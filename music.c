/* Original chiptune loops, synthesized on the fly (no audio files needed). */
#include <math.h>
#include <string.h>
#include "music.h"
#define SR 48000.f
#define NSTEP 64
static const uint8_t MEL0[NSTEP]={
 76,79,84,79,76,79,72,0,  69,72,76,72,69,72,76,0,  72,77,81,77,72,77,69,0,  74,79,83,79,74,79,71,0,
 84,0,79,76,79,0,76,72,   81,0,76,72,76,0,72,69,   77,0,81,84,81,77,72,0,    79,83,86,83,79,74,71,0};
static const uint8_t BASS0[8]={36,33,29,31,36,33,29,31};      /* C A F G C A F G (one per bar) */
static const uint8_t MEL1[NSTEP]={
 81,84,88,93,88,84,88,84,  77,81,84,89,84,81,84,81,  79,83,86,91,86,83,86,83,  76,79,83,88,83,79,83,79,
 81,0,88,0,93,88,84,0,     77,0,84,0,89,84,81,0,     79,0,86,0,91,86,83,0,     76,79,83,88,91,88,83,79};
static const uint8_t BASS1[8]={33,29,31,28,33,29,31,28};      /* A F G E */
typedef struct{float pl,pb,pk;float lp,hp;uint32_t rng;double t;int last;float kick;}Synth;
static Synth S[2];
static float mtof(int m){return 440.f*powf(2.f,(m-69)/12.f);}
static float sq(float ph,float duty){return ph<duty?1.f:-1.f;}
static float tri(float ph){return ph<.5f?4*ph-1:3-4*ph;}
static float noise(Synth *s){s->rng^=s->rng<<13;s->rng^=s->rng>>17;s->rng^=s->rng<<5;return(s->rng&0xffff)/32768.f-1.f;}
void music_render(int16_t *out,int frames,int track){
  if(track<0||track>1){memset(out,0,(size_t)frames*4);return;}
  Synth *s=&S[track];if(!s->rng)s->rng=2463534242u;
  const uint8_t *mel=track?MEL1:MEL0,*bass=track?BASS1:BASS0;
  float step=track?60.f/168.f/2.f:60.f/108.f/2.f;       /* 8th-note length (s) */
  for(int i=0;i<frames;i++){
    int idx=(int)(s->t/step);float within=(float)(s->t-idx*step)/step;int st=idx%NSTEP,bar=(st/8)%8,sb=st%8;
    if(idx!=s->last){s->last=idx;if(sb%2==0)s->kick=1;}
    float m=mel[st],lead=0,env=0;
    if(m>0){float f=mtof((int)m);s->pl+=f/SR;if(s->pl>=1)s->pl-=1;env=(1-within*.55f)*(within<.04f?within/.04f:1);lead=sq(s->pl,.25f)*.17f*env;}
    float bf=mtof(bass[bar]);int bnote=track?1:(sb==0||sb==3||sb==4||sb==7);
    if(track&&sb%2==1)bf*=2;                       /* fight: octave-jumping bass */
    s->pb+=bf/SR;if(s->pb>=1)s->pb-=1;
    float bv=bnote?tri(s->pb)*.30f*(1-within*.3f):0;
    float k=0,tk=(float)(s->t-floorf((float)(s->t/step/2))*step*2);
    if(sb%2==0){float tt=tk;if(tt<.14f){s->pk+=(40.f+90.f*expf(-tt*30))/SR;if(s->pk>=1)s->pk-=1;k=sinf(6.2831853f*s->pk)*.38f*expf(-tt*18);}}
    float hat=0;if(sb%2==1||track){float tt=within*step;if(tt<.05f)hat=noise(s)*.07f*(1-tt/.05f);}
    float sn=0;if(sb==4||(track&&sb==2)){float tt=within*step;if(tt<.12f){sn=noise(s)*.12f*expf(-tt*30);}}
    float v=(lead+bv+k+hat+sn)*.8f;
    if(v>1)v=1;if(v<-1)v=-1;
    int16_t o=(int16_t)(v*22000.f);out[i*2]=o;out[i*2+1]=o;
    s->t+=1.0/SR;
    if(s->t>step*NSTEP*1000)s->t-=step*NSTEP*1000;
  }
}
