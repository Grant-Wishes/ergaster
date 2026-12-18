#include "lab/json.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {LabJson *j;const char *p;unsigned depth;} Parser;
static void space(Parser *p){while(*p->p==' '||*p->p=='\t'||*p->p=='\r'||*p->p=='\n')p->p++;}
static bool put(Parser *p,unsigned c){if(p->j->used>=LAB_JSON_BYTES)return false;p->j->strings[p->j->used++]=(char)c;return true;}
static int hex(unsigned char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
static bool code(Parser *p,unsigned *u){*u=0;for(unsigned k=0;k<4;k++){int h=hex((unsigned char)*p->p);if(h<0)return false;p->p++;*u=*u*16+(unsigned)h;}return true;}
static char *string(Parser *p){
    if(*p->p++!='"')return NULL;
    char *s=p->j->strings+p->j->used;
    while(*p->p&&*p->p!='"'){
        unsigned c=(unsigned char)*p->p++;
        if(c<32)return NULL;
        if(c=='\\'){
            c=(unsigned char)*p->p++;if(!c)return NULL;
            switch(c){case '"':case '\\':case '/':break;case 'b':c=8;break;case 'f':c=12;break;case 'n':c=10;break;case 'r':c=13;break;case 't':c=9;break;
            case 'u':{if(!code(p,&c)||!c)return NULL;if(c>=0xd800&&c<=0xdbff){unsigned low;if(*p->p++!='\\'||*p->p++!='u'||!code(p,&low)||low<0xdc00||low>0xdfff)return NULL;c=0x10000+((c-0xd800)<<10)+low-0xdc00;}else if(c>=0xdc00&&c<=0xdfff)return NULL;
                if(c>=0x10000){if(!put(p,0xf0|(c>>18))||!put(p,0x80|((c>>12)&63)))return NULL;}else if(c>=0x800){if(!put(p,0xe0|(c>>12)))return NULL;}
                if(c>=0x80){if(c<0x800&&!put(p,0xc0|(c>>6)))return NULL;if(c>=0x800&&!put(p,0x80|((c>>6)&63)))return NULL;c=0x80|(c&63);}break;}
            default:return NULL;}
        }else if(c>=0x80){ /* Validate raw UTF-8, including overlong/surrogate encodings. */
            unsigned n=c>=0xf0?3:c>=0xe0?2:c>=0xc2?1:0,v=c&((1u<<(6-n))-1);if(!n||c>0xf4)return NULL;
            if(!put(p,c))return NULL;
            for(unsigned k=0;k<n;k++){unsigned b=(unsigned char)*p->p;if(b<0x80||b>0xbf)return NULL;p->p++;v=(v<<6)|(b&63);if(!put(p,b))return NULL;}
            if(v<(n==1?0x80u:n==2?0x800u:0x10000u)||v>0x10ffff||(v>=0xd800&&v<=0xdfff))return NULL;
            continue;
        }
        if(!put(p,c))return NULL;
    }
    if(*p->p!='"'||!put(p,0))return NULL;
    p->p++;return s;
}
static unsigned value(Parser *p){
    space(p);if(p->depth++>=32||p->j->count+1>=LAB_JSON_NODES)return 0;
    unsigned i=++p->j->count;LabJsonNode *v=&p->j->nodes[i];
    if(*p->p=='{'||*p->p=='['){bool object=*p->p++=='{';v->type=object?LJ_OBJECT:LJ_ARRAY;char end=object?'}':']';space(p);unsigned *next=&v->child;
        if(*p->p!=end)for(;;){char *key=NULL;if(object){if(*p->p!='"'||!(key=string(p)))return 0;for(unsigned x=v->child;x;x=p->j->nodes[x].next)if(!strcmp(key,p->j->nodes[x].key))return 0;space(p);if(*p->p++!=':')return 0;}
            unsigned c=value(p);if(!c)return 0;p->j->nodes[c].key=key;*next=c;next=&p->j->nodes[c].next;space(p);if(*p->p!=',')break;p->p++;space(p);}
        if(*p->p++!=end)return 0;
    }else if(*p->p=='"'){v->type=LJ_STRING;v->text=string(p);if(!v->text)return 0;
    }else if(!strncmp(p->p,"null",4)){v->type=LJ_NULL;p->p+=4;
    }else if(!strncmp(p->p,"true",4)||!strncmp(p->p,"false",5)){v->type=LJ_BOOL;bool yes=*p->p=='t';v->text=yes?"true":"false";p->p+=yes?4:5;
    }else{
        const char *start=p->p;if(*p->p=='-')p->p++;if(*p->p=='0')p->p++;else{if(*p->p<'1'||*p->p>'9')return 0;while(isdigit((unsigned char)*p->p))p->p++;}
        if(*p->p=='.'){p->p++;if(!isdigit((unsigned char)*p->p))return 0;while(isdigit((unsigned char)*p->p))p->p++;}
        if(*p->p=='e'||*p->p=='E'){p->p++;if(*p->p=='+'||*p->p=='-')p->p++;if(!isdigit((unsigned char)*p->p))return 0;while(isdigit((unsigned char)*p->p))p->p++;}
        v->type=LJ_NUMBER;v->text=p->j->strings+p->j->used;while(start<p->p)if(!put(p,(unsigned char)*start++))return 0;if(!put(p,0))return 0;errno=0;double d=strtod(v->text,NULL);if(errno||!isfinite(d))return 0;
    }
    p->depth--;return i;
}
void lab_json_free(LabJson *j){if(j){free(j->nodes);free(j->strings);memset(j,0,sizeof *j);}}
bool lab_json_parse(LabJson *j,const char *s){memset(j,0,sizeof *j);if(!s||strlen(s)>=LAB_JSON_BYTES)return false;j->nodes=calloc(LAB_JSON_NODES,sizeof *j->nodes);j->strings=malloc(LAB_JSON_BYTES);if(!j->nodes||!j->strings){lab_json_free(j);j->allocation_failed=true;return false;}Parser p={j,s,0};bool ok=value(&p)==1;if(ok){space(&p);if(*p.p)ok=false;}if(!ok)lab_json_free(j);return ok;}
unsigned lab_json_get(const LabJson *j,unsigned i,const char *key){if(!j||!i||i>j->count||j->nodes[i].type!=LJ_OBJECT)return 0;for(unsigned n=j->nodes[i].child;n;n=j->nodes[n].next)if(!strcmp(j->nodes[n].key,key))return n;return 0;}
const char *lab_json_string(const LabJson *j,unsigned i){return j&&i&&i<=j->count&&j->nodes[i].type==LJ_STRING?j->nodes[i].text:NULL;}
bool lab_json_number(const LabJson *j,unsigned i,double *d){if(!j||!i||i>j->count||j->nodes[i].type!=LJ_NUMBER)return false;*d=strtod(j->nodes[i].text,NULL);return isfinite(*d);}
bool lab_json_id(const LabJson *j,unsigned i,uint64_t *v){const char *s=lab_json_string(j,i);if(!s||!*s||(s[0]=='0'&&s[1]))return false;*v=0;for(;*s;s++){if(*s<'0'||*s>'9'||*v>(UINT64_MAX-(unsigned)(*s-'0'))/10)return false;*v=*v*10+(unsigned)(*s-'0');}return true;}
void lab_json_write(LabJsonWriter *w,const char *fmt,...){if(w->failed)return;va_list ap;va_start(ap,fmt);int n=vsnprintf(w->data+w->size,w->capacity-w->size,fmt,ap);va_end(ap);if(n<0||(size_t)n>=w->capacity-w->size){w->failed=true;return;}w->size+=(size_t)n;}
void lab_json_quote(LabJsonWriter *w,const char *s){lab_json_write(w,"\"");for(const unsigned char *p=(const unsigned char *)s;*p;p++){if(*p=='"'||*p=='\\')lab_json_write(w,"\\%c",*p);else if(*p<32)lab_json_write(w,"\\u%04x",*p);else lab_json_write(w,"%c",*p);}lab_json_write(w,"\"");}
void lab_json_emit(LabJsonWriter *w,const LabJson *j,unsigned i){if(!i){lab_json_write(w,"null");return;}const LabJsonNode *n=&j->nodes[i];if(n->type==LJ_STRING)lab_json_quote(w,n->text);else if(n->type==LJ_NULL)lab_json_write(w,"null");else if(n->type==LJ_BOOL||n->type==LJ_NUMBER)lab_json_write(w,"%s",n->text);else{bool obj=n->type==LJ_OBJECT;lab_json_write(w,obj?"{":"[");for(unsigned c=n->child;c;c=j->nodes[c].next){if(c!=n->child)lab_json_write(w,",");if(obj){lab_json_quote(w,j->nodes[c].key);lab_json_write(w,":");}lab_json_emit(w,j,c);}lab_json_write(w,obj?"}":"]");}}
