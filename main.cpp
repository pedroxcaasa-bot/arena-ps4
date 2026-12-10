/* Arena do Galinheiro - PS4 platform layer (OpenOrbis). Renders 1280x720 in RAM, upscales 1.5x to a 1920x1080 flip buffer. */
#include <stdint.h>
#include <string.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/AudioOut.h>

/* links libSceAudioOut even if the Makefile on the repo is an older one without -lSceAudioOut */
#pragma comment(lib,"SceAudioOut")

extern "C" {
#include "game.h"
#include "music.h"
}

#define OUTW 1920
#define OUTH 1080
#define NBUF 2

static int video=-1;
static OrbisKernelEqueue flipq;
static uint32_t *fb[NBUF];
static OrbisVideoOutBufferAttribute attr;

static bool init_video(void){
  video=sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN,ORBIS_VIDEO_OUT_BUS_MAIN,0,NULL);
  if(video<0)return false;
  if(sceKernelCreateEqueue(&flipq,"arena flip queue")<0)return false;
  sceVideoOutAddFlipEvent(flipq,video,NULL);
  const size_t fbsz=(size_t)OUTW*OUTH*4,align=0x200000;
  size_t total=((fbsz*NBUF)+align-1)/align*align;
  off_t off=0;void *mem=NULL;
  if(sceKernelAllocateDirectMemory(0,sceKernelGetDirectMemorySize(),total,align,3,&off)<0)return false;
  if(sceKernelMapDirectMemory(&mem,total,0x33,0,off,align)<0)return false;
  for(int i=0;i<NBUF;i++)fb[i]=(uint32_t*)((char*)mem+i*fbsz);
  sceVideoOutSetBufferAttribute(&attr,0x80000000,1,0,OUTW,OUTH,OUTW);
  if(sceVideoOutRegisterBuffers(video,0,(void*const*)fb,NBUF,&attr)!=0)return false;
  sceVideoOutSetFlipRate(video,0);
  return true;
}
static void wait_flip(int64_t id){
  for(;;){
    OrbisVideoOutFlipStatus st;sceVideoOutGetFlipStatus(video,&st);
    if(st.flipArg==id)break;
    OrbisKernelEvent ev;int cnt;
    if(sceKernelWaitEqueue(flipq,&ev,1,&cnt,NULL)!=0)break;
  }
}
static inline uint32_t avg(uint32_t a,uint32_t b){return(((a^b)&0xfefefefeu)>>1)+(a&b);}
/* 1280x720 -> 1920x1080: every 2x2 source block becomes 3x3 output pixels (corners copied, edges/center averaged) */
static void upscale15(const uint32_t *src,uint32_t *dst){
  for(int sy=0;sy<720;sy+=2){
    const uint32_t *s0=src+sy*1280,*s1=s0+1280;
    uint32_t *d0=dst+(sy/2*3)*OUTW,*d1=d0+OUTW,*d2=d1+OUTW;
    for(int sx=0;sx<1280;sx+=2){
      uint32_t a=s0[sx],b=s0[sx+1],c=s1[sx],d=s1[sx+1];
      uint32_t ab=avg(a,b),cd=avg(c,d);
      int o=sx/2*3;
      d0[o]=a|0x80000000u;d0[o+1]=ab|0x80000000u;d0[o+2]=b|0x80000000u;
      d1[o]=avg(a,c)|0x80000000u;d1[o+1]=avg(ab,cd)|0x80000000u;d1[o+2]=avg(b,d)|0x80000000u;
      d2[o]=c|0x80000000u;d2[o+1]=cd|0x80000000u;d2[o+2]=d|0x80000000u;
    }
  }
}
/* 960x540 -> 1920x1080 (used when the game lowers its internal resolution to keep 60 fps) */
static void upscale2(const uint32_t *src,uint32_t *dst){
  for(int sy=0;sy<540;sy++){
    const uint32_t *s0=src+sy*960,*s1=(sy<539)?s0+960:s0;
    uint32_t *d0=dst+(sy*2)*OUTW,*d1=d0+OUTW;
    for(int sx=0;sx<960;sx++){
      int n=sx<959?sx+1:sx;
      uint32_t a=s0[sx],b=s0[n],c=s1[sx],d=s1[n];
      uint32_t ab=avg(a,b),cd=avg(c,d);
      d0[sx*2]=a|0x80000000u;d0[sx*2+1]=ab|0x80000000u;
      d1[sx*2]=avg(a,c)|0x80000000u;d1[sx*2+1]=avg(ab,cd)|0x80000000u;
    }
  }
}
static void upscale(const uint32_t *src,int w,uint32_t *dst){if(w==960)upscale2(src,dst);else upscale15(src,dst);}

