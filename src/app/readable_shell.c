#include "lab/platform.h"
#include "readable_ui.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase UI-4 step 3: the two-pane screen (docs/READABLE_MODEL.md, "Interface"). A thin top bar; at the left the project as readable text in a text pane
   (src/ui/textpane.c), with the tabs model, notes and assistant; a divider that can be dragged; at the right the 3D scene of the CAD editor with three round buttons: ▶ runs structural
   studies through the background solves of the Study chapter (■ stops them), + a list of templates, ⋯ the rest (all settings, the four chapters, the console).

   LIVE SYNC. The text shows the live model whoever changed it. Four texts are kept: BASE, the model as formatted at the last revision the pane agreed with; AGREED, what the
   document said at that moment; the DOCUMENT the person edits; THEIRS, the model formatted after a revision made elsewhere. They are cut into top-level blocks (a line at column
   0 and the lines under it, keyed by its words up to the first ':' outside quotes). After an outside revision every block keeps the person's version unless the model changed it
   (THEIRS != BASE); a block the model changed and the person is still editing (DOCUMENT != AGREED) is a conflict: a banner asks, nothing is overwritten. The person's text is applied
   on a pause of 0.8 s, on Enter and when the pane loses the keyboard: lab_readable_apply, then lab_editor_publish as one undo step; an invalid text keeps the model as it was and
   shows the diagnostics in the pane. Comments and the person's own layout survive an outside change of another block. */
enum { TAB_MODEL,TAB_NOTES,TAB_ASSISTANT,TAB_COUNT };
enum { PANE_MODEL=7400,PANE_NOTES=7401,PANE_REVIEW=7402 };
#define APPLY_PAUSE 0.8
#define SPLIT_DEFAULT 0.39f
#define BAR_H 46.0f
static struct LabReadableUi *R(const LabApp *a){return a->readable;}

/* ---------- the look of the mockups ---------- */
#define HEX(h) {((h>>16)&255)/255.f,((h>>8)&255)/255.f,(h&255)/255.f,1}
static const LabSimpleStyle light_style={
    .bar=HEX(0x1d1f21),.bar_text=HEX(0xffffff),.bar_name=HEX(0xe9ecef),.bar_muted=HEX(0x8a9199),.bar_link=HEX(0xcfd3d6),.bar_button=HEX(0x3a3d40),.bar_button_text=HEX(0xcfd3d6),.share=HEX(0x2b6cb0),.share_text=HEX(0xffffff),
    .pane=HEX(0xffffff),.tabs=HEX(0xf4f5f7),.rule=HEX(0xe3e6ea),.tab_text=HEX(0x5f6b7a),.tab_on_text=HEX(0x1f2933),.line_number=HEX(0xb8c0c8),.code=HEX(0x1f2933),
    .keyword=HEX(0x7048e8),.name=HEX(0x2b8a3e),.quantity=HEX(0xc2255c),.comment=HEX(0xa0a8b0),.ok=HEX(0x2b8a3e),.info=HEX(0x1c7ed6),.warn=HEX(0xd9480f),.error=HEX(0xe03131),
    .scene=HEX(0xffffff),.part=HEX(0xdde2e8),.edge=HEX(0x7a8794),.load=HEX(0xd6336c),.support_fill=HEX(0xf1f3f5),.support_line=HEX(0xadb5bd),.support_text=HEX(0x868e96),
    .hint=HEX(0x5f6b7a),.hint_strong=HEX(0x1f2933),.stat=HEX(0x8a9199),.chip_border=HEX(0xdee2e6),.chip_text=HEX(0x8a9199),.select=HEX(0x1c7ed6),
    .run=HEX(0x2f9e44),.add=HEX(0x1c7ed6),.more=HEX(0x868e96),.stop=HEX(0xe03131),.on_round=HEX(0xffffff),
    .card=HEX(0xffffff),.card_border=HEX(0xe3e6ea),.card_shadow={0,0,0,.06f},.pill_ok=HEX(0xebfbee),.pill_ok_text=HEX(0x2b8a3e),.pill_bad=HEX(0xfff5f5),.pill_bad_text=HEX(0xe03131),
    .pill_warn=HEX(0xfff4e6),.pill_warn_text=HEX(0xd9480f),.muted=HEX(0x8a9199),.legend_text=HEX(0x5f6b7a),
    .menu=HEX(0x25272a),.menu_category=HEX(0x1b1c1e),.menu_text=HEX(0xe9ecef),.menu_muted=HEX(0xadb5bd),.menu_hover=HEX(0x34373b),.menu_rule=HEX(0x6c757d)};
static const LabSimpleStyle dark_style={
    .bar=HEX(0x141517),.bar_text=HEX(0xffffff),.bar_name=HEX(0xe9ecef),.bar_muted=HEX(0x8a9199),.bar_link=HEX(0xcfd3d6),.bar_button=HEX(0x2c2e31),.bar_button_text=HEX(0xcfd3d6),.share=HEX(0x2b6cb0),.share_text=HEX(0xffffff),
    .pane=HEX(0x1f2124),.tabs=HEX(0x18191b),.rule=HEX(0x2e3135),.tab_text=HEX(0x8a929c),.tab_on_text=HEX(0xe9ecef),.line_number=HEX(0x555c66),.code=HEX(0xdee2e6),
    .keyword=HEX(0xa48bfa),.name=HEX(0x69db7c),.quantity=HEX(0xf06595),.comment=HEX(0x737c87),.ok=HEX(0x69db7c),.info=HEX(0x4dabf7),.warn=HEX(0xffa94d),.error=HEX(0xff6b6b),
    .scene=HEX(0x1f2124),.part=HEX(0x9aa3ad),.edge=HEX(0x4a525b),.load=HEX(0xf06595),.support_fill=HEX(0x2a2d31),.support_line=HEX(0x5c636c),.support_text=HEX(0x8a929c),
    .hint=HEX(0x9aa3ad),.hint_strong=HEX(0xe9ecef),.stat=HEX(0x7d8690),.chip_border=HEX(0x3a3e44),.chip_text=HEX(0x8a929c),.select=HEX(0x4dabf7),
    .run=HEX(0x2f9e44),.add=HEX(0x1c7ed6),.more=HEX(0x5c636c),.stop=HEX(0xe03131),.on_round=HEX(0xffffff),
    .card=HEX(0x26292d),.card_border=HEX(0x373a40),.card_shadow={0,0,0,.3f},.pill_ok=HEX(0x1f3a27),.pill_ok_text=HEX(0x69db7c),.pill_bad=HEX(0x3d2224),.pill_bad_text=HEX(0xff8787),
    .pill_warn=HEX(0x3d2e1c),.pill_warn_text=HEX(0xffa94d),.muted=HEX(0x8a929c),.legend_text=HEX(0x9aa3ad),
    .menu=HEX(0x25272a),.menu_category=HEX(0x1b1c1e),.menu_text=HEX(0xe9ecef),.menu_muted=HEX(0xadb5bd),.menu_hover=HEX(0x34373b),.menu_rule=HEX(0x6c757d)};
const LabSimpleStyle *lab_simple_style(void){return lab_design()->dark?&dark_style:&light_style;}
LabColor lab_simple_mix(LabColor a,LabColor b,float t){return (LabColor){a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t,a.a+(b.a-a.a)*t};}
static void pane_style(LabTextPane *pane){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();float size=d->t_mono;
    LabTextPaneStyle s={.background=k->pane,.text=k->code,.keyword=k->keyword,.name=k->name,.quantity=k->quantity,.comment=k->comment,.number=k->line_number,.number_current=lab_simple_mix(k->line_number,k->code,.55f),
        .fold=k->muted,.success=k->ok,.accent=k->info,.warning=k->warn,.error=k->error,.muted=k->muted,.selection=lab_simple_mix(k->pane,k->info,d->dark?.28f:.14f),.caret=k->info,
        .size=size,.line_height=roundf(size*25.f/14.f),.gutter=60,.pad_top=18,.note_size=d->t_caption,.bold_keywords=true};
    lab_textpane_set_style(pane,&s);
}

/* ---------- blocks ---------- */
typedef struct { const char *s;size_t n;char key[200];bool used; } Block;
typedef struct { Block *b;size_t n,cap; } Blocks;
static void blocks_free(Blocks *v){free(v->b);v->b=NULL;v->n=v->cap=0;}
static bool blocks_push(Blocks *v,Block b){if(v->n==v->cap){size_t cap=v->cap?v->cap*2:64;Block *q=realloc(v->b,cap*sizeof *q);if(!q)return false;v->b=q;v->cap=cap;}v->b[v->n++]=b;return true;}
static void block_key(const char *line,size_t n,char *key,size_t cap){
    bool quoted=false;size_t k=0;while(k<n){char c=line[k];if(c=='"'&&(k==0||line[k-1]!='\\'))quoted=!quoted;if(c==':'&&!quoted)break;k++;}
    while(k&&isspace((unsigned char)line[k-1]))k--;snprintf(key,cap,"%.*s",(int)(k<cap-12?k:cap-12),line);
}
/* A block: a line written at column 0 and every line under it that is indented or blank. Lines before the first one form a block of their own (key ""). Equal keys are numbered. */
static bool blocks_of(const char *s,Blocks *v){
    v->n=0;size_t at=0,len=strlen(s);
    while(at<len){
        size_t start=at;const char *nl=memchr(s+at,'\n',len-at);size_t e=nl?(size_t)(nl-s):len;
        Block b={.s=s+start};if(s[start]!=' '&&s[start]!='\n'&&e>start)block_key(s+start,e-start,b.key,sizeof b.key);else b.key[0]=0;
        at=nl?e+1:len;
        while(at<len){const char *n2=memchr(s+at,'\n',len-at);size_t e2=n2?(size_t)(n2-s):len;bool blank=true;for(size_t i=at;i<e2;i++)if(s[i]!=' '){blank=false;break;}if(!blank&&s[at]!=' ')break;at=n2?e2+1:len;}
        b.n=(size_t)(s+at-b.s);
        unsigned dup=0;for(size_t i=0;i<v->n;i++){char base[200];snprintf(base,sizeof base,"%s",v->b[i].key);char *hash=strstr(base,"\x1f");if(hash)*hash=0;if(!strcmp(base,b.key))dup++;}
        if(dup){size_t k=strlen(b.key);snprintf(b.key+k,sizeof b.key-k,"\x1f%u",dup);}
        if(!blocks_push(v,b))return false;
    }
    return true;
}
static const Block *find(const Blocks *v,const char *key){for(size_t i=0;i<v->n;i++)if(!strcmp(v->b[i].key,key))return &v->b[i];return NULL;}
/* Two versions of a block are the same when they differ only in trailing blank lines. */
static size_t trimmed(const Block *b){size_t n=b->n;while(n&&(b->s[n-1]=='\n'||b->s[n-1]==' '))n--;return n;}
static bool same(const Block *x,const Block *y){if(!x||!y)return x==y;size_t a=trimmed(x),b=trimmed(y);return a==b&&!memcmp(x->s,y->s,a);}

typedef struct { char *data;size_t n,cap;bool failed; } Out;
static void put(Out *o,const char *s,size_t n){if(o->failed)return;if(o->n+n+1>o->cap){size_t cap=o->cap?o->cap:1024;while(cap<o->n+n+1)cap*=2;char *q=realloc(o->data,cap);if(!q){o->failed=true;return;}o->data=q;o->cap=cap;}memcpy(o->data+o->n,s,n);o->n+=n;o->data[o->n]=0;}
static void put_block(Out *o,const Block *b){put(o,b->s,b->n);if(b->n&&b->s[b->n-1]!='\n')put(o,"\n",1);}
/* The model's version of a block in the person's place: its text, then the blank lines the person had after it (none for a block the person did not have). */
static void put_theirs(Out *o,const Block *t,const Block *m){size_t n=trimmed(t);put(o,t->s,n);put(o,"\n",1);if(m){size_t k=trimmed(m);while(k<m->n&&m->s[k]!='\n')k++;if(k<m->n)put(o,m->s+k+1,m->n-k-1);}}
/* The 3-way merge of the comment at the top. Returns the merged text (malloc'd), the number of conflicts and the key of the first; `prefer_mine` decides a conflict. NULL on
   allocation failure. The order is the person's; a block only the model has goes after the block that precedes it in the model's text (or first). */
