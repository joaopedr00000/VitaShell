#!/usr/bin/env python3
"""Modify the original PSVshell source checkout, preserving its module and OC logic."""
from pathlib import Path
import sys
root=Path(sys.argv[1])
def edit(path, transform):
    p=root/path
    old=p.read_text()
    new=transform(old)
    if new==old: raise RuntimeError("No patch applied: "+path)
    p.write_text(new)
def replace(s,a,b):
    if s.count(a)!=1: raise RuntimeError("Unexpected source: "+a[:90])
    return s.replace(a,b,1)
def main(s):
    s=replace(s,"    if (mode == PSVS_GUI_MODE_FULL) {\n        psvs_perf_poll_memory();\n    }","    if (mode == PSVS_GUI_MODE_FULL || mode == PSVS_GUI_MODE_OSD) {\n        psvs_perf_poll_memory();\n    }")
    s=replace(s,"    if (mode == PSVS_GUI_MODE_OSD || mode == PSVS_GUI_MODE_FULL) {\n        psvs_gui_cpy(); // cpy from buffer\n    }","    if (mode == PSVS_GUI_MODE_OSD) {\n        psvs_gui_compact();\n    } else if (mode == PSVS_GUI_MODE_FULL) {\n        psvs_gui_cpy();\n    }")
    s=replace(s,"            if (mode == PSVS_GUI_MODE_OSD) {\n                psvs_gui_draw_osd_template();\n            } else if (mode == PSVS_GUI_MODE_FULL) {","            if (mode == PSVS_GUI_MODE_FULL) {")
    s=replace(s,"        // Draw OSD mode\n        if (mode == PSVS_GUI_MODE_OSD) {\n            psvs_gui_draw_osd_cpu();\n            psvs_gui_draw_osd_fps();\n            psvs_gui_draw_osd_batt();\n        }\n\n","")
    return s
