#ifndef APPS_POLICY_H
#define APPS_POLICY_H
#include <string.h>
#include <strings.h>
#include <ctype.h>
static int app_id(const char *s){if(strlen(s)!=9)return 0;for(unsigned i=0;i<9;i++)if(!((s[i]>='A'&&s[i]<='Z')||(s[i]>='0'&&s[i]<='9')))return 0;return 1;}
static int protected_id(const char *s){return !app_id(s)||!strncasecmp(s,"NPXS",4)||!strcasecmp(s,"CGCL00001")||!strcasecmp(s,"VITASHELL")||!strcasecmp(s,"MLCL00001")||!strcasecmp(s,"PKGJ00000");}
static int folder_name(const char *s){if(!*s||*s=='.'||strlen(s)>255)return 0;for(;*s;s++)if((unsigned char)*s<32||*s=='/'||*s=='\\'||*s==':'||(unsigned char)*s==127)return 0;return 1;}
static void norm(const char *s,char *out,unsigned cap){unsigned n=0;for(;*s&&n+1<cap;s++){unsigned char c=(unsigned char)*s;if(c<128&&isalnum(c))out[n++]=(char)tolower(c);}out[n]=0;}
static int protected_data_name(const char *s){
 char n[256];norm(s,n,sizeof(n));
 const char *keep[]={"vitashell","mlcl00001","molecularshell","cgcl00001","cangacocleaner","pkgj","pkgi","pkgj00000","tai","system","shell","savedata","saves","save","savestates","roms","bios","backup","backups","music","picture","pictures","video","videos","download","downloads","pspemu","license","trophy","config","configs","shared","data","npdrm","vdbdata","vdbvpk","vitadb","vitadbdownloader"};
 if(!folder_name(s)||!strncasecmp(s,"NPXS",4)||!*n)return 1;
 for(unsigned i=0;i<sizeof(keep)/sizeof(*keep);i++)if(!strcmp(n,keep[i]))return 1;return 0;
}
static int data_id(const char *p){const char *roots[]={"ux0:/data/","uma0:/data/","imc0:/data/","ur0:/data/"};for(unsigned i=0;i<4;i++){size_t n=strlen(roots[i]);if(!strncmp(p,roots[i],n))return !protected_data_name(p+n);}return 0;}
static int likely_id(const char *s){if(!app_id(s))return 0;for(unsigned i=0;i<9;i++)if(isdigit((unsigned char)s[i]))return 1;return 0;}
static const char *family(const char *s){
 static const struct {const char *alias,*key;} map[]={
 {"vitaplus","vitaplus"},{"vitaplusfork","vitaplus"},{"vitapluscovers","vitaplus"},{"vtpl00001","vitaplus"},{"vtplps352","vitaplus"},{"vtplps353","vitaplus"},{"vtplps354","vitaplus"},
 {"twitchonvita","twitchonvita"},{"vitatwitch","twitchonvita"},{"vtwi00001","twitchonvita"},{"twhv00001","twitchonvita"},
 {"greenvita","greenvita"},{"greenvitaxconsole","greenvita"},{"vitaflux","vitaflux"},{"vitafluxer","vitaflux"},{"vflx00001","vitaflux"},
 {"celestiavita","celestia"},{"celestia","celestia"},{"ysflight","ysflight"},{"ysflightvita","ysflight"},{"ysflightvitaedition","ysflight"},
 {"nerfvita","nerfarena"},{"nerfarenablast","nerfarena"},{"nerfarena","nerfarena"},{"nerfarenavitaedition","nerfarena"},{"etlegacy","etlegacy"},{"enemyterritoryvita","etlegacy"},{"enemyterritory","etlegacy"},
 {"youtubeonvita","youtubeonvita"},{"youtubeonvitanoads","youtubeonvita"},{"vitaorbis","vitaorbis"},{"myshell","vitaorbis"},{"vitaflix","vitaflix"},{"vitaflixptbr","vitaflix"},
 {"opennow","opennow"},{"opennowvita","opennow"},{"rocknrollracing","rocknrollracing"},{"rocknrollracingvitaedition","rocknrollracing"},{"scarfacepsvita","scarface"},{"scarfacevita","scarface"},{"trespasservita","trespasser"},{"jurassicparktrespasservita","trespasser"}};
 char n[256];norm(s,n,sizeof(n));if(!strncmp(n,"ytns100",7)&&strlen(n)==9)return "youtubeonvita";
 for(unsigned i=0;i<sizeof(map)/sizeof(*map);i++)if(!strcmp(n,map[i].alias))return map[i].key;return NULL;
}
static int name_matches(const char *folder,const char *title,const char *id){
 char a[256],b[256],c[256];norm(folder,a,sizeof(a));norm(title,b,sizeof(b));norm(id,c,sizeof(c));
 if(*a&&(!strcmp(a,b)||!strcmp(a,c)))return 1;
 const char *f=family(folder),*g=family(title),*h=family(id);return f&&((g&&!strcmp(f,g))||(h&&!strcmp(f,h)));
}
#endif
