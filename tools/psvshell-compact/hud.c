/* Single translucent performance HUD. Derived from Electry's PSVshell;
 * retain the original Terminus font license and upstream attribution. */
#include <vitasdkkern.h>
#include <taihen.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "gui.h"
#include "gui_font_ter-u14b.h"
#include "perf.h"
#include "oc.h"
#include "gpu_activity.h"
SceUInt32 ksceKernelGetProcessTimeLowCore(void);

#define HUD_W 440
#define HUD_H 154
#define BG 0x80000000U
#define BORDER 0xFFAAAAAAU
#define TEXT 0xFFFFFFFFU
#define GRID 0xFF777777U
#define TRACE 0xFFECECECU
#define HIST 96

static unsigned mode, generation, last_buttons;
static uint32_t pixels[HUD_H][HUD_W];
static uint32_t row[HUD_W];
static unsigned hud_tick,hud_gen;
static SceUID hud_pid=-1;
static bool hud_valid;

psvs_gui_mode_t psvs_gui_get_mode(void) {
    return __atomic_load_n(&mode,__ATOMIC_ACQUIRE) ? PSVS_GUI_MODE_OSD : PSVS_GUI_MODE_HIDDEN;
}
unsigned psvs_gui_generation(void) { return __atomic_load_n(&generation,__ATOMIC_ACQUIRE); }
void psvs_gui_input_check(uint32_t buttons) {
    const unsigned up=SCE_CTRL_SELECT|SCE_CTRL_UP, down=SCE_CTRL_SELECT|SCE_CTRL_DOWN;
    const bool up_edge=(buttons&up)==up && (last_buttons&up)!=up;
    const bool down_edge=(buttons&down)==down && (last_buttons&down)!=down;
    unsigned old=__atomic_load_n(&mode,__ATOMIC_RELAXED);
    unsigned next=down_edge?0:up_edge?1:old;
    if(next!=old) {
        __atomic_add_fetch(&generation,1,__ATOMIC_RELEASE);
        __atomic_store_n(&mode,next,__ATOMIC_RELEASE);
    }
    last_buttons=buttons;
}
int psvs_gui_init(void) { return 0; }
void psvs_gui_deinit(void) {}