edit("src/main.c",main)
edit("src/gui.h",lambda s:replace(s,"void psvs_gui_cpy();","void psvs_gui_cpy();\nvoid psvs_gui_compact(void);"))
edit("src/perf.h",lambda s:replace(s,"int psvs_perf_get_fps();","int psvs_perf_get_fps();\nint psvs_perf_get_total(void);\nunsigned psvs_perf_get_frametime(void);\nunsigned psvs_perf_get_history(unsigned *out, unsigned capacity);"))
def perf(s):
    s=replace(s,"static int g_perf_fps = 0;","""static int g_perf_fps = 0;
static volatile int compact_cpu = -1;
static unsigned compact_ft = 0;
#define FT_HISTORY 96
static unsigned ft_history[FT_HISTORY], ft_head, ft_count;
static SceUID ft_pid = -1;
static SceUID mem_pid = -1;
static unsigned mem_tick;
int psvs_perf_get_total(void) { return compact_cpu; }
unsigned psvs_perf_get_frametime(void) { return compact_ft; }
unsigned psvs_perf_get_history(unsigned *out, unsigned capacity) {
    unsigned n = ft_count < capacity ? ft_count : capacity;
    for (unsigned i=0; i<n; ++i)
        out[i]=ft_history[(ft_head+FT_HISTORY-n+i)%FT_HISTORY];
    return n;
}""")
    a=s.index("void psvs_perf_calc_fps() {")
    b=s.index("void psvs_perf_poll_cpu()",a)
    s=s[:a]+"""void psvs_perf_calc_fps() {
    SceUInt32 now=ksceKernelGetProcessTimeLowCore();
    unsigned dt=now-g_perf_tick_fps_last;
    g_perf_tick_fps_last=now;
    if (ft_pid!=g_pid || dt>1000000 || !dt || !ft_count && !compact_ft && !g_perf_frametime_n) {
        if(ft_pid!=g_pid || dt>1000000 || !dt) {
            ft_pid=g_pid; ft_count=ft_head=0; compact_ft=0;
            g_perf_fps=0; g_perf_frametime_sum=0; g_perf_frametime_n=0;
            return;
        }
    }
    compact_ft=dt;
    ft_history[ft_head]=dt; ft_head=(ft_head+1)%FT_HISTORY;
    if(ft_count<FT_HISTORY) ++ft_count;
    g_perf_frametime_sum+=dt;
    ++g_perf_frametime_n;
    if(g_perf_frametime_sum>=250000 || g_perf_frametime_n>=120) {
        g_perf_fps=(1000000U*g_perf_frametime_n+g_perf_frametime_sum/2)/g_perf_frametime_sum;
        g_perf_frametime_sum=0; g_perf_frametime_n=0;
    }
}

"""+s[b:]
    s=replace(s,"    SceThreadmgrForDriver_0x7E280B69(&info);","    if (!SceThreadmgrForDriver_0x7E280B69 || SceThreadmgrForDriver_0x7E280B69(&info)<0) { compact_cpu=-1; return; }")
    s=replace(s,"        for (int i = 0; i < 4; i++) {\n            g_perf_usage[i]","        int total=0, cores=0;\n        for (int i = 0; i < 4; i++) {\n            g_perf_usage[i]")
    s=replace(s,"            g_perf_idle_clock_last[i] = info.cpuInfo[i].idleClock;\n        }\n\n        g_perf_tick_last = tick_now;","            g_perf_idle_clock_last[i] = info.cpuInfo[i].idleClock;\n            if (info.activeCpuMask & (1U<<i)) { total+=g_perf_usage[i]; cores++; }\n        }\n        compact_cpu=(g_perf_tick_last && cores) ? (total+cores/2)/cores : -1;\n        g_perf_tick_last = tick_now;")
    s=replace(s,"    int max_usage = 0;\n    for (int i = 0; i < 4; i++) {","    if (!tick_q_diff) return;\n    int max_usage = 0;\n    for (int i = 0; i < 4; i++) {")
    a=s.index("void psvs_perf_poll_memory() {")
    b=s.index("void psvs_perf_poll_batt()",a)
    s=s[:a]+"""void psvs_perf_poll_memory() {
    unsigned now=ksceKernelGetProcessTimeLowCore();
    if(mem_pid==g_pid && now-mem_tick<500000) return;
    mem_pid=g_pid; mem_tick=now;
    uint32_t cas=(uint32_t)ksceKernelSysrootGetCurrentAddressSpaceCB();
    g_perf_memusage.main_free=g_perf_memusage.main_total=0;
    g_perf_memusage.cdram_free=g_perf_memusage.cdram_total=0;
    g_perf_memusage.phycont_free=g_perf_memusage.phycont_total=0;
    if(!cas || !SceSysmemForKernel_0x3650963F) return;
    SceSysmemAddressSpaceInfo info;
    uint32_t id=*(uint32_t *)(cas+328);
    if(id && SceSysmemForKernel_0x3650963F(id,&info)>=0 && info.free<=info.total) {
        g_perf_memusage.main_free=info.free; g_perf_memusage.main_total=info.total;
    }
    id=*(uint32_t *)(cas+332);
    if(id && SceSysmemForKernel_0x3650963F(id,&info)>=0 && info.free<=info.total) {
        g_perf_memusage.cdram_free=info.free; g_perf_memusage.cdram_total=info.total;
    }
    id=*(uint32_t *)(cas+316);
    if(id && SceSysmemForKernel_0x3650963F(id,&info)>=0 && info.free<=info.total) {
        g_perf_memusage.phycont_free=info.free; g_perf_memusage.phycont_total=info.total;
    }
    g_perf_memusage._has_changed=true;
}

"""+s[b:]
    return s
