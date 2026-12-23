
#define _POSIX_C_SOURCE 199309L
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <time.h>

#define W 1080
#define H 1056
static unsigned px[H*W];
static float clampf(float v,float lo,float hi){return v<lo?lo:v>hi?hi:v;}

static double now_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}

/* the wipe + the rounded-box pixel pass, copied from draw.c */
static void frame(float pill_w,float pill_h,float panel_h,float bright){
    int bx0=60,bx1=560,y1=(int)(6+pill_h+panel_h+3);
    /* 1) wipe last frame */
    for(int y=0;y<y1;y++) memset(&px[y*W+bx0],0,(size_t)(bx1-bx0)*4);
    /* 2) every pixel of the box */
    float cx=W/2.0f, box_h=pill_h+panel_h, cy=6+box_h/2, pill_cy=6+pill_h/2;
    float left=cx-pill_w/2,right=cx+pill_w/2, corner=24;
    for(int y=0;y<y1;y++){
        float fy=y+0.5f;
        for(int x=bx0;x<bx1;x++){
            unsigned *p=&px[y*W+x];
            float fx=x+0.5f;
            float qx=fabsf(fx-cx)-(pill_w/2-corner), qy=fabsf(fy-cy)-(box_h/2-corner);
            float ox=qx>0?qx:0, oy=qy>0?qy:0, in=qx>qy?qx:qy;
            float d=sqrtf(ox*ox+oy*oy)+(in<0?in:0)-corner;
            float inside=clampf(0.5f-d,0,1);
            if(inside<=0){*p=0;continue;}
            float tr=(((*p>>16)&255))/255.0f, tg=(((*p>>8)&255))/255.0f, tb=((*p)&255)/255.0f;
            float cov=tr>tg?(tr>tb?tr:tb):(tg>tb?tg:tb);
            float R=0*(1-cov)+tr*255,G=0*(1-cov)+tg*255,B=0*(1-cov)+tb*255;
            float a=inside*bright;
            *p=((unsigned)(a*255)<<24)|((unsigned)(R*a)<<16)|((unsigned)(G*a)<<8)|((unsigned)(B*a));
        }
    }
    /* 3) the preview card: 300x300 with the same rounded-rect math */
    for(int y=0;y<300;y++)for(int x=0;x<300;x++){
        float fx=x+0.5f,fy=y+0.5f,ccx=150,ccy=150;
        float qx=fabsf(fx-ccx)-(150-8),qy=fabsf(fy-ccy)-(150-8);
        float ox=qx>0?qx:0,oy=qy>0?qy:0,in=qx>qy?qx:qy;
        float d=sqrtf(ox*ox+oy*oy)+(in<0?in:0)-8;
        float inside=clampf(0.5f-d,0,1);
        if(inside<=0)continue;
    }
}

int main(void){
    double t0,t1;
    /* panel open: 460 wide, full panel height */
    t0=now_ms(); for(int i=0;i<60;i++) frame(460,36,880,1.0f); t1=now_ms();
    printf("panel open  : %6.2f ms per frame  (%.1f ms/s at 60fps = %.0f%% of a core)\n",(t1-t0)/60,(t1-t0),(t1-t0)/10);   /* 1000 ms in a second = 100% */
    /* panel closed: just the pill */
    t0=now_ms(); for(int i=0;i<60;i++) frame(120,36,0,1.0f); t1=now_ms();
    printf("pill only   : %6.2f ms per frame\n",(t1-t0)/60);
    /* the memory the layered window pushes to the compositor */
    printf("layered window surface : %d x %d px = %.2f MB per upload\n",W,H,(double)W*H*4/1048576.0);
    printf("at 60 fps that is      : %.0f MB/s into DWM, %.1f Mpx/s of per-pixel-alpha compositing\n",(double)W*H*4*60/1048576.0,(double)W*H*60/1e6);
    return 0;
}