/* Presenting runs on its own thread: the game renders frame N+1 while this thread upscales and flips frame N. */
static uint32_t snap[2][1280*720];
static volatile int snapReady[2],snapW[2];
static bool g_vok=false;
static void *present_thread(void *arg){
  (void)arg;int k=0,idx=0;int64_t frameId=0,pending=-1;
  for(;;){
    while(!snapReady[k])sceKernelUsleep(200);
    __sync_synchronize();
    if(g_vok){
      if(pending>=0)wait_flip(pending);   /* previous flip done: the other buffer is free */
      upscale(snap[k],snapW[k],fb[idx]);
      sceVideoOutSubmitFlip(video,idx,ORBIS_VIDEO_OUT_FLIP_VSYNC,frameId);
      pending=frameId++;idx=(idx+1)%NBUF;
    }else sceKernelUsleep(16000);
    __sync_synchronize();
    snapReady[k]=0;k^=1;
  }
  return NULL;
}

static int32_t g_audio_user=0;
static void *audio_thread(void *arg){
  (void)arg;
  if(sceAudioOutInit()<0&&0)return NULL;
  int h=sceAudioOutOpen(g_audio_user,ORBIS_AUDIO_OUT_PORT_TYPE_MAIN,0,256,48000,ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
  if(h<0)return NULL;
  static int16_t buf[256*2];
  for(;;){
    music_render(buf,256,game_music_track());
    sceAudioOutOutput(h,buf);        /* blocks until the grain has been consumed */
  }
  return NULL;
}
static Input read_pad(int pad){
  Input in;memset(&in,0,sizeof in);
  if(pad<0)return in;
  OrbisPadData d;memset(&d,0,sizeof d);
  if(scePadReadState(pad,&d)==0&&d.connected){
    uint32_t b=d.buttons;unsigned o=0;
    if(b&ORBIS_PAD_BUTTON_UP)o|=B_UP;
    if(b&ORBIS_PAD_BUTTON_DOWN)o|=B_DOWN;
    if(b&ORBIS_PAD_BUTTON_LEFT)o|=B_LEFT;
    if(b&ORBIS_PAD_BUTTON_RIGHT)o|=B_RIGHT;
    if(b&ORBIS_PAD_BUTTON_CROSS)o|=B_CROSS;
    if(b&ORBIS_PAD_BUTTON_CIRCLE)o|=B_CIRCLE;
    if(b&ORBIS_PAD_BUTTON_SQUARE)o|=B_SQUARE;
    if(b&ORBIS_PAD_BUTTON_TRIANGLE)o|=B_TRIANGLE;
    if(b&ORBIS_PAD_BUTTON_L1)o|=B_L1;
    if(b&ORBIS_PAD_BUTTON_R1)o|=B_R1;
    if(b&ORBIS_PAD_BUTTON_L2)o|=B_L2;
    if(b&ORBIS_PAD_BUTTON_R2)o|=B_R2;
    if(b&ORBIS_PAD_BUTTON_OPTIONS)o|=B_OPTIONS;
    in.buttons=o;in.connected=1;
    float lx=((float)d.leftStick.x-128.f)/127.f,ly=((float)d.leftStick.y-128.f)/127.f;
    in.lx=(lx>-.2f&&lx<.2f)?0.f:lx;in.ly=(ly>-.2f&&ly<.2f)?0.f:ly;
  }
  return in;
}

int main(void){
  gx_init(1280,720);
  game_init();
  bool vok=init_video();

  scePadInit();
  OrbisUserServiceInitializeParams up;up.priority=ORBIS_KERNEL_PRIO_FIFO_LOWEST;
  sceUserServiceInitialize(&up);
  int32_t uid=0;int pad1=-1,pad2=-1;
  if(sceUserServiceGetInitialUser(&uid)==0){
    pad1=scePadOpen(uid,0,0,NULL);
    int h=scePadOpen(uid,0,1,NULL);          /* 2nd controller of the same user, if the system offers it */
    if(h>=0&&h!=pad1)pad2=h;
  }
  if(pad2<0){                                 /* 2nd controller logged in as another user */
    OrbisUserServiceLoginUserIdList list;memset(&list,0xff,sizeof list);
    if(sceUserServiceGetLoginUserIdList(&list)==0){
      for(int i=0;i<ORBIS_USER_SERVICE_MAX_LOGIN_USERS&&pad2<0;i++){
        int32_t u=list.userId[i];
        if(u<0||u==uid)continue;
        int h=scePadOpen(u,0,0,NULL);
        if(h>=0&&h!=pad1)pad2=h;
      }
    }
  }

  g_audio_user=uid;
  { OrbisPthread th; scePthreadCreate(&th,NULL,audio_thread,NULL,"music"); }

  g_vok=vok;
  { OrbisPthread th2; scePthreadCreate(&th2,NULL,present_thread,NULL,"present"); }
  int cur=0;
  uint64_t last=sceKernelGetProcessTime();
  for(;;){
    uint64_t now=sceKernelGetProcessTime();
    float dt=(float)(now-last)*1e-6f;last=now;
    Input in1=read_pad(pad1),in2=read_pad(pad2);
    game_frame(&in1,&in2,dt);
    while(snapReady[cur])sceKernelUsleep(200);       /* both snapshots busy: wait for the presenter (this paces us to vsync) */
    int w=gx_w(),h=gx_h();
    memcpy(snap[cur],gx_buf(),(size_t)w*h*4);
    snapW[cur]=w;
    __sync_synchronize();
    snapReady[cur]=1;cur^=1;
  }
  return 0;
}
