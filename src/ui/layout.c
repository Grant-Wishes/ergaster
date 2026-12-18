#include "lab/layout.h"
#include "lab/utf8.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NONE (-1)
#define STACK_MAX 96
#define WRAP_MAX 16
struct LabLayNode {
    unsigned id;LabNodeSpec s;int parent,first,last,next,prev;unsigned char layer;
    char *text,*tooltip,*label,*name;LabLeafKind kind;
    float pl,pt,pr,pb;
    float pref_w,min_w,max_w,basis_w,pref_h,min_h,max_h,basis_h;
    float rx,ry,rw,rh;                 /* relative to the parent's content origin, before snapping */
    float text_w;unsigned lines;bool truncated;
    LabRect rect,clip,child_clip;float content_w,content_h,scroll_x,scroll_y;
    bool culled,inert;
};
struct LabTree {
    LabLayNode *nodes;unsigned count;char *arena;unsigned arena_used;bool overflow;
    int stack[STACK_MAX];int depth;
    LabRect window,reserved;float scale;
    struct { int root;LabLayerSpec spec;float margin; } layers[LAB_LAYER_MAX];unsigned layer_count,order[LAB_LAYER_MAX];
    unsigned hot,clicked_id;
    struct { unsigned id;char text[1024];double number; } fields[8];unsigned field_count;
    LabUi *ui;
};

/* ---------- ids, strings ---------- */
unsigned lab_id_child(unsigned parent,const char *name,unsigned idx){
    unsigned h=2166136261u^parent;h*=16777619u;
    for(;*name;name++){h^=(unsigned char)*name;h*=16777619u;}
    h^=idx*2654435761u;h*=16777619u;return h|0x80000000u; /* the high bit keeps hashed ids apart from the literal ids (200 console, 7300 code) of old code */
}
unsigned lab_id(const char *name){return lab_id_child(0,name,0);}
static char *arena_str(LabTree *t,const char *s){
    if(!s)return NULL;
    size_t n=strlen(s)+1;
    if(t->arena_used+n>LAB_TEXT_ARENA){t->overflow=true;return NULL;}
    char *p=t->arena+t->arena_used;memcpy(p,s,n);t->arena_used+=(unsigned)n;return p;
}
LabTree *lab_tree_create(void){
    LabTree *t=calloc(1,sizeof *t);if(!t)return NULL;
    t->nodes=calloc(LAB_NODE_MAX,sizeof *t->nodes);t->arena=malloc(LAB_TEXT_ARENA);
    if(!t->nodes||!t->arena){lab_tree_destroy(t);return NULL;}
    t->scale=1;return t;
}
void lab_tree_destroy(LabTree *t){if(!t)return;free(t->nodes);free(t->arena);free(t);}
bool lab_tree_overflowed(const LabTree *t){return t->overflow;}
unsigned lab_tree_node_count(const LabTree *t){return t->count;}

/* ---------- text metrics shared by measure and draw ---------- */
static float text_size(const LabTextStyle *ts){return fmaxf(13,ts->size>0?ts->size:lab_design()->t_body);}
static float line_height(float size){return roundf(size*lab_design()->lead);}
/* An explicit weight wins; `bold` is the semibold of the headings and selected segments. */
/* Secondary text is medium at the sizes of a UI: muted and regular is the thinnest, palest combination there is. */
static LabWeight style_weight(const LabTextStyle *ts){return ts->weight?ts->weight:ts->bold?LAB_WEIGHT_SEMIBOLD:(ts->role==LAB_ROLE_MUTED&&text_size(ts)<=18)?LAB_WEIGHT_MEDIUM:LAB_WEIGHT_REGULAR;}
static float text_width(const LabTextStyle *ts,const char *text){return lab_font_width_w(ts->face,text,text_size(ts),style_weight(ts));}
/* Content sizes are rounded UP to the device pixel grid: edges are snapped, and a text that fits to the hundredth of a point must not lose a half pixel to the snapping and grow an ellipsis. */
static float snap_up(const LabTree *t,float v){return ceilf(v*t->scale-.001f)/t->scale;}
static float ellipsis_min(const LabTextStyle *ts,const char *text,float natural){
    unsigned chars=ts->min_chars?ts->min_chars:3;size_t at=0,n=strlen(text);
    for(unsigned k=0;k<chars&&at<n;k++){uint32_t cp;size_t b=lab_utf8_decode(text+at,n-at,&cp);at+=b?b:1;}
    char head[128];snprintf(head,sizeof head,"%.*s",(int)(at<120?at:120),text);
    float w=text_width(ts,head)+lab_font_width_w(ts->face,"…",text_size(ts),style_weight(ts));return w<natural?w:natural;
}
static float longest_word(const LabTextStyle *ts,const char *text){
    float best=0;const char *p=text;
    while(*p){while(*p==' ')p++;const char *q=p;while(*q&&*q!=' '&&*q!='\n')q++;if(q>p){char word[128];snprintf(word,sizeof word,"%.*s",(int)(q-p<127?q-p:127),p);float w=text_width(ts,word);if(w>best)best=w;}p=*q?q+1:q;}
    return best;
}
/* Greedy word wrap; the last allowed line takes the whole rest and is ellipsized by the drawing. */
static unsigned wrap_lines(const LabTextStyle *ts,const char *text,float width,size_t *starts,size_t *lens,bool *truncated){
    float size=text_size(ts);unsigned count=0,limit=ts->max_lines?(ts->max_lines<WRAP_MAX?ts->max_lines:WRAP_MAX):WRAP_MAX;size_t pos=0,total=strlen(text);*truncated=false;
    while(pos<=total&&count<limit){
        while(text[pos]==' ')pos++;
        if(count+1==limit){starts[count]=pos;lens[count]=total-pos;count++;if(lab_font_width_w(ts->face,text+pos,size,style_weight(ts))>width+.01f)*truncated=true;return count;}
        const char *p=text+pos;size_t nl=0;while(p[nl]&&p[nl]!='\n')nl++;
        size_t n=lab_font_fit_w(ts->face,p,size,width,style_weight(ts));if(n>nl)n=nl;if(!n&&nl)n=1;
        if(n<nl){size_t w=n;while(w>1&&p[w]!=' ')w--;if(w>1)n=w;}
        starts[count]=pos;lens[count]=n;count++;pos+=n;if(text[pos]=='\n')pos++;if(pos>=total)break;
    }
    if(pos<total)*truncated=true;
    if(!count){starts[0]=0;lens[0]=0;count=1;}
    return count;
}

