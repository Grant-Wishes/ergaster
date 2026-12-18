#include "lab/utf8.h"
#include <string.h>
size_t lab_utf8_decode(const char *s,size_t n,uint32_t *out){
    if(!s||!n)return 0;
    const unsigned char *p=(const unsigned char*)s;uint32_t c=p[0];size_t k;
    if(c<128)k=1;else if(c>=0xc2&&c<=0xdf){k=2;c&=31;}else if(c>=0xe0&&c<=0xef){k=3;c&=15;}else if(c>=0xf0&&c<=0xf4){k=4;c&=7;}else return 0;
    if(k>n)return 0;
    for(size_t i=1;i<k;i++){if((p[i]&0xc0)!=0x80)return 0;c=(c<<6)|(p[i]&63);}
    if((k==2&&c<128)||(k==3&&c<2048)||(k==4&&c<65536)||c>0x10ffff||(c>=0xd800&&c<=0xdfff))return 0;
    if(out)*out=c;
    return k;
}
size_t lab_utf8_encode(uint32_t c,char out[4]){
    if(c>0x10ffff||(c>=0xd800&&c<=0xdfff))return 0;
    if(c<128){out[0]=(char)c;return 1;}
    if(c<2048){out[0]=(char)(0xc0|(c>>6));out[1]=(char)(0x80|(c&63));return 2;}
    if(c<65536){out[0]=(char)(0xe0|(c>>12));out[1]=(char)(0x80|((c>>6)&63));out[2]=(char)(0x80|(c&63));return 3;}
    out[0]=(char)(0xf0|(c>>18));out[1]=(char)(0x80|((c>>12)&63));out[2]=(char)(0x80|((c>>6)&63));out[3]=(char)(0x80|(c&63));return 4;
}
bool lab_utf8_valid(const char *s,size_t n,bool whitespace){
    if(!s)return false;
    for(size_t i=0;i<n;){uint32_t c;size_t k=lab_utf8_decode(s+i,n-i,&c);if(!k)return false;if(c<32||c==127||(c>=128&&c<160)){if(!whitespace||(c!='\n'&&c!='\r'&&c!='\t'))return false;}i+=k;}
    return true;
}
void lab_utf8_backspace(char *s){size_t n=strlen(s);if(!n)return;do{n--;}while(n&&((unsigned char)s[n]&0xc0)==0x80);s[n]=0;}
bool lab_utf8_append(char *s,size_t cap,const char *text){size_t n=strlen(s),m=strlen(text);if(n>=cap||m>=cap-n||!lab_utf8_valid(text,m,true))return false;memcpy(s+n,text,m+1);return true;}