static void conflict_at(unsigned *conflicts,char *what,size_t cap,const char *key){(*conflicts)++;if(what&&cap&&!what[0]){snprintf(what,cap,"%s",key);char *sep=strchr(what,'\x1f');if(sep)*sep=0;}}
static void emit_theirs_after(Out *o,const Blocks *M,const Blocks *B,const Blocks *A,const Blocks *T,const char *anchor,bool prefer_mine,unsigned *conflicts,char *what,size_t cap){
    for(size_t k=0;k<T->n;k++){
        const Block *t=&T->b[k];if(find(M,t->key)||t->key[0]=='#')continue;   /* the section headings of the formatter are not the person's: a merge never adds them */
        const char *at="";for(size_t j=k;j-->0;)if(find(M,T->b[j].key)){at=T->b[j].key;break;}
        if(strcmp(at,anchor))continue;
        const Block *b=find(B,t->key),*ag=find(A,t->key);
        if(ag){   /* the person deleted it and has not applied that yet */
            if(same(t,b))continue;
            conflict_at(conflicts,what,cap,t->key);if(prefer_mine)continue;
        }
        put_theirs(o,t,NULL);
    }
}
static char *merge(const char *base,const char *agreed,const char *doc,const char *theirs,bool prefer_mine,unsigned *conflicts,char *what,size_t what_cap){
    Blocks B={0},A={0},M={0},T={0};Out o={0};*conflicts=0;if(what&&what_cap)what[0]=0;
    if(!blocks_of(base,&B)||!blocks_of(agreed,&A)||!blocks_of(doc,&M)||!blocks_of(theirs,&T)){blocks_free(&B);blocks_free(&A);blocks_free(&M);blocks_free(&T);return NULL;}
    put(&o,"",0);
    emit_theirs_after(&o,&M,&B,&A,&T,"",prefer_mine,conflicts,what,what_cap);
    for(size_t i=0;i<M.n;i++){
        const Block *m=&M.b[i],*b=find(&B,m->key),*t=find(&T,m->key),*ag=find(&A,m->key);
        bool they=!same(t,b),mine=!same(m,ag);
        if(they&&mine&&!same(m,t)){conflict_at(conflicts,what,what_cap,m->key);if(prefer_mine)put_block(&o,m);else if(t)put_theirs(&o,t,m);}
        else if(they){if(t)put_theirs(&o,t,m);}   /* changed, or deleted, by the model */
        else put_block(&o,m);
        emit_theirs_after(&o,&M,&B,&A,&T,m->key,prefer_mine,conflicts,what,what_cap);
    }
    blocks_free(&B);blocks_free(&A);blocks_free(&M);blocks_free(&T);
    if(o.failed){free(o.data);return NULL;}
    return o.data;
}
/* Where an offset of `prev` is in `next`: at the same place of the same block when it is still there, else at the same line and column (lab_textdoc_replace). */
static bool map_offset(const char *prev,const char *next,size_t off,size_t *out){
    Blocks P={0},N={0};bool ok=false;
    if(blocks_of(prev,&P)&&blocks_of(next,&N))for(size_t i=0;i<P.n;i++){const Block *b=&P.b[i];size_t start=(size_t)(b->s-prev);if(off<start||off>start+b->n)continue;
        const Block *n=find(&N,b->key);if(n){size_t rel=off-start,limit=trimmed(n);*out=(size_t)(n->s-next)+(rel<limit?rel:limit);ok=true;}break;}
    blocks_free(&P);blocks_free(&N);return ok;
}
/* The lines of `next` that differ from `prev`: per block of `next`, the lines between the common first and last lines of its two versions; for the glow. */
static size_t count_lines(const char *s,size_t n){size_t k=0;for(size_t i=0;i<n;i++)k+=s[i]=='\n';return n&&s[n-1]!='\n'?k+1:k;}
static size_t common_head(const char *a,size_t an,const char *b,size_t bn){
    size_t lines=0,i=0;
    while(i<an&&i<bn){const char *ea=memchr(a+i,'\n',an-i),*eb=memchr(b+i,'\n',bn-i);size_t la=ea?(size_t)(ea-(a+i)):an-i,lb=eb?(size_t)(eb-(b+i)):bn-i;
        if(la!=lb||memcmp(a+i,b+i,la)||(!ea)!=(!eb))break;lines++;i+=la+1;}
    return lines;
}
static size_t common_tail(const char *a,size_t an,const char *b,size_t bn){
    size_t lines=0;
    while(an&&bn){size_t sa=an,sb=bn;while(sa&&a[sa-1]!='\n')sa--;while(sb&&b[sb-1]!='\n')sb--;
        if(an-sa!=bn-sb||memcmp(a+sa,b+sb,an-sa))break;lines++;if(!sa||!sb)break;an=sa-1;bn=sb-1;}
    return lines;
}
/* The changed lines glow with who changed them; returns how many, the first, and the key of its block (for the recent changes). */
static size_t mark_changes(LabTextPane *pane,const char *prev,const char *next,double now,const char *who,const char *tooltip,size_t *first,char *key,size_t key_capacity){
    Blocks P={0},N={0};size_t marked=0;*first=0;if(key_capacity)key[0]=0;if(!blocks_of(prev,&P)||!blocks_of(next,&N)){blocks_free(&P);blocks_free(&N);return 0;}
    size_t line=0;
    for(size_t i=0;i<N.n;i++){
        const Block *n=&N.b[i],*p=find(&P,n->key);
        if(!same(n,p)){
            size_t nt=trimmed(n),pt=p?trimmed(p):0,lines=count_lines(n->s,nt);
            size_t head=p?common_head(n->s,nt,p->s,pt):0,tail=p?common_tail(n->s,nt,p->s,pt):0;
            if(head>lines)head=lines;if(tail>lines-head)tail=lines-head;
            if(head+tail==lines&&lines){if(head)head--;else tail--;}   /* a line removed: the line where it was is marked */
            for(size_t k=head;k+tail<lines;k++){lab_textpane_mark_changed_by(pane,line+k,now,who,tooltip);if(!marked++){*first=line+k;snprintf(key,key_capacity,"%s",n->key);}}
        }
        for(size_t k=0;k<n->n;k++)line+=n->s[k]=='\n';
    }
    blocks_free(&P);blocks_free(&N);return marked;
}
void lab_readable_block_key(const char *text,size_t line,char *key,size_t cap){
    Blocks B={0};if(cap)key[0]=0;if(!blocks_of(text,&B)){blocks_free(&B);return;}size_t at=0;
    for(size_t i=0;i<B.n;i++){size_t n=0;for(size_t k=0;k<B.b[i].n;k++)n+=B.b[i].s[k]=='\n';if(B.b[i].n&&B.b[i].s[B.b[i].n-1]!='\n')n++;if(line>=at&&line<at+n){snprintf(key,cap,"%s",B.b[i].key);break;}at+=n;}
    blocks_free(&B);
}
long lab_readable_block_line(const char *text,const char *key){
    Blocks B={0};long found=-1;if(!key||!*key||!blocks_of(text,&B)){blocks_free(&B);return -1;}
    for(size_t i=0;i<B.n;i++)if(!strcmp(B.b[i].key,key)){size_t l=0;for(const char *q=text;q<B.b[i].s;q++)l+=*q=='\n';found=(long)l;break;}
    blocks_free(&B);return found;
}

/* ---------- what changed, in one short sentence ("Applied (GPT): force 2 kN → 2.5 kN"), for a change the person did not see happen ---------- */
typedef struct { const char *s;size_t n; } Tok;
static size_t tokens(const char *s,size_t n,Tok *t,size_t cap){   /* the words of a line, a quoted name being one word */
    size_t k=0,i=0;while(i<n&&s[i]==' ')i++;
    while(i<n&&k<cap){size_t start=i;bool q=false;while(i<n&&(q||s[i]!=' ')){if(s[i]=='"')q=!q;i++;}t[k++]=(Tok){s+start,i-start};while(i<n&&s[i]==' ')i++;}
    return k;
}
static bool same_tok(Tok a,Tok b){return a.n==b.n&&!memcmp(a.s,b.s,a.n);}
static size_t bare(Tok t){while(t.n&&(t.s[t.n-1]==','||t.s[t.n-1]==':'))t.n--;return t.n;}   /* without the comma or colon of the phrase */
static bool numeric(Tok t){char b[48];size_t n=bare(t);if(!n||n>=sizeof b)return false;memcpy(b,t.s,n);b[n]=0;char *e;(void)strtod(b,&e);return e!=b&&!*e;}
static bool unit_word(Tok t){
    static const char *const stop[]={"down","up","at","of","in","by","on","to","from","with","and","or","along","between","reads","to"};size_t n=bare(t);
    if(!n||n>9||memchr(t.s,'"',t.n))return false;for(unsigned i=0;i<sizeof stop/sizeof *stop;i++)if(strlen(stop[i])==n&&!memcmp(stop[i],t.s,n))return false;
    unsigned char c=(unsigned char)t.s[0];return isalpha(c)||c==0xC2||c=='%';   /* mm, kN, kg/m³, °C, % */
}
static bool plain_word(Tok t){if(!t.n)return false;for(size_t i=0;i<t.n;i++){unsigned char c=(unsigned char)t.s[i];if(!isalpha(c)&&c!='_')return false;}return true;}
static void put_tokens(char *out,size_t cap,const Tok *t,size_t from,size_t to){
    size_t n=strlen(out);for(size_t i=from;i<to&&n+1<cap;i++){size_t len=i+1==to?bare(t[i]):t[i].n;int w=snprintf(out+n,cap-n,"%s%.*s",i>from?" ":"",(int)len,t[i].s);if(w<0)break;n+=(size_t)w;if(n>=cap)n=cap-1;}
}
/* The words that changed in a line, with the word they belong to: "force 2 kN → 2.5 kN", "displacement 0.5 mm → 0.8 mm"; false when the line changed too much to say so. */
static bool phrase(const char *old,size_t on,const char *fresh,size_t fn,char *out,size_t cap){
    Tok A[48],B[48];size_t na=tokens(old,on,A,48),nb=tokens(fresh,fn,B,48);out[0]=0;if(!na||!nb)return false;
    size_t p=0;while(p<na&&p<nb&&same_tok(A[p],B[p]))p++;
    size_t s=0;while(s<na-p&&s<nb-p&&same_tok(A[na-1-s],B[nb-1-s]))s++;
    size_t ea=na-s,eb=nb-s;if(ea==p||eb==p||ea-p>4||eb-p>4)return false;
    if(s&&numeric(A[ea-1])&&numeric(B[eb-1])&&unit_word(A[ea])){ea++;eb++;}   /* the unit after the number */
    long c=-1;for(long i=(long)p-1;i>=0&&i>=(long)p-3;i--)if(plain_word(A[i])){c=i;break;}if(c<0)c=0;
    snprintf(out,cap,"%.*s ",(int)bare(A[c]),A[c].s);put_tokens(out,cap,A,p,ea);size_t n=strlen(out);snprintf(out+n,cap-n," → ");put_tokens(out,cap,B,p,eb);
    return strlen(out)<64;
}
static void subject(const char *line,size_t n,char *out,size_t cap){   /* the keyword and the name of a line: part "L bracket" */
    Tok t[4];size_t k=tokens(line,n,t,4);out[0]=0;if(!k)return;
    if(k>1&&t[1].s[0]=='"')snprintf(out,cap,"%.*s %.*s",(int)bare(t[0]),t[0].s,(int)(bare(t[1])<40?bare(t[1]):40),t[1].s);else snprintf(out,cap,"%.*s",(int)(bare(t[0])<40?bare(t[0]):40),t[0].s);
}
static bool line_of_block(const Block *b,size_t index,const char **s,size_t *n){   /* line `index` of a block (without its newline) */
    const char *p=b->s,*end=b->s+trimmed(b);for(size_t i=0;i<index;i++){const char *nl=memchr(p,'\n',(size_t)(end-p));if(!nl)return false;p=nl+1;}
    if(p>=end)return false;const char *nl=memchr(p,'\n',(size_t)(end-p));*s=p;*n=nl?(size_t)(nl-p):(size_t)(end-p);return true;
}
static size_t common_head(const char *a,size_t an,const char *b,size_t bn);
/* The sentence for a change made elsewhere: who, then what changed, block by block (two at most, then how many more). "" when nothing is worth saying. */
static void change_sentence(const char *prev,const char *next,const char *who,bool automatic,char *out,size_t cap){
    Blocks P={0},N={0};out[0]=0;if(!blocks_of(prev,&P)||!blocks_of(next,&N)){blocks_free(&P);blocks_free(&N);return;}
    char said[2][96];unsigned count=0;
    for(size_t i=0;i<N.n;i++){const Block *n=&N.b[i],*p=find(&P,n->key);if(same(n,p)||n->key[0]=='#')continue;
        char words[96]="";const char *ls,*ps;size_t ln,pn;
        if(!p){if(line_of_block(n,0,&ls,&ln)){char sub[80];subject(ls,ln,sub,sizeof sub);snprintf(words,sizeof words,"added %s",sub);}}
        else{size_t head=common_head(n->s,trimmed(n),p->s,trimmed(p));bool has_n=line_of_block(n,head,&ls,&ln),has_p=line_of_block(p,head,&ps,&pn);
            if(has_n&&has_p&&phrase(ps,pn,ls,ln,words,sizeof words)){}
            else if(has_n||has_p){char sub[80];if(has_n)subject(ls,ln,sub,sizeof sub);else subject(ps,pn,sub,sizeof sub);snprintf(words,sizeof words,"%s changed",sub);}}
        if(words[0]){if(count<2)snprintf(said[count],sizeof said[count],"%s",words);count++;}}
    for(size_t i=0;i<P.n;i++){const Block *p=&P.b[i];const char *ps;size_t pn;if(p->key[0]=='#'||find(&N,p->key)||!line_of_block(p,0,&ps,&pn))continue;char sub[80];subject(ps,pn,sub,sizeof sub);if(count<2)snprintf(said[count],sizeof said[count],"removed %s",sub);count++;}
    blocks_free(&P);blocks_free(&N);if(!count)return;
    if(!strcmp(who,"undo"))snprintf(out,cap,"Undone: ");else if(!strcmp(who,"redo"))snprintf(out,cap,"Redone: ");else snprintf(out,cap,"Applied%s (%.40s): ",automatic?" automatically":"",who);
    size_t n=strlen(out);snprintf(out+n,cap-n,"%s",said[0]);n=strlen(out);
    if(count>1){snprintf(out+n,cap-n,"%s%s",count==2?" and ":", ",said[1]);n=strlen(out);}
    if(count>2)snprintf(out+n,cap-n," and %u more",count-2);
}
/* Said for what the person did not see happen: an agent, the Assistant, undo and redo; not for the scene, the chapters or the console, where the person made it. */
static bool worth_saying(const char *who){static const char *const quiet[]={"scene","chapters","script","elsewhere"};for(unsigned i=0;i<4;i++)if(!strcmp(who,quiet[i]))return false;return true;}

