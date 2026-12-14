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

#define HUD_W 368
#define HUD_H 136
#define BG 0x60000000U
#define BORDER 0xFF909090U
#define TEXT 0xFFFFFFFFU
#define GRID 0xFF777777U
#define TRACE 0xFFECECECU
#define HIST 96

static unsigned mode, generation, last_buttons;
static uint32_t pixels[HUD_H][HUD_W];
/* Stage all rows before writing, and avoid repeatedly blending an already
 * painted row when a game submits the same framebuffer without repainting. */
#define HUD_SLOTS 3
typedef struct {
    uintptr_t base;
    SceUID pid;
    unsigned pitch,width,height,format,age;
    unsigned valid[HUD_H];
    uint32_t original[HUD_H][HUD_W];
    uint32_t painted[HUD_H][HUD_W];
} HudSlot;
typedef struct {
    HudSlot slot[HUD_SLOTS];
    uint32_t incoming[HUD_H][HUD_W];
    uint32_t output[HUD_H][HUD_W];
} HudWorkspace;
static HudWorkspace *ws;
static SceUID ws_uid=-1;
static unsigned age,fast_tick;
static bool fast_valid;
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
int psvs_gui_init(void) {
    unsigned size=(sizeof(HudWorkspace)+4095U)&~4095U;
    ws_uid=ksceKernelAllocMemBlock("psvs_hud_stage",SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_RW,size,NULL);
    if(ws_uid<0) return ws_uid;
    int rc=ksceKernelGetMemBlockBase(ws_uid,(void **)&ws);
    if(rc<0 || !ws) {ksceKernelFreeMemBlock(ws_uid);ws_uid=-1;ws=NULL;return rc<0?rc:-1;}
    memset(ws,0,sizeof(*ws));
    return 0;
}
void psvs_gui_deinit(void) {
    if(ws_uid>=0) ksceKernelFreeMemBlock(ws_uid);
    ws_uid=-1;ws=NULL;
}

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
static int graph_y(unsigned us) { return 130-(int)((us>50000?50000:us)*23/50000); }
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
    snprintf(b,sizeof(b),"CPU1:%s CPU2:%s CPU3:%s CPU4:%s",c[0],c[1],c[2],c[3]); text(8,4,b);
    snprintf(b,sizeof(b),"CPU GEN: %s | FREQ: %s",total,cpuclk); text(8,18,b);
    int gpu=psvs_gpu_get_activity();
    if(gpu>=0) snprintf(b,sizeof(b),"GPU ACT~: %d%% | FREQ: %s",gpu,gpuclk);
    else snprintf(b,sizeof(b),"GPU: N/A | FREQ: %s",gpuclk);
    text(8,32,b);
    psvs_memory_t *m=psvs_perf_get_memusage();
    mem_row(46,"RAM",m->main_total,m->main_free);
    mem_row(60,"VRAM",m->cdram_total,m->cdram_free);
    mem_row(74,"PHYCONT",m->phycont_total,m->phycont_free);
    text(8,112,"FT 0-50ms:");
}
static void hud_update_frame_metrics(void) {
    // Only clear/redraw the 500 ms FPS and frametime fields.
    // These regions are inside the background, away from the rounded border.
    for(int y=88;y<102;y++)
        for(int x=8;x<HUD_W-8;x++) pixels[y][x]=BG;
    for(int y=107;y<=130;y++)
        for(int x=104;x<HUD_W-8;x++) pixels[y][x]=BG;
    char b[48];
    int fps=psvs_perf_get_fps();
    if(fps>=0) snprintf(b,sizeof(b),"FPS: %d",fps);
    else snprintf(b,sizeof(b),"FPS: --");
    text(8,88,b);
    unsigned ft=psvs_perf_get_frametime();
    if(ft) snprintf(b,sizeof(b),"| FRAMETIME: %u.%03u ms",ft/1000,ft%1000);
    else snprintf(b,sizeof(b),"| FRAMETIME: -- ms");
    text(104,88,b);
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
static int fb_valid(const SceDisplayFrameBuf *fb) {
    return ws && fb && fb->pixelformat==0 && fb->base && fb->pitch>=fb->width &&
        fb->width>=HUD_W+12 && fb->height>=HUD_H+12 &&
        fb->width<=1920 && fb->height<=1088 && fb->pitch<=4096;
}
static uintptr_t row_address(const SceDisplayFrameBuf *fb,unsigned y) {
    return (uintptr_t)fb->base+4*((y+6)*fb->pitch+6);
}
static int slot_match(const HudSlot *s,const SceDisplayFrameBuf *fb,SceUID pid) {
    return s->base==(uintptr_t)fb->base && s->pid==pid && s->pitch==fb->pitch &&
        s->width==fb->width && s->height==fb->height && s->format==fb->pixelformat;
}
static HudSlot *find_slot(const SceDisplayFrameBuf *fb,SceUID pid,int create) {
    HudSlot *victim=&ws->slot[0];
    for(unsigned i=0;i<HUD_SLOTS;i++) {
        HudSlot *s=&ws->slot[i];
        if(s->base && s->pid!=pid) {s->base=0;memset(s->valid,0,sizeof(s->valid));}
        if(slot_match(s,fb,pid)) return s;
        if(!s->base || (victim->base && (unsigned)(age-s->age)>(unsigned)(age-victim->age))) victim=s;
    }
    if(!create) return NULL;
    victim->base=(uintptr_t)fb->base;victim->pid=pid;victim->pitch=fb->pitch;
    victim->width=fb->width;victim->height=fb->height;victim->format=fb->pixelformat;
    memset(victim->valid,0,sizeof(victim->valid));
    return victim;
}
static uint32_t tint(uint32_t bg) {
    // Keep 75% of original RGB (25% darkening), with a neutral gray tint.
    return (bg&0xff000000U)+((bg&0x00fefefeU)>>1)+((bg&0x00fcfcfcU)>>2)+0x00060606U;
}
static void composite(const SceDisplayFrameBuf *fb,int show) {
    if(!fb_valid(fb)) return;
    HudSlot *s=find_slot(fb,ksceKernelGetProcessId(),show);
    if(!s) return;
    s->age=++age;
    // Abort before modifying anything when a source row cannot be copied.
    for(unsigned y=0;y<HUD_H;y++) {
        if(ksceKernelCopyFromUser(ws->incoming[y],(const void *)row_address(fb,y),sizeof(ws->incoming[y]))<0) return;
    }
    for(unsigned y=0;y<HUD_H;y++) {
        const uint32_t *in=ws->incoming[y];
        int same=s->valid[y] && !memcmp(in,s->painted[y],sizeof(s->painted[y]));
        if(!same) {
            memcpy(s->original[y],in,sizeof(s->original[y]));
            s->valid[y]=0;
        }
        for(unsigned x=0;x<HUD_W;x++) {
            uint32_t bg=s->original[y][x],fg=pixels[y][x];
            uint32_t out=bg;
            if(show) {
                if(fg==BG) out=tint(bg);
                else if(fg) out=(bg&0xff000000U)|(fg&0x00ffffffU);
            }
            ws->output[y][x]=out;
        }
    }
    // Commit contiguous rows only after the complete HUD has been staged.
    // Keep a record of completed rows in case a user copy fails.
    for(unsigned y=0;y<HUD_H;y++) {
        if(!memcmp(ws->incoming[y],ws->output[y],sizeof(ws->output[y]))) continue;
        if(ksceKernelCopyToUser((void *)row_address(fb,y),ws->output[y],sizeof(ws->output[y]))<0) break;
        memcpy(s->painted[y],ws->output[y],sizeof(s->painted[y]));
        s->valid[y]=show;
    }
    if(!show) {s->base=0;memset(s->valid,0,sizeof(s->valid));}
}
void psvs_gui_compact(const SceDisplayFrameBuf *fb) {
    if(!fb_valid(fb)) return;
    unsigned now=ksceKernelGetProcessTimeLowCore(),gen=psvs_gui_generation();
    bool reset=!hud_valid || hud_pid!=g_pid || hud_gen!=gen;
    if(reset || now-hud_tick>=1000000U) {
        hud_valid=true;hud_pid=g_pid;hud_gen=gen;
        hud_tick=reset?now:hud_tick+((now-hud_tick)/1000000U)*1000000U;hud_build();
        // hud_build clears the fast fields, so rebuild those on this frame too.
        fast_valid=false;
    }
    if(!fast_valid || now-fast_tick>=500000U) {
        fast_valid=true;fast_tick=hud_tick+((now-hud_tick)/500000U)*500000U;hud_update_frame_metrics();
    }
    composite(fb,1);
}
void psvs_gui_restore(const SceDisplayFrameBuf *fb) {
    if(ws) composite(fb,0);
}
