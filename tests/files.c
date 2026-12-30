#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
static FILE *font(const char *key){
    char path[256];
    if(!key||strpbrk(key,"/\\")||strlen(key)>63)abort();
    snprintf(path,sizeof path,"app/assets/%s",key);
    return fopen(path,"rb");
}
int fail_font_once;
long cfw_file_size(int where,const char *key){
    if(fail_font_once && strstr(key,".ttf")){fail_font_once=0;return -1;}
    if(!strcmp(key,"rails.bin") && getenv("TEST_MISSING_CACHE"))return -1;
    FILE *f=font(key);if(!f||where!=1)return -1;
    fseek(f,0,SEEK_END);long n=ftell(f);fclose(f);return n;
}
long cfw_file_read(int where,const char *key,uint32_t pos,void *buf,uint32_t bytes){
    if(!strcmp(key,"rails.bin") && getenv("TEST_MISSING_CACHE"))return -1;
    FILE *f=font(key);if(!f||where!=1)return -1;
    fseek(f,pos,SEEK_SET);long n=fread(buf,1,bytes,f);fclose(f);
    if(!strcmp(key,"rails.bin") && pos==0 && n>0){
        if(getenv("TEST_BROKEN_CACHE"))((unsigned char *)buf)[0]^=1;
        if(getenv("TEST_SHORT_CACHE"))return n-1;
    }
    return n;
}
void cfw_log(const char *fmt,...){fprintf(stderr,"log: %s\n",fmt);}

/* The host fixture serializes both orders of worker and tick callbacks. */
static int locked;
void cfw_lock(void){if(locked)abort();locked=1;}
void cfw_unlock(void){if(!locked)abort();locked=0;}
