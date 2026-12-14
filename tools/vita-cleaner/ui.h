/* Native 960x544 pixel renderer. No GPU libraries or console renderer. */
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "debugScreen.h"
#include "debugScreenFont.c"
#define W 960
#define H 544
#define FB_BYTES (2*1024*1024)
#define RGB(r,g,b) (0xff000000u|((unsigned)(b)<<16)|((unsigned)(g)<<8)|(unsigned)(r))
#define BG RGB(11,19,29)
#define PANEL RGB(24,38,52)
#define LIGHT RGB(42,58,72)
#define WHITE RGB(235,242,248)
#define MUTED RGB(163,185,201)
#define GREEN RGB(91,222,184)
#define BLUE RGB(36,82,120)
#define AMBER RGB(247,190,105)
static SceUID block=-1;
static uint32_t *base,*fb;
static unsigned back;
static int msg_y,msg_x;
static void rect(int x,int y,int w,int h,uint32_t color){
    int x2=x+w,y2=y+h;if(x<0)x=0;if(y<0)y=0;if(x2>W)x2=W;if(y2>H)y2=H;
    for(int j=y;j<y2;j++)for(int i=x;i<x2;i++)fb[j*W+i]=color;
}
static void glyph(int x,int y,unsigned char c,int sx,int sy,uint32_t color){
    if(c<32||c>126)c='?';
    const unsigned char *g=psvDebugScreenFont.glyphs+(unsigned)c*8;
    for(int j=0;j<8;j++)for(int i=0;i<8;i++)if(g[j]&(0x80>>i))rect(x+i*sx,y+j*sy,sx,sy,color);
}
static void text(int x,int y,const char *s,int sx,int sy,uint32_t color,int max){
    for(int n=0;*s&&n<max;s++,n++,x+=8*sx)glyph(x,y,(unsigned char)*s,sx,sy,color);
}
static void linef(int x,int y,uint32_t color,const char *fmt,...){
    char b[256];va_list ap;va_start(ap,fmt);vsnprintf(b,sizeof(b),fmt,ap);va_end(ap);text(x,y,b,1,2,color,(W-x-12)/8);
}
static int gui_init(void){
    block=sceKernelAllocMemBlock("cleaner-ui",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,FB_BYTES*2,NULL);
    if(block<0)return block;
    if(sceKernelGetMemBlockBase(block,(void **)&base)<0||!base){sceKernelFreeMemBlock(block);block=-1;return -1;}
    back=0;fb=base;return 0;
}
static void gui_present(void){
    SceDisplayFrameBuf d={0};d.size=sizeof(d);d.base=fb;d.pitch=W;d.pixelformat=SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;d.width=W;d.height=H;
    if(sceDisplaySetFrameBuf(&d,SCE_DISPLAY_SETBUF_NEXTFRAME)>=0)sceDisplayWaitVblankStart();
    uint32_t *old=fb;back^=1;fb=base+back*(FB_BYTES/4);
    memcpy(fb,old,W*H*4);
}
static void gui_end(void){
    // Do not free active scanout memory before process exit.
}
static void header(const char *section){
    for(int y=0;y<H;y++)rect(0,y,W,1,RGB(10+y/80,19+y/65,31+y/48));
    rect(0,0,W,66,PANEL);rect(0,64,W,2,GREEN);
    rect(24,16,34,34,GREEN);rect(31,23,20,20,PANEL);rect(36,28,10,10,GREEN);
    text(70,17,"CANGACO CLEANER",2,2,WHITE,30);
    text(70,39,"UTILITARIO DE MANUTENCAO",1,1,MUTED,40);
    text(616,24,section,1,2,GREEN,40);
}
static void footer(const char *s){rect(0,498,W,46,PANEL);text(24,513,s,1,2,MUTED,114);}
static void card(int x,int y,int w,int h,const char *title,const char *detail,int focus){
    rect(x,y+3,w,h,BG);rect(x,y,w,h,focus?BLUE:PANEL);
    rect(x,y,w,2,focus?GREEN:LIGHT);rect(x,y,4,h,focus?GREEN:LIGHT);
    rect(x+15,y+17,38,38,focus?GREEN:LIGHT);
    int cx=x+34,cy=y+36;
    if(y<300&&x<300){rect(cx-9,cy-5,18,15,BG);rect(cx-12,cy-9,24,3,BG);rect(cx-4,cy-13,8,3,BG);}
    else if(y<300){for(int j=0;j<2;j++)for(int i=0;i<2;i++)rect(cx-11+i*12,cy-11+j*12,9,9,BG);}
    else {rect(cx-12,cy-6,24,15,BG);rect(cx-12,cy-10,10,5,BG);}
    text(x+68,y+13,title,2,2,WHITE,(w-86)/16);
    text(x+68,y+40,detail,1,2,focus?WHITE:MUTED,(w-86)/8);
}
static void message_begin(void){
    header("DETALHES");rect(24,86,912,394,PANEL);msg_x=44;msg_y=108;
}
static int gui_printf(const char *fmt,...){
    char b[2048];va_list ap;va_start(ap,fmt);int rc=vsnprintf(b,sizeof(b),fmt,ap);va_end(ap);
    for(const unsigned char *p=(const unsigned char *)b;*p;p++){
        if(*p==27&&p[1]=='['){p+=2;while(*p&& !(*p>=0x40&&*p<=0x7e))p++;if(!*p)break;continue;}
        if(*p=='\n'){msg_x=44;msg_y+=20;continue;}
        if(msg_x>=908){msg_x=44;msg_y+=20;}
        if(msg_y<465){glyph(msg_x,msg_y,*p,1,2,WHITE);msg_x+=8;}
    }
    gui_present();return rc;
}