/* ---------- building ---------- */
static LabLayNode *alloc(LabTree *t,LabNodeSpec s,int parent){
    if(t->count>=LAB_NODE_MAX){t->overflow=true;return NULL;}
    unsigned idx=t->count++;LabLayNode *n=&t->nodes[idx];memset(n,0,sizeof *n);
    n->s=s;n->parent=parent;n->first=n->last=n->next=n->prev=NONE;
    unsigned ordinal=0;if(parent!=NONE)for(int c=t->nodes[parent].first;c!=NONE;c=t->nodes[c].next)ordinal++;
    n->id=s.id?lab_id_child(parent!=NONE?t->nodes[parent].id:0,s.id,s.idx):lab_id_child(parent!=NONE?t->nodes[parent].id:0,"#",ordinal);
    n->text=arena_str(t,s.text);n->tooltip=arena_str(t,s.tooltip);n->label=arena_str(t,s.label);n->name=arena_str(t,s.id);
    n->s.text=n->text;n->s.tooltip=n->tooltip;n->s.label=n->label;n->s.id=n->name;
    n->pl=s.pad_l?s.pad_l:s.padx?s.padx:s.pad;n->pr=s.pad_r?s.pad_r:s.padx?s.padx:s.pad;
    n->pt=s.pad_t?s.pad_t:s.pady?s.pady:s.pad;n->pb=s.pad_b?s.pad_b:s.pady?s.pady:s.pad;
    n->layer=parent!=NONE?t->nodes[parent].layer:(unsigned char)t->layer_count;
    if(parent!=NONE){LabLayNode *p=&t->nodes[parent];n->prev=p->last;if(p->last!=NONE)t->nodes[p->last].next=(int)idx;else p->first=(int)idx;p->last=(int)idx;}
    return n;
}
static int top(const LabTree *t){return t->depth?t->stack[t->depth-1]:NONE;}
static int index_of(const LabTree *t,const LabLayNode *n){return (int)(n-t->nodes);}
LabLayNode *lab_open(LabTree *t,LabNodeSpec s){
    if(t->depth>=STACK_MAX){t->overflow=true;return NULL;}
    LabLayNode *n=alloc(t,s,top(t));t->stack[t->depth++]=n?index_of(t,n):NONE;return n;
}
void lab_close(LabTree *t){if(t->depth>1)t->depth--;}
LabLayNode *lab_leaf(LabTree *t,LabNodeSpec s){
    LabLayNode *n=alloc(t,s,top(t));if(!n)return NULL;
    n->kind=s.leaf?s.leaf:s.draw?LAB_LEAF_CUSTOM:(s.icon&&!s.text)?LAB_LEAF_ICON:s.text?LAB_LEAF_TEXT:LAB_LEAF_NONE;return n;
}
unsigned lab_node_id(const LabLayNode *n){return n?n->id:0;}
LabRect lab_node_box(const LabLayNode *n){return n->rect;}
unsigned lab_tree_next_id(const LabTree *t,const char *id,unsigned idx){int p=top(t);return lab_id_child(p!=NONE?t->nodes[p].id:0,id,idx);}
void lab_layer_begin(LabTree *t,LabLayerSpec spec){
    if(t->layer_count>=LAB_LAYER_MAX||t->depth>=STACK_MAX-1){t->overflow=true;return;}
    LabNodeSpec root={.id=spec.id?spec.id:"layer",.idx=t->layer_count,.axis=LAB_LAY_STACK,.cross=LAB_CROSS_START};
    float margin=spec.margin>0?spec.margin:8;
    if(spec.layer==LAB_LAYER_BASE){
        float h=t->reserved.w>0&&t->reserved.y>0?t->reserved.y:t->window.h;
        root.w=LAB_PX(t->window.w);root.h=LAB_PX(h);root.cross=LAB_CROSS_STRETCH;
    }else if(spec.layer==LAB_LAYER_MODAL){
        root.w=LAB_PX(t->window.w);root.h=LAB_PX(t->window.h);root.paint=LAB_PAINT_SCRIM;root.main=LAB_MAIN_CENTER;root.cross=LAB_CROSS_CENTER;root.flags|=LAB_NODE_BLOCK;
    }else{
        root.w=spec.w.kind?spec.w:LAB_FIT;root.h=spec.h.kind?spec.h:LAB_FIT;
        if(root.w.kind==LAB_SZ_FIT&&!root.w.max)root.w.max=t->window.w-2*margin;
        if(root.h.kind==LAB_SZ_FIT&&!root.h.max)root.h.max=t->window.h-2*margin;
        if(spec.block||spec.layer==LAB_LAYER_POPOVER||spec.layer==LAB_LAYER_HUD)root.flags|=LAB_NODE_BLOCK;
    }
    t->layers[t->layer_count].spec=spec;t->layers[t->layer_count].margin=margin;
    LabLayNode *n=alloc(t,root,NONE);
    t->layers[t->layer_count].root=n?index_of(t,n):NONE;
    t->layer_count++;
    if(n)n->layer=(unsigned char)(t->layer_count-1);
    t->stack[t->depth++]=n?index_of(t,n):NONE;
}
void lab_layer_end(LabTree *t){if(t->depth>1)t->depth--;}
void lab_tree_begin(LabTree *t,LabRect window,LabRect reserved,float scale){
    t->count=0;t->arena_used=0;t->overflow=false;t->depth=0;t->layer_count=0;t->field_count=0;t->hot=t->clicked_id=0;
    t->window=window;t->reserved=reserved;t->scale=scale>0?scale:1;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_BASE});
}

/* ---------- measure ---------- */
static float clampf(float v,float lo,float hi){if(hi>0&&v>hi)v=hi;if(v<lo)v=lo;return v;}
static bool is_text(const LabLayNode *n){return n->kind==LAB_LEAF_TEXT&&n->text;}
static bool is_field(const LabLayNode *n){return n->kind==LAB_LEAF_FIELD;}
static void measure_w(LabTree *t,int i){
    LabLayNode *n=&t->nodes[i];float cp=0,cm=0;
    for(int c=n->first;c!=NONE;c=t->nodes[c].next)measure_w(t,c);
    if(is_text(n)){
        n->text_w=text_width(&n->s.ts,n->text);cp=snap_up(t,n->text_w);
        cm=n->s.ts.overflow==LAB_TEXT_WRAP?longest_word(&n->s.ts,n->text):ellipsis_min(&n->s.ts,n->text,n->text_w);
    }else if(n->first==NONE){
        if(n->kind==LAB_LEAF_ICON)cp=cm=n->s.icon_size>0?n->s.icon_size:16;
        if(is_field(n)){cp=120;cm=48;}
    }else{
        float sp=0,sm=0;unsigned k=0;
        for(int c=n->first;c!=NONE;c=t->nodes[c].next){
            LabLayNode *ch=&t->nodes[c];k++;
            if(n->s.axis==LAB_LAY_ROW){sp+=ch->pref_w;sm+=ch->min_w;}else{if(ch->pref_w>sp)sp=ch->pref_w;if(ch->min_w>sm)sm=ch->min_w;}
        }
        float gaps=n->s.axis==LAB_LAY_ROW&&k?(k-1)*n->s.gap:0;cp=sp+gaps;cm=sm+gaps;
        if(n->s.flags&LAB_NODE_SCROLL_X)cm=0;
    }
    cp+=n->pl+n->pr;cm+=n->pl+n->pr;LabSize z=n->s.w;
    if(z.kind==LAB_SZ_FIXED){n->pref_w=n->min_w=n->max_w=n->basis_w=z.value;}
    else{
        n->max_w=z.max;
        if(z.kind==LAB_SZ_GROW){n->pref_w=clampf(cp,0,z.max);n->min_w=fmaxf(cm,z.min);n->basis_w=0;}
        else{n->pref_w=clampf(cp,z.min,z.max);n->min_w=fminf(n->pref_w,fmaxf(cm,z.min));n->basis_w=n->pref_w;}
    }
}
static void measure_h(LabTree *t,int i){
    LabLayNode *n=&t->nodes[i];float cp=0,cm=0;
    for(int c=n->first;c!=NONE;c=t->nodes[c].next)measure_h(t,c);
    if(is_text(n)){float lh=line_height(text_size(&n->s.ts));cp=cm=n->lines*lh;}
    else if(n->first==NONE){
        if(n->kind==LAB_LEAF_ICON)cp=cm=n->s.icon_size>0?n->s.icon_size:16;
        if(is_field(n))cp=cm=lab_design()->h_control;
    }else{
        float sp=0,sm=0;unsigned k=0;
        for(int c=n->first;c!=NONE;c=t->nodes[c].next){
            LabLayNode *ch=&t->nodes[c];k++;
            if(n->s.axis==LAB_LAY_COLUMN){sp+=ch->pref_h;sm+=ch->min_h;}else{if(ch->pref_h>sp)sp=ch->pref_h;if(ch->min_h>sm)sm=ch->min_h;}
        }
        float gaps=n->s.axis==LAB_LAY_COLUMN&&k?(k-1)*n->s.gap:0;cp=sp+gaps;cm=sm+gaps;
        if(n->s.flags&LAB_NODE_SCROLL_Y)cm=0;
    }
    cp+=n->pt+n->pb;cm+=n->pt+n->pb;LabSize z=n->s.h;
    if(z.kind==LAB_SZ_FIXED){n->pref_h=n->min_h=n->max_h=n->basis_h=z.value;}
    else{
        n->max_h=z.max;
        if(z.kind==LAB_SZ_GROW){n->pref_h=clampf(cp,0,z.max);n->min_h=fmaxf(cm,z.min);n->basis_h=0;}
        else{n->pref_h=clampf(cp,z.min,z.max);n->min_h=fminf(n->pref_h,fmaxf(cm,z.min));n->basis_h=n->pref_h;}
    }
}

