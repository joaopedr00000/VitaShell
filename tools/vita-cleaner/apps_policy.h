#ifndef APPS_POLICY_H
#define APPS_POLICY_H
#include <string.h>
#include <ctype.h>
static int app_id(const char *s){
    if(strlen(s)!=9)return 0;
    for(unsigned i=0;i<9;i++)if(!((s[i]>='A'&&s[i]<='Z')||(s[i]>='0'&&s[i]<='9')))return 0;
    return 1;
}
static int protected_id(const char *s){
    return !app_id(s)||!strncmp(s,"NPXS",4)||!strcmp(s,"CGCL00001")||
        !strcmp(s,"VITASHELL")||!strcmp(s,"MLCL00001");
}
static int data_id(const char *p){
    const char *roots[]={"ux0:/data/","uma0:/data/","imc0:/data/","ur0:/data/"};
    for(unsigned i=0;i<4;i++){size_t n=strlen(roots[i]);if(!strncmp(p,roots[i],n))return !protected_id(p+n);}
    return 0;
}
#endif
