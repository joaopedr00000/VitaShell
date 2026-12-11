/* Experimental recursive search in the selected filesystem directory. */
#include "main.h"
#include "browser.h"
#include "file_search.h"
#include "ime_dialog.h"
#include "language.h"
#include "utils.h"
#include "install_jobs.h"
#define SEARCH_MAX 256
#define SEARCH_DEPTH 32
static char matches[SEARCH_MAX][MAX_PATH_LENGTH], root[MAX_PATH_LENGTH], query[128];
static int count, stop, running, truncated, mode, selected;
static SceUID thread=-1;
static int stopped(void) { return __atomic_load_n(&stop,__ATOMIC_ACQUIRE); }
static void walk(const char *dir,int depth) {
  if(depth>=SEARCH_DEPTH||stopped())return;
  SceUID fd=sceIoDopen(dir);
  if(fd<0)return;
  for(;;) {
    SceIoDirent d;memset(&d,0,sizeof(d));
    if(stopped()||sceIoDread(fd,&d)<=0)break;
    if(!strcmp(d.d_name,".")||!strcmp(d.d_name,".."))continue;
    char path[MAX_PATH_LENGTH];
    int n=snprintf(path,sizeof(path),"%s%s%s",dir,hasEndSlash((char *)dir)?"":"/",d.d_name);
    if(n<0||n>=sizeof(path))continue;
    if(strcasestr(d.d_name,query)) {
      int i=__atomic_load_n(&count,__ATOMIC_RELAXED);
      if(i>=SEARCH_MAX) {__atomic_store_n(&truncated,1,__ATOMIC_RELEASE);__atomic_store_n(&stop,1,__ATOMIC_RELEASE);break;}
      memcpy(matches[i],path,n+1);
      __atomic_store_n(&count,i+1,__ATOMIC_RELEASE);
    }
    if(SCE_S_ISDIR(d.d_stat.st_mode)) walk(path,depth+1);
  }
  sceIoDclose(fd);
}
static int worker(SceSize argc,void *arg) {walk(root,0);__atomic_store_n(&running,0,__ATOMIC_RELEASE);return 0;}
static void reap(void) {
  if(thread>=0&&!__atomic_load_n(&running,__ATOMIC_ACQUIRE)) {
    sceKernelWaitThreadEnd(thread,NULL,NULL);sceKernelDeleteThread(thread);thread=-1;
  }
}
int fileSearchCtrl(void) {
  reap();
  if(!mode) {
    if(!installJobsActive()&&!isInArchive()&&strcmp(file_list.path,HOME_PATH)&&current_pad[PAD_RTRIGGER]&&pressed_pad[PAD_TRIANGLE]) {
      snprintf(root,sizeof(root),"%s",file_list.path);
      if(initImeDialog(language_container[SEARCH_FILES],"",64,SCE_IME_TYPE_BASIC_LATIN,0,0)>=0)mode=1;
      return 1;
    }
    return 0;
  }
  if(mode==1) {
    int r=updateImeDialog();
    if(r==IME_DIALOG_RESULT_FINISHED) {
      snprintf(query,sizeof(query),"%s",(const char *)getImeDialogInputTextUTF8());
      if(!*query){mode=0;return 1;}
      count=stop=truncated=selected=0;running=1;
      thread=sceKernelCreateThread("file_search",worker,0x90,0x40000,0,0,NULL);
      if(thread<0||sceKernelStartThread(thread,0,NULL)<0){if(thread>=0)sceKernelDeleteThread(thread);thread=-1;running=0;mode=0;return 1;}
      mode=2;
    } else if(r==IME_DIALOG_RESULT_CANCELED || r==IME_DIALOG_RESULT_NONE)mode=0;
    return 1;
  }
  if(pressed_pad[PAD_CANCEL]) {
    __atomic_store_n(&stop,1,__ATOMIC_RELEASE);mode=3;return 1;
  }
  if(mode==3) {if(thread<0)mode=0;return 1;}
  int n=__atomic_load_n(&count,__ATOMIC_ACQUIRE);
  if(pressed_pad[PAD_DOWN]&&selected+1<n)selected++;
  if(pressed_pad[PAD_UP]&&selected>0)selected--;
  if(pressed_pad[PAD_ENTER]&&n>0&&thread<0) {
    char path[MAX_PATH_LENGTH], name[MAX_NAME_LENGTH];
    snprintf(path,sizeof(path),"%s",matches[selected]);
    char *p=strrchr(path,'/');if(!p)p=strrchr(path,':');
    if(p&&p[1]) {
      snprintf(name,sizeof(name),"%s",p+1);p[1]=0;
      if(jump_to_directory_track_current_path(path)>=0) {setFocusOnFilename(name);mode=0;}
    }
  }
  return 1;
}
void fileSearchDraw(void) {
  if(mode<2)return;
  vita2d_draw_rectangle(50,50,860,450,0xF0202020);
  int n=__atomic_load_n(&count,__ATOMIC_ACQUIRE);
  pgf_draw_textf(70,63,0xFFFFFFFF,"%s: %s",language_container[SEARCH_FILES],query);
  pgf_draw_textf(70,94,0xFFFFFFFF,"%s: %d%s",language_container[SEARCH_RESULTS],n,__atomic_load_n(&running,__ATOMIC_ACQUIRE)?" ...":"");
  int start=selected>11?selected-11:0;
  for(int i=start;i<n&&i<start+12;i++) {
    int y=125+(i-start)*26;
    if(i==selected)vita2d_draw_rectangle(65,y,830,26,0xFF604020);
    const char *p=matches[i];size_t len=strlen(p);
    if(len>90)p+=len-90;
    pgf_draw_text(75,y,0xFFFFFFFF,p);
  }
  pgf_draw_text(70,443,0xFFFFFFFF,__atomic_load_n(&truncated,__ATOMIC_ACQUIRE)?language_container[SEARCH_LIMIT]:language_container[SEARCH_HINT]);
}