/* ---------- the structure of the text: folding, and which line writes which record ---------- */
LabTextDoc *lab_readable_doc(const LabApp *a){return lab_textpane_doc(R(a)->model);}
const LabTextStructure *lab_readable_structure(LabApp *a){
    struct LabReadableUi *r=R(a);LabTextDoc *doc=lab_readable_doc(a);LabTextStructure *s=&r->structure;
    uint64_t dr=lab_textdoc_revision(doc),pr=lab_project_revision(lab_project(a->editor));if(s->line&&s->doc==dr&&s->project==pr)return s;
    size_t n=lab_textdoc_lines(doc);
    if(n>s->capacity){size_t c=s->capacity?s->capacity:256;while(c<n)c*=2;LabReadableLine *q=realloc(s->line,c*sizeof *q);if(!q){s->count=0;return s;}s->line=q;s->capacity=c;}
    size_t lines=lab_readable_lines(lab_project(a->editor),lab_textdoc_text(doc),s->line,s->capacity);s->count=lines<s->capacity?lines:s->capacity;s->doc=dr;s->project=pr;return s;
}
static void fold_owners(void *user,const char *text,size_t lines,int *owner){
    (void)text;LabApp *a=user;const LabTextStructure *s=lab_readable_structure(a);
    for(size_t i=0;i<lines&&i<s->count;i++)owner[i]=s->line[i].kind==LAB_LINE_DETAIL?s->line[i].owner:-1;
}
long lab_readable_line_of(LabApp *a,const char *record,long index){
    const LabTextStructure *s=lab_readable_structure(a);if(!record||index<0)return -1;
    for(size_t i=0;i<s->count;i++)if(s->line[i].kind==LAB_LINE_RECORD&&s->line[i].record&&!strcmp(s->line[i].record,record)&&s->line[i].live==index)return (long)i;
    return -1;
}
void lab_readable_reveal_line(LabApp *a,size_t line){struct LabReadableUi *r=R(a);r->tab=TAB_MODEL;lab_textpane_show_line(r->model,line,lab_monotonic_seconds());r->caret_line_seen=line;r->caret_doc_seen=lab_textdoc_revision(lab_readable_doc(a));}
void lab_readable_say(LabApp *a,const char *message,bool error){struct LabReadableUi *r=R(a);if(!r)return;snprintf(r->said,sizeof r->said,"%s",message);r->said_at=lab_monotonic_seconds();r->said_error=error;r->said_warn=false;}
void lab_readable_warn(LabApp *a,const char *message){lab_readable_say(a,message,false);if(R(a))R(a)->said_warn=true;}

/* ---------- life ---------- */
bool lab_readable_init(LabApp *a){
    struct LabReadableUi *r=calloc(1,sizeof *r);if(!r)return false;
    r->model=lab_textpane_create(PANE_MODEL,LAB_TEXTPANE_READABLE,"Model text");r->notes=lab_textpane_create(PANE_NOTES,LAB_TEXTPANE_PLAIN,"Notes");r->review_pane=lab_textpane_create(PANE_REVIEW,LAB_TEXTPANE_READABLE,"Proposed text");
    if(!r->model||!r->notes||!r->review_pane){lab_textpane_destroy(r->model);lab_textpane_destroy(r->notes);lab_textpane_destroy(r->review_pane);free(r);return false;}
    lab_textpane_set_readonly(r->review_pane,true);r->review.session=-1;lab_textpane_set_folding(r->review_pane,lab_readable_review_owners,a);
    lab_textpane_set_placeholder(r->model,"Write the model here, one line per thing, or press + to add something.");
    lab_textpane_set_placeholder(r->notes,"Notes for yourself: they are not part of the model.");
    r->split=SPLIT_DEFAULT;r->depth=LAB_DEPTH_DETAIL;r->auto_apply=lab_readable_auto_load();a->readable=r;
    LabAgentHost *host=lab_app_agent_host(a);if(host)host->window_auto_apply=&r->auto_apply;
    lab_textpane_set_folding(r->model,fold_owners,a);r->selected.index=r->hovered.index=r->popover.index=-1;
    return true;
}
void lab_readable_destroy(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r)return;lab_readable_notes_flush(a);lab_readable_sketch_destroy(a);
    lab_readable_comments_free(r->comment,r->comment_count);free(r->review_owner);
    lab_textpane_destroy(r->model);lab_textpane_destroy(r->notes);lab_textpane_destroy(r->review_pane);free(r->base);free(r->agreed);free(r->theirs);free(r->structure.line);free(r);a->readable=NULL;
}
const char *lab_readable_base(const LabApp *a){return R(a)?R(a)->base:NULL;}
bool lab_readable_active(const LabApp *a){return a->readable&&a->simple;}
bool lab_readable_assistant_tab(const LabApp *a){return lab_readable_active(a)&&a->readable->tab==TAB_ASSISTANT;}
struct LabTextPane *lab_readable_pane(LabApp *a,unsigned tab){return !R(a)?NULL:tab==TAB_NOTES?R(a)->notes:tab==3?R(a)->review_pane:R(a)->model;}   /* 3: the proposal of an agent */
void lab_readable_set_tab(LabApp *a,unsigned tab){if(R(a)&&tab<TAB_COUNT){R(a)->tab=tab;lab_ui_clear_focus(&a->ui);}}
bool lab_readable_dirty(const LabApp *a){return R(a)&&R(a)->base&&lab_textdoc_revision(lab_textpane_doc(R(a)->model))!=R(a)->base_doc;}
size_t lab_readable_problems(const LabApp *a){return R(a)&&R(a)->failed?R(a)->problems:0;}
bool lab_readable_conflict(const LabApp *a){return R(a)&&R(a)->conflict;}
void lab_app_open_simple(LabApp *a){
    if(!a->readable)return;
    if(a->sketch_mode){lab_app_status(a,(LabResult){.code=LAB_CONFLICT,.message="Finish or cancel the sketch first"});return;}
    a->fluid_panel=a->thermal_panel=false;a->simple=true;a->cad_mode=true;
    lab_app_switch_workspace(a,LAB_WORKSPACE_BUILD);
}
static float left_width(const LabApp *a,float width){
    const struct LabReadableUi *r=R(a);float split=r->tab==TAB_ASSISTANT?fmaxf(r->split,.5f):r->split;
    float w=roundf(width*split),lo=fminf(300,width*.45f),hi=fmaxf(lo,width-360);return fmaxf(lo,fminf(hi,w));
}
bool lab_readable_status_hidden(const LabApp *a){return lab_readable_active(a)&&!a->console_visible;}
LabColor lab_readable_clear_color(const LabApp *a){return lab_readable_active(a)?lab_simple_style()->scene:lab_design()->viewport;}
float lab_readable_bar_height(void){return BAR_H+(lab_design()->toolbar_h-44);}   /* 46 points, taller with Large text like the tokens */
LabRect lab_readable_viewport(const LabApp *a,float width,float status_y){
    float top=lab_readable_bar_height(),x=left_width(a,width)+1;return (LabRect){x,top,fmaxf(1,width-x),fmaxf(1,status_y-top)};
}

