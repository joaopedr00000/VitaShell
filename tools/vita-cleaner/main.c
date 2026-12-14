#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/devctl.h>
#include <psp2/rtc.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/ctrl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "policy.h"
#define P gui_printf
#define MAX 8192
#define PATH 512
#define DEPTH 32
#define DAY 86400000000ULL
typedef struct {char path[PATH];uint64_t bytes,mtime,hash,count;unsigned kind,selected;} Entry;
typedef struct {uint64_t bytes,files,hash;int ok;} Snapshot;
static Entry *list,*plan;
static unsigned count,plan_count,errors,skipped,aborted,cursor,filter,vcount,visible[MAX];
static uint64_t now,scanned,files,dirs;
static const char *vols[]={"ux0:/","uma0:/","imc0:/","ur0:/"},*mounts[]={"ux0:","uma0:","imc0:","ur0:"};
static uint64_t free_space[4],total_space[4];static int present[4];
static const char *labels[]={"TODOS","DUMP","LOG","CACHE","PKG?","ARQ","TEMP?"};
static unsigned buttons(void){SceCtrlData p={0};sceCtrlPeekBufferPositive(0,&p,1);return p.buttons;}
static void clear(void){message_begin();}
static void sleep_ms(int n){sceKernelDelayThread(n*1000);}
static void release_buttons(void){while(buttons())sleep_ms(20);}
static unsigned press(void){unsigned b;release_buttons();while(!(b=buttons()))sleep_ms(20);return b;}
static int join(char *o,const char *p,const char *n){if(!name_ok(n))return 0;int z=snprintf(o,PATH,"%s%s%s",p,p[strlen(p)-1]=='/'?"":"/",n);return z>0&&z<PATH;}
static uint64_t tick(const SceDateTime *d){SceRtcTick t={0};return sceRtcGetTick(d,&t)<0?0:t.tick;}
static int regular(const SceIoStat *s){return SCE_S_ISREG(s->st_mode)&&!SCE_SO_ISLNK(s->st_attr)&&s->st_size>=0;}
static int directory(const SceIoStat *s){return SCE_S_ISDIR(s->st_mode)&&!SCE_SO_ISLNK(s->st_attr);}
static int old(const SceIoStat *s,unsigned k){uint64_t t=tick(&s->st_mtime),c=tick(&s->st_ctime),a=k==DUMP?3600000000ULL:k==TASK?2*DAY:7*DAY;return now&&t&&c&&now>=t&&now>=c&&now-t>=a&&now-c>=a;}
static void human(char *o,size_t n,uint64_t b){const char *u="B";uint64_t d=1;if(b>=1073741824ULL){u="GiB";d=1073741824ULL;}else if(b>=1048576){u="MiB";d=1048576;}else if(b>=1024){u="KiB";d=1024;}if(d==1)snprintf(o,n,"%llu B",(unsigned long long)b);else snprintf(o,n,"%llu.%llu %s",(unsigned long long)(b/d),(unsigned long long)((b%d)*10/d),u);}
static void storage(void){for(unsigned i=0;i<4;i++){SceIoDevInfo d={0};present[i]=sceIoDevctl(mounts[i],0x3001,NULL,0,&d,sizeof(d))>=0&&d.free_size>=0;free_space[i]=present[i]?d.free_size:0;total_space[i]=present[i]&&d.max_size>0?(uint64_t)d.max_size:0;}}
static void progress(const char *p){if((files+dirs)%256==0){char b[32];human(b,sizeof(b),scanned);clear();P("\n  CANGACO CLEANER / ANALISANDO\n\n  %llu arquivos | %s | %u candidatos\n  %.90s\n\n  O cancelar analise\n",(unsigned long long)files,b,count,p);if(buttons()&SCE_CTRL_CIRCLE)aborted=1;sleep_ms(1);}}
static void add(const char *p,const SceIoStat *s,unsigned k){if(count>=MAX){skipped++;return;}Entry *e=&list[count++];memset(e,0,sizeof(*e));strcpy(e->path,p);e->bytes=s->st_size;e->mtime=tick(&s->st_mtime);e->kind=k;}
static void inventory(const char *p,unsigned depth){
 if(aborted)return;if(depth>DEPTH){skipped++;return;}
 SceUID fd=sceIoDopen(p);if(fd<0){errors++;return;}SceIoDirent d;
 while(!aborted){memset(&d,0,sizeof(d));int rc=sceIoDread(fd,&d);if(rc<=0){if(rc<0)errors++;break;}d.d_name[255]=0;if(eq(d.d_name,".")||eq(d.d_name,".."))continue;char child[PATH];if(!join(child,p,d.d_name)){skipped++;continue;}
 if(directory(&d.d_stat)){dirs++;progress(child);inventory(child,depth+1);}else if(regular(&d.d_stat)){files++;scanned+=(uint64_t)d.d_stat.st_size;unsigned k=classify(child);if(k&&old(&d.d_stat,k))add(child,&d.d_stat,k);progress(child);}
 }sceIoDclose(fd);
}
static uint64_t hash_path(const char *p,const SceIoStat *s){uint64_t h=1469598103934665603ULL;for(;*p;p++){h^=(unsigned char)*p;h*=1099511628211ULL;}h^=(uint64_t)s->st_size;h*=1099511628211ULL;h^=tick(&s->st_mtime);h*=1099511628211ULL;h^=tick(&s->st_ctime);h*=1099511628211ULL;h^=s->st_mode;return h;}
static void task_walk(const char *p,unsigned depth,Snapshot *s,int save){
 if(!s->ok||depth>DEPTH){s->ok=0;return;}SceUID fd=sceIoDopen(p);if(fd<0){s->ok=0;return;}SceIoDirent d;
 while(s->ok){memset(&d,0,sizeof(d));int rc=sceIoDread(fd,&d);if(rc<=0){if(rc<0)s->ok=0;break;}d.d_name[255]=0;if(eq(d.d_name,".")||eq(d.d_name,".."))continue;char child[PATH];if(!join(child,p,d.d_name)||!old(&d.d_stat,TASK)){s->ok=0;break;}
 if(directory(&d.d_stat)){s->hash^=hash_path(child,&d.d_stat);task_walk(child,depth+1,s,save);}
 else if(regular(&d.d_stat)){s->bytes+=d.d_stat.st_size;s->files++;s->hash^=hash_path(child,&d.d_stat);if(s->files>MAX){s->ok=0;break;}if(save){Entry *e=&plan[plan_count++];strcpy(e->path,child);e->bytes=d.d_stat.st_size;e->mtime=tick(&d.d_stat.st_mtime);e->hash=hash_path(child,&d.d_stat);}}
 else{s->ok=0;break;}}
 sceIoDclose(fd);
}
static void tasks(const char *p){SceUID fd=sceIoDopen(p);if(fd<0)return;SceIoDirent d;while(!aborted){memset(&d,0,sizeof(d));if(sceIoDread(fd,&d)<=0)break;d.d_name[255]=0;char child[PATH];if(!join(child,p,d.d_name)||!directory(&d.d_stat)||!task_root(child)||!old(&d.d_stat,TASK))continue;Snapshot s={0,0,0,1};task_walk(child,0,&s,0);if(s.ok&&s.files&&count<MAX){Entry *e=&list[count++];memset(e,0,sizeof(*e));strcpy(e->path,child);e->kind=TASK;e->bytes=s.bytes;e->count=s.files;e->hash=s.hash;e->mtime=tick(&d.d_stat.st_mtime);}if(buttons()&SCE_CTRL_CIRCLE)aborted=1;}sceIoDclose(fd);}
static void prune(const char *p,unsigned depth){if(depth>DEPTH)return;SceUID fd=sceIoDopen(p);if(fd<0)return;SceIoDirent d;while(1){memset(&d,0,sizeof(d));if(sceIoDread(fd,&d)<=0)break;d.d_name[255]=0;char child[PATH];if(join(child,p,d.d_name)&&directory(&d.d_stat))prune(child,depth+1);}sceIoDclose(fd);sceIoRmdir(p);}
static int same_file(const Entry *e,unsigned k){SceIoStat st;return sceIoGetstat(e->path,&st)>=0&&regular(&st)&&old(&st,k)&&(uint64_t)st.st_size==e->bytes&&tick(&st.st_mtime)==e->mtime&&(k!=TASK?classify(e->path)==k:hash_path(e->path,&st)==e->hash);}
static int remove_task(const Entry *e,uint64_t *removed,unsigned *n){SceIoStat st;if(!task_root(e->path)||sceIoGetstat(e->path,&st)<0||!directory(&st)||!old(&st,TASK)||tick(&st.st_mtime)!=e->mtime)return 0;Snapshot s={0,0,0,1};plan_count=0;task_walk(e->path,0,&s,1);if(!s.ok||s.files!=e->count||s.bytes!=e->bytes||s.hash!=e->hash)return 0;for(unsigned i=0;i<plan_count;i++)if(!same_file(&plan[i],TASK))return 0;for(unsigned i=0;i<plan_count;i++){if(!same_file(&plan[i],TASK)||sceIoRemove(plan[i].path)<0)return 0;*removed+=plan[i].bytes;(*n)++;}prune(e->path,0);return 1;}
static void index_list(void){vcount=0;for(unsigned i=0;i<count;i++)if(!filter||list[i].kind==filter)visible[vcount++]=i;if(cursor>=vcount)cursor=vcount?vcount-1:0;}
static void selected(unsigned *n,uint64_t *bytes,unsigned *t){*n=0;*bytes=0;*t=0;for(unsigned i=0;i<count;i++)if(list[i].selected){(*n)++;*bytes+=list[i].bytes;if(list[i].kind==TASK)(*t)++;}}
static void draw(void){
    header("LIMPEZA DE ARQUIVOS");
    char size[32];unsigned n,t;uint64_t bytes;selected(&n,&bytes,&t);human(size,sizeof(size),bytes);
    rect(24,82,912,54,PANEL);
    linef(36,91,WHITE,"%u candidatos  |  %u marcados  |  %s",count,n,size);
    linef(36,113,MUTED,"Filtro: %s   |   %u erros / %u limites",labels[filter],errors,skipped);
    rect(704,92,218,34,BLUE);text(715,101,"[] Marcar / desmarcar",1,2,WHITE,25);
    unsigned first=cursor/8*8;
    for(unsigned i=first;i<vcount&&i<first+8;i++){
        Entry *e=&list[visible[i]];int y=148+(int)(i-first)*39;
        rect(24,y,912,36,i==cursor?BLUE:PANEL);
        rect(35,y+9,18,18,e->selected?GREEN:LIGHT);
        if(e->selected)text(37,y+10,"X",1,2,BG,1);
        linef(65,y+10,e->kind>=TASK?AMBER:WHITE,"%s",labels[e->kind]);
        human(size,sizeof(size),e->bytes);linef(790,y+10,WHITE,"%s",size);
        text(142,y+10,e->path,1,2,WHITE,77);
    }
    if(!vcount)text(48,200,"Nenhum item nesta categoria.",2,2,MUTED,40);
    linef(24,471,AMBER,"PKG? cancelados | ARQ instaladores | TEMP? revisar | cache manual.");
    footer("X marcar  |  [] marcar tudo no filtro  |  TRI limpar  |  L/R filtro  |  START analisar  |  O voltar");
    gui_present();
}
static void scan(void){count=errors=skipped=aborted=0;scanned=files=dirs=0;cursor=filter=0;SceRtcTick t={0};now=sceRtcGetCurrentTick(&t)>=0?t.tick:0;storage();clear();P("\n  Analisando armazenamento...\n");for(unsigned i=0;i<4&&!aborted;i++){SceIoStat st;if(sceIoGetstat(vols[i],&st)>=0||present[i])inventory(vols[i],0);}if(!aborted){tasks("ux0:/bgdl/t");tasks("ux0:/pkgj");}if(aborted){count=0;clear();P("\n  Analise cancelada. X continuar.\n");press();}index_list();}
static int cleanup(void){unsigned n,t;uint64_t bytes;selected(&n,&bytes,&t);if(!n)return 0;char b[32];human(b,sizeof(b),bytes);clear();P("\n  CONFIRMAR LIMPEZA PERMANENTE\n\n  %u itens / %s\n  Feche outros apps e pare downloads/instalacoes.\n",n,b);if(t)P("\n  %u tarefas PKG selecionadas. Confirme que foram CANCELADAS na LiveArea/PKGj.\n  Idade nao garante falha. Excluir tarefa errada perde o progresso.\n",t);P("\n  Revise tambem caches, instaladores e lixeira selecionados.\n  Segure L+R e pressione X. O cancela.\n");release_buttons();while(1){unsigned k=buttons();if(k&SCE_CTRL_CIRCLE)return 0;if((k&(SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER|SCE_CTRL_CROSS))==(SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER|SCE_CTRL_CROSS))break;sleep_ms(20);}
 uint64_t removed=0;unsigned done=0,failed=0;clear();P("\n  Limpando arquivos selecionados...\n");for(unsigned i=0;i<count;i++){Entry *e=&list[i];if(!e->selected)continue;if(e->kind==TASK){if(!remove_task(e,&removed,&done))failed++;}else if(same_file(e,e->kind)&&sceIoRemove(e->path)>=0){removed+=e->bytes;done++;}else failed++;}
 storage();clear();human(b,sizeof(b),removed);P("\n  LIMPEZA CONCLUIDA\n\n  %u arquivos removidos | %s em arquivos | %u itens ignorados/erros\n",done,b,failed);for(unsigned i=0;i<4;i++)if(present[i]){human(b,sizeof(b),free_space[i]);P("  %s %s livres agora\n",mounts[i],b);}P("\n  Sem rebuild. RAM global nao foi forcada.\n  X nova analise | O sair e liberar a memoria do Cleaner\n");if(press()&SCE_CTRL_CIRCLE)return 1;scan();return 0;}