/* ---------- distribution along an axis ---------- */
typedef struct { float basis,min,max,weight,size;bool rigid,frozen,grower; } Item;
/* Flex-lite along one axis. Fixed children are rigid; content-sized children take their preferred size and shrink towards their minimum when the space is short; growing children have basis 0 and share
   what is left by weight, frozen at their minimum or maximum when the proportional share violates it (so two GROW(1) children beside a content-sized centre stay symmetric). */
static void distribute(Item *it,unsigned n,float avail){
    float fixed=0,gmin=0;bool any=false;
    for(unsigned i=0;i<n;i++){
        it[i].grower=it[i].weight>0&&!it[i].rigid;it[i].frozen=!it[i].grower;
        if(it[i].grower){it[i].size=it[i].min;gmin+=it[i].size;any=true;}
        else{it[i].size=it[i].rigid?it[i].basis:clampf(it[i].basis,it[i].min,it[i].max);fixed+=it[i].size;}
    }
    float sum=fixed+gmin;
    if(sum>avail+.001f){
        float deficit=sum-avail,room=0;
        for(unsigned i=0;i<n;i++)if(!it[i].grower&&!it[i].rigid&&it[i].size>it[i].min)room+=it[i].size-it[i].min;
        if(room>0){float take=fminf(deficit,room);for(unsigned i=0;i<n;i++)if(!it[i].grower&&!it[i].rigid&&it[i].size>it[i].min)it[i].size-=(it[i].size-it[i].min)/room*take;}
        /* if even the minima do not fit the children keep them and the audit reports it: nothing is hidden by clipping */
        return;
    }
    if(!any)return;
    for(unsigned pass=0;pass<=n;pass++){
        float frozen_sum=0,total=0;
        for(unsigned i=0;i<n;i++)if(it[i].grower){if(it[i].frozen)frozen_sum+=it[i].size;else total+=it[i].weight;}
        if(total<=0)break;
        float free=avail-fixed-frozen_sum;bool changed=false;
        for(unsigned i=0;i<n;i++)if(it[i].grower&&!it[i].frozen){
            float share=free*it[i].weight/total;
            if(share<it[i].min){it[i].size=it[i].min;it[i].frozen=true;changed=true;}
            else if(it[i].max>0&&share>it[i].max){it[i].size=it[i].max;it[i].frozen=true;changed=true;}
        }
        if(!changed){for(unsigned i=0;i<n;i++)if(it[i].grower&&!it[i].frozen)it[i].size=free*it[i].weight/total;break;}
    }
}
static float cross_size(LabSize z,float pref,float min,float max,float inner,LabCross a){
    float v;if(z.kind==LAB_SZ_FIXED)return z.value;
    v=(a==LAB_CROSS_STRETCH||z.kind==LAB_SZ_GROW)?inner:fminf(pref,inner);
    if(max>0&&v>max)v=max;
    if(v<min)v=min;
    return v;
}
static float cross_offset(float inner,float size,LabCross a){return a==LAB_CROSS_CENTER?(inner-size)*.5f:a==LAB_CROSS_END?inner-size:0;}

