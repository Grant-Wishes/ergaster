/* Phase UI-4 step 4b (docs/READABLE_MODEL.md, "Notes and comments"): the comments a person writes in the readable text, and where they go when the text is written again.
   THE ANCHORING RULE. A comment is a run of lines that start with '#' (after the indentation), except the formatter's own section headings (`# CAD`: a comment line that its
   text writes at column 0). It is attached to the next line that writes a record: by that record's ID when the record is in the model (an ID survives a rename, a
   reformatting, a reload, an edit made elsewhere), else by the words of that line up to its first ':' outside quotes and their occurrence among the lines with the same
   words. A comment with no record after it belongs to the end of the text. Placing the comments in a text written again puts each one directly above its record, at the
   indentation of that line (a top-level one after a blank line when the line before it is neither blank nor a comment), unless it is already there; one whose record is in
   the text no more goes to the end of the text, so that nothing the person wrote is lost. Nothing here touches the model. */
#include "lab/readable.h"
#include "../agent/records.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *s;size_t n,indent; } Line;
static size_t split(const char *text,Line **out){
    size_t n=1;for(const char *p=text;*p;p++)n+=*p=='\n';Line *v=malloc(n*sizeof *v);if(!v){*out=NULL;return 0;}
    size_t k=0;for(const char *p=text;;){const char *e=strchr(p,'\n');size_t len=e?(size_t)(e-p):strlen(p),ind=0;while(ind<len&&p[ind]==' ')ind++;v[k++]=(Line){p,len,ind};if(!e)break;p=e+1;}
    *out=v;return k;
}
static bool blank(Line l){return l.indent==l.n;}
static bool comment(Line l){return l.indent<l.n&&l.s[l.indent]=='#';}
/* the words of a line up to its first ':' outside quotes, without its indentation */
static void line_key(Line l,char *key,size_t cap){
    const char *s=l.s+l.indent;size_t n=l.n-l.indent,k=0;bool q=false;while(k<n){char c=s[k];if(c=='"'&&(k==0||s[k-1]!='\\'))q=!q;if(c==':'&&!q)break;k++;}
    while(k&&isspace((unsigned char)s[k-1]))k--;snprintf(key,cap,"%.*s",(int)(k<cap-1?k:cap-1),s);
}
static unsigned occurrence(const Line *v,size_t line,const char *key){unsigned n=0;char k[200];for(size_t i=0;i<line;i++){if(blank(v[i])||comment(v[i]))continue;line_key(v[i],k,sizeof k);if(!strcmp(k,key))n++;}return n;}
static bool heading(const char *formatted,Line l){
    if(!formatted||l.indent)return false;
    for(const char *p=formatted;*p;){const char *e=strchr(p,'\n');size_t m=e?(size_t)(e-p):strlen(p);if(m==l.n&&*p=='#'&&!memcmp(p,l.s,m))return true;if(!e)break;p=e+1;}
    return false;
}
static LabId record_id(const LabProject *p,const char *record,long live){const AgentRecord *r=record?lab_agent_record(record):NULL;if(!r||live<0||(size_t)live>=r->count(p))return 0;return *(const LabId*)r->at(p,(size_t)live);}
static LabReadableLine *structure(const LabProject *p,const char *text,size_t lines){LabReadableLine *s=calloc(lines?lines:1,sizeof *s);if(s)lab_readable_lines(p,text,s,lines);return s;}

