/*
 * Experimental installer queue for VitaShell. GPL-3.0-or-later.
 * Extraction may run in two independent workers; native promotion is serialized.
 */
#include "main.h"
#include "install_jobs.h"
#include "package_installer.h"
#include "archive.h"
#include "file.h"
#include "utils.h"
#include "language.h"
#include "sfo.h"

#define JOB_LIMIT 16
#define JOB_ROOT "ux0:data/vitashell_jobs"
enum { J_EMPTY, J_QUEUED, J_RUNNING, J_REGISTER, J_DONE, J_FAILED, J_CANCELED };
typedef struct {
  char path[MAX_PATH_LENGTH], titleid[12], stage[128];
  uint64_t total;
  uint32_t seq;
  int state, progress, cancel, error;
  SceIoStat source;
} Job;
static Job jobs[JOB_LIMIT];
static SceKernelLwMutexWork jobs_mutex, promote_mutex;
static SceUID threads[2] = {-1,-1};
static int lanes[2] = {-1,-1};
static uint32_t sequence;
static int manager, selection, enabled, boosted, saved_clock, applied_clock;
static uint64_t last_frame, window_start;
static unsigned frames, slow_frames;
static int worker_priority=0x60;
static int readState(Job *j) { return __atomic_load_n(&j->state, __ATOMIC_ACQUIRE); }
static void state(Job *j, int value) { __atomic_store_n(&j->state,value,__ATOMIC_RELEASE); }
static int live(int s) { return s == J_QUEUED || s == J_RUNNING || s == J_REGISTER; }
static int canceled(int lane) { return __atomic_load_n(&jobs[lanes[lane]].cancel,__ATOMIC_ACQUIRE); }
static int cancel0(void) { return canceled(0); }
static int cancel1(void) { return canceled(1); }
static void progress(int lane, uint64_t value, uint64_t max) {
  int p = max ? (int)((double)value * 98.0 / (double)max) : 0;
  if (p > 98) p = 98;
  __atomic_store_n(&jobs[lanes[lane]].progress,p,__ATOMIC_RELEASE);
}
static void progress0(uint64_t v,uint64_t m) { progress(0,v,m); }
static void progress1(uint64_t v,uint64_t m) { progress(1,v,m); }