/* ---------- live sync ---------- */
static LabTextDoc *doc_of(const LabApp *a){return lab_textpane_doc(R(a)->model);}
static char *format_now(const LabApp *a){char *t=lab_readable_format(lab_project(a->editor),R(a)->depth);return t;}
static char *dup_text(const char *s){size_t n=strlen(s);char *p=malloc(n+1);if(p)memcpy(p,s,n+1);return p;}
static void set_diagnostics(LabApp *a,const LabReadableReport *rep){
    struct LabReadableUi *r=R(a);LabTextDiagnostic d[LAB_READABLE_DIAGNOSTICS];size_t n=0;
    for(size_t i=0;rep&&i<rep->diagnostic_count&&i<LAB_READABLE_DIAGNOSTICS;i++){const LabReadableDiagnostic *g=&rep->diagnostic[i];d[n]=(LabTextDiagnostic){.line=g->line?g->line-1:0,.column=g->column?g->column-1:0};snprintf(d[n].message,sizeof d[n].message,"%s",g->message);n++;}
    lab_textpane_set_diagnostics(r->model,d,n);r->problems=rep?rep->diagnostic_count:0;
}
/* The pane agrees with the model as it is now: the document is `doc_text` (already in the document), the model's text is `formatted`. */
static void agree(LabApp *a,const char *doc_text,char *formatted){
    struct LabReadableUi *r=R(a);free(r->base);r->base=formatted;free(r->agreed);r->agreed=dup_text(doc_text);
    r->revision=lab_project_revision(lab_project(a->editor));r->base_doc=r->doc_seen=lab_textdoc_revision(doc_of(a));
}
/* A full rendering of the model (a project opened, the depth switched): the formatter's text, with the person's comments put back above their records (readable.notes). */
static void resync(LabApp *a){
    struct LabReadableUi *r=R(a);char *t=format_now(a);if(!t)return;
    free(r->base);r->base=dup_text(t);   /* the formatter's headings are known to the comment reader */
    char *shown=lab_readable_comments_restore(a,t);
    lab_textdoc_replace(doc_of(a),shown?shown:t);lab_textpane_clear_changed(r->model);r->editor=a->editor;r->own_revision=0;r->conflict=false;free(r->theirs);r->theirs=NULL;r->failed=false;set_diagnostics(a,NULL);
    agree(a,shown?shown:t,dup_text(t));r->comments_doc=lab_textdoc_revision(doc_of(a));free(shown);free(t);
}
static void apply(LabApp *a){
    struct LabReadableUi *r=R(a);LabTextDoc *doc=doc_of(a);lab_readable_comments_capture(a);const char *text=lab_textdoc_text(doc);
    LabReadableReport rep;memset(&rep,0,sizeof rep);r->tried_doc=lab_textdoc_revision(doc);
    LabEditor *draft=lab_readable_apply(a->editor,text,r->depth,&rep);
    if(!draft){r->failed=true;set_diagnostics(a,&rep);if(!rep.diagnostic_count){LabReadableReport one={.diagnostic_count=1};snprintf(one.diagnostic[0].message,sizeof one.diagnostic[0].message,"The text could not be applied (out of memory)");set_diagnostics(a,&one);}return;}
    if(rep.created||rep.edited||rep.deleted){
        LabResult res=lab_editor_publish(a->editor,draft,lab_project_revision(lab_project(a->editor)));
        if(res.code){lab_editor_destroy(draft);LabReadableReport one={.diagnostic_count=1};snprintf(one.diagnostic[0].message,sizeof one.diagnostic[0].message,"%s",res.message);r->failed=true;set_diagnostics(a,&one);return;}
        r->own_revision=lab_project_revision(lab_project(a->editor));
        LabResult ok={.code=LAB_OK};snprintf(ok.message,sizeof ok.message,"Applied from the text: %zu added, %zu changed, %zu removed",rep.created,rep.edited,rep.deleted);lab_app_status(a,ok);
    }
    lab_editor_destroy(draft);r->failed=false;set_diagnostics(a,NULL);
    char *t=format_now(a);if(!t)return;agree(a,lab_textdoc_text(doc),t);
}
/* A revision made elsewhere: the merge, a conflict, or nothing to do. */
static void outside(LabApp *a,double now,bool prefer_mine,bool decided){
    struct LabReadableUi *r=R(a);LabTextDoc *doc=doc_of(a);lab_readable_comments_capture(a);char *theirs=format_now(a);if(!theirs)return;
    uint64_t from=r->revision,to=lab_project_revision(lab_project(a->editor));char who[40],tooltip[200];bool automatic=false;lab_readable_who(a,from,to,who,sizeof who,tooltip,sizeof tooltip,&automatic);
    if(!r->base||!r->agreed){lab_textdoc_replace(doc,theirs);agree(a,theirs,theirs);return;}
    if(!strcmp(theirs,r->base)&&!r->conflict){free(theirs);r->revision=lab_project_revision(lab_project(a->editor));return;}   /* a revision that does not change the text (an undo and its redo, the journal of a task) */
    const char *mine=lab_textdoc_text(doc);bool dirty=lab_textdoc_revision(doc)!=r->base_doc;
    unsigned conflicts=0;char what[160];char *merged=merge(r->base,r->agreed,mine,theirs,prefer_mine,&conflicts,what,sizeof what);
    if(!merged){free(theirs);return;}
    if(conflicts&&dirty&&!decided){r->conflict=true;snprintf(r->conflict_what,sizeof r->conflict_what,"%s",what);free(r->theirs);r->theirs=theirs;r->theirs_revision=lab_project_revision(lab_project(a->editor));free(merged);return;}
    unsigned c2;char *agreed=merge(r->base,r->agreed,r->agreed,theirs,false,&c2,NULL,0);
    {free(r->base);r->base=dup_text(theirs);   /* the comments go back above their records in what the person sees and in what was agreed (a block the model changed comes without them) */
     char *m2=lab_readable_comments_restore(a,merged);if(m2){free(merged);merged=m2;}if(agreed){char *a2=lab_readable_comments_restore(a,agreed);if(a2){free(agreed);agreed=a2;}}}
    char *before=dup_text(mine);
    if(strcmp(merged,mine)){size_t c=lab_textdoc_cursor(doc),an=lab_textdoc_anchor(doc),nc,na;bool mc=before&&map_offset(before,merged,c,&nc),ma=before&&map_offset(before,merged,an,&na);
        lab_textdoc_replace(doc,merged);if(mc&&ma)lab_textdoc_select(doc,na,nc);else if(mc)lab_textdoc_set_cursor(doc,nc,false);}
    if(before){size_t first,lines;char key[200];lines=mark_changes(r->model,before,lab_textdoc_text(doc),now,strcmp(who,"elsewhere")?who:NULL,tooltip,&first,key,sizeof key);   /* no word for a change no path named */
        if(lines){lab_readable_remember_change(a,who,tooltip,key,first,lines,automatic,NULL);
            if(worth_saying(who)){char said[200];change_sentence(before,lab_textdoc_text(doc),who,automatic,said,sizeof said);if(said[0])lab_readable_say(a,said,false);}}
        free(before);}
    uint64_t keep=r->base_doc;
    free(r->base);r->base=theirs;free(r->agreed);r->agreed=agreed?agreed:dup_text(theirs);r->revision=lab_project_revision(lab_project(a->editor));
    r->doc_seen=lab_textdoc_revision(doc);r->base_doc=dirty?keep:r->doc_seen;   /* the person's unapplied edits stay unapplied */
    r->conflict=false;free(r->theirs);r->theirs=NULL;free(merged);r->comments_doc=lab_textdoc_revision(doc);
    if(!dirty&&r->failed){r->failed=false;set_diagnostics(a,NULL);}
}
char *lab_readable_merge_preview(LabApp *a,const char *theirs){
    struct LabReadableUi *r=R(a);if(!r||!r->base||!r->agreed||!theirs)return NULL;unsigned conflicts=0;
    char *merged=merge(r->base,r->agreed,lab_textdoc_text(doc_of(a)),theirs,false,&conflicts,NULL,0);if(!merged)return NULL;
    char *kept=lab_readable_comments_restore(a,merged);if(kept){free(merged);merged=kept;}return merged;
}
void lab_readable_apply_now(LabApp *a){if(R(a)&&lab_readable_dirty(a)&&!R(a)->conflict&&!lab_in_transaction(a->editor))apply(a);}

/* ---------- verdicts at the end of the ask lines ---------- */
static const char *why_words(LabVerdictWhy w){
    switch(w){case LAB_WHY_NO_RESULT:return "not run yet";case LAB_WHY_STALE:return "out of date: press ▶";case LAB_WHY_SOURCE_MISSING:return "something it needs is missing";case LAB_WHY_SOURCE_UNAVAILABLE:return "not computable here";
    case LAB_WHY_EVIDENCE_INCOMPATIBLE:return "the evidence measures something else";case LAB_WHY_NO_EVIDENCE:return "one solve, no convergence study";case LAB_WHY_EVIDENCE_UNUSABLE:return "convergence evidence not usable";
    case LAB_WHY_STATUS_NOT_ACCEPTED:return "the value is not accepted";case LAB_WHY_BAND_STRADDLES:return "the error band straddles the limit";case LAB_WHY_SOLVE_NOT_CONVERGED:return "the solve did not converge";case LAB_WHY_SIGN_CHANGE:return "the value changes sign";default:return "";}
}
static bool verdict_note(const LabProject *p,size_t index,const LabRequirementOutcome *o,bool ran,LabTextNote *n){
    const LabRequirement *rq=lab_requirement_at(p,index);const LabRequirementCheck *c=o->count&&o->governing<o->count?&o->cases[o->governing]:NULL;char margin[64]="";
    if(c&&c->margin_ok){char m[48];lab_ui_number_against(m,sizeof m,c->margin_difference?lab_requirement_format_kind(rq?rq->quantity:0):LAB_FQ_FACTOR,c->margin,-1,c->margin_difference?0:1);snprintf(margin,sizeof margin,c->margin_difference?" · margin %s":" · %s×",m);}
    switch(o->verdict){
    case LAB_VERDICT_MEETS:*n=(LabTextNote){.icon=LAB_ICON_MEETS,.role=LAB_ROLE_SUCCESS};snprintf(n->text,sizeof n->text,"meets%s",margin);return true;
    case LAB_VERDICT_FAILS:*n=(LabTextNote){.icon=LAB_ICON_FAILS,.role=LAB_ROLE_ERROR};snprintf(n->text,sizeof n->text,"fails%s",margin);return true;
    case LAB_VERDICT_UNDETERMINED:*n=(LabTextNote){.icon=LAB_ICON_UNDETERMINED,.role=LAB_ROLE_WARNING};snprintf(n->text,sizeof n->text,"undetermined%s%s",c&&*why_words(c->why)?" · ":"",c?why_words(c->why):"");return true;
    default:
        if(c&&c->why==LAB_WHY_STALE){*n=(LabTextNote){.icon=LAB_ICON_STALE,.role=LAB_ROLE_WARNING};snprintf(n->text,sizeof n->text,"%s",why_words(c->why));return true;}
        if(!ran)return false;
        *n=(LabTextNote){.icon=LAB_ICON_NOT_EVALUATED,.role=LAB_ROLE_MUTED};snprintf(n->text,sizeof n->text,"not evaluated%s%s",c&&*why_words(c->why)?" · ":"",c?why_words(c->why):"");return true;
    }
}
static void update_notes(LabApp *a){
    struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);LabTextDoc *doc=doc_of(a);
    const LabVerdicts *v=!lab_readable_dirty(a)&&!r->conflict&&lab_requirement_count(p)?lab_hub_verdicts(a):NULL;
    size_t caret=lab_textdoc_line_of(doc,lab_textdoc_cursor(doc));bool sketching=lab_readable_sketching(a);
    uint64_t key[6]={lab_textdoc_revision(doc),lab_project_revision(p),v?v->generation:0,v?v->revision:0,(uint64_t)r->ran|((uint64_t)lab_hub_active(a,0)<<1)|((uint64_t)sketching<<2),(uint64_t)caret};
    if(!memcmp(key,r->notes_key,sizeof key))return;memcpy(r->notes_key,key,sizeof key);
    LabTextNote notes[LAB_REQUIREMENT_LIMIT+1];size_t count=0;
    if(!sketching){LabId sk=lab_readable_sketch_of_line(a,caret);   /* step 4e: the sketch the caret is in can be edited in the scene */
        if(sk){const LabTextStructure *st=lab_readable_structure(a);size_t at=caret;while(at>0&&lab_readable_sketch_of_line(a,at-1)==sk&&!(st->line[at].kind==LAB_LINE_RECORD&&st->line[at].record&&!strcmp(st->line[at].record,"feature")))at--;
            notes[count++]=(LabTextNote){.line=at,.icon=LAB_ICON_SKETCH,.role=LAB_ROLE_ACCENT,.action=true};snprintf(notes[0].text,sizeof notes[0].text,"edit sketch");}}
    if(v&&v->valid){
        size_t nreq=lab_requirement_count(p);char (*handle)[160]=calloc(nreq?nreq:1,sizeof *handle);if(!handle)return;
        for(size_t i=0;i<nreq;i++)if(!lab_readable_handle(p,"requirement",i,handle[i],sizeof handle[i]))handle[i][0]=0;
        const char *t=lab_textdoc_text(doc);size_t lines=lab_textdoc_lines(doc);
        for(size_t line=0;line<lines&&count<LAB_REQUIREMENT_LIMIT+1;line++){
            const char *s=t+lab_textdoc_line_start(doc,line),*e=t+lab_textdoc_line_end(doc,line);while(s<e&&*s==' ')s++;
            size_t skip=!strncmp(s,"ask \"",5)?4:!strncmp(s,"requirement \"",13)?12:0;if(!skip)continue;
            const char *q=s+skip+1;char name[160];size_t k=0;while(q<e&&*q!='"'&&k+1<sizeof name){if(*q=='\\'&&q+1<e)q++;name[k++]=*q++;}name[k]=0;
            for(size_t i=0;i<nreq&&i<v->count;i++)if(!strcmp(handle[i],name)){LabTextNote n;const LabRequirement *rq=lab_requirement_at(p,i);bool solving=false;for(unsigned k=0;rq&&k<rq->count;k++)if(lab_hub_active(a,rq->study[k]))solving=true;
                if(solving){n=(LabTextNote){.line=line,.icon=LAB_ICON_SOLVING,.role=LAB_ROLE_ACCENT};snprintf(n.text,sizeof n.text,"solving…");notes[count++]=n;}
                else if(verdict_note(p,i,&v->outcomes[i],r->ran,&n)){n.line=line;notes[count++]=n;}break;}
        }
        free(handle);
    }
    lab_textpane_set_notes(r->model,notes,count);
}