static void resolve_w(LabTree *t,int i){
    LabLayNode *n=&t->nodes[i];float inner=fmaxf(0,n->rw-n->pl-n->pr);
    if(n->first!=NONE){
        if(n->s.axis==LAB_LAY_ROW){
            Item it[256];unsigned k=0;int ids[256];
            for(int c=n->first;c!=NONE&&k<256;c=t->nodes[c].next){LabLayNode *ch=&t->nodes[c];
                it[k]=(Item){.basis=ch->basis_w,.min=ch->min_w,.max=ch->max_w,.weight=ch->s.w.kind==LAB_SZ_GROW?(ch->s.w.value>0?ch->s.w.value:1):0,.rigid=ch->s.w.kind==LAB_SZ_FIXED};ids[k++]=c;}
            float gaps=k?(k-1)*n->s.gap:0,avail=inner-gaps,sum=0;
            if(n->s.flags&LAB_NODE_SCROLL_X){float basis=0;for(unsigned q=0;q<k;q++)basis+=fmaxf(it[q].basis,it[q].min);if(basis>avail)avail=basis;}
            distribute(it,k,avail);
            for(unsigned q=0;q<k;q++)sum+=it[q].size;
            float free=avail-sum,x=0,gap=n->s.gap;bool grows=false;for(unsigned q=0;q<k;q++)if(it[q].weight>0)grows=true;
            if(!grows&&free>0){if(n->s.main==LAB_MAIN_CENTER)x=free*.5f;else if(n->s.main==LAB_MAIN_END)x=free;else if(n->s.main==LAB_MAIN_BETWEEN&&k>1)gap+=free/(k-1);}
            for(unsigned q=0;q<k;q++){LabLayNode *ch=&t->nodes[ids[q]];ch->rw=it[q].size;ch->rx=x;x+=it[q].size+gap;}
            n->content_w=x-gap+n->pl+n->pr;if(!k)n->content_w=n->pl+n->pr;
        }else{
            for(int c=n->first;c!=NONE;c=t->nodes[c].next){LabLayNode *ch=&t->nodes[c];
                ch->rw=cross_size(ch->s.w,ch->pref_w,ch->min_w,ch->max_w,inner,n->s.cross);ch->rx=cross_offset(inner,ch->rw,n->s.cross);}
            n->content_w=n->rw;
        }
        for(int c=n->first;c!=NONE;c=t->nodes[c].next)resolve_w(t,c);
    }else if(is_text(n)){
        float width=fmaxf(0,inner);const LabTextStyle *ts=&n->s.ts;
        if(ts->overflow==LAB_TEXT_WRAP){size_t st[WRAP_MAX],ln[WRAP_MAX];bool tr;n->lines=wrap_lines(ts,n->text,width,st,ln,&tr);n->truncated=tr;}
        else{n->lines=1;n->truncated=n->text_w>width+.01f;}
    }
}
/* Heights depend on the widths (wrapped text), so the text is counted once the widths are known and before measure_h. */
static void count_lines(LabTree *t,int i){
    LabLayNode *n=&t->nodes[i];for(int c=n->first;c!=NONE;c=t->nodes[c].next)count_lines(t,c);
    if(is_text(n)){float inner=fmaxf(0,n->rw-n->pl-n->pr);const LabTextStyle *ts=&n->s.ts;
        if(ts->overflow==LAB_TEXT_WRAP){size_t st[WRAP_MAX],ln[WRAP_MAX];bool tr;n->lines=wrap_lines(ts,n->text,inner,st,ln,&tr);n->truncated=tr;}else{n->lines=1;n->truncated=n->text_w>inner+.01f;}}
}
static void resolve_h(LabTree *t,int i){
    LabLayNode *n=&t->nodes[i];float inner=fmaxf(0,n->rh-n->pt-n->pb);
    if(n->first!=NONE){
        if(n->s.axis==LAB_LAY_COLUMN){
            Item it[256];unsigned k=0;int ids[256];
            for(int c=n->first;c!=NONE&&k<256;c=t->nodes[c].next){LabLayNode *ch=&t->nodes[c];
                it[k]=(Item){.basis=ch->basis_h,.min=ch->min_h,.max=ch->max_h,.weight=ch->s.h.kind==LAB_SZ_GROW?(ch->s.h.value>0?ch->s.h.value:1):0,.rigid=ch->s.h.kind==LAB_SZ_FIXED};ids[k++]=c;}
            float gaps=k?(k-1)*n->s.gap:0,avail=inner-gaps,sum=0;
            if(n->s.flags&LAB_NODE_SCROLL_Y){float basis=0;for(unsigned q=0;q<k;q++)basis+=fmaxf(it[q].basis,it[q].min);if(basis>avail)avail=basis;}
            distribute(it,k,avail);
            for(unsigned q=0;q<k;q++)sum+=it[q].size;
            float free=avail-sum,y=0,gap=n->s.gap;bool grows=false;for(unsigned q=0;q<k;q++)if(it[q].weight>0)grows=true;
            if(!grows&&free>0){if(n->s.main==LAB_MAIN_CENTER)y=free*.5f;else if(n->s.main==LAB_MAIN_END)y=free;else if(n->s.main==LAB_MAIN_BETWEEN&&k>1)gap+=free/(k-1);}
            for(unsigned q=0;q<k;q++){LabLayNode *ch=&t->nodes[ids[q]];ch->rh=it[q].size;ch->ry=y;y+=it[q].size+gap;}
            n->content_h=y-gap+n->pt+n->pb;if(!k)n->content_h=n->pt+n->pb;
        }else{
            for(int c=n->first;c!=NONE;c=t->nodes[c].next){LabLayNode *ch=&t->nodes[c];
                ch->rh=cross_size(ch->s.h,ch->pref_h,ch->min_h,ch->max_h,inner,n->s.cross);ch->ry=cross_offset(inner,ch->rh,n->s.cross);}
            n->content_h=n->rh;
        }
        for(int c=n->first;c!=NONE;c=t->nodes[c].next)resolve_h(t,c);
    }
}
static float snap(const LabTree *t,float v){return roundf(v*t->scale)/t->scale;}
static LabRect intersect(LabRect a,LabRect b){float x=fmaxf(a.x,b.x),y=fmaxf(a.y,b.y);return (LabRect){x,y,fmaxf(0,fminf(a.x+a.w,b.x+b.w)-x),fmaxf(0,fminf(a.y+a.h,b.y+b.h)-y)};}
static void position(LabTree *t,int i,float ox,float oy,LabRect clip,bool culled){
    LabLayNode *n=&t->nodes[i];
    float x0=snap(t,ox+n->rx),y0=snap(t,oy+n->ry),x1=snap(t,ox+n->rx+n->rw),y1=snap(t,oy+n->ry+n->rh);
    n->rect=(LabRect){x0,y0,x1-x0,y1-y0};n->clip=clip;
    LabRect vis=intersect(n->rect,clip);n->culled=culled||(vis.w<=0&&n->rect.w>0)||(vis.h<=0&&n->rect.h>0);
    LabRect cc=clip;float sx=0,sy=0;
    if(n->s.flags&(LAB_NODE_SCROLL_X|LAB_NODE_SCROLL_Y)){
        cc=intersect(clip,(LabRect){n->rect.x,n->rect.y,n->rect.w,n->rect.h});
        LabUiScroll *st=t->ui?lab_ui_scroll(t->ui,n->id):NULL;
        float mx=fmaxf(0,n->content_w-n->rw),my=fmaxf(0,n->content_h-n->rh);
        if(n->s.flags&LAB_NODE_SCROLL_X){sx=clampf(st?st->x:0,0,mx>0?mx:.0001f);if(mx<=0)sx=0;sx=roundf(sx*t->scale)/t->scale;if(st)st->x=sx;}
        if(n->s.flags&LAB_NODE_SCROLL_Y){sy=clampf(st?st->y:0,0,my>0?my:.0001f);if(my<=0)sy=0;sy=roundf(sy*t->scale)/t->scale;if(st)st->y=sy;}
    }
    n->scroll_x=sx;n->scroll_y=sy;n->child_clip=cc;
    float cx=ox+n->rx+n->pl-sx,cy=oy+n->ry+n->pt-sy;
    for(int c=n->first;c!=NONE;c=t->nodes[c].next)position(t,c,cx,cy,cc,n->culled);
}
static void place_layer(LabTree *t,unsigned li){
    LabLayNode *r=&t->nodes[t->layers[li].root];LabLayerSpec *sp=&t->layers[li].spec;float m=t->layers[li].margin,gap=4;
    float W=t->window.w,H=t->window.h;LabRect a=sp->anchor;float x=0,y=0;
    if(sp->layer==LAB_LAYER_BASE||sp->layer==LAB_LAYER_MODAL){r->rx=r->ry=0;return;}
    switch(sp->place){
    case LAB_PLACE_BELOW:x=a.x+sp->offset_x;y=a.y+a.h+gap+sp->offset_y;if(y+r->rh>H-m&&a.y-gap-r->rh>=m)y=a.y-gap-r->rh;break;
    case LAB_PLACE_ABOVE:x=a.x+sp->offset_x;y=a.y-gap-r->rh+sp->offset_y;if(y<m&&a.y+a.h+gap+r->rh<=H-m)y=a.y+a.h+gap;break;
    case LAB_PLACE_RIGHT:x=a.x+a.w+gap+sp->offset_x;y=a.y+sp->offset_y;if(x+r->rw>W-m&&a.x-gap-r->rw>=m)x=a.x-gap-r->rw;break;
    case LAB_PLACE_LEFT:x=a.x-gap-r->rw+sp->offset_x;y=a.y+sp->offset_y;if(x<m&&a.x+a.w+gap+r->rw<=W-m)x=a.x+a.w+gap;break;
    case LAB_PLACE_INSIDE_BOTTOM:x=a.x+(a.w-r->rw)*.5f+sp->offset_x;y=a.y+a.h-r->rh-12+sp->offset_y;break;
    case LAB_PLACE_INSIDE_TOP:x=a.x+(a.w-r->rw)*.5f+sp->offset_x;y=a.y+12+sp->offset_y;break;
    case LAB_PLACE_INSIDE_TOP_RIGHT:x=a.x+a.w-r->rw-12+sp->offset_x;y=a.y+12+sp->offset_y;break;
    case LAB_PLACE_CENTER:x=(W-r->rw)*.5f;y=(H-r->rh)*.5f;break;
    case LAB_PLACE_WINDOW:default:x=a.x+sp->offset_x;y=a.y+sp->offset_y;break;
    }
    /* clamped into the window: an overlay can never leave it, whatever its anchor */
    if(x+r->rw>W-m)x=W-m-r->rw;
    if(x<m)x=m;
    if(y+r->rh>H-m)y=H-m-r->rh;
    if(y<m)y=m;
    r->rx=x;r->ry=y;
}
static void layout_all(LabTree *t){
    for(unsigned li=0;li<t->layer_count;li++){
        int root=t->layers[li].root;if(root==NONE)continue;LabLayNode *r=&t->nodes[root];
        measure_w(t,root);
        if(r->s.w.kind==LAB_SZ_FIXED)r->rw=r->s.w.value;else r->rw=clampf(r->pref_w,r->min_w,r->max_w);
        resolve_w(t,root);count_lines(t,root);measure_h(t,root);
        if(r->s.h.kind==LAB_SZ_FIXED)r->rh=r->s.h.value;else r->rh=clampf(r->pref_h,r->min_h,r->max_h);
        resolve_h(t,root);
        place_layer(t,li);
        position(t,root,0,0,t->window,false);
        if(t->layers[li].spec.layer!=LAB_LAYER_BASE)(void)0;
    }
    /* stable draw order by layer kind */
    for(unsigned i=0;i<t->layer_count;i++)t->order[i]=i;
    for(unsigned i=1;i<t->layer_count;i++){unsigned v=t->order[i];int j=(int)i-1;while(j>=0&&t->layers[t->order[j]].spec.layer>t->layers[v].spec.layer){t->order[j+1]=t->order[j];j--;}t->order[j+1]=v;}
}
void lab_tree_layout(LabTree *t){t->ui=NULL;layout_all(t);}