void installJobsInit(void) {
  if (sceKernelCreateLwMutex(&jobs_mutex,"vpk_jobs",2,0,NULL)<0) return;
  if (sceKernelCreateLwMutex(&promote_mutex,"vpk_promote",2,0,NULL)<0) return;
  enabled=1;
}
int installJobsActive(void) {
  if (!enabled) return 0;
  for (int i=0;i<JOB_LIMIT;i++) if (live(readState(&jobs[i]))) return 1;
  return 0;
}
int installJobsEnqueue(const char *path,const char *titleid,uint64_t total) {
  if (!enabled || strlen(path)>=MAX_PATH_LENGTH) return -1;
  SceIoStat st;
  if (sceIoGetstat(path,&st)<0 || !SCE_S_ISREG(st.st_mode)) return -1;
  sceKernelLockLwMutex(&jobs_mutex,1,NULL);
  int index=-1; uint64_t reserved=0;
  for (int i=0;i<JOB_LIMIT;i++) {
    Job *j=&jobs[i]; int s=readState(j);
    if (live(s)) {
      if (!strcasecmp(j->path,path)||!strcmp(j->titleid,titleid)) { index=-1; goto fail; }
      if (UINT64_MAX-reserved < j->total) goto fail;
      reserved+=j->total;
    } else if (i!=lanes[0] && i!=lanes[1] &&
        (index<0 || s==J_EMPTY || jobs[index].seq>j->seq)) index=i;
  }
  uint64_t free_size=0,max_size=0;
  if(index<0 || sceAppMgrGetDevInfo("ux0:",&max_size,&free_size)<0 ||
     total>free_size || reserved>free_size-total) goto fail;
  Job *j=&jobs[index];
  memset(j,0,sizeof(*j));
  snprintf(j->path,sizeof(j->path),"%s",path);
  snprintf(j->titleid,sizeof(j->titleid),"%s",titleid);
  j->source=st; j->total=total; j->seq=++sequence;
  state(j,J_QUEUED);
  manager=1; selection=index;
  sceKernelUnlockLwMutex(&jobs_mutex,1);
  return 0;
fail:
  sceKernelUnlockLwMutex(&jobs_mutex,1);
  return VITASHELL_ERROR_ALREADY_RUNNING;
}
static int installWorker(SceSize argc,void *arg) {
  int lane=*(int *)arg; Job *j=&jobs[lanes[lane]];
  int res=-1, own=0;
  SceIoStat st;
  if (sceIoGetstat(j->path,&st)<0 || st.st_size!=j->source.st_size ||
      memcmp(&st.st_mtime,&j->source.st_mtime,sizeof(st.st_mtime))) goto done;
  res=sceIoMkdir(JOB_ROOT,0777);
  if (res<0 && res!=SCE_ERROR_ERRNO_EEXIST) goto done;
  snprintf(j->stage,sizeof(j->stage),JOB_ROOT "/%08x-%08x",(unsigned)sceKernelGetProcessTimeWide(),j->seq);
  res=sceIoMkdir(j->stage,0777);
  if (res<0) goto done;
  own=1;
  uint64_t value=0;
  FileProcessParam p={&value,j->total,lane?progress1:progress0,lane?cancel1:cancel0};
  res=extractVpkSequential(j->path,j->stage,&p);
  if (res<=0 || canceled(lane)) { if (canceled(lane)) res=0; goto done; }
  res=makeHeadBinAt(j->stage);
  if (res<0) goto done;
  char sfo_path[192], extracted_id[12]={0}; void *sfo=NULL;
  snprintf(sfo_path,sizeof(sfo_path),"%s/sce_sys/param.sfo",j->stage);
  int size=allocateReadFile(sfo_path,&sfo);
  if(size<0 || !validPackageSfo(sfo,size) || getSfoString(sfo,"TITLE_ID",extracted_id,sizeof(extracted_id))<0 || strcmp(extracted_id,j->titleid)) {free(sfo);res=-1;goto done;}
  free(sfo);
  sceKernelLockLwMutex(&promote_mutex,1,NULL);
  if (canceled(lane)) { sceKernelUnlockLwMutex(&promote_mutex,1); res=0; goto done; }
  state(j,J_REGISTER);
  __atomic_store_n(&j->progress,99,__ATOMIC_RELEASE);
  res=promoteApp(j->stage);
  sceKernelUnlockLwMutex(&promote_mutex,1);
  if (res>=0) { res=1; __atomic_store_n(&j->progress,100,__ATOMIC_RELEASE); }
done:
  if (own) removePath(j->stage,NULL);
  j->error=res;
  state(j,res>0?J_DONE:(res==0||canceled(lane)?J_CANCELED:J_FAILED));
  return 0;
}
static void boost(void) {
  if (boosted) return;
  boosted=1; powerLock();
  saved_clock=scePowerGetArmClockFrequency(); applied_clock=saved_clock;
  if (saved_clock>0 && saved_clock<500) {
    int rc=scePowerSetArmClockFrequency(500);
    if (rc<0 && saved_clock<444) scePowerSetArmClockFrequency(444);
    applied_clock=scePowerGetArmClockFrequency();
  }
}
static void unboost(void) {
  if (!boosted) return;
  if (saved_clock>0 && applied_clock!=saved_clock && scePowerGetArmClockFrequency()==applied_clock)
    scePowerSetArmClockFrequency(saved_clock);
  powerUnlock(); boosted=0;
}
/* Adapt worker CPU priority to sustained UI frame time, without pinning normal cores. */
static void adaptWorkload(void) {
  uint64_t now=sceKernelGetProcessTimeWide();
  if(!installJobsActive()) {last_frame=window_start=0;frames=slow_frames=0;worker_priority=0x60;return;}
  if(!window_start)window_start=now;
  if(last_frame && now>last_frame) {++frames;if(now-last_frame>25000)++slow_frames;}
  last_frame=now;
  if(now-window_start<1000000 || !frames)return;
  int target=worker_priority;
  if(slow_frames*4>frames)target=0x80;
  else if(slow_frames*10<frames)target=0x60;
  if(target!=worker_priority) {
    worker_priority=target;
    for(int l=0;l<2;l++)if(threads[l]>=0)sceKernelChangeThreadPriority(threads[l],target);
  }
  window_start=now;frames=slow_frames=0;
}
void installJobsPump(void) {
  if (!enabled) return;
  sceKernelLockLwMutex(&jobs_mutex,1,NULL);
  for (int l=0;l<2;l++) {
    if (threads[l]>=0 && !live(readState(&jobs[lanes[l]]))) {
      sceKernelWaitThreadEnd(threads[l],NULL,NULL);
      sceKernelDeleteThread(threads[l]); threads[l]=-1; lanes[l]=-1;
    }
  }
  adaptWorkload();
  if (installJobsActive()) boost();
  for (int l=0;l<2;l++) {
    if (threads[l]>=0) continue;
    int next=-1;
    for(int i=0;i<JOB_LIMIT;i++) if(readState(&jobs[i])==J_QUEUED &&
       (next<0||jobs[i].seq<jobs[next].seq)) next=i;
    if(next<0) continue;
    Job *j=&jobs[next];
    lanes[l]=next; state(j,J_RUNNING);
    // The optional fourth core is tried for the second worker; normal affinity is the fallback.
    SceUID id=-1;
    if(l) id=sceKernelCreateThread("vpk_worker4",installWorker,worker_priority,0x80000,0,0x80000,NULL);
    if(id<0) id=sceKernelCreateThread("vpk_worker",installWorker,worker_priority,0x80000,0,0,NULL);
    int started=id<0?-1:sceKernelStartThread(id,sizeof(l),&l);
    if(l && id>=0 && started<0) {sceKernelDeleteThread(id);id=sceKernelCreateThread("vpk_worker",installWorker,worker_priority,0x80000,0,0,NULL);started=id<0?-1:sceKernelStartThread(id,sizeof(l),&l);}
    if(id<0 || started<0) {
      if(id>=0) sceKernelDeleteThread(id);
      j->error=-1; state(j,J_FAILED); lanes[l]=-1;
    } else threads[l]=id;
  }
  if (!installJobsActive() && threads[0]<0 && threads[1]<0) unboost();
  sceKernelUnlockLwMutex(&jobs_mutex,1);
}
void installJobsShutdown(void) {
  if (!enabled) return;
  for(int i=0;i<JOB_LIMIT;i++) {
    if(readState(&jobs[i])==J_QUEUED) state(&jobs[i],J_CANCELED);
    if(readState(&jobs[i])==J_RUNNING) __atomic_store_n(&jobs[i].cancel,1,__ATOMIC_RELEASE);
  }
  for(int l=0;l<2;l++) if(threads[l]>=0) {
    sceKernelWaitThreadEnd(threads[l],NULL,NULL); sceKernelDeleteThread(threads[l]);
    threads[l]=-1; lanes[l]=-1;
  }
  unboost();
}
int installJobsCtrl(void) {
  if(!enabled) return 0;
  sceKernelLockLwMutex(&jobs_mutex,1,NULL);
  if((pressed_pad[PAD_LTRIGGER] && current_pad[PAD_RTRIGGER]) ||
     (pressed_pad[PAD_RTRIGGER] && current_pad[PAD_LTRIGGER])) { manager=!manager; goto handled; }
  if(!manager) { sceKernelUnlockLwMutex(&jobs_mutex,1); return 0; }
  if(pressed_pad[PAD_SQUARE]||pressed_pad[PAD_CANCEL]) manager=0;
  if(pressed_pad[PAD_UP]||pressed_pad[PAD_DOWN]) {
    int step=pressed_pad[PAD_UP]?-1:1;
    for(int n=1;n<=JOB_LIMIT;n++) { int i=(selection+n*step+JOB_LIMIT)%JOB_LIMIT; if(readState(&jobs[i])!=J_EMPTY){selection=i;break;} }
  }
  if(pressed_pad[PAD_TRIANGLE]) {
    Job *j=&jobs[selection]; int s=readState(j);
    if(s==J_QUEUED) state(j,J_CANCELED);
    if(s==J_RUNNING) __atomic_store_n(&j->cancel,1,__ATOMIC_RELEASE);
  }
handled:
  sceKernelUnlockLwMutex(&jobs_mutex,1); return 1;
}
static const char *jobLabel(int s) {
  switch(s) {
    case J_QUEUED:return language_container[JOBS_QUEUED];
    case J_RUNNING:return language_container[INSTALLING];
    case J_REGISTER:return language_container[JOBS_REGISTERING];
    case J_DONE:return language_container[JOBS_DONE];
    case J_FAILED:return language_container[JOBS_FAILED];
    case J_CANCELED:return language_container[JOBS_CANCELED];
    default:return "";
  }
}
void installJobsDraw(void) {
  if(!enabled) return;
  sceKernelLockLwMutex(&jobs_mutex,1,NULL);
  if(manager) {
    vita2d_draw_rectangle(75,65,810,414,0xF0202020);
    pgf_draw_text(95,72,0xFFFFFFFF,language_container[JOBS_TITLE]);
    int start=selection>7?selection-7:0; int row=0;
    for(int i=start;i<JOB_LIMIT&&row<8;i++) {
      Job *j=&jobs[i]; int s=readState(j); if(!s) continue;
      int y=115+row++*38;
      if(i==selection) vita2d_draw_rectangle(90,y,780,35,0xFF604020);
      const char *name=strrchr(j->path,'/'); name=name?name+1:j->path;
      char short_name[65]; snprintf(short_name,sizeof(short_name),"%.60s",name);
      pgf_draw_text(100,y,0xFFFFFFFF,short_name);
      pgf_draw_textf(580,y,0xFFFFFFFF,"%s  %d%%",jobLabel(s),__atomic_load_n(&j->progress,__ATOMIC_ACQUIRE));
      if(s==J_FAILED) pgf_draw_textf(725,y,0xFF9090FF,"%08X",(unsigned)j->error);
    }
    pgf_draw_text(95,431,0xFFFFFFFF,language_container[JOBS_BACKGROUND]);
    pgf_draw_text(95,455,0xFFFFFFFF,language_container[JOBS_CANCEL_HINT]);
  } else {
    int row=0;
    for(int l=0;l<2;l++) {
      if(lanes[l]<0) continue;
      Job *j=&jobs[lanes[l]]; if(!live(readState(j)))continue;
      int y=SCREEN_HEIGHT-33-row++*27;
      vita2d_draw_rectangle(SCREEN_WIDTH-210,y,200,25,0xE0202020);
      const char *name=strrchr(j->path,'/');if(!name)name=strrchr(j->path,':');name=name?name+1:j->path;
      char label[48];snprintf(label,sizeof(label),"%.13s  %d%%",name,__atomic_load_n(&j->progress,__ATOMIC_ACQUIRE));
      pgf_draw_text(SCREEN_WIDTH-200,y-2,0xFFFFFFFF,label);
    }
  }
  sceKernelUnlockLwMutex(&jobs_mutex,1);
}
