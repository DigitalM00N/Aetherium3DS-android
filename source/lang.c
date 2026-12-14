#include "lang.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
static const struct { const char *en,*ru; } entries[]={
#include "ru.inc"
};
int russian=0;
void language_init(void){
    FILE *f=fopen("language","r");
    russian = f && fgetc(f) == '1';
    if (f) fclose(f);
}
void language_save(void){
    FILE *f=fopen("language.tmp","w");
    if(!f)return;
    int ok=fputc(russian?'1':'0',f);
    if(!fclose(f)&&ok!=EOF)rename("language.tmp","language");
}
const char *tr(const char *text){
    if(!russian||!text||!*text||(unsigned char)*text>=128)return text;
    int l=0,r=sizeof entries/sizeof entries[0];
    while(l<r){
        int m=(l+r)/2;
        int diff=strcmp(text,entries[m].en);
        if(!diff)return entries[m].ru;
        if(diff>0)l=m+1;else r=m;
    }
    return text;
}
unsigned folded(const char **s){
    unsigned c=(unsigned char)*(*s)++;
    if(c<128)return tolower(c);
    if(c>=192&&c<224&&**s){
        c=((c&31)<<6)|(*(*s)++&63);
        if(c>=0x410&&c<=0x42f)c+=32;
        if(c==0x401||c==0x451)c=0x435;
    }
    return c;
}