/* ---------- every frame ---------- */
void lab_readable_tick(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r)return;
    double now=lab_monotonic_seconds();
    if(!lab_readable_active(a)){
        if(a->ui.focus==PANE_MODEL||a->ui.focus==PANE_NOTES||a->ui.focus==PANE_REVIEW)lab_ui_clear_focus(&a->ui);r->was_focused=false;
        /* a change made while the chapters are on show is theirs, unless its path said who made it */
        uint64_t rev=lab_project_revision(lab_project(a->editor));if(r->editor==a->editor&&rev!=r->away_revision){r->away_revision=rev;bool known=false;for(unsigned i=0;i<LAB_ATTRIBUTIONS;i++)known|=r->attribution[i].revision==rev;if(!known)lab_readable_attribute(a,"chapters","Changed in the chapters (⋯ → Advanced)");}
        lab_readable_notes_tick(a,now);return;}
    LabTextDoc *doc=doc_of(a);r->away_revision=lab_project_revision(lab_project(a->editor));
    if((r->tab!=TAB_MODEL&&a->ui.focus==PANE_MODEL)||(r->tab!=TAB_NOTES&&a->ui.focus==PANE_NOTES)||((r->tab!=TAB_MODEL||!lab_readable_reviewing(a))&&a->ui.focus==PANE_REVIEW))lab_ui_clear_focus(&a->ui);
    if(r->tab==TAB_MODEL&&lab_readable_reviewing(a)&&a->ui.focus==PANE_MODEL)lab_textpane_focus(r->review_pane,&a->ui);   /* the keys go to the text on show (read-only) */
    if(r->editor!=a->editor||!r->base){bool other=r->editor!=a->editor;if(other){lab_readable_notes_flush(a);r->editor=a->editor;lab_readable_notes_open(a);r->recent_count=0;memset(r->attribution,0,sizeof r->attribution);r->review=(LabReview){.session=-1};}
        resync(a);if(other){lab_textpane_set_scroll(r->model,0);r->ran=r->running=r->stopped=false;r->run_message[0]=0;r->run_seconds=0;r->framed_parts=0;r->show_result=false;r->restore_result=true;r->selected=r->popover=(LabSceneObject){SEL_NONE,-1,0};}}
    uint64_t d=lab_textdoc_revision(doc);if(d!=r->doc_seen){r->doc_seen=d;r->last_edit=now;}
    bool focused=lab_textpane_focused(r->model,&a->ui),blurred=r->was_focused&&!focused;r->was_focused=focused;
    #define DUE() (lab_textdoc_revision(doc)!=r->base_doc&&!r->conflict&&!lab_in_transaction(a->editor)&&(r->apply_now||((blurred||now-r->last_edit>=APPLY_PAUSE)&&lab_textdoc_revision(doc)!=r->tried_doc)))
    if(r->auto_apply&&DUE())lab_readable_review_before_apply(a);   /* Apply automatically: an agent's changes go in first, and merge below with what the person typed */
    uint64_t rev=lab_project_revision(lab_project(a->editor));
    if(rev==r->own_revision)r->revision=rev;
    else if(rev!=r->revision&&!lab_in_transaction(a->editor)&&!(r->conflict&&rev==r->theirs_revision))outside(a,now,false,false);
    if(DUE())apply(a);
    #undef DUE
    r->apply_now=false;
    if(r->running&&!lab_hub_active(a,0)){
        r->running=false;r->run_seconds=now-r->run_started;
        LabSolveInfo jobs[LAB_SOLVE_TABLE];size_t n=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);
        for(size_t i=0;i<n&&!r->stopped;i++){
            const LabSolveInfo *job=jobs+i;
            if(job->job<r->first_job||job->job>r->last_job||job->state!=LAB_JOB_FAILED)continue;
            snprintf(r->run_message,sizeof r->run_message,"%s failed. %.166s",
                     job->kind==LAB_JOB_VERIFICATION?"Verification":"Solve",job->result.message);
            lab_readable_say(a,r->run_message,true);break;
        }
    }
    update_notes(a);
    lab_readable_notes_tick(a,now);lab_readable_review_tick(a);
    /* the errors of the application, said for a few seconds on the scene (the status bar is not on this screen); its other messages are about what the person just did and saw */
    if(strcmp(a->status,r->status)){snprintf(r->status,sizeof r->status,"%s",a->status);if(a->status_error)lab_readable_say(a,a->status,true);}
    lab_readable_sketch_tick(a);lab_readable_scene_tick(a);
}

/* ---------- running structural studies ---------- */
LabResult lab_readable_run_all(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r)return (LabResult){.code=LAB_INVALID};
    lab_readable_apply_now(a);
    if(r->failed||lab_readable_dirty(a)||r->conflict){LabResult e={.code=LAB_INVALID};snprintf(e.message,sizeof e.message,"The text has a problem: fix it first, the model is still the last valid one");snprintf(r->run_message,sizeof r->run_message,"%s",e.message);return e;}
    LabQuestion q[64];size_t n=lab_questions(a,q,64);unsigned started=0;LabResult last={.code=LAB_OK};
    const LabProject *project=lab_project(a->editor);
    for(size_t i=0;i<n;i++){
        const LabStructuralStudy *study=lab_structural_study(project,q[i].study);
        if(study&&study->type==1&&!study->idealization)
            lab_readable_warn(a,"Solid modes: frequencies only. Mode tracking and frequency verdicts need a beam or shell.");
        if(lab_hub_active(a,q[i].study))continue;LabResult s=lab_hub_solve_question(a,q[i].study,0);if(s.code)last=s;else{if(!started)r->first_job=s.id;started++;}}
    r->ran=true;r->stopped=false;
    if(started){
        LabSolveInfo jobs[LAB_SOLVE_TABLE];size_t count=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);
        r->last_job=count?jobs[count-1].job:r->first_job;
        r->running=true;r->run_started=lab_monotonic_seconds();r->run_count=started;
        snprintf(r->run_message,sizeof r->run_message,"%s",last.code?last.message:"");
    }
    else if(!n)snprintf(r->run_message,sizeof r->run_message,"No structural study to run");
    else if(last.code)snprintf(r->run_message,sizeof r->run_message,"%s",last.message);
    if(last.code)lab_app_status(a,last);
    return started||!n?(LabResult){.code=LAB_OK}:last;
}
static void run_status(LabApp *a,char *out,size_t cap){
    struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);
    if(lab_readable_dirty(a)||r->conflict){snprintf(out,cap,"Pending text · verdicts paused");return;}
    if(r->running){LabSolveInfo s[LAB_SOLVE_TABLE];size_t n=lab_hub_solves(a,s,LAB_SOLVE_TABLE);unsigned left=0;for(size_t i=0;i<n;i++)if(s[i].state==LAB_JOB_QUEUED||s[i].state==LAB_JOB_RUNNING)left++;
        char c[16];lab_ui_count(c,sizeof c,left);snprintf(out,cap,"Solving · %s job%s left · ■ stops",c,left==1?"":"s");return;}
    if(r->run_message[0]){snprintf(out,cap,"%s",r->run_message);return;}
    if(r->ran&&r->run_seconds>0){char t[40];lab_ui_number(t,sizeof t,LAB_FQ_TIME,r->run_seconds,-1);size_t n=(size_t)snprintf(out,cap,r->stopped?"Stopped after %s":"Answered in %s",t);
        const LabVerdicts *v=lab_requirement_count(p)?lab_hub_verdicts(a):NULL;
        if(v&&v->valid&&!r->stopped){static const char *words[]={"not evaluated","meets","fails","undetermined"};unsigned count[4]={0};for(size_t i=0;i<v->count;i++)if((unsigned)v->outcomes[i].verdict<4)count[v->outcomes[i].verdict]++;
            for(unsigned k=1;k<5&&n<cap;k++){unsigned w=k%4;if(count[w]){char c[16];lab_ui_count(c,sizeof c,count[w]);n+=(size_t)snprintf(out+n,cap-n," · %s %s",c,words[w]);}}}
        return;}
    size_t asks=lab_requirement_count(p),studies=lab_structural_study_count(p);char c[16];
    if(asks){lab_ui_count(c,sizeof c,asks);snprintf(out,cap,"%s question%s · press ▶ for structural studies",c,asks==1?"":"s");}
    else if(studies){lab_ui_count(c,sizeof c,studies);snprintf(out,cap,"%s stud%s · press ▶ to solve %s",c,studies==1?"y":"ies",studies==1?"it":"them");}
    else snprintf(out,cap,"Write the model at the left; the scene follows it");
}

/* ---------- declaration ---------- */
static LabSize px(float v){return LAB_PX(v);}
static LabTextPane *pane_on_show(const LabApp *a){struct LabReadableUi *r=R(a);return r->tab==TAB_NOTES?r->notes:r->tab==TAB_MODEL&&lab_readable_reviewing(a)?r->review_pane:r->model;}
static void draw_pane(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){(void)t;LabApp *a=user;LabTextPane *pane=pane_on_show(a);pane_style(pane);lab_textpane_draw(pane,&a->ui,c,lab_node_box(n),lab_monotonic_seconds());}
void lab_readable_focus_review(LabApp *a,bool on){struct LabReadableUi *r=R(a);if(on)lab_textpane_focus(r->review_pane,&a->ui);else if(a->ui.focus==PANE_REVIEW)lab_ui_clear_focus(&a->ui);}
typedef enum { ROUND_RUN,ROUND_STOP,ROUND_ADD,ROUND_MORE } RoundKind;
/* The three round buttons of the mockup: flat discs of one colour, a white glyph of the icon set (22 points, its holes the colour of the disc), a faint shadow. */
static void round_button(LabTree *t,const LabLayNode *n,LabCanvas *c,RoundKind kind){
    const LabSimpleStyle *k=lab_simple_style();LabRect r=lab_node_box(n);bool hot=lab_hot(t,lab_node_id(n));float cx=r.x+r.w*.5f,cy=r.y+r.h*.5f,rad=fminf(r.w,r.h)*.5f;
    LabColor fill=kind==ROUND_RUN?k->run:kind==ROUND_STOP?k->stop:kind==ROUND_ADD?k->add:k->more,ink=k->on_round;
    if(hot)fill=lab_simple_mix(fill,(LabColor){0,0,0,1},.08f);
    lab_circle(c,cx,cy+1,rad+.5f,(LabColor){0,0,0,.10f});lab_circle(c,cx,cy+.5f,rad+.2f,(LabColor){0,0,0,.08f});lab_circle(c,cx,cy,rad,fill);
    static const LabIcon glyphs[]={LAB_ICON_PLAY,LAB_ICON_STOP,LAB_ICON_ADD,LAB_ICON_MORE};
    lab_icon(c,glyphs[kind],(LabRect){cx-11,cy-11,22,22},ink);
}
static void draw_run(LabTree *t,const LabLayNode *n,LabCanvas *c,void *u){(void)u;round_button(t,n,c,ROUND_RUN);}
static void draw_stop(LabTree *t,const LabLayNode *n,LabCanvas *c,void *u){(void)u;round_button(t,n,c,ROUND_STOP);}
static void draw_add(LabTree *t,const LabLayNode *n,LabCanvas *c,void *u){(void)u;round_button(t,n,c,ROUND_ADD);}
static void draw_more(LabTree *t,const LabLayNode *n,LabCanvas *c,void *u){(void)u;round_button(t,n,c,ROUND_MORE);}
static void draw_scene(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){(void)t;LabApp *a=user;lab_readable_scene_draw(a,c,lab_node_box(n));}
static void project_name(const LabApp *a,char *out,size_t cap){
    const char *base=strrchr(a->path,'/');base=base?base+1:a->path;const char *shown=*base?base:"Untitled";snprintf(out,cap,"%s",shown);size_t n=strlen(out);if(n>4&&!strcmp(out+n-4,".lab"))out[n-4]=0;
}
static LabTextStyle look_text(float size,LabWeight weight,LabColor color){return (LabTextStyle){.size=size,.weight=weight,.color=color,.min_chars=4};}
/* A flat button of the bar: a filled rounded box with its words. */
static void bar_button(LabTree *t,const char *id,const char *words,const char *label,const char *tooltip,LabColor fill,LabColor ink,bool open,bool menu){
    const LabDesign *d=lab_design();LabColor hover=lab_simple_mix(fill,(LabColor){1,1,1,1},.10f);
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.h=px(d->h_compact),.padx=12,.gap=4,.cross=LAB_CROSS_CENTER,.main=LAB_MAIN_CENTER,.fill=open?hover:fill,.fill_hover=hover,.radius=4,.flags=LAB_NODE_INTERACTIVE,.label=label,.tooltip=tooltip});
    lab_leaf(t,(LabNodeSpec){.text=words,.ts=look_text(d->t_caption,LAB_WEIGHT_SEMIBOLD,ink)});
    if(menu)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_DOWN,.icon_size=12,.ts={.color=ink}});   /* the chevron of a menu */
    lab_close(t);
}
/* A plain word of the bar that does something (the agent, Docs, the appearance). */
static void bar_link(LabTree *t,const char *id,const char *words,const char *label,const char *tooltip,bool open,bool menu,LabIcon icon){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.h=px(d->h_compact),.padx=6,.gap=4,.cross=LAB_CROSS_CENTER,.fill_hover=lab_simple_mix(k->bar,(LabColor){1,1,1,1},.08f),.fill=open?lab_simple_mix(k->bar,(LabColor){1,1,1,1},.08f):(LabColor){0},.radius=4,.flags=LAB_NODE_INTERACTIVE,.label=label,.tooltip=tooltip});
    if(icon)lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=15,.ts={.color=k->bar_link}});
    if(words&&*words)lab_leaf(t,(LabNodeSpec){.text=words,.ts=look_text(d->t_caption,LAB_WEIGHT_REGULAR,k->bar_link)});
    if(menu)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_DOWN,.icon_size=12,.ts={.color=k->bar_link}});
    lab_close(t);
}
/* The words of the agent selector (ui6, the owner's words): "Agent: None" (the built-in engine, no AI) or "Agent: API" (an external agent through the Engineering API), the same choice as the
   Assistant's "Runs on"; "· auto" when its changes apply without the person's Accept. */
