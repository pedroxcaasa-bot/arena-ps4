#pragma once
#include <stdint.h>
#include "gfx.h"

typedef enum{EYE_NORMAL,EYE_ANGRY,EYE_X,EYE_DIZZY,EYE_HAPPY}Eye;
typedef struct{float phase,walk,tuck,flap,peck,mouth;int eye;}Pose;
typedef struct Breed{
  const char *name,*blurb;float hp,spd,pow,sc,hw,ry,lie;uint32_t col;
  void(*draw)(const Pose*);int st[3];
}Breed;
#define NBREEDS 6
extern Breed BREEDS[NBREEDS];
void bird_init(void);
void draw_bird(const Breed *b,float x,float y,int flip,float rot,float sy,const Pose *p,float scale);

/* controller input, platform independent */
enum{B_UP=1,B_DOWN=2,B_LEFT=4,B_RIGHT=8,B_CROSS=16,B_CIRCLE=32,B_SQUARE=64,B_TRIANGLE=128,B_L1=256,B_R1=512,B_L2=1024,B_R2=2048,B_OPTIONS=4096};
typedef struct{unsigned buttons;float lx,ly;int connected;}Input;   /* lx,ly in -1..1 (down is +) */

void game_init(void);
void game_frame(const Input *in1,const Input *in2,float dt);   /* in2 = 2nd controller (may be NULL); update + render into gx_buf() */
void game_set_autoplay(int on);
void game_debug_start(int mode,int p1,int p2,int diff);
int  game_debug_phase(void);
int  game_debug_stage(void);
void game_set_render(int on);
void game_debug_weaken(void);
void game_debug_cmd(int cmd,int a);
int game_music_track(void);  /* -1 silence, 0 menu/world, 1 fight */
float game_debug_x(int slot);float game_debug_hp(int slot);
int game_debug_st(int slot);
int game_debug_blocked(float x,float y);float game_debug_npc(int i,int c);
