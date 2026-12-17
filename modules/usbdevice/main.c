/*
  VitaShell
  Copyright (C) 2015-2018, TheFloW

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/io/fcntl.h>
#include <psp2kern/udcd.h>
#include <psp2kern/kernel/threadmgr/misc.h>
#include <stdint.h>

#include <stdio.h>
#include <string.h>

#include <taihen.h>

static tai_hook_ref_t ksceIoOpenRef;
static tai_hook_ref_t ksceIoReadRef;

static tai_hook_ref_t ksceIoWriteRef;
static SceUID hooks[4] = {-1,-1,-1,-1};
static int first = 1;

// Only the USB mass-storage driver's synchronous I/O imports are measured.
// 32-bit lock-free counters avoid heap allocation and log I/O in hot paths.
// Sectors+remainder support up to 2 TiB per direction without 64-bit atomics.
typedef struct { uint32_t calls, sectors, tail, errors, short_io, max_request, busy_us, bins[5]; } UsbStats;
static UsbStats reads, writes;
static uint32_t begin_us;
static void sample(UsbStats *s, SceSize size, int res, uint32_t elapsed) {
  __atomic_fetch_add(&s->calls,1,__ATOMIC_RELAXED);
  __atomic_fetch_add(&s->busy_us,elapsed,__ATOMIC_RELAXED);
  unsigned b=size<=4096?0:size<=16384?1:size<=65536?2:size<=262144?3:4;
  __atomic_fetch_add(&s->bins[b],1,__ATOMIC_RELAXED);
  uint32_t prev=__atomic_load_n(&s->max_request,__ATOMIC_RELAXED);
  while(size>prev && !__atomic_compare_exchange_n(&s->max_request,&prev,size,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED)){}
  if(res<0){__atomic_fetch_add(&s->errors,1,__ATOMIC_RELAXED);return;}
  if((SceSize)res<size)__atomic_fetch_add(&s->short_io,1,__ATOMIC_RELAXED);
  __atomic_fetch_add(&s->sectors,(uint32_t)res>>9,__ATOMIC_RELAXED);
  __atomic_fetch_add(&s->tail,(uint32_t)res&511u,__ATOMIC_RELAXED);
}
static void report(SceUID fd,const char *label,const UsbStats *s) {
  char line[300];
  int n=snprintf(line,sizeof(line),"%s calls=%u sectors512=%u tail_bytes=%u errors=%u short=%u max_request=%u busy_us_mod32=%u req_le4k=%u req_le16k=%u req_le64k=%u req_le256k=%u req_gt256k=%u\n",label,s->calls,s->sectors,s->tail,s->errors,s->short_io,s->max_request,s->busy_us,s->bins[0],s->bins[1],s->bins[2],s->bins[3],s->bins[4]);
  if(n>0 && n<(int)sizeof(line))ksceIoWrite(fd,line,n);
}
static void saveStats(void) {
  SceUID fd=ksceIoOpen("ur0:VitaShell-usb-stats.txt",SCE_O_WRONLY|SCE_O_CREAT|SCE_O_TRUNC,0600);
  if(fd<0)return;
  char line[128];
  int n=snprintf(line,sizeof(line),"USB_IO_V1 wall_us_mod32=%u read_hook=%d write_hook=%d\n",(uint32_t)(ksceKernelGetSystemTimeLow()-begin_us),hooks[2]>=0,hooks[3]>=0);
  if(n>0 && n<(int)sizeof(line))ksceIoWrite(fd,line,n);
  report(fd,"READ",&reads);report(fd,"WRITE",&writes);ksceIoClose(fd);
}

static SceUID ksceIoOpenPatched(const char *file, int flags, SceMode mode) {
  __atomic_store_n(&first,1,__ATOMIC_RELAXED);

  SceUID fd = TAI_CONTINUE(SceUID, ksceIoOpenRef, file, flags, mode);

  if (fd == 0x800F090D)
    return TAI_CONTINUE(SceUID, ksceIoOpenRef, file, flags & ~SCE_O_WRONLY, mode);

  return fd;
}

static int ksceIoReadPatched(SceUID fd, void *data, SceSize size) {
  uint32_t start=ksceKernelGetSystemTimeLow();
  int res = TAI_CONTINUE(int, ksceIoReadRef, fd, data, size);
  sample(&reads,size,res,ksceKernelGetSystemTimeLow()-start);
  // Preserve the original exFAT compatibility patch, but only access bytes
  // actually returned and validate the sector-size exponent.
  if(res>0 && __atomic_exchange_n(&first,0,__ATOMIC_RELAXED) && data && res>=0x6D && size>=0x6D) {
    uint8_t *bytes=(uint8_t*)data;
    if(memcmp(bytes+3,"EXFAT",5)==0 && bytes[0x6C]>=9 && bytes[0x6C]<=12){
      uint16_t sector=(uint16_t)(1u<<bytes[0x6C]);
      memcpy(bytes+0xB,&sector,sizeof(sector));
      memcpy(bytes+0x20,bytes+0x48,4);
    }
  }
  return res;
}

static int ksceIoWritePatched(SceUID fd, const void *data, SceSize size) {
  uint32_t start=ksceKernelGetSystemTimeLow();
  int res=TAI_CONTINUE(int,ksceIoWriteRef,fd,data,size);
  sample(&writes,size,res,ksceKernelGetSystemTimeLow()-start);
  return res;
}

void _start() __attribute__ ((weak, alias("module_start")));
int module_start(SceSize args, void *argp) {
  begin_us=ksceKernelGetSystemTimeLow();
  // Get tai module info
  tai_module_info_t info;
  info.size = sizeof(tai_module_info_t);
  if (taiGetModuleInfoForKernel(KERNEL_PID, "SceUsbstorVStorDriver", &info) < 0)
    return SCE_KERNEL_START_SUCCESS;

  // Remove image path limitation
  char zero[0x6E];
  memset(zero, 0, 0x6E);
  hooks[0] = taiInjectDataForKernel(KERNEL_PID, info.modid, 0, 0x1738, zero, 0x6E);

  // Add patches to support exFAT
  hooks[1] = taiHookFunctionImportForKernel(KERNEL_PID, &ksceIoOpenRef, "SceUsbstorVStorDriver",
                                            0x40FD29C7, 0x75192972, ksceIoOpenPatched);
  hooks[2] = taiHookFunctionImportForKernel(KERNEL_PID, &ksceIoReadRef, "SceUsbstorVStorDriver",
                                            0x40FD29C7, 0xE17EFC03, ksceIoReadPatched);

  // Optional instrumentation; some firmware may not import synchronous write.
  hooks[3] = taiHookFunctionImportForKernel(KERNEL_PID, &ksceIoWriteRef, "SceUsbstorVStorDriver",
                                            0x40FD29C7, 0x21EE91F0, ksceIoWritePatched);
  ksceUdcdStopCurrentInternal(2);

  return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize args, void *argp) {
  // Called only after sceUsbstorVStorStop. No writes to the exposed volume.
  if (hooks[3] >= 0)
    taiHookReleaseForKernel(hooks[3], ksceIoWriteRef);
  if (hooks[2] >= 0)
    taiHookReleaseForKernel(hooks[2], ksceIoReadRef);
  if (hooks[1] >= 0)
    taiHookReleaseForKernel(hooks[1], ksceIoOpenRef);
  if (hooks[0] >= 0)
    taiInjectReleaseForKernel(hooks[0]);

  saveStats();
  return SCE_KERNEL_STOP_SUCCESS;
}