void lab_readable_comments_free(LabReadableComment *c,size_t n){for(size_t i=0;i<n&&c;i++)free(c[i].lines);free(c);}
bool lab_readable_comments_equal(const LabReadableComment *x,size_t nx,const LabReadableComment *y,size_t ny){
    if(nx!=ny)return false;
    for(size_t i=0;i<nx;i++)if(x[i].id!=y[i].id||x[i].occurrence!=y[i].occurrence||strcmp(x[i].record,y[i].record)||strcmp(x[i].key,y[i].key)||strcmp(x[i].lines,y[i].lines))return false;
    return true;
}
bool lab_readable_comments(const LabProject *live,const char *text,const char *formatted,LabReadableComment **out,size_t *count){
    *out=NULL;*count=0;Line *v;size_t n=split(text,&v);if(!v)return false;LabReadableLine *st=structure(live,text,n);if(!st){free(v);return false;}
    LabReadableComment *list=NULL;size_t used=0,cap=0;bool ok=true;
    for(size_t i=0;i<n&&ok;){
        if(!comment(v[i])||heading(formatted,v[i])){i++;continue;}
        size_t start=i;while(i<n&&comment(v[i])&&!heading(formatted,v[i]))i++;
        size_t bytes=0;for(size_t k=start;k<i;k++)bytes+=v[k].n-v[k].indent+1;char *lines=malloc(bytes+1);if(!lines){ok=false;break;}size_t at=0;
        for(size_t k=start;k<i;k++){memcpy(lines+at,v[k].s+v[k].indent,v[k].n-v[k].indent);at+=v[k].n-v[k].indent;if(k+1<i)lines[at++]='\n';}lines[at]=0;
        LabReadableComment c={.lines=lines};
        size_t t=i;while(t<n&&st[t].kind!=LAB_LINE_RECORD)t++;   /* the next line that writes a record */
        if(t<n){snprintf(c.record,sizeof c.record,"%s",st[t].record?st[t].record:"");c.id=record_id(live,st[t].record,st[t].live);line_key(v[t],c.key,sizeof c.key);c.occurrence=occurrence(v,t,c.key);}
        if(used==cap){size_t nc=cap?cap*2:16;LabReadableComment *q=realloc(list,nc*sizeof *q);if(!q){free(lines);ok=false;break;}list=q;cap=nc;}
        list[used++]=c;
    }
    free(st);free(v);
    if(!ok){lab_readable_comments_free(list,used);return false;}
    *out=list;*count=used;return true;
}
/* are the lines of a comment directly above line t (blank lines between allowed)? */
static bool above(const Line *v,size_t t,const char *lines){
    size_t parts=1;for(const char *p=lines;*p;p++)parts+=*p=='\n';
    size_t k=t;while(k&&blank(v[k-1]))k--;if(k<parts)return false;k-=parts;
    for(const char *p=lines;;){const char *e=strchr(p,'\n');size_t m=e?(size_t)(e-p):strlen(p);const Line l=v[k++];if(l.n-l.indent!=m||memcmp(l.s+l.indent,p,m))return false;if(!e)break;p=e+1;}
    return true;
}
static bool anywhere(const Line *v,size_t n,const char *lines){for(size_t t=0;t<=n;t++)if(above(v,t,lines))return true;return false;}
typedef struct { char *data;size_t size,cap;bool failed; } Out;
static void put(Out *o,const char *s,size_t n){if(o->failed)return;if(o->size+n+1>o->cap){size_t c=o->cap?o->cap:4096;while(c<o->size+n+1)c*=2;char *q=realloc(o->data,c);if(!q){o->failed=true;return;}o->data=q;o->cap=c;}memcpy(o->data+o->size,s,n);o->size+=n;o->data[o->size]=0;}
static void put_comment(Out *o,const char *lines,size_t indent){
    for(const char *p=lines;;){const char *e=strchr(p,'\n');size_t m=e?(size_t)(e-p):strlen(p);for(size_t k=0;k<indent;k++)put(o," ",1);put(o,p,m);put(o,"\n",1);if(!e)break;p=e+1;}
}
char *lab_readable_comments_place(const LabProject *live,const char *text,const LabReadableComment *c,size_t count){
    if(!count||!text)return NULL;
    Line *v;size_t n=split(text,&v);if(!v)return NULL;LabReadableLine *st=structure(live,text,n);if(!st){free(v);return NULL;}
    long *target=malloc(count*sizeof *target);if(!target){free(st);free(v);return NULL;}size_t inserted=0;
    for(size_t k=0;k<count;k++){
        const LabReadableComment *m=&c[k];long t=-1;
        if(m->id)for(size_t i=0;i<n&&t<0;i++)if(st[i].kind==LAB_LINE_RECORD&&st[i].record&&!strcmp(st[i].record,m->record)&&record_id(live,st[i].record,st[i].live)==m->id)t=(long)i;
        if(t<0&&m->key[0]){unsigned seen=0;char key[200];for(size_t i=0;i<n&&t<0;i++){if(blank(v[i])||comment(v[i]))continue;line_key(v[i],key,sizeof key);if(!strcmp(key,m->key)&&seen++==m->occurrence)t=(long)i;}}
        if(t>=0&&above(v,(size_t)t,m->lines))t=-2;                 /* already there */
        else if(t<0&&anywhere(v,n,m->lines))t=-2;                  /* a comment without its record, already in the text */
        target[k]=t;if(t!=-2)inserted++;
    }
    char *result=NULL;
    if(inserted){
        Out o={0};put(&o,"",0);size_t lines=n;bool ended=lines&&!v[lines-1].n;if(ended)lines--;   /* the empty piece after the last newline */
        for(size_t i=0;i<lines;i++){
            bool first=true;
            for(size_t k=0;k<count;k++)if(target[k]==(long)i){
                if(first&&!v[i].indent&&i&&!blank(v[i-1])&&!comment(v[i-1]))put(&o,"\n",1);   /* a comment at the top level starts a paragraph */
                put_comment(&o,c[k].lines,v[i].indent);first=false;}
            put(&o,v[i].s,v[i].n);put(&o,"\n",1);
        }
        bool any=false;for(size_t k=0;k<count;k++)if(target[k]==-1){if(!any&&o.size&&!(o.size>1&&o.data[o.size-2]=='\n'))put(&o,"\n",1);any=true;put_comment(&o,c[k].lines,0);}
        if(!ended&&!any&&o.size&&o.data[o.size-1]=='\n')o.data[--o.size]=0;   /* a text without a final newline keeps it so */
        if(!o.failed)result=o.data;else free(o.data);
    }
    free(target);free(st);free(v);return result;
}