/* ---------- lookup ---------- */
static int find_id(const LabTree *t,unsigned id){for(unsigned i=0;i<t->count;i++)if(t->nodes[i].id==id)return (int)i;return NONE;}
unsigned lab_node_id_named(const LabTree *t,const char *name,unsigned idx){for(unsigned i=0;i<t->count;i++)if(t->nodes[i].name&&!strcmp(t->nodes[i].name,name)&&t->nodes[i].s.idx==idx)return t->nodes[i].id;return 0;}
bool lab_node_rect_named(const LabTree *t,const char *name,unsigned idx,LabRect *r){unsigned id=lab_node_id_named(t,name,idx);return id&&lab_node_rect(t,id,r);}
bool lab_node_rect(const LabTree *t,unsigned id,LabRect *r){int i=find_id(t,id);if(i==NONE)return false;*r=t->nodes[i].rect;return true;}
bool lab_clicked_id(const LabTree *t,unsigned id){return t->clicked_id==id&&id;}
bool lab_clicked_idx(const LabTree *t,const char *name,unsigned *idx){
    if(!t->clicked_id)return false;
    int c=find_id(t,t->clicked_id);
    if(c==NONE||!t->nodes[c].name||strcmp(t->nodes[c].name,name))return false;
    if(idx)*idx=t->nodes[c].s.idx;
    return true;
}
bool lab_clicked(const LabTree *t,const char *name){return lab_clicked_idx(t,name,NULL);}
bool lab_hot(const LabTree *t,unsigned id){return t->hot==id&&id;}
double *lab_tree_alloc_double(LabTree *t,double v){
    size_t at=(t->arena_used+7)&~(size_t)7;
    if(at+sizeof(double)>LAB_TEXT_ARENA){t->overflow=true;static double spare;spare=v;return &spare;}
    double *p=(double *)(void *)(t->arena+at);*p=v;t->arena_used=(unsigned)(at+sizeof(double));return p;
}
bool lab_quantity_result(const LabTree *t,unsigned id,double *v){for(unsigned i=0;i<t->field_count;i++)if(t->fields[i].id==id){if(v)*v=t->fields[i].number;return true;}return false;}
bool lab_field_result(const LabTree *t,unsigned id,char *out,size_t cap){for(unsigned i=0;i<t->field_count;i++)if(t->fields[i].id==id){if(out&&cap)snprintf(out,cap,"%s",t->fields[i].text);return true;}return false;}
LabRect lab_tree_root_rect(const LabTree *t,unsigned li){return li<t->layer_count&&t->layers[li].root!=NONE?t->nodes[t->layers[li].root].rect:(LabRect){0};}

/* ---------- input ---------- */
static bool inside(const LabLayNode *n,float x,float y){return !n->culled&&lab_contains(n->rect,x,y)&&lab_contains(n->clip,x,y);}
static int find_interactive(const LabTree *t,int i,float x,float y){
    const LabLayNode *n=&t->nodes[i];if(!inside(n,x,y))return NONE;
    for(int c=n->last;c!=NONE;c=t->nodes[c].prev){int r=find_interactive(t,c,x,y);if(r!=NONE)return r;}
    return (n->s.flags&LAB_NODE_INTERACTIVE)?i:NONE;
}
/* The node under a point, honouring layers: the first (topmost) layer whose root holds the point and either has an interactive node there or blocks stops the search. */
static int hit(const LabTree *t,const LabUi *u,float x,float y,bool *blocked){
    *blocked=false;
    for(unsigned k=t->layer_count;k-->0;){
        unsigned li=t->order[k];int root=t->layers[li].root;if(root==NONE)continue;
        unsigned kind=t->layers[li].spec.layer;
        if(u&&lab_ui_block_layer(u,x,y)>kind)continue;
        const LabLayNode *r=&t->nodes[root];
        if(kind==LAB_LAYER_BASE&&!lab_contains(r->rect,x,y))continue;
        if(r->inert&&lab_contains(r->rect,x,y)){*blocked=true;return NONE;}
        int h=find_interactive(t,root,x,y);if(h!=NONE)return h;
        if((r->s.flags&LAB_NODE_BLOCK)&&lab_contains(r->rect,x,y)){*blocked=true;return NONE;}
    }
    return NONE;
}
static void tooltip_scan(const LabTree *t,int i,float x,float y,const LabLayNode **best){
    const LabLayNode *n=&t->nodes[i];if(!inside(n,x,y))return;
    for(int c=n->last;c!=NONE;c=t->nodes[c].prev)tooltip_scan(t,c,x,y,best);
    if(!*best&&((n->tooltip&&*n->tooltip)||(is_text(n)&&n->truncated)))*best=n;
}