void lab_readable_agent_words(const LabApp *a,char *out,size_t cap){
    /* v0.1: an external agent is also one connected to the Engineering API now (Codex or Claude Code through tools/lab_mcp.py): then AI is used, and the bar must not say "None" */
    bool external=(a->assistant&&AS(a)->compose.engine==LAB_TASK_ENGINE_EXTERNAL)||lab_app_agent_clients(a)>0;snprintf(out,cap,"Agent: %s",!external?"None":R(a)&&R(a)->auto_apply?"API · auto":"API");
}
static void top_bar(LabApp *a){
    LabTree *t=a->tree;const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();char name[128];project_name(a,name,sizeof name);bool dirty=lab_app_unsaved(a);LabUi *ui=&a->ui;
    lab_open(t,(LabNodeSpec){.id="chrome",.axis=LAB_LAY_ROW,.h=px(lab_readable_bar_height()),.padx=16,.gap=14,.cross=LAB_CROSS_CENTER,.fill=k->bar});
    lab_leaf(t,(LabNodeSpec){.id="wordmark",.text=LAB_PRODUCT_NAME,.ts=look_text(d->t_headline+1,LAB_WEIGHT_SEMIBOLD,k->bar_text)});
    bar_button(t,"project","SAVE","Project","Save, open, reload and export",k->bar_button,k->bar_button_text,lab_ui_overlay_is_open(ui,lab_id("project")),true);   /* saving and exporting: one menu */
    lab_open(t,(LabNodeSpec){.id="name",.axis=LAB_LAY_COLUMN,.w=LAB_FIT_MAX(320),.gap=0,.main=LAB_MAIN_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="project-name",.text=name,.ts=look_text(d->t_body,LAB_WEIGHT_MEDIUM,k->bar_name)});
    lab_leaf(t,(LabNodeSpec){.id="saved",.text=dirty?"unsaved changes":"saved",.ts=look_text(fmaxf(11,d->t_caption-2),LAB_WEIGHT_REGULAR,dirty?lab_simple_mix(k->bar_muted,k->warn,.6f):k->bar_muted)});
    lab_close(t);
    lab_kit_spacer(t,1);
    char agent[96];lab_readable_agent_words(a,agent,sizeof agent);
    bar_link(t,"runs-on",agent,"Agent","Who works on the model: None (the built-in engine, no AI) or API (an external agent through the Engineering API), and how its changes are applied",lab_ui_overlay_is_open(ui,lab_id("runs-on")),true,LAB_ICON_NONE);
    lab_close(t);   /* Docs and the appearance are set once: they are under ⋯ → Settings */
}
static void draw_tabs(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){(void)t;(void)user;const LabSimpleStyle *k=lab_simple_style();LabRect r=lab_node_box(n);lab_rect(c,r,k->tabs);lab_rect(c,(LabRect){r.x,r.y+r.h-1,r.w,1},k->rule);}
static void draw_tab_on(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){   /* the selected tab: white, a thin border, open at the bottom into the pane */
    (void)t;(void)user;const LabSimpleStyle *k=lab_simple_style();LabRect r=lab_node_box(n);
    lab_round_rect(c,(LabRect){r.x,r.y,r.w,r.h+6},6,k->rule);lab_round_rect(c,(LabRect){r.x+1,r.y+1,r.w-2,r.h+6},5,k->pane);lab_rect(c,(LabRect){r.x+1,r.y+r.h-6,r.w-2,7},k->pane);
}
static void tabs(LabApp *a){
    LabTree *t=a->tree;static const char *names[]={"model","notes","assistant"};const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();float h=d->h_compact+4;
    lab_open(t,(LabNodeSpec){.id="tab-strip",.axis=LAB_LAY_STACK,.h=px(h+8)});
    lab_leaf(t,(LabNodeSpec){.id="tab-ground",.w=LAB_FILL,.h=LAB_FILL,.draw=draw_tabs,.flags=LAB_NODE_DECORATION});
    lab_open(t,(LabNodeSpec){.id="tabs",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=LAB_FILL,.pad_l=10,.pad_t=8,.gap=2,.cross=LAB_CROSS_END});
    for(unsigned i=0;i<TAB_COUNT;i++){bool on=R(a)->tab==i;
        lab_open(t,(LabNodeSpec){.id="tab",.idx=i,.axis=LAB_LAY_STACK,.h=px(h),.flags=LAB_NODE_INTERACTIVE|(on?LAB_NODE_SELECTED:0),.label=names[i],.fill_hover=on?(LabColor){0}:lab_simple_mix(k->tabs,k->tab_text,.08f),.radius=6});
        if(on)lab_leaf(t,(LabNodeSpec){.id="tab-on",.w=LAB_FILL,.h=LAB_FILL,.draw=draw_tab_on,.flags=LAB_NODE_DECORATION});
        lab_leaf(t,(LabNodeSpec){.text=names[i],.padx=14,.ts=look_text(d->t_caption,on?LAB_WEIGHT_SEMIBOLD:LAB_WEIGHT_REGULAR,on?k->tab_on_text:k->tab_text)});lab_close(t);}
    lab_close(t);lab_close(t);
}
static void conflict_banner(LabApp *a){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;char text[260];
    snprintf(text,sizeof text,"%.150s was changed elsewhere while you were editing it. Your text is kept until you choose.",r->conflict_what);
    lab_open(t,(LabNodeSpec){.id="conflict",.axis=LAB_LAY_COLUMN,.padx=12,.pady=10,.gap=8,.paint=LAB_PAINT_BANNER_WARNING});
    lab_leaf(t,(LabNodeSpec){.text=text,.ts={.size=lab_design()->t_caption,.weight=LAB_WEIGHT_MEDIUM,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    lab_open(t,(LabNodeSpec){.id="conflict-actions",.axis=LAB_LAY_ROW,.gap=8});
    lab_kit_button(t,"take-theirs",0,"Use the new version",LAB_ICON_NONE,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_kit_button(t,"keep-mine",0,"Keep mine",LAB_ICON_NONE,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_close(t);lab_close(t);
}
/* Words of the HUD with the ▶ or ■ they name drawn as the run or stop icon, in their colour ("press ▶ to answer them", "■ stops"), as on the mockup. */
static void glyph_words(LabTree *t,const char *id,const char *text,LabTextStyle ts,float max_w,float pad_l){
    const char *g=strstr(text,"▶"),*s=strstr(text,"■");LabIcon icon=LAB_ICON_PLAY;if(!g||(s&&s<g)){g=s;icon=LAB_ICON_STOP;}
    if(!g){lab_leaf(t,(LabNodeSpec){.id=id,.text=text,.w=LAB_FIT_MAX(max_w),.pad_l=pad_l,.ts=ts});return;}
    char before[200];size_t n=(size_t)(g-text);while(n&&text[n-1]==' ')n--;snprintf(before,sizeof before,"%.*s",(int)(n<sizeof before?n:sizeof before-1),text);
    const char *after=g+strlen("▶");while(*after==' ')after++;float size=roundf(ts.size*.85f);LabWeight w=ts.bold?LAB_WEIGHT_SEMIBOLD:ts.weight;
    float need=pad_l+(*before?lab_font_width_w(LAB_FONT_UI,before,ts.size,w)+4:0)+size+(*after?4+lab_font_width_w(LAB_FONT_UI,after,ts.size,w):0)+2;
    if(need>max_w){lab_leaf(t,(LabNodeSpec){.id=id,.text=text,.w=LAB_FIT_MAX(max_w),.pad_l=pad_l,.ts=ts});return;}   /* no room for all of it: the words alone, shortened */
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.gap=4,.pad_l=pad_l,.cross=LAB_CROSS_CENTER});
    if(*before)lab_leaf(t,(LabNodeSpec){.id="words",.text=before,.ts=ts});
    lab_leaf(t,(LabNodeSpec){.id="glyph",.icon=icon,.icon_size=size,.w=px(size),.h=px(size),.ts={.color=ts.color}});
    if(*after)lab_leaf(t,(LabNodeSpec){.id="words-after",.text=after,.ts=ts});
    lab_close(t);
}
/* The round buttons at the top left of the scene and the sentence after them: "3 questions · press ▶ to answer them". */
static void hud(LabApp *a,LabRect view){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();char status[200];bool strong=false;
    if(lab_readable_sketching(a)){lab_readable_sketch_hud(a,view);return;}   /* step 4e: the bar of the sketch mode in place of ▶ + ⋯ */
    if(lab_readable_result_shown(a)&&!r->running&&!r->run_message[0])lab_readable_scene_status(a,status,sizeof status,&strong);else run_status(a,status,sizeof status);
    bool running=r->running&&lab_hub_active(a,0);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=view,.offset_x=16,.offset_y=14,.id="hud",.w=LAB_FIT_MAX(fmaxf(160,view.w-32-(VIEW_CUBE+30)))});
    lab_open(t,(LabNodeSpec){.id="buttons",.axis=LAB_LAY_ROW,.gap=10,.cross=LAB_CROSS_CENTER});
    if(running)lab_leaf(t,(LabNodeSpec){.id="stop",.w=px(40),.h=px(40),.draw=draw_stop,.user=a,.flags=LAB_NODE_INTERACTIVE,.label="Stop",.tooltip="Stop the solves"});
    else lab_leaf(t,(LabNodeSpec){.id="run",.w=px(40),.h=px(40),.draw=draw_run,.user=a,.flags=LAB_NODE_INTERACTIVE,.label="Run structural studies",.tooltip="Run structural studies. Mass is evaluated directly."});
    lab_leaf(t,(LabNodeSpec){.id="hud-add",.w=px(40),.h=px(40),.draw=draw_add,.user=a,.flags=LAB_NODE_INTERACTIVE|(lab_ui_overlay_is_open(&a->ui,lab_id("hud-add"))?LAB_NODE_SELECTED:0),.label="Add",.tooltip="Add something to the model"});
    lab_leaf(t,(LabNodeSpec){.id="hud-more",.w=px(40),.h=px(40),.draw=draw_more,.user=a,.flags=LAB_NODE_INTERACTIVE|(lab_ui_overlay_is_open(&a->ui,lab_id("hud-more"))?LAB_NODE_SELECTED:0),.label="More",.tooltip="All settings, the chapters, the console"});
    LabColor ink=r->run_message[0]?k->warn:strong?k->hint_strong:k->hint;char *press=r->run_message[0]?NULL:strstr(status,"press ▶");float room=fmaxf(80,view.w-32-150-24-(VIEW_CUBE+30));   /* the view cube keeps the top right corner */
    if(press&&press>status){   /* "3 questions · press ▶ to answer them", the second half in the strong colour as on the mockup */
        char first[200];snprintf(first,sizeof first,"%.*s",(int)(press-status),status);
        lab_open(t,(LabNodeSpec){.id="run-words",.axis=LAB_LAY_ROW,.pad_l=20,.cross=LAB_CROSS_CENTER});
        lab_leaf(t,(LabNodeSpec){.id="run-status",.text=first,.w=LAB_FIT_MAX(room*.5f),.ts={.size=d->t_caption,.color=k->hint,.min_chars=8}});
        glyph_words(t,"run-hint",press,(LabTextStyle){.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->hint_strong,.min_chars=4},room*.5f,0);lab_close(t);}
    else glyph_words(t,"run-status",status,(LabTextStyle){.size=d->t_caption,.weight=strong||r->run_message[0]?LAB_WEIGHT_MEDIUM:LAB_WEIGHT_REGULAR,.color=ink,.min_chars=8},room,20);
    lab_close(t);lab_layer_end(t);
}
void lab_readable_declare(LabApp *a,LabRect window,LabRect reserved){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();(void)reserved;
    top_bar(a);
    float left=left_width(a,window.w);LabRect view=a->viewport;
    lab_open(t,(LabNodeSpec){.id="body",.axis=LAB_LAY_ROW,.h=LAB_GROW(1)});
    lab_open(t,(LabNodeSpec){.id="left-pane",.axis=LAB_LAY_COLUMN,.w=px(left),.fill=k->pane});
    tabs(a);
    if(r->tab==TAB_ASSISTANT){lab_assistant_declare_pane(a,left);lab_leaf(t,(LabNodeSpec){.id="pane-end",.h=px(lab_design()->h_control),.flags=LAB_NODE_DECORATION});}   /* the rows the Assistant scrolls stop short of the window's edge */
    else{
        if(r->tab==TAB_MODEL&&r->conflict)conflict_banner(a);
        if(r->tab==TAB_MODEL)lab_readable_review_bar(a);
        if(r->tab==TAB_NOTES)lab_leaf(t,(LabNodeSpec){.id="notes-caption",.text="Notes are kept with the project (readable.notes), outside the model.",.padx=16,.pad_t=10,.ts={.size=lab_design()->t_caption,.color=k->muted,.overflow=LAB_TEXT_WRAP}});
        lab_leaf(t,(LabNodeSpec){.id=r->tab==TAB_NOTES?"notes-text":r->tab==TAB_MODEL&&lab_readable_reviewing(a)?"review-text":"model-text",.w=LAB_FILL,.h=LAB_GROW(1),.draw=draw_pane,.user=a});
    }
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="divider",.w=px(1),.fill=k->rule,.flags=LAB_NODE_DECORATION});
    lab_open(t,(LabNodeSpec){.id="scene",.axis=LAB_LAY_STACK,.w=LAB_GROW(1)});
    lab_leaf(t,(LabNodeSpec){.id="viewport",.w=LAB_FILL,.h=LAB_FILL,.draw=draw_scene,.user=a,.flags=LAB_NODE_DECORATION});
    lab_close(t);
    lab_close(t);
    hud(a,view);
    lab_readable_scene_declare(a,view);
}

