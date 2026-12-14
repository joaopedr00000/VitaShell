/* Standalone application manager. Promoter sequence follows VitaShell
 * package_installer.c (TheFloW, GPL-3.0); no direct app.db writes. */
#include <psp2/promoterutil.h>
#include <psp2/sysmodule.h>
#include <psp2/appmgr.h>
#include "apps_policy.h"
#define APPS_MAX 2048
typedef struct {char id[256],title[96],path[PATH];uint64_t bytes;unsigned kind,status,selected;} AppItem;
static AppItem *items;
static unsigned ac,ai,af,avis[APPS_MAX],an,alim;
enum { A_INSTALLED=1,A_DATA=2,A_ORPHAN=3,A_UNKNOWN=4 };
static const char *app_labels[]={"","APP","DADOS","ORFAO?","REVISAR"};
static void data_walk(const char *p,unsigned depth,Snapshot *s,int save);
static int paf_owned,prom_owned,prom_ready;
static void promoter_close(void){
    if(prom_ready)scePromoterUtilityExit();
    prom_ready=0;
    if(prom_owned)sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    prom_owned=0;
    if(paf_owned){SceSysmoduleOpt o={0};sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF,0,NULL,&o);}
    paf_owned=0;
}
static int promoter_open(void){
    int rc;
    if(sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PAF)<0){
        uint32_t args[]={0x180000,0xffffffff,0xffffffff,1,0xffffffff,0xffffffff};
        int result=-1;
        SceSysmoduleOpt o={0};o.flags=sizeof(o);o.result=&result;o.unused[0]=o.unused[1]=-1;
        rc=sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF,sizeof(args),args,&o);
        if(rc<0)return rc;
        paf_owned=1;
    }
    if(sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL)<0){
        rc=sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
        if(rc<0){promoter_close();return rc;}
        prom_owned=1;
    }
    rc=scePromoterUtilityInit();
    if(rc<0){promoter_close();return rc;}
    prom_ready=1;return 0;
}
static int registered(const char *id){int result=0;return prom_ready&&scePromoterUtilityCheckExist(id,&result)>=0;}
static int absent_error(int rc){return (uint32_t)rc==0x80010002u;}
static int installed_path(const char *id){
    int uncertain=0;
    const char *roots[]={"ux0:/app","uma0:/app","imc0:/app","ur0:/app","gro0:/app","grw0:/app"};
    for(unsigned i=0;i<6;i++){
        SceIoStat st;char p[PATH];int root=sceIoGetstat(roots[i],&st);
        if(root<0){if(i==0||!absent_error(root))uncertain=1;continue;}
        if(!directory(&st)||!join(p,roots[i],id)){uncertain=1;continue;}
        int rc=sceIoGetstat(p,&st);
        if(rc>=0)return 1;
        if(!absent_error(rc))uncertain=1;
    }
    return uncertain?-1:0;
}
static uint16_t rd16(const uint8_t *p){return (uint16_t)p[0]|(uint16_t)p[1]<<8;}
static uint32_t rd32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
/* Parse bounded param.sfo, validate TITLE_ID against directory; display TITLE. */
static int sfo_title(const char *path,const char *id,char *title,size_t cap){
    char p[PATH];int n=snprintf(p,sizeof(p),"%s/sce_sys/param.sfo",path);
    if(n<0||n>=PATH)return 0;
    SceIoStat st;if(sceIoGetstat(p,&st)<0||!regular(&st)||st.st_size<20||st.st_size>65536)return 0;
    unsigned size=(unsigned)st.st_size;uint8_t *buf=malloc(size);if(!buf)return 0;
    SceUID fd=sceIoOpen(p,SCE_O_RDONLY,0);if(fd<0){free(buf);return 0;}
    unsigned got=0;while(got<size){int rc=sceIoRead(fd,buf+got,size-got);if(rc<=0)break;got+=(unsigned)rc;}sceIoClose(fd);
    int valid=0;title[0]=0;
    if(got!=size||rd32(buf)!=0x46535000u)goto done;
    unsigned keys=rd32(buf+8),values=rd32(buf+12),cnt=rd32(buf+16);
    if(cnt>(size-20)/16||keys<20+16*cnt||keys>values||values>size)goto done;
    for(unsigned i=0;i<cnt;i++){
        const uint8_t *e=buf+20+i*16;unsigned ko=rd16(e),len=rd32(e+4),vo=rd32(e+12);
        if(ko>=values-keys||vo>size-values||len>size-values-vo||!len)continue;
        const char *key=(const char *)buf+keys+ko,*val=(const char *)buf+values+vo;
        if(!memchr(key,0,values-keys-ko)||!memchr(val,0,len))continue;
        if(!strcmp(key,"TITLE_ID")&&!strcmp(val,id))valid=1;
        if(!strcmp(key,"TITLE")){
            size_t j=0;for(;val[j]&&j+1<cap;j++){unsigned char c=val[j];title[j]=(c>=32&&c<127)?c:'?';}title[j]=0;
        }
    }
done:free(buf);if(!title[0])snprintf(title,cap,"%s",id);return valid;
}
static void app_collect(const char *root,int data){
    SceUID fd=sceIoDopen(root);if(fd<0)return;
    SceIoDirent d;for(;;){memset(&d,0,sizeof(d));int rc=sceIoDread(fd,&d);if(rc<=0){if(rc<0)alim++;break;}
        d.d_name[255]=0;if(!directory(&d.d_stat)||(data?protected_data_name(d.d_name):!app_id(d.d_name)))continue;
        char p[PATH];if(!join(p,root,d.d_name))continue;
        if(ac>=APPS_MAX){alim++;break;}
        AppItem *a=&items[ac];memset(a,0,sizeof(*a));strcpy(a->id,d.d_name);strcpy(a->path,p);
        if(!data){if(!sfo_title(p,a->id,a->title,sizeof(a->title)))continue;a->kind=A_INSTALLED;}
        else {
            if(!data_id(p))continue;
            int linked=0;
            for(unsigned j=0;j<ac;j++)if(items[j].kind==A_INSTALLED&&name_matches(a->id,items[j].title,items[j].id)){linked=1;break;}
            int exact=likely_id(a->id),fs=exact?installed_path(a->id):-1,db=exact&&registered(a->id);
            a->kind=linked||fs==1||db?A_DATA:((exact&&fs==0&&prom_ready)||family(a->id))?A_ORPHAN:A_UNKNOWN;
            snprintf(a->title,sizeof(a->title),"%.95s",a->id);
            Snapshot measure={0,0,0,1};data_walk(p,0,&measure,0);a->bytes=measure.bytes;a->status=measure.ok;
            if(!measure.ok)alim++;
            if((ac%8)==0){clear();P("\n  Analisando pastas de dados...\n  %u encontradas\n  %.90s\n",ac,p);}

        }
        ac++;
    }sceIoDclose(fd);
}
static int by_size(const void *x,const void *y){const AppItem *a=x,*b=y;if(a->kind!=b->kind)return (int)a->kind-(int)b->kind;if(a->bytes!=b->bytes)return a->bytes>b->bytes?-1:1;return strcasecmp(a->id,b->id);}
static void app_index(void){an=0;for(unsigned i=0;i<ac;i++)if(!af||items[i].kind==af||(af==A_ORPHAN&&items[i].kind==A_UNKNOWN))avis[an++]=i;if(ai>=an)ai=an?an-1:0;}
static void apps_scan(void){
    ac=ai=af=alim=0;
    clear();P("\n  Gerenciador: buscando aplicativos e pastas de dados...\n");
    int rc=promoter_open();
    app_collect("ux0:/app",0);
    app_collect("uma0:/app",0);app_collect("imc0:/app",0);app_collect("ur0:/app",0);app_collect("gro0:/app",0);
    for(unsigned i=0;i<4;i++){char root[PATH];if(join(root,vols[i],"data"))app_collect(root,1);}
    if(rc>=0)promoter_close();
    qsort(items,ac,sizeof(*items),by_size);
    app_index();
}
static int app_confirm(void){
    P("\n  L+R+X confirma exclusao permanente. O cancela.\n");
    release_buttons();
    for(;;){unsigned k=buttons();if(k&SCE_CTRL_CIRCLE)return 0;
        if((k&(SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER|SCE_CTRL_CROSS))==(SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER|SCE_CTRL_CROSS))return 1;
        sleep_ms(20);
    }
}
/* Independent exact-file snapshot for explicit data removal. Unlike cleanup
 * of stale cache, a deliberate data reset is not age-restricted. */
