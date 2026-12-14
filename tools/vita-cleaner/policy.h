#ifndef CLEAN_POLICY_H
#define CLEAN_POLICY_H
#include <string.h>
#include <strings.h>
#include <ctype.h>
enum { NONE,DUMP,LOG,CACHE,TASK,ARCHIVE,REVIEW_TEMP };
static int eq(const char *a,const char *b){return !strcasecmp(a,b);}
static int prefix(const char *a,const char *b){return !strncasecmp(a,b,strlen(b));}
static int suffix(const char *a,const char *b){size_t x=strlen(a),y=strlen(b);return x>=y&&!strcasecmp(a+x-y,b);}
static int name_ok(const char *s){if(!*s||eq(s,".")||eq(s,".."))return 0;for(;*s;s++)if((unsigned char)*s<32||*s==127||*s=='/'||*s=='\\'||*s==':')return 0;return 1;}
static int component(const char *p,const char *name){size_t n=strlen(name);while(*p){while(*p=='/')p++;const char *e=strchr(p,'/');size_t z=e?(size_t)(e-p):strlen(p);if(z==n&&!strncasecmp(p,name,n))return 1;if(!e)break;p=e+1;}return 0;}
static int task_root(const char *p){
 const char *n;
 if(prefix(p,"ux0:/bgdl/t/")){n=p+strlen("ux0:/bgdl/t/");if(strlen(n)!=8)return 0;for(;*n;n++)if(!isxdigit((unsigned char)*n))return 0;return 1;}
 if(!prefix(p,"ux0:/pkgj/"))return 0;n=p+strlen("ux0:/pkgj/");if(strlen(n)!=9)return 0;
 for(int i=0;i<9;i++)if(i<4?!(n[i]>='A'&&n[i]<='Z'):!(n[i]>='0'&&n[i]<='9'))return 0;return 1;
}
static int classify(const char *p){
 if(!(prefix(p,"ux0:/")||prefix(p,"uma0:/")||prefix(p,"imc0:/")||prefix(p,"ur0:/")))return NONE;
 const char *rel=strchr(p,':')+2,*n=strrchr(rel,'/');n=n?n+1:rel;
 if(!name_ok(n))return NONE;
 const char *protect[]={"savedata","save","saves","savestates","savegames","user","backup","backups","config","configs","settings","license","tai","app","appmeta","patch","addcont","repatch","readdcont","database","db","system","pspemu","roms","bios","cheats","trophy"};
 for(unsigned i=0;i<sizeof(protect)/sizeof(*protect);i++)if(component(rel,protect[i]))return NONE;
 int data=prefix(rel,"data/");
 if((data||!strchr(rel,'/'))&&(suffix(n,".psp2dmp")||suffix(n,".psp2dmp.tmp")||
 ((prefix(n,"psp2core")||prefix(n,"psp2crash")||prefix(n,"gpucrash"))&&(suffix(n,".dmp")||suffix(n,".dump")||suffix(n,".log")||suffix(n,".txt")))))return DUMP;
 if(data&&(suffix(n,".log")||suffix(n,".log.old")||suffix(n,".log.1")||suffix(n,".log.bak")||
 (suffix(n,".txt")&&(eq(n,"log.txt")||eq(n,"log_prev.txt")||prefix(n,"boot-")||prefix(n,"session-")||prefix(n,"stream-")||prefix(n,"diagnostic-")||component(rel,"logs")||component(rel,"diagnostics")||component(rel,"diagnostics-sessions")))||
 (suffix(n,".csv")&&(prefix(n,"lab")||prefix(n,"benchmark")||component(rel,"benchmarks")))))return LOG;
 if(!component(rel,"cache")&&!component(rel,"caches")&&(data||!strchr(rel,'/')||prefix(rel,"download/")||prefix(rel,"downloads/")||prefix(rel,"vpk/")||prefix(rel,"temp/"))&&
 (suffix(n,".vpk")||suffix(n,".pkg")||suffix(n,".zip")||suffix(n,".7z")||suffix(n,".rar")))return ARCHIVE;
 if(prefix(rel,"SceIoTrash/"))return REVIEW_TEMP;
 if(prefix(rel,"temp/")&&(suffix(n,".tmp")||suffix(n,".temp")||suffix(n,".part")||suffix(n,".log")||suffix(n,".psp2dmp")))return REVIEW_TEMP;
 if((data&&(component(rel,"cache")||component(rel,"caches")||component(rel,"shadercache")||component(rel,"shader_cache")||component(rel,"thumbnails")||component(rel,"VitaPlus-Covers")||component(rel,"tmp")||component(rel,"temp")))||prefix(rel,"pkgj/covers/")||prefix(rel,"pkgj/cache/")||prefix(rel,"usagi-pkgj/cover/")||prefix(rel,"vdb_data/cache/")){
  if(suffix(n,".png")||suffix(n,".jpg")||suffix(n,".jpeg")||suffix(n,".webp")||suffix(n,".tmp")||suffix(n,".cache")||suffix(n,".part")||suffix(n,".html")||suffix(n,".temp"))return CACHE;
 }
 return NONE;
}
#endif