/* ---------- what was clicked ---------- */
void lab_readable_after_run(LabApp *a){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;unsigned i;
    if(lab_clicked_idx(t,"tab",&i)&&i<TAB_COUNT){r->tab=i;if(i==TAB_MODEL||i==TAB_NOTES)lab_textpane_focus(i==TAB_NOTES?r->notes:r->model,&a->ui);}
    if(lab_clicked(t,"runs-on"))lab_ui_overlay_open(&a->ui,lab_id("runs-on"),LAB_LAYER_POPOVER,false);
    lab_readable_review_after_run(a);
    if(lab_clicked(t,"run"))(void)lab_readable_run_all(a);
    if(lab_clicked(t,"stop")){lab_hub_cancel_all(a);r->stopped=true;}
    if(lab_clicked(t,"hud-add")){lab_ui_overlay_open(&a->ui,lab_id("hud-add"),LAB_LAYER_POPOVER,false);r->add_query[0]=0;r->add_selected=0;a->ui.next_focus=LAB_LIBRARY_FIELD;}
    if(lab_clicked(t,"hud-more"))lab_ui_overlay_open(&a->ui,lab_id("hud-more"),LAB_LAYER_POPOVER,false);
    if(lab_clicked(t,"take-theirs")||lab_clicked(t,"keep-mine")){bool mine=lab_clicked(t,"keep-mine");r->conflict=false;outside(a,lab_monotonic_seconds(),mine,true);}
    uint64_t before=lab_project_revision(lab_project(a->editor));
    lab_readable_scene_after_run(a);lab_readable_sketch_after_run(a);
    {size_t line;if(lab_textpane_take_action(r->model,&line)){LabId sketch=lab_readable_sketch_of_line(a,line);if(sketch)lab_readable_sketch_begin(a,sketch);}}   /* "edit sketch" at the end of a sketch's line */
    if(lab_project_revision(lab_project(a->editor))!=before)lab_readable_attribute(a,"scene","Changed in the scene");
}