static void put(int x,int y,uint32_t v) {
    if((unsigned)x<HUD_W && (unsigned)y<HUD_H) pixels[y][x]=v;
}
static void text(int x,int y,const char *str) {
    while(*str && x+8<HUD_W-3) {
        unsigned char c=(unsigned char)*str++;
        if(c>=32 && c<127) for(int i=0;i<14;++i) {
            unsigned char bits=FONT_TER_U14B[c*14+i];
            for(int j=0;j<8;++j) if(bits&(0x80>>j)) put(x+j,y+i,TEXT);
        }
        x+=8;
    }
}
static void fmt_percent(char *s,unsigned cap,unsigned v) {
    if(v<=100) snprintf(s,cap,"%u%%",v);
    else snprintf(s,cap,"N/A");
}
static void fmt_clock(char *s,unsigned cap,int v) {
    if(v>0) snprintf(s,cap,"%d MHz",v);
    else snprintf(s,cap,"N/A");
}
static void mem_row(int y,const char *label,uint32_t total,uint32_t free) {
    char b[64];
    if(total && free<=total) {
        uint32_t used=total-free;
        unsigned pct=(unsigned)(((uint64_t)used*100+total/2)/total);
        snprintf(b,sizeof(b),"%s: %u / %u MiB (%u%%)",label,used>>20,total>>20,pct);
    } else snprintf(b,sizeof(b),"%s: N/A",label);
    text(8,y,b);
}
static int absi(int n) { return n<0?-n:n; }
static void line(int x0,int y0,int x1,int y1,uint32_t color) {
    int dx=absi(x1-x0),dy=-absi(y1-y0),sx=x0<x1?1:-1,sy=y0<y1?1:-1,e=dx+dy;
    for(;;) {
        put(x0,y0,color);
        if(x0==x1 && y0==y1) break;
        int e2=2*e;
        if(e2>=dy){e+=dy;x0+=sx;}
        if(e2<=dx){e+=dx;y0+=sy;}
    }
}
static int graph_y(unsigned us) { return 148-(int)((us>50000?50000:us)*29/50000); }
static void hud_build(void) {
    for(int y=0;y<HUD_H;y++) for(int x=0;x<HUD_W;x++) {
        int a=x<HUD_W-1-x?x:HUD_W-1-x;
        int b=y<HUD_H-1-y?y:HUD_H-1-y;
        pixels[y][x]=a+b<5?0:(a==0||b==0||a+b==5)?BORDER:BG;
    }
    char b[64],c[4][8],total[8],cpuclk[16],gpuclk[16];
    unsigned packed=psvs_perf_get_cpu_snapshot(),sum=0,ncpu=0;
    for(unsigned i=0;i<4;i++) {
        unsigned p=(packed>>(i*8))&255;
        fmt_percent(c[i],sizeof(c[i]),p);
        if(p<=100){sum+=p;ncpu++;}
    }
    fmt_percent(total,sizeof(total),ncpu?(sum+ncpu/2)/ncpu:255);
    fmt_clock(cpuclk,sizeof(cpuclk),psvs_oc_get_freq(PSVS_OC_DEVICE_CPU));
    fmt_clock(gpuclk,sizeof(gpuclk),psvs_oc_get_freq(PSVS_OC_DEVICE_GPU_ES4));
    snprintf(b,sizeof(b),"CPU1 %s | CPU2 %s | CPU3 %s | CPU4 %s",c[0],c[1],c[2],c[3]); text(8,5,b);
    snprintf(b,sizeof(b),"CPU GEN: %s | FREQ: %s",total,cpuclk); text(8,21,b);
    int gpu=psvs_gpu_get_activity();
    if(gpu>=0) snprintf(b,sizeof(b),"GPU ACT~: %d%% | FREQ: %s",gpu,gpuclk);
    else snprintf(b,sizeof(b),"GPU: N/A | FREQ: %s",gpuclk);
    text(8,37,b);
    psvs_memory_t *m=psvs_perf_get_memusage();
    mem_row(53,"RAM",m->main_total,m->main_free);
    mem_row(69,"VRAM",m->cdram_total,m->cdram_free);
    mem_row(85,"PHYCONT",m->phycont_total,m->phycont_free);
    text(296,85,"SWAP: N/A");
    // Snapshot FPS together with the other one-second metrics.
    int fps=psvs_perf_publish_fps();
    if(fps>=0) snprintf(b,sizeof(b),"FPS: %d",fps);
    else snprintf(b,sizeof(b),"FPS: --");
    text(8,101,b);
    text(8,126,"FT 0-50ms:");
}
static void hud_update_frametime(void) {
    // Only clear/redraw the live frametime fields; leave slow metrics intact.
    // These regions are inside the background, away from the rounded border.
    for(int y=101;y<115;y++)
        for(int x=104;x<HUD_W-8;x++) pixels[y][x]=BG;
    for(int y=119;y<=148;y++)
        for(int x=104;x<HUD_W-8;x++) pixels[y][x]=BG;
    char b[48];
    unsigned ft=psvs_perf_get_frametime();
    if(ft) snprintf(b,sizeof(b),"| FRAMETIME: %u.%03u ms",ft/1000,ft%1000);
    else snprintf(b,sizeof(b),"| FRAMETIME: -- ms");
    text(104,101,b);
    for(int x=104;x<HUD_W-8;x+=4) {
        put(x,graph_y(16667),GRID);
        put(x,graph_y(33333),GRID);
    }
    unsigned hist[HIST],n=psvs_perf_get_history(hist,HIST);
    int prevx=0,prevy=0;
    for(unsigned i=0;i<n;i++) {
        int x=104+(int)((HUD_W-113)*(HIST-n+i)/(HIST-1));
        int y=graph_y(hist[i]);
        if(i) line(prevx,prevy,x,y,TRACE); else put(x,y,TRACE);
        prevx=x;prevy=y;
    }
}
void psvs_gui_compact(const SceDisplayFrameBuf *fb) {
    if(!fb || fb->pixelformat!=0 || !fb->base || fb->pitch<fb->width ||
       fb->width<HUD_W+12 || fb->height<HUD_H+12 ||
       fb->width>1920 || fb->height>1088 || fb->pitch>4096) return;
    // Slow metrics refresh at 1 Hz (or app/toggle change).
    // Frametime and its graph follow every accepted frame submission.
    unsigned now=ksceKernelGetProcessTimeLowCore(),gen=psvs_gui_generation();
    if(!hud_valid || hud_pid!=g_pid || hud_gen!=gen || now-hud_tick>=1000000) {
        hud_valid=true;hud_pid=g_pid;hud_gen=gen;hud_tick=now;hud_build();
    }
    hud_update_frametime();
    for(unsigned y=0;y<HUD_H;y++) {
        uintptr_t dst=(uintptr_t)fb->base+4*((y+6)*fb->pitch+6);
        if(ksceKernelCopyFromUser(row,(const void *)dst,sizeof(row))<0) break;
        for(unsigned x=0;x<HUD_W;x++) {
            uint32_t fg=pixels[y][x],bg=row[x];
            if(fg==BG) {
                // Cheap 50% black + subtle gray tint, preserve framebuffer alpha.
                row[x]=(bg&0xFF000000U)|(((bg&0x00FEFEFEU)>>1)+0x00101010U);
            } else if(fg) row[x]=fg;
        }
        if(ksceKernelCopyToUser((void *)dst,row,sizeof(row))<0) break;
    }
}
