#define FT_HISTORY 96
static unsigned ft_history[FT_HISTORY], ft_head, ft_count, compact_ft;
static SceUID ft_pid=-1;
static unsigned ft_generation, ft_last;
static bool ft_valid;
static int compact_fps=-1;
static unsigned fps_sum,fps_count;
static uint32_t cpu_snapshot=0xFFFFFFFFU;
static unsigned cpu_mask_last;
static bool cpu_baseline;
uint32_t psvs_perf_get_cpu_snapshot(void) { return __atomic_load_n(&cpu_snapshot,__ATOMIC_ACQUIRE); }
unsigned psvs_perf_get_frametime(void) { return compact_ft; }
unsigned psvs_perf_get_history(unsigned *out,unsigned cap) {
    unsigned n=ft_count<cap?ft_count:cap;
    for(unsigned i=0;i<n;i++) out[i]=ft_history[(ft_head+FT_HISTORY-n+i)%FT_HISTORY];
    return n;
}
void psvs_perf_calc_fps(void) {
    unsigned now=ksceKernelGetProcessTimeLowCore();
    unsigned gen=psvs_gui_generation();
    unsigned dt=now-ft_last;
    ft_last=now;
    if(!ft_valid || ft_pid!=g_pid || ft_generation!=gen || dt>5000000) {
        ft_valid=true;ft_pid=g_pid;ft_generation=gen;
        ft_head=ft_count=compact_ft=fps_sum=fps_count=0;
        compact_fps=-1;
        return;
    }
    if(!dt) return;
    compact_ft=dt;
    ft_history[ft_head]=dt;ft_head=(ft_head+1)%FT_HISTORY;
    if(ft_count<FT_HISTORY) ft_count++;
    fps_sum+=dt;fps_count++;
}
int psvs_perf_publish_fps(void) {
    // Called exactly when the slow HUD snapshot is rebuilt. This avoids
    // two independent 1 Hz clocks and an extra second of display latency.
    if(fps_count && fps_sum) {
        compact_fps=(int)(((uint64_t)1000000U*fps_count+fps_sum/2)/fps_sum);
        fps_sum=fps_count=0;
    } else if(!ft_count) compact_fps=-1;
    return compact_fps;
}
int psvs_perf_get_fps(void) { return compact_fps; }
int psvs_perf_get_load(int core) {
    if(core<0 || core>3) return -1;
    unsigned p=(psvs_perf_get_cpu_snapshot()>>(core*8))&255;
    return p<=100?(int)p:-1;
}
int psvs_perf_get_peak(void) { return -1; }
psvs_battery_t *psvs_perf_get_batt(void) { return &g_perf_batt; }
psvs_memory_t *psvs_perf_get_memusage(void) { return &g_perf_memusage; }

void psvs_perf_poll_cpu(void) {
    unsigned now=ksceKernelGetProcessTimeLowCore();
    unsigned dt=now-g_perf_tick_last;
    if(cpu_baseline && dt<1000000) return;
    SceKernelSystemInfo info={0};
    info.size=sizeof(info);
    if(!SceThreadmgrForDriver_0x7E280B69 || SceThreadmgrForDriver_0x7E280B69(&info)<0) {
        __atomic_store_n(&cpu_snapshot,0xFFFFFFFFU,__ATOMIC_RELEASE);
        cpu_baseline=false;return;
    }
    uint32_t packed=0;
    unsigned mask=info.activeCpuMask&15;
    for(unsigned i=0;i<4;i++) {
        unsigned p=255;
        if(cpu_baseline && dt && dt<=2000000 && (mask&(1U<<i)) && (cpu_mask_last&(1U<<i))) {
            uint64_t idle=info.cpuInfo[i].idleClock-g_perf_idle_clock_last[i];
            if(idle<=dt) p=(unsigned)(((uint64_t)(dt-idle)*100+dt/2)/dt);
        }
        g_perf_idle_clock_last[i]=info.cpuInfo[i].idleClock;
        packed|=p<<(i*8);
    }
    cpu_mask_last=mask;g_perf_tick_last=now;cpu_baseline=true;
    __atomic_store_n(&cpu_snapshot,packed,__ATOMIC_RELEASE);
}
static SceUID mem_pid=-1;
static unsigned mem_tick;
void psvs_perf_poll_memory(void) {
    unsigned now=ksceKernelGetProcessTimeLowCore();
    if(mem_pid==g_pid && now-mem_tick<1000000) return;
    mem_pid=g_pid;mem_tick=now;
    uint32_t cas=(uint32_t)ksceKernelSysrootGetCurrentAddressSpaceCB();
    memset(&g_perf_memusage,0,sizeof(g_perf_memusage));
    if(!cas || !SceSysmemForKernel_0x3650963F) return;
    SceSysmemAddressSpaceInfo info;
    uint32_t id=*(uint32_t *)(cas+328);
    if(id && SceSysmemForKernel_0x3650963F(id,&info)>=0 && info.free<=info.total) {
        g_perf_memusage.main_free=info.free;g_perf_memusage.main_total=info.total;
    }
    id=*(uint32_t *)(cas+332);
    if(id && SceSysmemForKernel_0x3650963F(id,&info)>=0 && info.free<=info.total) {
        g_perf_memusage.cdram_free=info.free;g_perf_memusage.cdram_total=info.total;
    }
    id=*(uint32_t *)(cas+316);
    if(id && SceSysmemForKernel_0x3650963F(id,&info)>=0 && info.free<=info.total) {
        g_perf_memusage.phycont_free=info.free;g_perf_memusage.phycont_total=info.total;
    }
}

