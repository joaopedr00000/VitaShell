/*
 * Experimental read-only SGX clock-activity sampler for retail Vita.
 * Driver acquisition/signature approach adapted from
 * shoui520/psp2-cex-gpues4-prof (MIT, see GPU-PROF-LICENSE).
 * No MMIO writes, no GPU counter reconfiguration, no hooks.
 * Clock activity is a proxy, NOT calibrated GPU busy time.
 */
#include <vitasdkkern.h>
#include <taihen.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "gpu_activity.h"

int module_get_offset(SceUID pid, SceUID modid, int segment, size_t offset, uintptr_t *address);
int ksceKernelIsAccessibleRange(int mode, const void *address, SceSize size);
SceUInt32 ksceKernelGetProcessTimeLowCore(void);
static uintptr_t code_base, data_base;
static int (*power_try)(int,int);
static void (*power_unlock)(int);
static uintptr_t (*device_node)(void);
static uintptr_t (*power_lookup)(uintptr_t,uintptr_t,uint32_t);
static uint32_t (*init_state)(int);
static unsigned enabled, initialized, last_tick, samples, busy_samples, published_tick;
static int activity=-1;
static const struct { uint32_t offset; unsigned char bytes[8]; } signatures[]={
    {0x4018, {0x01,0x28,0x04,0xd0,0x02,0x28,0x04,0xd0}},
    {0x4040, {0x08,0xb5,0x01,0x46,0x03,0x4b,0x18,0x68}},
    {0x4058, {0x17,0x4b,0x2d,0xe9,0xf0,0x41,0x05,0x46}},
    {0x9044, {0x01,0x4b,0x18,0x68,0x70,0x47,0x00,0xbf}},
    {0x2cd4, {0x0e,0xb4,0x03,0x46,0x77,0xb5,0x00,0x20}},
    {0x2d94, {0x43,0x69,0x0a,0x68,0x93,0x42,0x18,0xbf}},
};
static bool valid(uintptr_t p,unsigned n) {
    return p && !(p&3) && ksceKernelIsAccessibleRange(3,(const void *)p,n)>=0;
}
static uint32_t word(uintptr_t p,unsigned off) {return *(volatile uint32_t *)(p+off);}
void psvs_gpu_init(void) {
    // Only explicitly opted-in devices attempt the experimental MMIO read.
    SceUID fd=ksceIoOpen("ur0:data/psvshell-gpu-experimental",SCE_O_RDONLY,0);
    if(fd<0) return;
    ksceIoClose(fd);
    tai_module_info_t m;
    memset(&m,0,sizeof(m));m.size=sizeof(m);
    if(taiGetModuleInfoForKernel(KERNEL_PID,"SceGpuEs4",&m)<0) return;
    if(m.module_nid!=0xc0f361a3 && m.module_nid!=0x237202cb) return;
    uintptr_t end;
    if(module_get_offset(KERNEL_PID,m.modid,0,0,&code_base)<0 ||
       module_get_offset(KERNEL_PID,m.modid,0,0x904b,&end)<0 ||
       module_get_offset(KERNEL_PID,m.modid,1,0,&data_base)<0 ||
       module_get_offset(KERNEL_PID,m.modid,1,0x41e3,&end)<0) return;
    for(unsigned i=0;i<sizeof(signatures)/sizeof(signatures[0]);i++)
        if(memcmp((void *)(code_base+signatures[i].offset),signatures[i].bytes,8)) return;
    power_try=(void *)((code_base+0x4058)|1);
    power_unlock=(void *)((code_base+0x4040)|1);
    device_node=(void *)((code_base+0x9044)|1);
    power_lookup=(void *)((code_base+0x2cd4)|1);
    init_state=(void *)((code_base+0x4018)|1);
    enabled=1;
}
// -1: unavailable/lock busy; 0: no selected rendering clocks active;
// 1: one or more rendering clocks active in this instantaneous sample.
static int sample(void) {
    if(!enabled || !init_state(1) || !init_state(2)) return -1;
    if(power_try(-3,0)) return -1;
    int result=-1;
    uintptr_t sys=word(data_base,0x41e0),node=device_node();
    if(!valid(sys,0x24)||!valid(node,0x58)) goto done;
    uintptr_t power=power_lookup(word(sys,0x20),(code_base+0x2d94)|1,word(node,8));
    if(!valid(power,0x20)||word(power,0x1c)!=0) goto done;
    uintptr_t info=word(node,0x54);
    if(!valid(info,0x24)||!word(info,0x20)) goto done;
    uintptr_t regs=word(info,0x14);
    // Known SGX MP4 layout from retail profiler, no physical mapping guess.
    if(!regs || (regs&3) || (word(regs,0x4000)&3u)!=3u) goto done;
    // SGX543 EUR_CR_CLKGATESTATUS, shader/geometry/raster clock bits.
    // Generic SGX register documentation; Vita-specific meaning needs calibration.
    const uint32_t mask=(1u<<0)|(1u<<1)|(1u<<4)|(1u<<6)|(1u<<11)|(1u<<15)|(1u<<20);
    uint32_t seen=0;
    __asm__ volatile("dmb sy" ::: "memory");
    for(unsigned c=0;c<4;c++) {
        uint32_t v=word(regs,0x8000u+c*0x4000u+8u);
        if(v==0xffffffffu) goto done;
        seen|=v&mask;
    }
    __asm__ volatile("dmb sy" ::: "memory");
    result=seen?1:0;
done:
    power_unlock(-3);
    return result;
}
void psvs_gpu_poll(bool visible) {
    if(!enabled) return;
    if(!visible) {
        initialized=0;samples=busy_samples=0;
        __atomic_store_n(&activity,-1,__ATOMIC_RELEASE);
        return;
    }
    unsigned now=ksceKernelGetProcessTimeLowCore();
    if(!initialized) {
        initialized=1;last_tick=published_tick=now;samples=busy_samples=0;
        return;
    }
    if(now-last_tick<10000) return;
    last_tick=now;
    int v=sample();
    if(v>=0){samples++;busy_samples+=(unsigned)v;}
    if(now-published_tick>=1000000) {
        // Require a substantial fraction of valid samples, otherwise N/A.
        int pct=samples>=60?(int)((busy_samples*100+samples/2)/samples):-1;
        __atomic_store_n(&activity,pct,__ATOMIC_RELEASE);
        samples=busy_samples=0;published_tick=now;
    }
}
int psvs_gpu_get_activity(void) {return __atomic_load_n(&activity,__ATOMIC_ACQUIRE);}