edit("src/perf.c",perf)
def gui(s):
    a=s.index("    // Toggle menu\n")
    b=s.index("    // In full menu",a)
    s=s[:a]+"""    // The compact HUD is the first mode; keep the original clock menu and FPS mode.
    if (buttons & SCE_CTRL_SELECT) {
        if (buttons_new & SCE_CTRL_UP) {
            switch(g_gui_mode) {
                case PSVS_GUI_MODE_HIDDEN: g_gui_mode=PSVS_GUI_MODE_OSD; break;
                case PSVS_GUI_MODE_OSD: g_gui_mode=PSVS_GUI_MODE_FULL; break;
                case PSVS_GUI_MODE_FULL: g_gui_mode=PSVS_GUI_MODE_FPS; break;
                default: g_gui_mode=PSVS_GUI_MODE_HIDDEN; break;
            }
            g_gui_mode_changed=true;
        } else if (buttons_new & SCE_CTRL_DOWN) {
            switch(g_gui_mode) {
                case PSVS_GUI_MODE_HIDDEN: g_gui_mode=PSVS_GUI_MODE_FPS; break;
                case PSVS_GUI_MODE_FPS: g_gui_mode=PSVS_GUI_MODE_FULL; break;
                case PSVS_GUI_MODE_FULL: g_gui_mode=PSVS_GUI_MODE_OSD; break;
                default: g_gui_mode=PSVS_GUI_MODE_HIDDEN; break;
            }
            g_gui_mode_changed=true;
        }
    }
"""+s[b:]
    return s+"""
/* RivaTuner-style compact OSD. Uses the original PSVshell framebuffer hook.
 * Alpha-blend into the original frame, never change the app's resolution.
 * GPU utilization is unavailable without a validated native counter backend.
 */
#define HUD_W 168
#define HUD_H 96
#define HUD_BG 0xBC000000U
#define HUD_RED 0xFF2828F3U
#define HUD_CYAN 0xFFE1B923U
#define HUD_GREEN 0xFF37DB29U
#define HUD_ORANGE 0xFF26A1FFU
#define HUD_PURPLE 0xFFE98BB3U
#define HUD_PINK 0xFFB391ECU
#define HUD_WHITE 0xFFFFFFFFU
static uint32_t compact_pixels[HUD_H][HUD_W];
static int compact_busy;
static unsigned compact_update;
static SceUID compact_pid=-1;
static void hud_text(int x,int y,const char *str,uint32_t color) {
    while(*str && x+8<=HUD_W-3) {
        unsigned char c=(unsigned char)*str++;
        if(c>=32 && c<127) for(int r=0;r<14;++r) {
            unsigned char bits=FONT_TER_U14B[c*14+r];
            for(int col=0;col<8;++col)
                if(bits&(0x80>>col)) compact_pixels[y+r][x+col]=color;
        }
        x+=8;
    }
}
static void hud_row(int y,const char *label,uint32_t color,const char *value) {
    hud_text(5,y,label,color); hud_text(45,y,value,HUD_ORANGE);
}
static void hud_mem(int y,const char *label,uint32_t color,unsigned total,unsigned free) {
    char value[24];
    if(total && free<=total) snprintf(value,sizeof(value),"%u/%u MB",(total-free)>>20,total>>20);
    else snprintf(value,sizeof(value),"N/A");
    hud_row(y,label,color,value);
}
static int hud_cut(int x,int y) {
    int a=x<HUD_W-1-x?x:HUD_W-1-x;
    int b=y<HUD_H-1-y?y:HUD_H-1-y;
    return a+b<4;
}
static void hud_build(void) {
    for(int y=0;y<HUD_H;y++) for(int x=0;x<HUD_W;x++) {
        int edge=(x==0||y==0||x==HUD_W-1||y==HUD_H-1);
        compact_pixels[y][x]=hud_cut(x,y)?0:edge?HUD_RED:HUD_BG;
    }
    char value[24];
    int cpu=psvs_perf_get_total(), clock=psvs_oc_get_freq(PSVS_OC_DEVICE_CPU);
    if(cpu>=0 && clock>0) snprintf(value,sizeof(value),"%d%% %d MHz",cpu,clock);
    else if(clock>0) snprintf(value,sizeof(value),"N/A %d MHz",clock);
    else snprintf(value,sizeof(value),"N/A");
    hud_row(3,"CPU",HUD_CYAN,value);
    clock=psvs_oc_get_freq(PSVS_OC_DEVICE_GPU_ES4);
    if(clock>0) snprintf(value,sizeof(value),"N/A %d MHz",clock);
    else snprintf(value,sizeof(value),"N/A");
    hud_row(17,"GPU",HUD_GREEN,value);
    psvs_memory_t *mem=psvs_perf_get_memusage();
    hud_mem(31,"RAM",HUD_CYAN,mem->main_total,mem->main_free);
    hud_mem(45,"VRAM",HUD_PURPLE,mem->cdram_total,mem->cdram_free);
    hud_text(5,59,"FPS",HUD_PINK);
    int fps=psvs_perf_get_fps();
    if(fps>0) snprintf(value,sizeof(value),"%d",fps); else snprintf(value,sizeof(value),"--");
    hud_text(45,59,value,HUD_WHITE);
    unsigned ft=psvs_perf_get_frametime();
    if(ft) snprintf(value,sizeof(value),"%u.%02u ms",ft/1000,(ft%1000)/10);
    else snprintf(value,sizeof(value),"-- ms");
    hud_text(77,59,value,HUD_PINK);
    unsigned points[96]; unsigned n=psvs_perf_get_history(points,96);
    int prev=-1,px=0;
    for(unsigned i=0;i<n;++i) {
        int x=5+(int)((HUD_W-11)*(96-n+i)/95);
        unsigned v=points[i]>50000?50000:points[i];
        int y=91-(int)(v*16/50000);
        if(prev>=0) {
            for(int xx=px;xx<=x;++xx) {
                int yy=prev+(y-prev)*(xx-px)/(x-px?x-px:1);
                compact_pixels[yy][xx]=HUD_PINK;
            }
        }
        compact_pixels[y][x]=HUD_PINK; prev=y;px=x;
    }
}
void psvs_gui_compact(void) {
    if(g_gui_fb.pixelformat!=0 || !g_gui_fb.base || g_gui_fb.pitch<g_gui_fb.width ||
       g_gui_fb.width<HUD_W+12 || g_gui_fb.height<HUD_H+12 ||
       g_gui_fb.width>1920 || g_gui_fb.height>1088 || g_gui_fb.pitch>4096) return;
    if(__atomic_exchange_n(&compact_busy,1,__ATOMIC_ACQUIRE)) return;
    unsigned now=ksceKernelGetProcessTimeLowCore();
    if(compact_pid!=g_pid || now-compact_update>=100000 || !compact_update) {
        compact_pid=g_pid; compact_update=now; hud_build();
    }
    uint32_t row[HUD_W];
    for(int y=0;y<HUD_H;++y) {
        uintptr_t dst=(uintptr_t)g_gui_fb.base+4*((y+6)*g_gui_fb.pitch+6);
        if(ksceKernelMemcpyUserToKernel(row,dst,sizeof(row))<0) break;
        for(int x=0;x<HUD_W;++x) {
            uint32_t fg=compact_pixels[y][x];
            unsigned alpha=fg>>24;
            if(alpha==255) row[x]=fg;
            else if(alpha) {
                uint32_t bg=row[x];
                unsigned keep=255-alpha;
                unsigned r=((bg&255)*keep+(fg&255)*alpha+127)/255;
                unsigned g=(((bg>>8)&255)*keep+((fg>>8)&255)*alpha+127)/255;
                unsigned b=(((bg>>16)&255)*keep+((fg>>16)&255)*alpha+127)/255;
                row[x]=(bg&0xFF000000U)|r|(g<<8)|(b<<16);
            }
        }
        if(ksceKernelMemcpyKernelToUser(dst,row,sizeof(row))<0) break;
    }
    __atomic_store_n(&compact_busy,0,__ATOMIC_RELEASE);
}
"""
edit("src/gui.c",gui)
print("Original PSVshell patched: compact OSD; original module/OC retained.")

# VitaSDK 2026 header/API compatibility; retain the underlying calls and ABI.
edit("src/main.c",lambda s:s.replace("bool ksceSblAimgrIsGenuineDolce();","int ksceSblAimgrIsGenuineDolce(void);").replace("ksceKernelMemcpyKernelToUser((uintptr_t)&pad_data[i].buttons","ksceKernelCopyToUser((void *)&pad_data[i].buttons"))
edit("src/gui.c",lambda s:s.replace("int vsnprintf(char *s, size_t n, const char *format, va_list arg);","int vsnprintf(char *s, size_t n, const char *format, va_list arg);\nSceUInt32 ksceKernelGetProcessTimeLowCore(void);").replace("ksceKernelMemcpyKernelToUser((uintptr_t)(px + xx)","ksceKernelCopyToUser((void *)(px + xx)").replace("ksceKernelMemcpyKernelToUser(\n            (uintptr_t)&","ksceKernelCopyToUser(\n            (void *)&").replace("ksceKernelMemcpyUserToKernel(row,dst","ksceKernelCopyFromUser(row,(const void *)dst").replace("ksceKernelMemcpyKernelToUser(dst,row","ksceKernelCopyToUser((void *)dst,row"))