/* ---------- drawing ---------- */
static LabColor role_color(LabRole r){const LabDesign *d=lab_design();switch(r){case LAB_ROLE_MUTED:return d->muted;case LAB_ROLE_ACCENT:return d->accent;case LAB_ROLE_DISABLED:return d->disabled;case LAB_ROLE_ON_PRIMARY:return d->on_primary;case LAB_ROLE_SUCCESS:return d->success;case LAB_ROLE_WARNING:return d->warning;case LAB_ROLE_ERROR:return d->error;case LAB_ROLE_INFO:return d->info;default:return d->text;}}
static LabColor alpha(LabColor c,float a){c.a*=a;return c;}
static void shadow(LabCanvas *c,LabRect r,float radius){const LabDesign *d=lab_design();for(int i=4;i>=1;i--){LabRect q={r.x-i*1.5f,r.y-i*1.5f+2,r.w+i*3,r.h+i*3};lab_round_rect(c,q,radius+i*1.5f,alpha(d->shadow,d->dark?.22f:.30f/(float)i));}}
static void dashed(LabCanvas *c,LabRect r,LabColor color){
    for(float x=r.x+6;x<r.x+r.w-6;x+=7){float w=fminf(4,r.x+r.w-6-x);lab_rect(c,(LabRect){x,r.y,w,1},color);lab_rect(c,(LabRect){x,r.y+r.h-1,w,1},color);}
    for(float y=r.y+6;y<r.y+r.h-6;y+=7){float h=fminf(4,r.y+r.h-6-y);lab_rect(c,(LabRect){r.x,y,1,h},color);lab_rect(c,(LabRect){r.x+r.w-1,y,1,h},color);}
}
static void fill(LabCanvas *c,LabRect r,float radius,LabColor border,LabColor body,bool has_border){
    if(has_border){lab_round_rect(c,r,radius,border);lab_round_rect(c,lab_inset(r,1),fmaxf(0,radius-1),body);}else lab_round_rect(c,r,radius,body);
}
static void paint_node(const LabLayNode *n,LabCanvas *c,bool hover,bool pressed){
    const LabDesign *d=lab_design();LabRect r=n->rect;unsigned f=n->s.flags;bool sel=f&LAB_NODE_SELECTED,dis=f&LAB_NODE_DISABLED;
    float rc=n->s.radius>0?n->s.radius:d->r_control,pill=r.h*.5f;
    if(dis)hover=pressed=false;
    if(n->s.fill.a>0||n->s.stroke.a>0){LabColor body=(hover||sel)&&n->s.fill_hover.a>0?n->s.fill_hover:n->s.fill;float q=n->s.radius;
        if(n->s.paint==LAB_PAINT_POPOVER||n->s.paint==LAB_PAINT_HUD||n->s.paint==LAB_PAINT_CARD){float k=d->dark?2.2f:1;for(int i=5;i>=1;i--)lab_round_rect(c,(LabRect){r.x-i*1.2f,r.y-i*1.2f+3,r.w+i*2.4f,r.h+i*2.4f},q+i*1.2f,(LabColor){0,0,0,.014f*k*(n->s.paint==LAB_PAINT_POPOVER?2.f:1.f)});}   /* a soft shadow, lighter than the tokens' */
        if(n->s.stroke.a>0){lab_round_rect(c,r,q,n->s.stroke);if(body.a>0)lab_round_rect(c,lab_inset(r,1),fmaxf(0,q-1),body);}else lab_round_rect(c,r,q,body);return;}
    else if(n->s.fill_hover.a>0&&(hover||sel)){lab_round_rect(c,r,n->s.radius,n->s.fill_hover);return;}
    switch(n->s.paint){
    case LAB_PAINT_NONE:break;
    case LAB_PAINT_SURFACE:lab_rect(c,r,d->surface);break;
    case LAB_PAINT_RAISED:lab_rect(c,r,d->raised);break;
    case LAB_PAINT_SECONDARY:lab_rect(c,r,d->secondary);break;
    case LAB_PAINT_SCRIM:lab_rect(c,r,d->scrim);break;
    case LAB_PAINT_HAIRLINE:lab_rect(c,r,d->border);break;
    case LAB_PAINT_CARD:{float q=n->s.radius>0?n->s.radius:d->r_card;fill(c,r,q,sel||hover?d->accent:d->border,sel?d->selection:d->raised,true);break;}
    case LAB_PAINT_POPOVER:{float q=n->s.radius>0?n->s.radius:d->r_card;shadow(c,r,q);fill(c,r,q,d->border_strong,d->raised,true);break;}
    case LAB_PAINT_HUD:{float q=r.h<=56?pill:d->r_card;shadow(c,r,q);fill(c,r,q,d->border,d->raised,true);break;}
    case LAB_PAINT_BUTTON_PRIMARY:fill(c,r,rc,d->primary,dis?d->secondary:pressed?d->primary_active:hover?d->primary_hover:d->primary,false);break;
    case LAB_PAINT_BUTTON_SECONDARY:case LAB_PAINT_BUTTON_DANGER:fill(c,r,rc,sel?d->accent:d->border_strong,dis?d->secondary:pressed?d->active:hover?d->hover:sel?d->selection:d->raised,true);break;
    case LAB_PAINT_BUTTON_TERTIARY:if(pressed||hover||sel)fill(c,r,rc,d->border,pressed?d->active:sel?d->selection:d->hover,false);break;
    case LAB_PAINT_SEGMENT_TRACK:fill(c,r,rc,d->border,d->secondary,true);break;
    case LAB_PAINT_SEGMENT:if(sel)fill(c,r,fmaxf(0,rc-2),d->border_strong,d->raised,true);else if(hover)fill(c,r,fmaxf(0,rc-2),d->border,d->hover,false);break;
    case LAB_PAINT_CHIP:{if(f&LAB_NODE_DASHED){lab_round_rect(c,r,pill,dis?d->secondary:d->secondary);dashed(c,r,d->ghost);}else fill(c,r,pill,sel?d->accent:d->border_strong,sel?d->selection:pressed?d->active:hover?d->hover:d->raised,true);break;}
    case LAB_PAINT_ROW:{if(sel||hover){lab_round_rect(c,r,fminf(5,r.h*.5f),sel?d->selection:d->hover);}if(sel)lab_rect(c,(LabRect){r.x,r.y+6,2,fmaxf(0,r.h-12)},d->accent);break;}
    case LAB_PAINT_FIELD:fill(c,r,rc,d->border_strong,d->raised,true);break;
    case LAB_PAINT_BANNER_INFO:fill(c,r,d->r_card,d->info,d->info_bg,true);break;
    case LAB_PAINT_BANNER_SUCCESS:fill(c,r,d->r_card,d->success,d->success_bg,true);break;
    case LAB_PAINT_BANNER_WARNING:fill(c,r,d->r_card,d->warning,d->warning_bg,true);break;
    case LAB_PAINT_BANNER_ERROR:fill(c,r,d->r_card,d->error,d->error_bg,true);break;
    case LAB_PAINT_PILL_NEUTRAL:lab_round_rect(c,r,pill,d->neutral_bg);break;
    case LAB_PAINT_PILL_SUCCESS:lab_round_rect(c,r,pill,d->success_bg);break;
    case LAB_PAINT_PILL_WARNING:lab_round_rect(c,r,pill,d->warning_bg);break;
    case LAB_PAINT_PILL_ERROR:lab_round_rect(c,r,pill,d->error_bg);break;
    case LAB_PAINT_PILL_INFO:lab_round_rect(c,r,pill,d->info_bg);break;
    }
}
static void draw_text(const LabLayNode *n,LabCanvas *c){
    const LabTextStyle *ts=&n->s.ts;float size=text_size(ts),lh=line_height(size);LabColor color=ts->color.a>0?ts->color:role_color(ts->role);
    if(n->s.flags&LAB_NODE_DISABLED)color=lab_design()->disabled;
    LabRect box={n->rect.x+n->pl,n->rect.y+n->pt,fmaxf(0,n->rect.w-n->pl-n->pr),fmaxf(0,n->rect.h-n->pt-n->pb)};
    /* Text that fits is drawn plainly (a rectangle exactly as wide as the text must not cost it a character to rounding); only a truncated text goes through the ellipsis fitting. */
    if(ts->overflow==LAB_TEXT_WRAP){
        size_t st[WRAP_MAX],ln[WRAP_MAX];bool tr;unsigned lines=wrap_lines(ts,n->text,box.w,st,ln,&tr);
        for(unsigned k=0;k<lines;k++){char part[1024];snprintf(part,sizeof part,"%.*s",(int)(ln[k]<1023?ln[k]:1023),n->text+st[k]);
            float y=box.y+k*lh+(lh-size)*.5f-1;bool last_cut=tr&&k+1==lines;
            if(y+lh<c->clip.y||y>c->clip.y+c->clip.h)continue;   /* a line that is entirely outside the clip (a long paragraph in a scrolled column) is not drawn at all */
            if(last_cut)lab_text_fit_w(c,(LabRect){box.x,y,box.w,lh},part,color,size,ts->face,style_weight(ts));else lab_text_weight(c,box.x,y,part,color,size,ts->face,style_weight(ts));}
        return;
    }
    float y=box.y+(box.h-size)*.5f-1,w=fminf(n->text_w,box.w),x=box.x;
    if(ts->align==LAB_TEXT_CENTERED)x+=(box.w-w)*.5f;else if(ts->align==LAB_TEXT_RIGHT)x+=box.w-w;
    if(n->truncated)lab_text_fit_w(c,(LabRect){box.x,y,box.w,lh},n->text,color,size,ts->face,style_weight(ts));
    else lab_text_weight(c,x,y,n->text,color,size,ts->face,style_weight(ts));
}
static const LabLayNode *first_text(const LabTree *t,int i){
    const LabLayNode *n=&t->nodes[i];if(is_text(n))return n;
    for(int c=n->first;c!=NONE;c=t->nodes[c].next){const LabLayNode *r=first_text(t,c);if(r)return r;}return NULL;
}
static void draw_node(LabTree *t,int i,LabCanvas *c,LabUi *u,unsigned layer_kind){
    LabLayNode *n=&t->nodes[i];if(n->culled)return;
    c->clip=n->clip;bool interactive=n->s.flags&LAB_NODE_INTERACTIVE;
    bool partial=n->rect.x<n->clip.x-.01f||n->rect.y<n->clip.y-.01f||n->rect.x+n->rect.w>n->clip.x+n->clip.w+.01f||n->rect.y+n->rect.h>n->clip.y+n->clip.h+.01f;
    if(partial&&c->log)c->log->suppress++;
    bool hover=interactive&&t->hot==n->id,pressed=hover&&u&&u->down;
    paint_node(n,c,hover,pressed);
    if(n->s.draw)n->s.draw(t,n,c,n->s.user);
    else if(is_field(n)){
        unsigned id=n->s.field_id?n->s.field_id:n->id;bool changed=false;char out[1024]={0};
        if(u){u->layer=layer_kind;
            if(n->s.flags&LAB_NODE_CODE)changed=lab_ui_textarea(u,c,id,n->rect,n->text?n->text:"",out,sizeof out);
            else if(n->s.quantity)changed=lab_ui_quantity(u,c,id,n->rect,n->s.quantity,n->s.unit?n->s.unit:"");
            else changed=lab_ui_field(u,c,id,n->rect,n->text?n->text:"",out,sizeof out);}
        if(changed&&t->field_count<8){t->fields[t->field_count].id=id;snprintf(t->fields[t->field_count].text,sizeof t->fields[0].text,"%s",out);t->fields[t->field_count].number=n->s.quantity?*n->s.quantity:0;t->field_count++;}
    }else if(is_text(n))draw_text(n,c);
    else if(n->kind==LAB_LEAF_ICON){float s=n->s.icon_size>0?n->s.icon_size:16;LabColor col=n->s.ts.color.a>0?n->s.ts.color:role_color(n->s.ts.role);if(n->s.flags&LAB_NODE_DISABLED)col=lab_design()->disabled;
        lab_icon(c,n->s.icon,(LabRect){n->rect.x+(n->rect.w-s)*.5f,n->rect.y+(n->rect.h-s)*.5f,s,s},col);}
    if(interactive&&u){u->layer=layer_kind;const LabLayNode *ft=n->label?NULL:first_text(t,i);lab_ui_register(u,c,n->id,n->rect,n->label?n->label:ft?ft->text:"");}
    for(int ch=n->first;ch!=NONE;ch=t->nodes[ch].next)draw_node(t,ch,c,u,layer_kind);
    if(partial&&c->log)c->log->suppress--;
    if(n->s.flags&LAB_NODE_SCROLL_Y&&n->content_h>n->rh+.5f){
        c->clip=n->clip;float track=n->rect.h-8,th=fmaxf(24,track*n->rh/n->content_h),my=n->content_h-n->rh,ty=n->rect.y+4+(my>0?(track-th)*n->scroll_y/my:0);
        lab_round_rect(c,(LabRect){n->rect.x+n->rect.w-6,ty,4,th},2,alpha(lab_design()->border_strong,.8f));
    }
    if(n->s.flags&LAB_NODE_SCROLL_X&&n->content_w>n->rw+.5f){
        c->clip=n->clip;float track=n->rect.w-8,tw=fmaxf(24,track*n->rw/n->content_w),mx=n->content_w-n->rw,tx=n->rect.x+4+(mx>0?(track-tw)*n->scroll_x/mx:0);
        lab_round_rect(c,(LabRect){tx,n->rect.y+n->rect.h-6,tw,4},2,alpha(lab_design()->border_strong,.8f));
    }
}
static bool find_scroll(const LabTree *t,int i,float x,float y,int *out,bool vertical){
    const LabLayNode *n=&t->nodes[i];if(!inside(n,x,y))return false;
    for(int c=n->last;c!=NONE;c=t->nodes[c].prev)if(find_scroll(t,c,x,y,out,vertical))return true;
    unsigned want=vertical?LAB_NODE_SCROLL_Y:LAB_NODE_SCROLL_X;
    if((n->s.flags&want)&&(vertical?n->content_h>n->rh+.5f:n->content_w>n->rw+.5f)){*out=i;return true;}
    return false;
}
void lab_tree_run(LabTree *t,LabUi *u,LabCanvas *c){
    t->ui=u;layout_all(t);
    /* an overlay opened in this very frame does not take input until the next one (the press that opened it is still pending) */
    for(unsigned li=0;li<t->layer_count;li++)if(t->layers[li].root!=NONE){LabLayNode *r=&t->nodes[t->layers[li].root];unsigned oid=t->layers[li].spec.overlay;r->inert=false;
        if(oid&&u)for(unsigned k=0;k<u->overlay_count;k++)if(u->overlays[k].id==oid&&u->overlays[k].opened==u->frame)r->inert=true;}
    if(u&&u->wheel_pending){
        for(unsigned k=t->layer_count;k-->0&&u->wheel_pending;){unsigned li=t->order[k];int root=t->layers[li].root;if(root==NONE)continue;
            if(lab_ui_block_layer(u,u->wheel_x,u->wheel_y)>t->layers[li].spec.layer)continue;
            int s;
            if(find_scroll(t,root,u->wheel_x,u->wheel_y,&s,true)){
                LabUiScroll *st=lab_ui_scroll(u,t->nodes[s].id);st->y-=u->wheel*30;if(st->y<0)st->y=0;
                u->wheel_pending=false;u->wheel=0;layout_all(t);break;}
        }
    }
    bool blocked;
    if(u){
        int h=hit(t,u,u->mouse_x,u->mouse_y,&blocked);t->hot=h!=NONE?t->nodes[h].id:0;
        if(h!=NONE&&(t->nodes[h].s.flags&LAB_NODE_DISABLED))t->hot=0;
        if(u->clicked&&!u->claimed){
            int p=hit(t,u,u->click_x,u->click_y,&blocked);
            if(p!=NONE&&!(t->nodes[p].s.flags&LAB_NODE_DISABLED)){t->clicked_id=t->nodes[p].id;u->claimed=true;lab_ui_clear_focus(u);}
            else if(blocked)u->claimed=true;
        }
    }
    LabRect saved=c->clip;
    for(unsigned k=0;k<t->layer_count;k++){
        unsigned li=t->order[k];int root=t->layers[li].root;if(root==NONE)continue;
        LabLayNode *r=&t->nodes[root];unsigned kind=t->layers[li].spec.layer;
        draw_node(t,root,c,u,kind);
        if(u){
            if(r->s.flags&LAB_NODE_BLOCK){
                LabRect panel=kind==LAB_LAYER_MODAL&&r->first!=NONE?t->nodes[r->first].rect:r->rect;
                lab_ui_push_blocker(u,r->rect,panel,kind,t->layers[li].spec.overlay);
            }
            for(unsigned i=0;i<t->count;i++)if(t->nodes[i].layer==li&&(t->nodes[i].s.flags&(LAB_NODE_SCROLL_Y|LAB_NODE_SCROLL_X))&&!t->nodes[i].culled)lab_ui_push_scroll_region(u,intersect(t->nodes[i].rect,t->nodes[i].clip),kind);
            u->layer=0;
        }
    }
    c->clip=saved;
    if(u){
        const LabLayNode *tip=NULL;bool b2;int h=hit(t,u,u->mouse_x,u->mouse_y,&b2);(void)h;
        for(unsigned k=t->layer_count;k-->0&&!tip;){unsigned li=t->order[k];int root=t->layers[li].root;if(root==NONE)continue;
            if(lab_ui_block_layer(u,u->mouse_x,u->mouse_y)>t->layers[li].spec.layer)continue;
            tooltip_scan(t,root,u->mouse_x,u->mouse_y,&tip);
            if((t->nodes[root].s.flags&LAB_NODE_BLOCK)&&lab_contains(t->nodes[root].rect,u->mouse_x,u->mouse_y))break;}
        if(tip){u->layer=t->layers[tip->layer].spec.layer;lab_ui_tooltip(u,tip->rect,tip->tooltip&&*tip->tooltip?tip->tooltip:tip->text);u->layer=0;}
    }
}