static void data_walk(const char *p,unsigned depth,Snapshot *s,int save){
    if(!s->ok||depth>DEPTH){s->ok=0;return;}
    SceUID fd=sceIoDopen(p);if(fd<0){s->ok=0;return;}
    SceIoDirent d;
    while(s->ok){memset(&d,0,sizeof(d));int rc=sceIoDread(fd,&d);if(rc<=0){if(rc<0)s->ok=0;break;}
        d.d_name[255]=0;if(eq(d.d_name,".")||eq(d.d_name,".."))continue;
        char child[PATH];if(!join(child,p,d.d_name)){s->ok=0;break;}
        if(directory(&d.d_stat)){s->hash^=hash_path(child,&d.d_stat);data_walk(child,depth+1,s,save);}
        else if(regular(&d.d_stat)){s->bytes+=(uint64_t)d.d_stat.st_size;s->files++;s->hash^=hash_path(child,&d.d_stat);
            if(s->files>MAX){s->ok=0;break;}
            if(save){Entry *e=&plan[plan_count++];strcpy(e->path,child);e->bytes=d.d_stat.st_size;e->hash=hash_path(child,&d.d_stat);}
        }else{s->ok=0;break;}
    }sceIoDclose(fd);
}
static int data_file_same(const Entry *e){SceIoStat s;return sceIoGetstat(e->path,&s)>=0&&regular(&s)&&hash_path(e->path,&s)==e->hash;}
/* Remove exact files only; leave directories to avoid deleting newly-created
 * or shared directory structure on a concurrently modified volume. */