#include "apps.inc"
static int cleaner_menu(void){
    scan();
    for(;;){
        draw();unsigned k=press();if(k&SCE_CTRL_CIRCLE)return 0;
        if(k&SCE_CTRL_START){scan();continue;}
        if(k&SCE_CTRL_UP&&cursor)cursor--;
        if(k&SCE_CTRL_DOWN&&cursor+1<vcount)cursor++;
        if(k&SCE_CTRL_LTRIGGER){filter=(filter+6)%7;cursor=0;index_list();}
        if(k&SCE_CTRL_RTRIGGER){filter=(filter+1)%7;cursor=0;index_list();}
        if((k&SCE_CTRL_CROSS)&&vcount){Entry *e=&list[visible[cursor]];e->selected=!e->selected;}
        if(k&SCE_CTRL_SQUARE){int mark=0;for(unsigned i=0;i<vcount;i++)if(!list[visible[i]].selected)mark=1;for(unsigned i=0;i<vcount;i++)list[visible[i]].selected=mark;}
        if((k&SCE_CTRL_TRIANGLE)&&cleanup())return 0;
    }
}
static void home(unsigned choice){
    storage();header("MANUTENCAO  01.04");
    text(24,84,"Armazenamento",2,2,WHITE,28);
    for(unsigned i=0;i<4;i++){
        int x=24+i*230;rect(x,113,222,79,PANEL);
        linef(x+12,123,GREEN,"%s",mounts[i]);char f[32];human(f,sizeof(f),free_space[i]);
        linef(x+12,144,WHITE,"%s",present[i]?f:"Indisponivel");
        rect(x+12,173,198,5,LIGHT);
        if(present[i]&&total_space[i]&&free_space[i]<=total_space[i])
            rect(x+12,173,(int)(198.0*(total_space[i]-free_space[i])/total_space[i]),5,GREEN);
    }
    card(24,212,448,80,"Limpeza inteligente","Dumps, logs, caches e pacotes",choice==0);
    card(488,212,448,80,"Aplicativos","Desinstalar jogos e homebrews",choice==1);
    card(24,304,448,80,"Dados dos apps","Revisar pastas dos aplicativos",choice==2);
    card(488,304,448,80,"Dados residuais","Orfaos e pastas sem identificacao",choice==3);
    SceKernelFreeMemorySizeInfo m={0};m.size=sizeof(m);
    if(sceKernelGetFreeMemorySize(&m)>=0)linef(24,414,MUTED,"Memoria disponivel ao app: RAM %d MiB | VRAM %d MiB",m.size_user/1048576,m.size_cdram/1048576);
    linef(24,448,GREEN,"PROTECAO ATIVA   |   Sem rebuild da database   |   Revisao antes de apagar");
    footer("DIRECIONAL navegar   |   X abrir   |   O sair");
    gui_present();
}
int main(void){
    if(gui_init()<0)return 1;
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
    list=calloc(MAX,sizeof(*list));plan=calloc(MAX,sizeof(*plan));
    if(!list||!plan){clear();P("Memoria insuficiente.\n");sleep_ms(2000);goto end;}
    unsigned choice=0;
    for(;;){
        home(choice);unsigned k=press();if(k&SCE_CTRL_CIRCLE)break;
        if(k&(SCE_CTRL_LEFT|SCE_CTRL_RIGHT))choice^=1;
        if(k&(SCE_CTRL_UP|SCE_CTRL_DOWN))choice^=2;
        if(k&SCE_CTRL_CROSS){
            if(!choice)cleaner_menu();
            else apps_menu(choice);
        }
    }
end:free(list);free(plan);gui_end();sceKernelExitProcess(0);return 0;
}