/* ---------- audit (A3) ---------- */
const char *lab_audit_name(LabAuditKind k){static const char *names[]={"overlap","child escapes parent","outside window","under status bar","text cut","below minimum size","off pixel grid","tree capacity","more than one primary action"};return k<LAB_AUDIT_KINDS?names[k]:"?";}
static void report(LabAudit *a,LabAuditKind k,const LabLayNode *x,const LabLayNode *y,const char *text){
    a->counts[k]++;a->total++;
    if(a->first_count<16){LabViolation *v=&a->first[a->first_count++];v->kind=k;v->a=x?x->id:0;v->b=y?y->id:0;v->ra=x?x->rect:(LabRect){0};v->rb=y?y->rect:(LabRect){0};snprintf(v->text,sizeof v->text,"%s",text?text:"");}
}
static float area(LabRect a,LabRect b){LabRect i=intersect(a,b);return i.w*i.h;}
void lab_tree_audit(const LabTree *t,LabAudit *a){
    memset(a,0,sizeof *a);float tol=1.0f/t->scale+.01f,grid=1e-3f;a->nodes=t->count;
    if(t->overflow)report(a,LAB_AUDIT_OVERFLOW,NULL,NULL,"nodes or strings");
    /* one primary action per surface: a surface is one layer of the tree (the base screen, or one open overlay) */
    for(unsigned li=0;li<t->layer_count;li++){unsigned primaries=0;const LabLayNode *second=NULL;
        for(unsigned i=0;i<t->count;i++){const LabLayNode *n=&t->nodes[i];if(n->layer==li&&!n->culled&&n->s.paint==LAB_PAINT_BUTTON_PRIMARY&&!(n->s.flags&LAB_NODE_DISABLED)){if(++primaries==2)second=n;}}
        if(primaries>1)report(a,LAB_AUDIT_PRIMARY,second,NULL,second->label?second->label:"");}
    for(unsigned i=0;i<t->count;i++){
        const LabLayNode *n=&t->nodes[i];if(n->culled)continue;
        bool scroll_anc=false;for(int p=n->parent;p!=NONE;p=t->nodes[p].parent)if(t->nodes[p].s.flags&(LAB_NODE_SCROLL_X|LAB_NODE_SCROLL_Y))scroll_anc=true;
        const LabLayNode *par=n->parent!=NONE?&t->nodes[n->parent]:NULL;
        if(is_text(n)){a->texts++;float lh=line_height(text_size(&n->s.ts));
            if(n->rect.h+tol<n->lines*lh)report(a,LAB_AUDIT_TEXT_CUT,n,NULL,n->text);
            else if(n->s.ts.overflow==LAB_TEXT_WRAP&&n->truncated&&!n->s.ts.max_lines)report(a,LAB_AUDIT_TEXT_CUT,n,NULL,n->text);}
        if(!scroll_anc){
            LabRect w=t->window;
            if(n->rect.x<w.x-tol||n->rect.y<w.y-tol||n->rect.x+n->rect.w>w.x+w.w+tol||n->rect.y+n->rect.h>w.y+w.h+tol)report(a,LAB_AUDIT_OUTSIDE_WINDOW,n,NULL,n->text);
        }
        unsigned lk=t->layers[n->layer].spec.layer;
        if(t->reserved.w>0&&lk<=LAB_LAYER_HUD&&n->parent!=NONE&&area(intersect(n->rect,n->clip),t->reserved)>.25f)report(a,LAB_AUDIT_UNDER_RESERVED,n,NULL,n->text);
        if(n->s.w.kind!=LAB_SZ_FIXED&&n->rect.w+tol<n->min_w&&!(n->s.flags&LAB_NODE_SCROLL_X))report(a,LAB_AUDIT_MIN_VIOLATION,n,NULL,"width");
        if(n->s.h.kind!=LAB_SZ_FIXED&&n->rect.h+tol<n->min_h&&!(n->s.flags&LAB_NODE_SCROLL_Y))report(a,LAB_AUDIT_MIN_VIOLATION,n,NULL,"height");
        float sx=n->rect.x*t->scale,sy=n->rect.y*t->scale,ex=(n->rect.x+n->rect.w)*t->scale,ey=(n->rect.y+n->rect.h)*t->scale;
        if(fabsf(sx-roundf(sx))>grid||fabsf(sy-roundf(sy))>grid||fabsf(ex-roundf(ex))>grid||fabsf(ey-roundf(ey))>grid)report(a,LAB_AUDIT_OFF_GRID,n,NULL,n->text);
        if(par&&par->s.axis!=LAB_LAY_STACK&&!(n->s.flags&LAB_NODE_OVERLAP_OK)){
            for(int s=n->next;s!=NONE;s=t->nodes[s].next){const LabLayNode *o=&t->nodes[s];if(o->culled||(o->s.flags&LAB_NODE_OVERLAP_OK))continue;if(area(n->rect,o->rect)>.25f)report(a,LAB_AUDIT_OVERLAP,n,o,n->text?n->text:o->text);}
        }
        if(par&&!(par->s.flags&(LAB_NODE_SCROLL_X|LAB_NODE_SCROLL_Y))&&!(n->s.flags&LAB_NODE_OVERLAP_OK)){
            LabRect inner={par->rect.x+par->pl,par->rect.y+par->pt,par->rect.w-par->pl-par->pr,par->rect.h-par->pt-par->pb};
            if(n->rect.x<inner.x-tol||n->rect.y<inner.y-tol||n->rect.x+n->rect.w>inner.x+inner.w+tol||n->rect.y+n->rect.h>inner.y+inner.h+tol)report(a,LAB_AUDIT_CHILD_ESCAPES,n,par,n->text);
        }else if(par&&(par->s.flags&LAB_NODE_SCROLL_Y)&&!(par->s.flags&LAB_NODE_SCROLL_X)){
            if(n->rect.x<par->rect.x+par->pl-tol||n->rect.x+n->rect.w>par->rect.x+par->rect.w-par->pr+tol)report(a,LAB_AUDIT_CHILD_ESCAPES,n,par,n->text);
        }
    }
}