/* ---------- the popovers ---------- */
/* A popover of this screen: the white card of the mockup (a light border, 8-point corners, a soft shadow). */
bool lab_readable_pop_begin(LabApp *a,const char *overlay,LabRect anchor,LabPlace place,float width){
    LabTree *t=a->overlay_tree;const LabSimpleStyle *k=lab_simple_style();unsigned oid=lab_id(overlay);if(!lab_ui_overlay_is_open(&a->ui,oid))return false;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_POPOVER,.place=place,.anchor=anchor,.overlay=oid,.id=overlay,.w=width>0?LAB_PX(width):LAB_FIT,.offset_y=6});
    lab_open(t,(LabNodeSpec){.id="panel",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=10,.gap=4,.paint=LAB_PAINT_POPOVER,.fill=k->card,.stroke=lab_design()->dark?k->card_border:lab_simple_mix(k->card_border,(LabColor){0,0,0,1},.02f),.radius=8});return true;
}
void lab_readable_pop_end(LabApp *a){lab_close(a->overlay_tree);lab_layer_end(a->overlay_tree);}
void lab_readable_pop_title(LabApp *a,const char *text){const LabSimpleStyle *k=lab_simple_style();lab_leaf(a->overlay_tree,(LabNodeSpec){.id="pop-title",.text=text,.pad_b=2,.ts={.size=fmaxf(11,lab_design()->t_caption-1),.weight=LAB_WEIGHT_MEDIUM,.color=k->muted,.min_chars=4}});}
void lab_readable_menu_row(LabTree *t,const char *id,unsigned idx,const char *label,const char *detail,LabIcon icon,bool enabled){
    const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(30),.padx=8,.gap=10,.cross=LAB_CROSS_CENTER,.fill_hover=lab_simple_mix(k->card,k->info,d->dark?.18f:.07f),.radius=5,.flags=LAB_NODE_INTERACTIVE|(enabled?0:LAB_NODE_DISABLED),.label=label});
    if(icon)lab_leaf(t,(LabNodeSpec){.icon=icon,.icon_size=16,.ts={.role=enabled?LAB_ROLE_MUTED:LAB_ROLE_DISABLED}});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=d->t_caption+1,.role=enabled?LAB_ROLE_TEXT:LAB_ROLE_DISABLED,.min_chars=6}});
    if(detail&&*detail)lab_leaf(t,(LabNodeSpec){.text=detail,.w=LAB_FIT_MAX(160),.ts={.size=d->t_caption,.color=k->muted,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
}
static void menu_row(LabTree *t,const char *id,unsigned idx,const char *label,const char *detail,LabIcon icon,bool enabled){lab_readable_menu_row(t,id,idx,label,detail,icon,enabled);}
static void section(LabApp *a,const char *text){lab_readable_pop_title(a,text);}
/* Appearance, set once: three flat choices in the style of the screen */
static void appearance_row(LabTree *t){
    const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();static const char *const words[]={"System","Dark","Light"};unsigned on=(unsigned)lab_theme_mode();
    lab_open(t,(LabNodeSpec){.id="appearance",.axis=LAB_LAY_ROW,.h=px(30),.padx=8,.gap=10,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.icon=d->dark?LAB_ICON_MOON:LAB_ICON_SUN,.icon_size=16,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text="Appearance",.w=LAB_GROW(1),.ts={.size=d->t_caption+1,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_open(t,(LabNodeSpec){.id="appearance-choices",.axis=LAB_LAY_ROW,.h=px(24),.gap=2,.pad=2,.fill=lab_simple_mix(k->card,k->muted,d->dark?.18f:.10f),.radius=6,.cross=LAB_CROSS_CENTER});
    for(unsigned i=0;i<3;i++)lab_leaf(t,(LabNodeSpec){.id="menu-theme",.idx=i,.text=words[i],.h=LAB_FILL,.padx=8,.radius=4,.fill=i==on?k->card:(LabColor){0},.fill_hover=lab_simple_mix(k->card,k->info,.10f),.flags=LAB_NODE_INTERACTIVE|(i==on?LAB_NODE_SELECTED:0),.label=words[i],
        .ts={.size=d->t_caption-1,.weight=i==on?LAB_WEIGHT_SEMIBOLD:LAB_WEIGHT_REGULAR,.color=i==on?k->hint_strong:k->muted,.min_chars=4}});
    lab_close(t);lab_close(t);
}
/* A choice of a menu: a check in front of the one in force, the same room in front of the others so that the words line up; what it means is its tooltip (ui6: no sublines). */
static void choice_row(LabTree *t,const char *id,unsigned idx,const char *label,const char *tooltip,bool on){
    const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();
    lab_open(t,(LabNodeSpec){.id=id,.idx=idx,.axis=LAB_LAY_ROW,.h=px(30),.padx=8,.gap=10,.cross=LAB_CROSS_CENTER,.fill_hover=lab_simple_mix(k->card,k->info,d->dark?.18f:.07f),.radius=5,.flags=LAB_NODE_INTERACTIVE,.label=label,.tooltip=tooltip&&*tooltip?tooltip:NULL});
    if(on)lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_CHECK,.icon_size=16,.w=px(16),.ts={.color=k->info}});else lab_leaf(t,(LabNodeSpec){.w=px(16),.h=px(16),.flags=LAB_NODE_DECORATION});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=d->t_caption+1,.weight=on?LAB_WEIGHT_MEDIUM:LAB_WEIGHT_REGULAR,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_close(t);
}
/* Agent changes, set once like the appearance: ask before applying an agent's draft, or apply it automatically */
static void agent_changes_row(LabApp *a){
    LabTree *t=a->overlay_tree;const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();static const char *const words[]={"Ask before applying","Apply automatically"};unsigned on=R(a)->auto_apply?1:0;
    static const char *const tips[]={"An agent's draft waits for your Accept or Reject","An agent's changes go into the model when the agent pauses, one undo step each, and the agent goes on; one made on an older model waits for you"};
    lab_open(t,(LabNodeSpec){.id="agent-changes",.axis=LAB_LAY_COLUMN,.padx=8,.pad_b=4,.gap=4});
    lab_open(t,(LabNodeSpec){.id="agent-changes-title",.axis=LAB_LAY_ROW,.h=px(26),.gap=10,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_AGENT,.icon_size=16,.ts={.role=LAB_ROLE_MUTED}});
    lab_leaf(t,(LabNodeSpec){.text="Changes from an agent",.w=LAB_GROW(1),.ts={.size=d->t_caption+1,.role=LAB_ROLE_TEXT,.min_chars=6}});
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="agent-changes-choices",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=px(26),.gap=2,.pad=2,.fill=lab_simple_mix(k->card,k->muted,d->dark?.18f:.10f),.radius=6,.cross=LAB_CROSS_CENTER});
    for(unsigned i=0;i<2;i++)lab_leaf(t,(LabNodeSpec){.id="menu-agent-mode",.idx=i,.text=words[i],.w=LAB_GROW(1),.h=LAB_FILL,.padx=6,.radius=4,.fill=i==on?k->card:(LabColor){0},.fill_hover=lab_simple_mix(k->card,k->info,.10f),.flags=LAB_NODE_INTERACTIVE|(i==on?LAB_NODE_SELECTED:0),.label=words[i],.tooltip=tips[i],
        .ts={.size=d->t_caption-1,.weight=i==on?LAB_WEIGHT_SEMIBOLD:LAB_WEIGHT_REGULAR,.color=i==on?k->hint_strong:k->muted,.align=LAB_TEXT_CENTERED,.min_chars=6}});
    lab_close(t);lab_close(t);
}
static void more_popover(LabApp *a,LabRect anchor){
    LabTree *t=a->overlay_tree;struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);
    if(!lab_readable_pop_begin(a,"hud-more",anchor,LAB_PLACE_BELOW,380))return;
    const LabEntity *e=lab_entity(p,a->selected);char sel[120];snprintf(sel,sizeof sel,"%s",e?e->name:"nothing selected");
    section(a,"MODEL");
    menu_row(t,"menu-all",0,"All settings for the selection",sel,LAB_ICON_SETTINGS,true);
    bool open=lab_textpane_all_unfolded(r->model);
    menu_row(t,"menu-fold",0,open?"Fold the details":"Unfold all","",open?LAB_ICON_FOLD:LAB_ICON_UNFOLD,true);
    menu_row(t,"menu-depth",0,r->depth==LAB_DEPTH_ALL?"Text: what differs only":"Text: every field","",LAB_ICON_CODE,true);
    char recent[16]="";if(r->recent_count)snprintf(recent,sizeof recent,"%zu",r->recent_count);
    menu_row(t,"menu-recent",0,"Recent changes",recent,LAB_ICON_HISTORY,true);
    section(a,"ADVANCED");
    static const char *chapters[]={"Model","Study","Result","Assistant"};static const LabIcon icons[]={LAB_ICON_PART,LAB_ICON_STATIC,LAB_ICON_CHART,LAB_ICON_ASSISTANT};
    for(unsigned i=0;i<4;i++)menu_row(t,"menu-chapter",i,chapters[i],"",icons[i],true);
    menu_row(t,"menu-console",0,"Console","⌘L",LAB_ICON_CONSOLE,true);
    section(a,"SETTINGS");
    appearance_row(t);
    agent_changes_row(a);
    menu_row(t,"menu-docs",0,"Docs","",LAB_ICON_DOCS,true);
    lab_readable_pop_end(a);
}
/* ui6 (the owner's words): two choices, None and API, and the two ways an agent's changes go in; no sublines, no disclaimer (the explanations are tooltips and Docs). */
static void runs_on_popover(LabApp *a,LabRect anchor){
    LabTree *t=a->overlay_tree;if(!a->assistant||!lab_readable_pop_begin(a,"runs-on",anchor,LAB_PLACE_BELOW,240))return;
    unsigned engine=AS(a)->compose.engine;bool on=R(a)->auto_apply;section(a,"AGENT");
    choice_row(t,"runs-on-engine",LAB_TASK_ENGINE_LOCAL,"None","The built-in engine of this Mac, no AI",engine==LAB_TASK_ENGINE_LOCAL);
    choice_row(t,"runs-on-engine",LAB_TASK_ENGINE_EXTERNAL,"API","An external agent (GPT, Claude, a script) through the Engineering API; its name is the one it declared, not verified",engine==LAB_TASK_ENGINE_EXTERNAL);
    section(a,"CHANGES");
    choice_row(t,"agent-mode",0,"Ask before applying","An agent's draft waits for your Accept or Reject",!on);
    choice_row(t,"agent-mode",1,"Apply automatically","An agent's changes go in when it pauses, one undo step each; one made on an older model waits for you",on);
    /* the agents connected now, as they declared themselves (not verified: the tooltip says so) */
    LabAgentHost *h=lab_app_agent_host(a);size_t sessions=h?lab_agent_session_count(h):0,shown=0;
    if(h&&agent_free_slots(h)<=4){
        char msg[88];snprintf(msg,sizeof msg,"Agent sessions remaining: %zu",agent_free_slots(h));
        lab_leaf(t,(LabNodeSpec){.text=msg,.ts={.size=lab_design()->t_caption,.role=LAB_ROLE_TEXT,.overflow=LAB_TEXT_WRAP}});
    }
    for(size_t i=sessions;i-->0&&shown<4;){char who[64],tip[120];as_session_who(&h->sessions[i],who,sizeof who);snprintf(tip,sizeof tip,"%.60s — declared by the client, not verified",who);if(!shown)section(a,"CONNECTED");
        const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();
        lab_open(t,(LabNodeSpec){.id="runs-on-session",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.h=px(30),.padx=8,.gap=10,.cross=LAB_CROSS_CENTER,.label=who,.tooltip=tip});
        lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_AGENT,.icon_size=16,.w=px(16),.ts={.role=LAB_ROLE_MUTED}});
        lab_leaf(t,(LabNodeSpec){.text=who,.w=LAB_GROW(1),.ts={.size=d->t_caption+1,.role=LAB_ROLE_TEXT,.min_chars=6}});
        lab_leaf(t,(LabNodeSpec){.text=as_session_word(&h->sessions[i]),.w=LAB_FIT_MAX(110),.ts={.size=d->t_caption,.color=k->muted,.align=LAB_TEXT_RIGHT,.min_chars=4}});lab_close(t);shown++;}
    lab_kit_hairline(t,false);
    menu_row(t,"runs-on-settings",0,"Agent settings","",LAB_ICON_SETTINGS,true);
    lab_readable_pop_end(a);
}
/* SAVE ▾: saving and exporting in one menu */
static void project_popover(LabApp *a,LabRect anchor){
    LabTree *t=a->overlay_tree;if(!lab_readable_pop_begin(a,"project",anchor,LAB_PLACE_BELOW,320))return;
    const LabEntity *e=lab_entity(lab_project(a->editor),a->selected);
    section(a,"PROJECT");
    menu_row(t,"save",0,"Save","⌘S",LAB_ICON_SAVE,true);
    menu_row(t,"open",0,"Open project…","⌘O",LAB_ICON_OPEN,true);
    menu_row(t,"reload",0,"Reload saved project","",LAB_ICON_RESET,true);
    section(a,"EXPORT");
    menu_row(t,"export",0,"The selected part as STL",e?e->name:"",LAB_ICON_EXPORT,e!=NULL);   /* disabled with nothing selected */
    lab_readable_pop_end(a);
}
static void docs_popover(LabApp *a,LabRect anchor){
    LabTree *t=a->overlay_tree;if(!lab_readable_pop_begin(a,"docs",anchor,LAB_PLACE_BELOW,340))return;const LabSimpleStyle *k=lab_simple_style();
    section(a,"THE TEXT IS THE MODEL");
    static const char *tips[]={"One line per thing: a part, a material, a study, a question.","▶ runs structural studies. Mass is evaluated directly.","+ adds from the library; click the scene to say where.",
        "Drag the scene to turn it; click a part, a support or a load to change it.","The cube at the top right: drag it to turn the scene, click a face, an edge or a corner to look from there; ⌂ under it goes home, ▾ lists the views.","▸ N more: the details of a line. ⌘⌥] opens, ⌘⌥[ folds."};
    for(unsigned i=0;i<sizeof tips/sizeof *tips;i++)lab_leaf(t,(LabNodeSpec){.id="tip",.idx=i,.text=tips[i],.pad=3,.ts={.size=lab_design()->t_caption,.color=k->hint,.overflow=LAB_TEXT_WRAP}});
    menu_row(t,"docs-open",0,"The whole guide","READABLE_MODEL.md",LAB_ICON_DOCS,true);
    lab_readable_pop_end(a);
}
void lab_readable_overlays(LabApp *a,LabRect window){
    (void)window;if(!lab_readable_active(a))return;LabRect anchor;
    if(lab_node_rect_named(a->tree,"hud-add",0,&anchor))lab_readable_library(a,anchor);
    if(lab_node_rect_named(a->tree,"hud-more",0,&anchor)){more_popover(a,anchor);docs_popover(a,anchor);lab_readable_recent_popover(a,anchor);}
    if(lab_node_rect_named(a->tree,"runs-on",0,&anchor))runs_on_popover(a,anchor);
    if(lab_node_rect_named(a->tree,"project",0,&anchor))project_popover(a,anchor);
    lab_readable_scene_overlays(a);lab_readable_sketch_overlays(a);
}
void lab_readable_overlays_after(LabApp *a){
    if(!lab_readable_active(a))return;
    struct LabReadableUi *r=R(a);LabTree *t=a->overlay_tree;unsigned i;
    uint64_t before=lab_project_revision(lab_project(a->editor));
    lab_readable_library_after(a);lab_readable_scene_overlays_after(a);lab_readable_sketch_overlays_after(a);
    if(lab_project_revision(lab_project(a->editor))!=before&&lab_project_revision(lab_project(a->editor))!=r->own_revision)lab_readable_attribute(a,"scene","Changed in the scene: its card, or + on a face");
    lab_readable_recent_after(a);
    if(lab_clicked(t,"save"))lab_readable_apply_now(a);   /* the project menu's Save takes what is typed */
    if(lab_clicked(t,"menu-all")){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));lab_readable_apply_now(a);lab_app_open_section(a,LAB_SECTION_SHAPE);a->selected_feature=0;lab_model_show_details(a,a->selected!=0);}
    if(lab_clicked(t,"menu-fold")){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));lab_textpane_unfold_all(r->model,!lab_textpane_all_unfolded(r->model));}
    if(lab_clicked(t,"menu-depth")){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));lab_readable_apply_now(a);if(!r->failed){r->depth=r->depth==LAB_DEPTH_ALL?LAB_DEPTH_DETAIL:LAB_DEPTH_ALL;resync(a);}}
    if(lab_clicked_idx(t,"menu-chapter",&i)&&i<4){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));lab_readable_apply_now(a);lab_app_open_chapter(a,(LabChapter)i);}
    if(lab_clicked(t,"menu-console")){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));a->console_visible=true;a->ui.next_focus=200;}
    if(lab_clicked_idx(t,"runs-on-engine",&i)&&i<=LAB_TASK_ENGINE_EXTERNAL&&a->assistant){AS(a)->compose.engine=i;lab_ui_overlay_close(&a->ui,lab_id("runs-on"));}
    if(lab_clicked(t,"runs-on-settings")){lab_ui_overlay_close(&a->ui,lab_id("runs-on"));lab_assistant_settings_open(a);}
    if(lab_clicked_idx(t,"agent-mode",&i)&&i<2){LabResult res=lab_readable_set_auto_apply(a,i==1,true);if(res.code)lab_readable_say(a,res.message,true);lab_ui_overlay_close(&a->ui,lab_id("runs-on"));}
    if(lab_clicked_idx(t,"menu-agent-mode",&i)&&i<2){LabResult res=lab_readable_set_auto_apply(a,i==1,true);if(res.code)lab_readable_say(a,res.message,true);}
    if(lab_clicked_idx(t,"menu-theme",&i)&&i<3){lab_theme_set((LabThemeMode)i,lab_design()->dark);if(!lab_theme_save((LabThemeMode)i))lab_app_status(a,(LabResult){.code=LAB_IO,.message="Could not save appearance preference"});}
    if(lab_clicked(t,"menu-docs")){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));lab_ui_overlay_open(&a->ui,lab_id("docs"),LAB_LAYER_POPOVER,false);}
    if(lab_clicked(t,"menu-recent")){lab_ui_overlay_close(&a->ui,lab_id("hud-more"));lab_ui_overlay_open(&a->ui,lab_id("recent"),LAB_LAYER_POPOVER,false);}
    if(lab_clicked(t,"docs-open")){lab_ui_overlay_close(&a->ui,lab_id("docs"));if(!lab_resource_path(a->open_document,sizeof a->open_document,"docs/READABLE_MODEL.md"))a->open_document[0]=0;}
}

/* ---------- input ---------- */
static LabTextPane *focused_pane(const LabApp *a){struct LabReadableUi *r=R(a);if(!r||!lab_readable_active(a))return NULL;if(lab_textpane_focused(r->model,&a->ui))return r->model;if(lab_textpane_focused(r->notes,&a->ui))return r->notes;if(lab_textpane_focused(r->review_pane,&a->ui))return r->review_pane;return NULL;}
char *lab_readable_selection(LabApp *a){LabTextPane *p=focused_pane(a);return p?lab_textdoc_copy(lab_textpane_doc(p)):NULL;}
bool lab_readable_paste(LabApp *a,const char *text){LabTextPane *p=focused_pane(a);return p&&lab_textpane_paste(p,&a->ui,text);}
bool lab_readable_event(LabApp *a,const LabEvent *e){
    struct LabReadableUi *r=R(a);if(!lab_readable_active(a))return false;
    float width=(float)a->width,divider=left_width(a,width),top=lab_readable_bar_height(),bottom=a->viewport.y+a->viewport.h;
    if(r->dragging){
        if(e->kind==LAB_EVENT_MOVE){if(width>0)r->split=fmaxf(.2f,fminf(.75f,e->x/width));return true;}
        if(e->kind==LAB_EVENT_UP||e->kind==LAB_EVENT_BLUR){r->dragging=false;return true;}
    }
    if(e->kind==LAB_EVENT_DOWN&&e->button==0&&!a->ui.consumed&&!lab_ui_block_layer(&a->ui,e->x,e->y)&&e->y>top&&e->y<bottom&&fabsf(e->x-divider)<=4){r->dragging=true;return true;}
    if(lab_readable_cube_event(a,e))return true;   /* a press that began on the view cube: its drag orbits, its release may snap */
    if(lab_readable_library_key(a,e))return true;
    if(lab_readable_sketch_event(a,e))return true;
    if(lab_readable_scene_event(a,e))return true;
    LabTextPane *pane=pane_on_show(a);
    if(r->tab==TAB_ASSISTANT)return false;
    LabTextPaneResult res;
    if(lab_textpane_event(pane,&a->ui,e,&res)){
        if(res.clipboard){free(a->clipboard_owned);a->clipboard_owned=res.clipboard;}
        if(res.enter&&pane==r->model)r->apply_now=true;
        return true;
    }
    if(e->kind==LAB_EVENT_DOWN&&e->x<divider&&e->y>top&&e->y<bottom)return true;   /* the left pane is never the scene */
    if(e->kind==LAB_EVENT_KEY&&e->action==LAB_ACTION_SAVE&&lab_textpane_focused(r->model,&a->ui))lab_readable_apply_now(a);   /* Save takes what is typed */
    return false;
}
