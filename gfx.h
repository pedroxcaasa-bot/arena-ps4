/* Tiny anti-aliased software renderer (signed-distance shapes). Logical canvas is 1280x720; the
   real buffer can be any multiple of it (KS = buffer width / 1280). */
#pragma once
#include <stdint.h>
#define LW 1280
#define LH 720
void gx_init(int w,int h);
uint32_t *gx_buf(void);
int gx_w(void);
int gx_h(void);
void gx_store_bg(void);
void gx_load_bg(void);
void gx_clear(uint32_t c);
void gx_identity(void);
void gx_origin(float x,float y);
void gx_mat(float a,float b,float c,float d,float tx,float ty);
void gx_bird_mat(float x,float y,float s,int flip,float sy,float rotdeg);
void gx_alpha(float a);
void gx_ellipse(float cx,float cy,float rx,float ry,float angdeg,uint32_t fill,float ol);
void gx_line(float x0,float y0,float x1,float y1,float w,uint32_t col);
void gx_lines(const float *pts,int n,uint32_t col,float w);
void gx_quad(float x0,float y0,float cx,float cy,float x1,float y1,uint32_t col,float w);
void gx_poly(const float *pts,int n,uint32_t fill,float ol);
void gx_stripe(float x0,float y0,float x1,float y1,float w,uint32_t col,float ex,float ey,float erx,float ery,float eang);
void gx_rrect(float x,float y,float w,float h,float r,uint32_t fill,float ol,uint32_t olcol);
void gx_fillrect(float x,float y,float w,float h,uint32_t col,float alpha);
void gx_star(float cx,float cy,float R,int spikes,float rot,uint32_t fill,uint32_t ol);
void gx_text(const char *s,float x,float y,float size,uint32_t fill,uint32_t stroke,float sw,int align);
float gx_text_w(const char *s,float size);
int gx_text_wrap(const char *s,float x,float y,float maxw,float size,float lineh,uint32_t fill,int draw);
void gx_wrap_align(int a); /* 0=center 1=left 2=right for gx_text_wrap */