static void data_delete(const AppItem *a){
    if(!data_id(a->path))return;
    SceIoStat st;
    if(sceIoGetstat(a->path,&st)<0||!directory(&st))return;
    Snapshot before={0,0,0,1};data_walk(a->path,0,&before,0);
    clear();char b[32];human(b,sizeof(b),before.bytes);
    P("\n  APAGAR DADOS DO APP\n\n  %s\n  %s\n  %llu arquivos | %s\n",a->id,a->path,(unsigned long long)before.files,b);
    if(!before.ok){P("\n  Nao foi possivel verificar toda a pasta. Nada apagado.\n");press();return;}
    P("\n  Pode apagar configuracoes, progresso e arquivos necessarios ao app.\n  Faca backup e feche o app. A instalacao nao sera removida.\n");
    if(a->kind==A_ORPHAN||a->kind==A_UNKNOWN)P("  Possivel orfao nao e prova de que os dados nao sao usados.\n");
    if(!app_confirm())return;
    Snapshot after={0,0,0,1};plan_count=0;data_walk(a->path,0,&after,1);
    unsigned done=0;uint64_t bytes=0;int ok=after.ok&&before.files==after.files&&before.bytes==after.bytes&&before.hash==after.hash;
    for(unsigned i=0;i<plan_count&&ok;i++)if(!data_file_same(&plan[i]))ok=0;
    for(unsigned i=0;i<plan_count&&ok;i++){
        if(!data_file_same(&plan[i])||sceIoRemove(plan[i].path)<0){ok=0;break;}
        done++;bytes+=plan[i].bytes;
    }
    // Only prune an empty root; leave nested paths untouched.
    if(ok)sceIoRmdir(a->path);
    clear();human(b,sizeof(b),bytes);P("\n  %u arquivos removidos | %s\n  %s\n\n  X voltar\n",done,b,ok?"Concluido.": "Interrompido por alteracao ou erro de acesso.");
    press();
}
static void uninstall_app(const AppItem *a){
    if(a->kind!=A_INSTALLED||protected_id(a->id)||!prefix(a->path,"ux0:/app/")){clear();P("App protegido ou fora de ux0.\n");press();return;}
    char title[96];if(!sfo_title(a->path,a->id,title,sizeof(title)))return;
    clear();P("\n  DESINSTALAR APLICATIVO\n\n  %s\n  %s\n\n  O servico do Vita pode remover saves, atualizacoes e DLC associados.\n  Faca backup do progresso. Feche o jogo antes de continuar.\n  Nenhum rebuild da database sera solicitado.\n",title,a->id);
    if(!app_confirm())return;
    clear();P("\n  Desinstalando pelo servico de pacotes do Vita...\n");
    int rc=promoter_open();
    if(rc>=0){
        if(!registered(a->id))rc=-1;
        else {SceUID pid=-1;if(sceAppMgrGetIdByName(&pid,a->id)>=0&&pid>=0)rc=-2;
            else rc=scePromoterUtilityDeletePkg(a->id);}
        if(rc>=0){
            // Some service versions complete asynchronously.
            for(unsigned i=0;i<100&&registered(a->id);i++)sleep_ms(100);
            if(registered(a->id))rc=-3;
        }
        promoter_close();
    }
    clear();P("\n  %s\n  Resultado: 0x%08X\n\n  X voltar\n",rc>=0?"Pedido de desinstalacao aceito. Confira a LiveArea.":"Nao concluido. Nenhuma exclusao manual da pasta app foi feita.",(unsigned)rc);
    press();
}
static void review_selected_data(void){
    unsigned n=0;uint64_t bytes=0;
    for(unsigned i=0;i<ac;i++)if(items[i].selected&&items[i].kind!=A_INSTALLED){n++;bytes+=items[i].bytes;}
    if(!n)return;
    char b[32];human(b,sizeof(b),bytes);clear();
    P("\n  REVISAO DAS PASTAS MARCADAS\n\n  %u pastas | %s estimados\n\n  Cada pasta sera apresentada para confirmacao individual.\n  Dados desconhecidos podem conter saves, jogos ou configuracoes.\n  X iniciar revisao | O voltar\n",n,b);
    if(press()&SCE_CTRL_CIRCLE)return;
    for(unsigned i=0;i<ac;i++){
        if(!items[i].selected||items[i].kind==A_INSTALLED)continue;
        clear();P("\n  PASTA MARCADA\n\n  %.180s\n\n  X revisar e confirmar esta pasta\n  Quadrado pular esta pasta\n  O encerrar revisao\n",items[i].path);
        unsigned k=press();if(k&SCE_CTRL_CIRCLE)break;
        if(k&SCE_CTRL_CROSS)data_delete(&items[i]);
    }
}
static void apps_menu(unsigned initial){
    items=calloc(APPS_MAX,sizeof(*items));if(!items){clear();P("Memoria insuficiente.\n");press();return;}
    apps_scan();af=initial;app_index();
    for(;;){
        header("GERENCIADOR DE APPS");
        rect(24,82,912,54,PANEL);
        unsigned marked=0;for(unsigned i=0;i<ac;i++)marked+=items[i].selected!=0;
        linef(36,91,WHITE,"%u registros  |  %u marcados  |  %u limites/erros",ac,marked,alim);
        rect(704,92,218,34,BLUE);text(715,101,"[] Marcar / desmarcar",1,2,WHITE,25);
        linef(36,113,MUTED,"Filtro: %s",af?app_labels[af]:"TODOS");
        unsigned first=ai/8*8;
        for(unsigned i=first;i<an&&i<first+8;i++){
            AppItem *a=&items[avis[i]];int y=148+(int)(i-first)*39;
            rect(24,y,912,36,i==ai?BLUE:PANEL);
            rect(34,y+9,18,18,a->selected?GREEN:LIGHT);
            if(a->selected)text(36,y+10,"X",1,2,BG,1);
            linef(58,y+10,a->kind>=A_ORPHAN?AMBER:GREEN,"%s",app_labels[a->kind]);
            text(132,y+10,a->kind==A_INSTALLED?a->title:a->path,1,2,WHITE,77);
            char sz[32];human(sz,sizeof(sz),a->bytes);
            if(a->kind!=A_INSTALLED)linef(790,y+10,a->status?GREEN:AMBER,"%s%s",a->status?"":">=",sz);
        }
        if(!an)text(48,200,"Nenhum item nesta categoria.",2,2,MUTED,40);
        linef(24,471,AMBER,"ORFAO? = suspeita | REVISAR = nome sem vinculo | Backup antes de apagar.");
        footer("X acao  |  SELECT marcar  |  [] marcar tudo  |  TRI revisar  |  L/R filtro  |  O voltar");
        gui_present();
        unsigned k=press();if(k&SCE_CTRL_CIRCLE)break;
        if(k&SCE_CTRL_START){unsigned keep=af;apps_scan();af=keep;app_index();continue;}
        if(k&SCE_CTRL_UP&&ai)ai--;
        if(k&SCE_CTRL_DOWN&&ai+1<an)ai++;
        if(k&SCE_CTRL_LTRIGGER){af=(af+4)%5;ai=0;app_index();}
        if(k&SCE_CTRL_RTRIGGER){af=(af+1)%5;ai=0;app_index();}
        if((k&SCE_CTRL_SELECT)&&an&&items[avis[ai]].kind!=A_INSTALLED){AppItem *a=&items[avis[ai]];a->selected=!a->selected;}
        if(k&SCE_CTRL_SQUARE){
            int mark=0;for(unsigned i=0;i<an;i++)if(items[avis[i]].kind!=A_INSTALLED&&!items[avis[i]].selected)mark=1;
            for(unsigned i=0;i<an;i++)if(items[avis[i]].kind!=A_INSTALLED)items[avis[i]].selected=mark;
        }
        if(k&SCE_CTRL_TRIANGLE){review_selected_data();unsigned keep=af;apps_scan();af=keep;app_index();continue;}
        if((k&SCE_CTRL_CROSS)&&an){AppItem a=items[avis[ai]];
            if(a.kind==A_INSTALLED)uninstall_app(&a);else data_delete(&a);
            unsigned keep=af;apps_scan();af=keep;app_index();
        }
    }
    free(items);items=NULL;
}
