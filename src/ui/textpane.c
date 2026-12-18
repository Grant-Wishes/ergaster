#include "lab/textpane.h"
#include "lab/utf8.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The text pane (include/lab/textpane.h). Every line of the document is cut into visual rows that fit the width (at the last space, else at a codepoint; a continuation row is
   indented under the text of its line), followed by a row for a note that does not fit after the line and a row per diagnostic. The rows are a cache keyed by the revision of
   the document, its decorations, the width and the type sizes, so a frame that changes nothing measures nothing. Positions are sums of the advances of the monospaced face, the
   same advances lab_text_size moves its pen by, so the caret, the selection and the glyphs agree to the hundredth of a point. */
enum { ROW_TEXT,ROW_NOTE,ROW_DIAG,ROW_MARK };
typedef struct { size_t line,start,end;float indent,width,note_x,mark_x;size_t index,ms,me;unsigned char kind;bool first,last; } Row;   /* mark_x: the fold marker of a folded owner line, -1 */   /* ms, me: the part of a diagnostic's message on this row */
enum { SPAN_TEXT,SPAN_KEYWORD,SPAN_NAME,SPAN_QUANTITY,SPAN_COMMENT };
typedef struct { size_t start,end;unsigned char role; } Span;
enum { SPAN_MAX=192 };
#define PAD_TOP_DEFAULT 10.0f
#define PAD_BOTTOM 28.0f
#define GLOW_HOLD 0.6
#define GLOW_FADE 2.4
#define MARK_SECONDS 9.0

struct LabTextPane {
    LabTextDoc *doc;unsigned id;LabTextSyntax syntax;char label[64],placeholder[160];
    LabTextDiagnostic *diag;size_t diag_count;LabTextNote *notes;size_t note_count;uint64_t decor;
    double *changed;size_t changed_capacity;unsigned char *author;   /* author[line]: 1 + an index into who/tip, 0 none */
    char who[32][24],tip[32][200];unsigned authors;LabRect author_box[8];size_t author_line[8];unsigned author_boxes;
    bool readonly;unsigned char *diff_kind;unsigned *diff_number;size_t diff_count;
    LabRect rect;float size,lh,gutter,text_x,text_w,space,caption,pad_top;
    Row *rows;size_t row_count,row_capacity;bool laid;uint64_t layout_doc,layout_decor,layout_fold;float layout_w,layout_size,layout_caption;
    float scroll,goal_x;bool goal,reveal;
    bool press_shift,dragging;double last_press;unsigned clicks;float press_x,press_y;size_t drag_lo,drag_hi;
    LabTextPaneStyle style;bool styled;long highlight;
    /* folding (a view state): owner[line] from the caller per revision of the document; state[line] 0 default, 1 open, 2 closed; the text the state belongs to */
    LabTextFoldFn fold_fn;void *fold_user;int *owner;size_t *details;unsigned char *state,*hidden;size_t fold_lines,fold_capacity,state_capacity;
    uint64_t fold_doc,fold_gen;bool fold_valid,all_open,has_keyboard;char *fold_text;
    bool action_pressed;size_t action_line;   /* step 4e: a press on an action note, reported once */
};

static void fold_mark(LabCanvas *c,float x,float y,float h,LabColor color,bool open);
/* ---------- metrics ---------- */
static float advance(uint32_t cp,float size){return lab_font_glyph(LAB_FONT_MONO,cp,size).advance;}
static float width_of(const char *s,size_t n,float size){float w=0;for(size_t i=0;i<n;){uint32_t cp;size_t b=lab_utf8_decode(s+i,n-i,&cp);if(!b){b=1;cp=0xfffd;}w+=advance(cp,size);i+=b;}return w;}
/* A note: its icon (the verdict's own glyph, 14 points), then its words; the ▶ of "press ▶" is drawn as the run icon, as on the buttons. */
#define NOTE_ICON 14.0f
#define NOTE_ICON_ROOM 19.0f
static const char RUN_GLYPH[]="\xe2\x96\xb6";   /* ▶ */
static float inline_icon(const LabTextPane *p){return roundf(p->caption*.85f);}
static float words_width(const LabTextPane *p,const char *text){
    const char *g=strstr(text,RUN_GLYPH);float w=lab_font_width_w(LAB_FONT_UI,text,p->caption,LAB_WEIGHT_MEDIUM);if(!g)return w;
    return w-lab_font_width_w(LAB_FONT_UI,RUN_GLYPH,p->caption,LAB_WEIGHT_MEDIUM)+inline_icon(p)+1;
}
static float note_width(const LabTextPane *p,const LabTextNote *n){return (n->icon?NOTE_ICON_ROOM:0)+words_width(p,n->text);}
static LabRect intersect(LabRect a,LabRect b){float x=fmaxf(a.x,b.x),y=fmaxf(a.y,b.y);return (LabRect){x,y,fmaxf(0,fminf(a.x+a.w,b.x+b.w)-x),fmaxf(0,fminf(a.y+a.h,b.y+b.h)-y)};}

/* ---------- life ---------- */
LabTextPane *lab_textpane_create(unsigned id,LabTextSyntax syntax,const char *label){
    LabTextPane *p=calloc(1,sizeof *p);if(!p)return NULL;
    p->doc=lab_textdoc_create();if(!p->doc){free(p);return NULL;}
    p->id=id;p->syntax=syntax;snprintf(p->label,sizeof p->label,"%s",label?label:"Text");p->decor=1;p->highlight=-1;return p;
}
void lab_textpane_destroy(LabTextPane *p){if(!p)return;lab_textdoc_destroy(p->doc);free(p->diag);free(p->notes);free(p->changed);free(p->author);free(p->diff_kind);free(p->diff_number);free(p->rows);free(p->owner);free(p->details);free(p->state);free(p->hidden);free(p->fold_text);free(p);}
LabTextDoc *lab_textpane_doc(LabTextPane *p){return p->doc;}
unsigned lab_textpane_id(const LabTextPane *p){return p->id;}
void lab_textpane_set_placeholder(LabTextPane *p,const char *text){snprintf(p->placeholder,sizeof p->placeholder,"%s",text?text:"");}
static int by_line_diag(const void *a,const void *b){const LabTextDiagnostic *x=a,*y=b;return x->line<y->line?-1:x->line>y->line?1:x->column<y->column?-1:x->column>y->column;}
static int by_line_note(const void *a,const void *b){const LabTextNote *x=a,*y=b;return x->line<y->line?-1:x->line>y->line;}
void lab_textpane_set_diagnostics(LabTextPane *p,const LabTextDiagnostic *d,size_t n){
    if(n==p->diag_count&&(!n||!memcmp(d,p->diag,n*sizeof *d)))return;
    LabTextDiagnostic *copy=n?malloc(n*sizeof *copy):NULL;if(n&&!copy)return;
    if(n){memcpy(copy,d,n*sizeof *copy);qsort(copy,n,sizeof *copy,by_line_diag);}
    if(n==p->diag_count&&n&&!memcmp(copy,p->diag,n*sizeof *copy)){free(copy);return;}
    free(p->diag);p->diag=copy;p->diag_count=n;p->decor++;
}
void lab_textpane_set_notes(LabTextPane *p,const LabTextNote *notes,size_t n){
    LabTextNote *copy=n?malloc(n*sizeof *copy):NULL;if(n&&!copy)return;
    if(n){memcpy(copy,notes,n*sizeof *copy);qsort(copy,n,sizeof *copy,by_line_note);}
    if(n==p->note_count&&(!n||!memcmp(copy,p->notes,n*sizeof *copy))){free(copy);return;}
    free(p->notes);p->notes=copy;p->note_count=n;p->decor++;
}
size_t lab_textpane_diagnostic_count(const LabTextPane *p){return p->diag_count;}
void lab_textpane_mark_changed(LabTextPane *p,size_t line,double now){lab_textpane_mark_changed_by(p,line,now,NULL,NULL);}
void lab_textpane_mark_changed_by(LabTextPane *p,size_t line,double now,const char *who,const char *tooltip){
    if(line>=p->changed_capacity){size_t cap=p->changed_capacity?p->changed_capacity:256;while(cap<=line)cap*=2;double *q=realloc(p->changed,cap*sizeof *q);if(!q)return;unsigned char *w=realloc(p->author,cap);if(!w){p->changed=q;return;}
        memset(q+p->changed_capacity,0,(cap-p->changed_capacity)*sizeof *q);memset(w+p->changed_capacity,0,cap-p->changed_capacity);p->changed=q;p->author=w;p->changed_capacity=cap;}
    p->changed[line]=now>0?now:1e-9;p->author[line]=0;
    if(who&&*who){   /* the authors are a small table of the last ones: the same author keeps its slot */
        unsigned slot=32;for(unsigned i=0;i<p->authors&&i<32;i++)if(!strcmp(p->who[i],who)&&!strcmp(p->tip[i],tooltip?tooltip:""))slot=i;
        if(slot==32){slot=p->authors%32;p->authors++;for(size_t l=0;l<p->changed_capacity;l++)if(p->author[l]==slot+1)p->author[l]=0;snprintf(p->who[slot],sizeof p->who[slot],"%s",who);snprintf(p->tip[slot],sizeof p->tip[slot],"%s",tooltip?tooltip:"");}
        p->author[line]=(unsigned char)(slot+1);
    }
}
static void clear_changed(LabTextPane *p){if(p->changed)memset(p->changed,0,p->changed_capacity*sizeof *p->changed);if(p->author)memset(p->author,0,p->changed_capacity);}
void lab_textpane_clear_changed(LabTextPane *p){clear_changed(p);}
bool lab_textpane_changed_by(const LabTextPane *p,size_t line,double now,char *who,size_t wc,char *tip,size_t tc){
    if(line>=p->changed_capacity||!(p->changed[line]>0)||now-p->changed[line]>=9.0||!p->author||!p->author[line])return false;
    unsigned slot=p->author[line]-1u;if(who&&wc)snprintf(who,wc,"%s",p->who[slot]);if(tip&&tc)snprintf(tip,tc,"%s",p->tip[slot]);return true;
}
bool lab_textpane_author_rect(const LabTextPane *p,size_t line,LabRect *rect){for(unsigned i=0;i<p->author_boxes;i++)if(p->author_line[i]==line){*rect=p->author_box[i];return true;}return false;}
void lab_textpane_set_readonly(LabTextPane *p,bool readonly){p->readonly=readonly;}
void lab_textpane_set_diff(LabTextPane *p,const unsigned char *kind,const unsigned *number,size_t n){
    if(n==p->diff_count&&(!n||(!memcmp(kind,p->diff_kind,n)&&!memcmp(number,p->diff_number,n*sizeof *number))))return;
    unsigned char *k=n?malloc(n):NULL;unsigned *num=n?malloc(n*sizeof *num):NULL;if(n&&(!k||!num)){free(k);free(num);return;}
    if(n){memcpy(k,kind,n);memcpy(num,number,n*sizeof *num);}
    free(p->diff_kind);free(p->diff_number);p->diff_kind=k;p->diff_number=num;p->diff_count=n;p->decor++;
}
size_t lab_textpane_changed_count(const LabTextPane *p,double now){size_t n=0;for(size_t i=0;i<p->changed_capacity;i++)if(p->changed[i]>0&&now-p->changed[i]<MARK_SECONDS)n++;return n;}
bool lab_textpane_focused(const LabTextPane *p,const LabUi *u){return u->focus==p->id;}
void lab_textpane_focus(LabTextPane *p,LabUi *u){p->has_keyboard=true;if(u->focus!=p->id){u->focus=p->id;u->edit[0]=0;u->cursor=u->anchor=0;u->select_all=false;u->commit=0;u->next_focus=0;}}
float lab_textpane_scroll(const LabTextPane *p){return p->scroll;}
void lab_textpane_set_scroll(LabTextPane *p,float s){p->scroll=fmaxf(0,s);}
void lab_textpane_reveal(LabTextPane *p){p->reveal=true;}
void lab_textpane_set_style(LabTextPane *p,const LabTextPaneStyle *s){if(s){if(!p->styled||memcmp(&p->style,s,sizeof *s)){p->style=*s;p->styled=true;p->decor++;}}else if(p->styled){p->styled=false;p->decor++;}}
void lab_textpane_set_highlight(LabTextPane *p,long line){p->highlight=line;}

/* ---------- folding ---------- */
/* The lines common to the start and to the end of two texts: the state of a line before a change is the state of the same line after it, a line after the
   change keeps its state at its new number, a line inside the changed range keeps the state of the line at its position. */
static size_t lines_in(const char *s){size_t n=1;for(;*s;s++)n+=*s=='\n';return n;}
static void remap(LabTextPane *p,const char *old,const char *now,size_t old_lines,size_t new_lines,unsigned char *out){
    size_t head=0;const char *a=old,*b=now;
    while(head<old_lines&&head<new_lines){const char *ea=strchr(a,'\n'),*eb=strchr(b,'\n');size_t la=ea?(size_t)(ea-a):strlen(a),lb=eb?(size_t)(eb-b):strlen(b);if(la!=lb||memcmp(a,b,la)||!ea!=!eb)break;head++;if(!ea)break;a=ea+1;b=eb+1;}
    size_t tail=0,an=strlen(old),bn=strlen(now);
    while(tail+head<old_lines&&tail+head<new_lines){size_t sa=an,sb=bn;while(sa&&old[sa-1]!='\n')sa--;while(sb&&now[sb-1]!='\n')sb--;if(an-sa!=bn-sb||memcmp(old+sa,now+sb,an-sa))break;tail++;if(!sa||!sb)break;an=sa-1;bn=sb-1;}
    for(size_t i=0;i<new_lines;i++){size_t from;
        if(i<head)from=i;else if(i>=new_lines-tail)from=i+old_lines-new_lines;else from=i<old_lines-tail?i:(size_t)-1;
        out[i]=from<old_lines&&from<p->state_capacity?p->state[from]:0;}
}
static bool grow(void **v,size_t *capacity,size_t want,size_t size){if(want<=*capacity)return true;size_t c=*capacity?*capacity:64;while(c<want)c*=2;void *q=realloc(*v,c*size);if(!q)return false;*v=q;*capacity=c;return true;}
/* state: 0 as the pane says (folded, or open after "Unfold all"), 1 opened, 2 folded, 3 opened by itself (the caret or a diagnostic went in): it folds again when they leave */
static bool open_owner(const LabTextPane *p,size_t line){unsigned char st=line<p->fold_lines&&line<p->state_capacity?p->state[line]:0;return st==1||st==3||(st==0&&p->all_open);}
/* The owners and the details of the text of this revision, the state carried over from the previous one, and which lines are hidden. */
static void fold_structure(LabTextPane *p){
    uint64_t rev=lab_textdoc_revision(p->doc);const char *t=lab_textdoc_text(p->doc);size_t lines=lab_textdoc_lines(p->doc);
    if(!p->fold_valid||p->fold_doc!=rev){
        size_t cap=p->fold_capacity;void *o=p->owner,*dt=p->details,*h=p->hidden;
        if(!grow(&o,&cap,lines,sizeof(int))){p->fold_valid=false;return;}p->owner=o;cap=p->fold_capacity;
        if(!grow(&dt,&cap,lines,sizeof(size_t))){p->fold_valid=false;return;}p->details=dt;cap=p->fold_capacity;
        if(!grow(&h,&cap,lines,1)){p->fold_valid=false;return;}p->hidden=h;p->fold_capacity=cap;
        for(size_t i=0;i<lines;i++)p->owner[i]=-1;
        if(p->fold_fn)p->fold_fn(p->fold_user,t,lines,p->owner);
        for(size_t i=0;i<lines;i++){p->details[i]=0;if(p->owner[i]>=(int)i||p->owner[i]<-1)p->owner[i]=-1;}
        for(size_t i=0;i<lines;i++)if(p->owner[i]>=0)p->details[p->owner[i]]++;
        unsigned char *next=calloc(lines,1);
        if(next){if(p->fold_text&&p->state)remap(p,p->fold_text,t,lines_in(p->fold_text),lines,next);free(p->state);p->state=next;p->state_capacity=lines;}
        free(p->fold_text);size_t n=lab_textdoc_length(p->doc);p->fold_text=malloc(n+1);if(p->fold_text)memcpy(p->fold_text,t,n+1);
        p->fold_lines=lines;p->fold_doc=rev;p->fold_valid=true;p->fold_gen++;
    }
    /* what opens by itself: the block of the caret (an edit, an undo, a move into it), a block with a diagnostic on one of its details */
    size_t caret=lab_textdoc_line_of(p->doc,lab_textdoc_cursor(p->doc));long here=caret<p->fold_lines&&p->has_keyboard?(p->owner[caret]>=0?p->owner[caret]:(long)caret):-1;
    for(size_t i=0;i<p->fold_lines&&i<p->state_capacity;i++)if(p->state[i]==3&&(long)i!=here)p->state[i]=0;   /* the caret left a block it had opened, or the pane lost the keyboard */
    if(here>=0&&p->owner[caret]>=0&&!open_owner(p,(size_t)p->owner[caret])&&(size_t)p->owner[caret]<p->state_capacity)p->state[p->owner[caret]]=3;
    for(size_t k=0;k<p->diag_count;k++){size_t l=p->diag[k].line;if(l<p->fold_lines&&p->owner[l]>=0&&!open_owner(p,(size_t)p->owner[l])&&(size_t)p->owner[l]<p->state_capacity)p->state[p->owner[l]]=3;}
    bool changed=false;for(size_t i=0;i<p->fold_lines;i++){unsigned char hid=p->owner[i]>=0&&!open_owner(p,(size_t)p->owner[i]);if(hid!=p->hidden[i]){p->hidden[i]=hid;changed=true;}}
    if(changed)p->fold_gen++;
}
void lab_textpane_set_folding(LabTextPane *p,LabTextFoldFn fn,void *user){p->fold_fn=fn;p->fold_user=user;p->fold_valid=false;}
void lab_textpane_unfold_all(LabTextPane *p,bool unfolded){p->all_open=unfolded;if(p->state)memset(p->state,0,p->state_capacity);p->fold_gen++;}
bool lab_textpane_all_unfolded(const LabTextPane *p){return p->all_open;}
size_t lab_textpane_details(LabTextPane *p,size_t line){fold_structure(p);return p->fold_valid&&line<p->fold_lines?p->details[line]:0;}
bool lab_textpane_folded(LabTextPane *p,size_t line){fold_structure(p);return p->fold_valid&&line<p->fold_lines&&p->details[line]&&!open_owner(p,line);}
bool lab_textpane_line_hidden(LabTextPane *p,size_t line){fold_structure(p);return p->fold_valid&&line<p->fold_lines&&p->hidden[line];}
size_t lab_textpane_hidden_lines(LabTextPane *p){fold_structure(p);size_t n=0;for(size_t i=0;p->fold_valid&&i<p->fold_lines;i++)n+=p->hidden[i];return n;}
void lab_textpane_set_fold(LabTextPane *p,size_t line,bool open){
    fold_structure(p);if(!p->fold_valid||line>=p->fold_lines||line>=p->state_capacity||!p->details[line])return;
    p->state[line]=open?1:2;
    if(!open){size_t c=lab_textdoc_cursor(p->doc),cl=lab_textdoc_line_of(p->doc,c);if(cl<p->fold_lines&&p->owner[cl]==(int)line)lab_textdoc_set_cursor(p->doc,lab_textdoc_line_end(p->doc,line),false);}   /* the caret leaves what folds */
    fold_structure(p);p->fold_gen++;
}
static bool line_visible(const LabTextPane *p,size_t line){return !(p->fold_valid&&line<p->fold_lines&&p->hidden[line]);}
/* After a move of the caret left or right: a caret that went into hidden details goes past them, in the direction it was going. */
static void skip_hidden(LabTextPane *p,int dir,bool extend){
    if(!p->fold_valid||p->fold_doc!=lab_textdoc_revision(p->doc))fold_structure(p);if(!p->fold_valid)return;   /* the lines hidden before the move (the move itself would open the block) */
    size_t c=lab_textdoc_cursor(p->doc),line=lab_textdoc_line_of(p->doc,c);
    if(line>=p->fold_lines||!p->hidden[line])return;
    if(dir>0){size_t l=line;while(l<p->fold_lines&&p->hidden[l])l++;lab_textdoc_set_cursor(p->doc,l<p->fold_lines?lab_textdoc_line_start(p->doc,l):lab_textdoc_length(p->doc),extend);}
    else{size_t l=line;while(l>0&&p->hidden[l])l--;lab_textdoc_set_cursor(p->doc,lab_textdoc_line_end(p->doc,l),extend);}
}
/* Enter at the end of a folded owner line: the new line goes after its hidden details, not between the owner and them. */
static bool enter_after_fold(LabTextPane *p){
    fold_structure(p);if(!p->fold_valid)return false;size_t lo,hi;lab_textdoc_selection(p->doc,&lo,&hi);if(lo!=hi)return false;
    size_t line=lab_textdoc_line_of(p->doc,lo);if(line>=p->fold_lines||lo!=lab_textdoc_line_end(p->doc,line)||!p->details[line]||open_owner(p,line))return false;
    size_t l=line+1;while(l+1<p->fold_lines&&p->hidden[l+1])l++;if(l>=p->fold_lines||!p->hidden[l])return false;
    const char *t=lab_textdoc_text(p->doc);size_t s=lab_textdoc_line_start(p->doc,line),ind=0;while(t[s+ind]==' '&&ind<62)ind++;
    char text[64]="\n";memset(text+1,' ',ind);text[ind+1]=0;   /* the indentation of the owner, not of its last detail */
    lab_textdoc_set_cursor(p->doc,lab_textdoc_line_end(p->doc,l),false);return lab_textdoc_insert(p->doc,text);
}

/* ---------- the grammar's colours ---------- */
static bool word_byte(unsigned char c){return c>=0x80||c=='_'||isalnum(c);}
static bool unit_like(const char *s,size_t n){
    static const char *units[]={"mm","cm","m","km","um","µm","nm","in","ft","N","kN","MN","lbf","Pa","kPa","MPa","GPa","bar","psi","K","°C","°F","degC","°","deg","rad","kg","g","lb","t",
        "s","ms","µs","us","ns","min","h","Hz","kHz","MHz","rpm","W","kW","MW","V","mV","kV","µV","A","mA","kA","µA","pA","nA","Ω","kΩ","MΩ","mΩ","GΩ","ohm","kohm","F","mF","µF","uF","nF","pF",
        "H","mH","µH","uH","nH","J","kJ","S","mS","µS","pS","nS","C","%","N·m","N.m","kN·m","MN·m","×"};
    for(size_t i=0;i<sizeof units/sizeof *units;i++)if(strlen(units[i])==n&&!memcmp(units[i],s,n))return true;
    for(size_t i=0;i<n;i++)if(s[i]=='/'||(i+1<n&&(unsigned char)s[i]==0xc2&&((unsigned char)s[i+1]==0xb7||(unsigned char)s[i+1]==0xb2||(unsigned char)s[i+1]==0xb3)))return true;   /* kg/m³, 1/K, N·m, m² */
    return false;
}
/* The spans of one line (offsets relative to it), contiguous and in order: the first word is a keyword (or the name of a parameter before '='), quoted strings are names, a
   number and the unit written after it are a quantity, a line that starts with '#' is a comment. */
static size_t tokenize(const char *s,size_t n,Span *out,size_t cap){
    size_t k=0,from=0,i=0;
#define EMIT(a,b,r) do{if((b)>(a)){if(k+1<cap)out[k++]=(Span){(a),(b),(unsigned char)(r)};else{out[k-1].end=(b);}}}while(0)
#define TOKEN(a,b,r) do{EMIT(from,(a),SPAN_TEXT);EMIT((a),(b),(r));from=(b);}while(0)
    if(!cap)return 0;
    while(i<n&&s[i]==' ')i++;
    if(i<n&&s[i]=='#'){TOKEN(i,n,SPAN_COMMENT);return k;}
    if(i<n&&isalpha((unsigned char)s[i])){
        size_t j=i;while(j<n&&(word_byte((unsigned char)s[j])||s[j]=='.'))j++;
        size_t q=j;while(q<n&&s[q]==' ')q++;
        if(q<n&&s[q]=='='&&!(q+1<n&&s[q+1]=='='))TOKEN(i,j,SPAN_NAME);
        else{
            /* keywords of several words (the phrases of every domain): the longest that starts the line, its words separated by single spaces */
            static const char *const many[]={"static study","modal study","nonlinear study","buckling study","transient study","linear pattern","radial pattern","line load","resultant force",
                "construction point","construction line","voltage source","current source","angle sensor","speed sensor","symbol of","body of","fixed joint","revolute joint","prismatic joint",
                "distance joint","spherical joint","torque actuator","force actuator","velocity actuator","servo actuator","simulation settings","circuit settings","thermal settings",
                "thermal properties","phase change","thermal node","ideal contact","heat source","fixed temperature","heat flux","steady thermal study","transient thermal study","thermal study",
                "vented tank","minor loss","flow study","velocity inlet","pressure outlet","not gate","and gate","or gate","delay gate","comparator gate","gpio input","gpio output"};
            size_t best=j;
            for(size_t k=0;k<sizeof many/sizeof *many;k++){size_t m=strlen(many[k]);if(m<=best-i||i+m>n||memcmp(s+i,many[k],m)||(i+m<n&&word_byte((unsigned char)s[i+m])))continue;best=i+m;}
            j=best;
            TOKEN(i,j,SPAN_KEYWORD);
        }
        i=j;
    }
    while(i<n){
        unsigned char c=(unsigned char)s[i];
        if(c=='"'){size_t j=i+1;while(j<n&&s[j]!='"'){if(s[j]=='\\'&&j+1<n)j++;j++;}if(j<n)j++;TOKEN(i,j,SPAN_NAME);i=j;continue;}
        bool after_word=i>0&&word_byte((unsigned char)s[i-1]);
        bool digit_next=i+1<n&&(isdigit((unsigned char)s[i+1])||(s[i+1]=='.'&&i+2<n&&isdigit((unsigned char)s[i+2])));
        if(!after_word&&(isdigit(c)||((c=='-'||c=='+'||c=='.'||c=='~')&&digit_next))){
            size_t j=i;if(s[j]=='~')j++;if(j<n&&(s[j]=='-'||s[j]=='+'))j++;
            while(j<n&&(isdigit((unsigned char)s[j])||s[j]=='.'))j++;
            if(j+1<n&&(s[j]=='e'||s[j]=='E')&&(isdigit((unsigned char)s[j+1])||((s[j+1]=='-'||s[j+1]=='+')&&j+2<n&&isdigit((unsigned char)s[j+2])))){j+=2;while(j<n&&isdigit((unsigned char)s[j]))j++;}
            size_t u=j;if(u<n&&s[u]==' ')u++;size_t e=u;while(e<n&&s[e]!=' '&&s[e]!=','&&s[e]!=')'&&s[e]!=';'&&s[e]!=':')e++;
            if(e>u&&unit_like(s+u,e-u))j=e;
            else if(j<n&&word_byte((unsigned char)s[j])){while(j<n&&word_byte((unsigned char)s[j]))j++;i=j;continue;}   /* glued to a word: not a number */
            TOKEN(i,j,SPAN_QUANTITY);i=j;continue;
        }
        i++;
    }
    EMIT(from,n,SPAN_TEXT);
#undef TOKEN
#undef EMIT
    return k;
}
static LabColor span_color(const LabTextPane *p,unsigned role,const LabDesign *d){
    if(p->styled){const LabTextPaneStyle *s=&p->style;switch(role){case SPAN_KEYWORD:return s->keyword;case SPAN_NAME:return s->name;case SPAN_QUANTITY:return s->quantity;case SPAN_COMMENT:return s->comment;default:return s->text;}}
    switch(role){case SPAN_KEYWORD:return d->plot[3];case SPAN_NAME:return d->plot[2];case SPAN_QUANTITY:return d->plot[4];case SPAN_COMMENT:return d->muted;default:return d->text;}}

/* ---------- layout ---------- */
static bool push_row(LabTextPane *p,Row r){
    if(p->row_count==p->row_capacity){size_t cap=p->row_capacity?p->row_capacity*2:256;Row *q=realloc(p->rows,cap*sizeof *q);if(!q)return false;p->rows=q;p->row_capacity=cap;}
    p->rows[p->row_count++]=r;return true;
}
static float mark_width(const LabTextPane *p,size_t n){char text[32];snprintf(text,sizeof text,"%zu more",n);return 12+lab_font_width_w(LAB_FONT_UI,text,p->caption,LAB_WEIGHT_MEDIUM);}
static void layout(LabTextPane *p){
    if(p->text_w<=0)return;
    fold_structure(p);
    uint64_t rev=lab_textdoc_revision(p->doc);
    if(p->laid&&p->layout_doc==rev&&p->layout_decor==p->decor&&p->layout_fold==p->fold_gen&&p->layout_w==p->text_w&&p->layout_size==p->size&&p->layout_caption==p->caption)return;
    p->row_count=0;const char *t=lab_textdoc_text(p->doc);size_t lines=lab_textdoc_lines(p->doc);float W=fmaxf(p->space*8,p->text_w);size_t di=0,ni=0;
    for(size_t line=0;line<lines;line++){
        size_t s=lab_textdoc_line_start(p->doc,line),e=lab_textdoc_line_end(p->doc,line),ind=0;while(s+ind<e&&t[s+ind]==' ')ind++;
        if(!line_visible(p,line))continue;   /* a detail of a folded block */
        float cont=fminf((float)(ind+4)*p->space,W*.5f),avail=W;size_t pos=s;bool first=true;
        do{
            float x=0;size_t at=pos,brk=0;
            while(at<e){uint32_t cp;size_t b=lab_utf8_decode(t+at,e-at,&cp);if(!b){b=1;cp=0xfffd;}float a=advance(cp,p->size);if(x+a>avail+.01f&&at>pos)break;x+=a;at+=b;if(cp==' '&&at<e)brk=at;}
            size_t end=at;float w=x;if(at<e&&brk>pos){end=brk;w=width_of(t+pos,end-pos,p->size);}
            if(!push_row(p,(Row){.line=line,.start=pos,.end=end,.indent=first?0:cont,.width=w,.note_x=-1,.mark_x=-1,.kind=ROW_TEXT,.first=first}))return;
            first=false;pos=end;avail=fmaxf(p->space*8,W-cont);
        }while(pos<e);
        p->rows[p->row_count-1].last=true;
        while(ni<p->note_count&&p->notes[ni].line<line)ni++;
        size_t text_row=p->row_count-1,first_note=ni;
        for(;ni<p->note_count&&p->notes[ni].line==line;ni++){
            Row *last=&p->rows[p->row_count-1];float used=last->indent+last->width,nw=note_width(p,&p->notes[ni]);
            if(last->kind==ROW_TEXT&&last->note_x<0&&used+12+nw<=W)last->note_x=used+12;
            else push_row(p,(Row){.line=line,.start=e,.end=e,.indent=fminf((float)ind*p->space,W*.5f),.note_x=-1,.mark_x=-1,.index=ni,.kind=ROW_NOTE});
        }
        if(p->fold_valid&&line<p->fold_lines&&p->details[line]&&!open_owner(p,line)){   /* "▸ N more" after the text (and its note) of a folded owner */
            Row *last=&p->rows[text_row];float mw=mark_width(p,p->details[line]),used=last->note_x>=0&&first_note<p->note_count?last->note_x+note_width(p,&p->notes[first_note]):last->indent+last->width;
            if(text_row==p->row_count-1&&used+12+mw<=W)last->mark_x=used+12;
            else push_row(p,(Row){.line=line,.start=e,.end=e,.indent=fminf((float)ind*p->space,W*.5f),.note_x=-1,.mark_x=fminf((float)ind*p->space,W*.5f),.index=line,.kind=ROW_MARK});
        }
        while(di<p->diag_count&&p->diag[di].line<line)di++;
        for(;di<p->diag_count&&(p->diag[di].line==line||(line+1==lines&&p->diag[di].line>line));di++){
            /* the message wraps at spaces, at most four rows, the last one ellipsized when it is longer */
            float in=fminf((float)ind*p->space,W*.5f),room=fmaxf(40,W-in-24);const char *m=p->diag[di].message;size_t n=strlen(m),at=0;
            for(unsigned part=0;part<4&&(at<n||!part);part++){
                size_t fit=lab_font_fit_w(LAB_FONT_UI,m+at,p->caption,room,LAB_WEIGHT_MEDIUM),end=at+fit;
                if(end<n&&part<3){size_t b=end;while(b>at&&m[b]!=' ')b--;if(b>at)end=b;else if(!fit)end=at+1;}
                else end=n;
                push_row(p,(Row){.line=line,.start=e,.end=e,.indent=in,.note_x=-1,.mark_x=-1,.index=di,.ms=at,.me=end,.kind=ROW_DIAG,.first=!part});
                at=end;while(at<n&&m[at]==' ')at++;
            }
        }
    }
    p->laid=true;p->layout_doc=rev;p->layout_decor=p->decor;p->layout_fold=p->fold_gen;p->layout_w=p->text_w;p->layout_size=p->size;p->layout_caption=p->caption;
}
size_t lab_textpane_rows(const LabTextPane *p){return p->row_count;}
/* The text row that shows an offset: the last row starting at or before it (an offset on a wrap shows at the start of the next row). */
static size_t row_of_offset(const LabTextPane *p,size_t off){
    if(!p->row_count)return 0;
    size_t lo=0,hi=p->row_count;while(hi-lo>1){size_t mid=(lo+hi)/2;if(p->rows[mid].start<=off)lo=mid;else hi=mid;}
    while(lo&&p->rows[lo].kind!=ROW_TEXT)lo--;
    return lo;
}
static float x_in_row(const LabTextPane *p,const Row *w,size_t off){
    const char *t=lab_textdoc_text(p->doc);if(off<w->start)off=w->start;if(off>w->end)off=w->end;
    return w->indent+width_of(t+w->start,off-w->start,p->size);
}
static size_t offset_in_row(const LabTextPane *p,const Row *w,float x){
    const char *t=lab_textdoc_text(p->doc);float acc=w->indent;if(x<=acc)return w->start;
    for(size_t at=w->start;at<w->end;){uint32_t cp;size_t b=lab_utf8_decode(t+at,w->end-at,&cp);if(!b){b=1;cp=0xfffd;}float a=advance(cp,p->size);if(x<acc+a*.5f)return at;acc+=a;at+=b;}
    return w->end;
}
size_t lab_textpane_offset_at(const LabTextPane *p,float x,float y){
    if(!p->row_count)return lab_textdoc_length(p->doc);
    float ly=y-(p->rect.y+p->pad_top)+p->scroll;long ri=(long)floorf(ly/p->lh);
    if(ri<0)return p->rows[0].start;
    if((size_t)ri>=p->row_count)return lab_textdoc_length(p->doc);
    while(ri>0&&p->rows[ri].kind!=ROW_TEXT)ri--;
    const Row *w=&p->rows[ri];
    if(!w->last&&(size_t)ri+1<p->row_count&&x>=p->text_x+w->indent+w->width){size_t e=w->end;const char *t=lab_textdoc_text(p->doc);if(e>w->start){e--;while(e>w->start&&((unsigned char)t[e]&0xc0)==0x80)e--;}return e;}   /* past the end of a wrapped row: before its last character, on that row */
    return offset_in_row(p,w,x-p->text_x);
}
bool lab_textpane_caret_rect(const LabTextPane *p,LabRect *r){
    if(!p->row_count)return false;size_t c=lab_textdoc_cursor(p->doc),ri=row_of_offset(p,c);const Row *w=&p->rows[ri];
    *r=(LabRect){p->text_x+x_in_row(p,w,c),p->rect.y+p->pad_top+ri*p->lh-p->scroll,1.5f,p->lh};return true;
}

/* ---------- keyboard ---------- */
static void vertical(LabTextPane *p,int dir,size_t steps,bool extend){
    layout(p);size_t c=lab_textdoc_cursor(p->doc);
    if(!p->row_count){size_t line=lab_textdoc_line_of(p->doc,c),col=c-lab_textdoc_line_start(p->doc,line),lines=lab_textdoc_lines(p->doc);
        size_t target=dir<0?(line>=steps?line-steps:0):(line+steps<lines?line+steps:lines-1);size_t s=lab_textdoc_line_start(p->doc,target),e=lab_textdoc_line_end(p->doc,target);
        lab_textdoc_set_cursor(p->doc,s+col<e?s+col:e,extend);return;}
    size_t ri=row_of_offset(p,c);if(!p->goal){p->goal_x=x_in_row(p,&p->rows[ri],c);p->goal=true;}
    size_t rj=ri;
    for(size_t k=0;k<steps;k++){
        size_t n=rj;bool moved=false;
        while(dir<0?n>0:n+1<p->row_count){n=dir<0?n-1:n+1;if(p->rows[n].kind==ROW_TEXT){moved=true;break;}}
        if(!moved){if(k==0){lab_textdoc_set_cursor(p->doc,dir<0?0:lab_textdoc_length(p->doc),extend);return;}break;}
        rj=n;
    }
    lab_textdoc_set_cursor(p->doc,offset_in_row(p,&p->rows[rj],p->goal_x),extend);
}
bool lab_textpane_paste(LabTextPane *p,const LabUi *u,const char *text){
    if(u->focus!=p->id||!text||p->readonly)return false;
    if(!lab_textdoc_insert(p->doc,text))return false;
    clear_changed(p);p->reveal=true;p->goal=false;return true;
}
bool lab_textpane_event(LabTextPane *p,LabUi *u,const LabEvent *e,LabTextPaneResult *res){
    if(res)*res=(LabTextPaneResult){0};p->has_keyboard=u->focus==p->id;
    if(e->kind==LAB_EVENT_DOWN){p->press_shift=e->shift;return false;}
    if(e->kind==LAB_EVENT_SCROLL){
        if(!lab_contains(p->rect,e->x,e->y)||u->consumed||lab_ui_block_layer(u,e->x,e->y))return false;
        p->scroll=fmaxf(0,p->scroll-e->scroll*30);return true;
    }
    if(u->focus!=p->id)return false;
    LabTextDoc *d=p->doc;uint64_t before=lab_textdoc_revision(d);bool keep_goal=false;
    u->edit[0]=0;u->cursor=u->anchor=0;u->select_all=false;   /* the generic field editor of LabUi saw the event too: it edits nothing here */
    if(p->readonly){   /* a proposal on show: it can be read, moved through and copied, not edited */
        if(e->kind==LAB_EVENT_TEXT)return true;
        if(e->kind==LAB_EVENT_KEY){int key=e->key;LabAction act=e->action;
            bool edits=act==LAB_ACTION_UNDO||act==LAB_ACTION_REDO||act==LAB_ACTION_PASTE||(e->ctrl&&(key=='Z'||key=='Y'||key=='X'||key=='V'))||key==LAB_KEY_BACKSPACE||key==LAB_KEY_DELETE||key==LAB_KEY_ENTER||key==LAB_KEY_TAB;
            if(edits)return true;}
    }
    if(e->kind==LAB_EVENT_TEXT){
        if(e->character<32||e->character==127||e->ctrl)return true;
        char s[5]={0};if(lab_utf8_encode(e->character,s))lab_textdoc_insert(d,s);
    }else if(e->kind==LAB_EVENT_KEY){
        LabAction act=e->action;int key=e->key;bool shift=e->shift;
        if(act==LAB_ACTION_SAVE)return false;
        if(e->ctrl&&e->alt&&(key=='['||key==']')){size_t line=lab_textdoc_line_of(d,lab_textdoc_cursor(d));fold_structure(p);   /* Cmd-Alt-[ folds, Cmd-Alt-] opens the block of the caret */
            if(p->fold_valid&&line<p->fold_lines&&!p->details[line]&&p->owner[line]>=0)line=(size_t)p->owner[line];lab_textpane_set_fold(p,line,key==']');p->reveal=true;return true;}
        if(act==LAB_ACTION_SELECT_ALL||(e->ctrl&&key=='A'))lab_textdoc_select_all(d);
        else if(act==LAB_ACTION_UNDO||(e->ctrl&&!shift&&key=='Z'))lab_textdoc_undo(d);
        else if(act==LAB_ACTION_REDO||(e->ctrl&&shift&&key=='Z')||(e->ctrl&&key=='Y'))lab_textdoc_redo(d);
        else if(act==LAB_ACTION_COPY||(e->ctrl&&key=='C')){if(res)res->clipboard=lab_textdoc_copy(d);return true;}
        else if(e->ctrl&&key=='X'){size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);if(lo!=hi){if(res)res->clipboard=lab_textdoc_copy(d);lab_textdoc_delete(d,false);}}
        else if(act==LAB_ACTION_PASTE||(e->ctrl&&key=='V'))return true;   /* the text arrives with the clipboard event (lab_textpane_paste) */
        else switch(key){
        case LAB_KEY_LEFT:lab_textdoc_move(d,e->ctrl?LAB_MOVE_LINE_START:e->alt?LAB_MOVE_WORD_LEFT:LAB_MOVE_LEFT,shift);skip_hidden(p,-1,shift);break;
        case LAB_KEY_RIGHT:lab_textdoc_move(d,e->ctrl?LAB_MOVE_LINE_END:e->alt?LAB_MOVE_WORD_RIGHT:LAB_MOVE_RIGHT,shift);skip_hidden(p,1,shift);break;
        case LAB_KEY_UP:if(e->ctrl)lab_textdoc_move(d,LAB_MOVE_DOC_START,shift);else{vertical(p,-1,1,shift);keep_goal=true;}break;
        case LAB_KEY_DOWN:if(e->ctrl)lab_textdoc_move(d,LAB_MOVE_DOC_END,shift);else{vertical(p,1,1,shift);keep_goal=true;}break;
        case LAB_KEY_HOME:lab_textdoc_move(d,e->ctrl?LAB_MOVE_DOC_START:LAB_MOVE_LINE_START,shift);break;
        case LAB_KEY_END:lab_textdoc_move(d,e->ctrl?LAB_MOVE_DOC_END:LAB_MOVE_LINE_END,shift);break;
        case LAB_KEY_PAGE_UP:case LAB_KEY_PAGE_DOWN:{size_t page=p->lh>0?(size_t)fmaxf(1,floorf(p->rect.h/p->lh)-2):10;vertical(p,key==LAB_KEY_PAGE_UP?-1:1,page,shift);
            p->scroll=fmaxf(0,p->scroll+(key==LAB_KEY_PAGE_UP?-1.f:1.f)*page*p->lh);keep_goal=true;break;}
        case LAB_KEY_BACKSPACE:if(e->ctrl){size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);if(lo==hi){size_t s=lab_textdoc_line_start(d,lab_textdoc_line_of(d,lo));if(s<lo){lab_textdoc_select(d,s,lo);}}lab_textdoc_backspace(d,false);}
            else lab_textdoc_backspace(d,e->alt);break;
        case LAB_KEY_DELETE:lab_textdoc_delete(d,e->alt);break;
        case LAB_KEY_ENTER:if(!enter_after_fold(p))lab_textdoc_newline(d);if(res)res->enter=true;break;
        case LAB_KEY_TAB:lab_textdoc_indent(d,shift);break;
        case LAB_KEY_ESCAPE:return true;
        default:if(e->ctrl)return false;break;   /* the window's own shortcuts (Find, console, open) */
        }
    }else return false;
    if(!keep_goal)p->goal=false;
    p->reveal=true;
    if(lab_textdoc_revision(d)!=before){clear_changed(p);if(res)res->edited=true;}
    return true;
}

/* ---------- drawing ---------- */
static LabColor with_alpha(LabColor c,float a){c.a*=a;return c;}
static LabColor mix(LabColor a,LabColor b,float t){return (LabColor){a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t,a.a+(b.a-a.a)*t};}
/* A keyword in semibold, glyph by glyph at the advances of the regular face, so that the columns, the caret and the selection stay where the regular face puts them. */
static void draw_bold(LabCanvas *c,float x,float y,const char *s,size_t n,LabColor color,float size){
    for(size_t i=0;i<n;){uint32_t cp;size_t b=lab_utf8_decode(s+i,n-i,&cp);if(!b){b=1;cp=0xfffd;}char one[5]={0};if(cp!=' '&&lab_utf8_encode(cp,one))lab_text_weight(c,x,y,one,color,size,LAB_FONT_MONO,LAB_WEIGHT_SEMIBOLD);x+=advance(cp,size);i+=b;}
}
static void draw_bytes(LabCanvas *c,float x,float y,const char *s,size_t n,LabColor color,float size){
    char buf[512];
    while(n){size_t k=n<sizeof buf-1?n:sizeof buf-1;if(k<n)while(k&&((unsigned char)s[k]&0xc0)==0x80)k--;if(!k)k=n<sizeof buf-1?n:sizeof buf-1;
        memcpy(buf,s,k);buf[k]=0;bool blank=true;for(size_t i=0;i<k;i++)if(buf[i]!=' '){blank=false;break;}
        if(!blank)lab_text_size(c,x,y,buf,color,size,LAB_FONT_MONO);
        x+=width_of(s,k,size);s+=k;n-=k;}
}
static void squiggle(LabCanvas *c,float x0,float x1,float y,LabColor color){
    if(x1<x0+4)x1=x0+4;
    for(float x=x0;x<x1;x+=3){float x2=fminf(x1,x+3);int k=(int)((x-x0)/3);lab_line_2d(c,x,y+(k&1?1.5f:0),x2,y+(k&1?0:1.5f),1.2f,color);}
}
static void draw_note(LabTextPane *p,LabCanvas *c,const LabTextNote *n,float x,float y,float room){
    const LabDesign *d=lab_design();LabColor color=n->role==LAB_ROLE_SUCCESS?d->success:n->role==LAB_ROLE_ERROR?d->error:n->role==LAB_ROLE_WARNING?d->warning:n->role==LAB_ROLE_ACCENT?d->accent:d->muted;
    if(p->styled){const LabTextPaneStyle *s=&p->style;color=n->role==LAB_ROLE_SUCCESS?s->success:n->role==LAB_ROLE_ERROR?s->error:n->role==LAB_ROLE_WARNING?s->warning:n->role==LAB_ROLE_ACCENT||n->role==LAB_ROLE_INFO?s->accent:s->muted;}
    float ty=y+(p->lh-p->caption)*.5f-1;
    if(n->icon){lab_icon(c,n->icon,(LabRect){x,y+(p->lh-NOTE_ICON)*.5f,NOTE_ICON,NOTE_ICON},color);x+=NOTE_ICON_ROOM;room-=NOTE_ICON_ROOM;}
    const char *g=strstr(n->text,RUN_GLYPH);
    if(g&&words_width(p,n->text)<=room){   /* "out of date: press ▶": the words, then the run icon in their colour */
        char before[sizeof n->text];snprintf(before,sizeof before,"%.*s",(int)(g-n->text),n->text);float s=inline_icon(p),bw=lab_font_width_w(LAB_FONT_UI,before,p->caption,LAB_WEIGHT_MEDIUM);
        lab_text_weight(c,x,ty,before,color,p->caption,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);lab_icon(c,LAB_ICON_PLAY,(LabRect){x+bw,y+(p->lh-s)*.5f,s,s},color);
        if(g[sizeof RUN_GLYPH-1])lab_text_weight(c,x+bw+s+1,ty,g+sizeof RUN_GLYPH-1,color,p->caption,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);
    }else lab_text_fit_w(c,(LabRect){x,ty,fmaxf(0,room),p->caption+4},n->text,color,p->caption,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);   /* a note on a row of its own is ellipsized when even that row is too narrow */
}
/* "▸ 3 more": the details a folded owner hides, quiet, a little stronger under the pointer */
static void draw_mark(LabTextPane *p,LabCanvas *c,const Row *w,float y,const LabUi *u){
    const LabDesign *d=lab_design();size_t n=w->line<p->fold_lines?p->details[w->line]:0;if(!n)return;char text[32];snprintf(text,sizeof text,"%zu more",n);
    float x=p->text_x+w->mark_x,mw=mark_width(p,n);bool hot=u->mouse_x>=x-4&&u->mouse_x<=x+mw+4&&u->mouse_y>=y&&u->mouse_y<y+p->lh;
    LabColor color=p->styled?p->style.fold:d->muted;if(hot)color=p->styled?p->style.accent:d->accent;
    fold_mark(c,x,y,p->lh,color,false);lab_text_fit_w(c,(LabRect){x+12,y+(p->lh-p->caption)*.5f-1,mw-12+2,p->caption+4},text,color,p->caption,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);
}
static void draw_text_row(LabTextPane *p,LabCanvas *c,const Row *w,float y){
    const LabDesign *d=lab_design();const char *t=lab_textdoc_text(p->doc);
    size_t ls=lab_textdoc_line_start(p->doc,w->line),le=lab_textdoc_line_end(p->doc,w->line);
    Span spans[SPAN_MAX];size_t n;
    if(p->syntax==LAB_TEXTPANE_READABLE)n=tokenize(t+ls,le-ls,spans,SPAN_MAX);else{spans[0]=(Span){0,le-ls,SPAN_TEXT};n=1;}
    float x=p->text_x+w->indent,ty=y+(p->lh-p->size)*.5f-1;
    for(size_t k=0;k<n;k++){
        size_t a=ls+spans[k].start,b=ls+spans[k].end;if(a<w->start)a=w->start;if(b>w->end)b=w->end;if(a>=b)continue;
        if(spans[k].role==SPAN_KEYWORD&&p->styled&&p->style.bold_keywords)draw_bold(c,x,ty,t+a,b-a,span_color(p,spans[k].role,d),p->size);
        else draw_bytes(c,x,ty,t+a,b-a,span_color(p,spans[k].role,d),p->size);
        x+=width_of(t+a,b-a,p->size);
    }
}
/* The fold control under a point: the marker of a folded owner, or the chevron in the gutter of any owner. */
static bool fold_hit(const LabTextPane *p,float x,float y,size_t *line){
    if(!p->row_count||!p->fold_valid)return false;float ly=y-(p->rect.y+p->pad_top)+p->scroll;long ri=(long)floorf(ly/p->lh);if(ri<0||(size_t)ri>=p->row_count)return false;
    const Row *w=&p->rows[ri];
    if(w->mark_x>=0){float x0=p->text_x+w->mark_x;if(x>=x0-4&&x<=x0+mark_width(p,w->line<p->fold_lines?p->details[w->line]:0)+4){*line=w->line;return true;}}
    if(w->kind==ROW_TEXT&&w->first&&w->line<p->fold_lines&&p->details[w->line]&&x>=p->rect.x+p->gutter-15&&x<p->text_x-1){*line=w->line;return true;}
    return false;
}
/* The action note under a point (a link at the end of a line or on a row of its own) and its box. */
static bool note_box(const LabTextPane *p,size_t i,size_t *line,LabRect *box){
    const Row *w=&p->rows[i];float y=p->rect.y+p->pad_top+i*p->lh-p->scroll;
    if(w->kind==ROW_TEXT&&w->last&&w->note_x>=0){for(size_t k=0;k<p->note_count;k++)if(p->notes[k].line==w->line){if(!p->notes[k].action)return false;*line=w->line;*box=(LabRect){p->text_x+w->note_x-2,y,note_width(p,&p->notes[k])+4,p->lh};return true;}return false;}
    if(w->kind==ROW_NOTE&&w->index<p->note_count&&p->notes[w->index].action){*line=w->line;*box=(LabRect){p->text_x+w->indent-2,y,note_width(p,&p->notes[w->index])+4,p->lh};return true;}
    return false;
}
static bool note_hit(const LabTextPane *p,float x,float y,size_t *line){
    if(!p->row_count)return false;float ly=y-(p->rect.y+p->pad_top)+p->scroll;long ri=(long)floorf(ly/p->lh);if(ri<0||(size_t)ri>=p->row_count)return false;
    LabRect box;return note_box(p,(size_t)ri,line,&box)&&lab_contains(box,x,y);
}
bool lab_textpane_take_action(LabTextPane *p,size_t *line){if(!p||!p->action_pressed)return false;p->action_pressed=false;if(line)*line=p->action_line;return true;}
bool lab_textpane_note(const LabTextPane *p,size_t line,LabTextNote *out){for(size_t i=0;i<p->note_count;i++)if(p->notes[i].line==line){if(out)*out=p->notes[i];return true;}return false;}
bool lab_textpane_note_rect(const LabTextPane *p,size_t line,LabRect *rect){for(size_t i=0;i<p->row_count;i++){size_t l;if(p->rows[i].line==line&&note_box(p,i,&l,rect))return true;}return false;}
bool lab_textpane_fold_marker(const LabTextPane *p,size_t line,LabRect *rect){
    for(size_t i=0;i<p->row_count;i++){const Row *w=&p->rows[i];if(w->line!=line||w->mark_x<0)continue;
        *rect=(LabRect){p->text_x+w->mark_x,p->rect.y+p->pad_top+i*p->lh-p->scroll,mark_width(p,line<p->fold_lines?p->details[line]:0),p->lh};return true;}
    return false;
}
void lab_textpane_show_line(LabTextPane *p,size_t line,double now){
    (void)now;size_t lines=lab_textdoc_lines(p->doc);if(line>=lines)return;
    lab_textdoc_set_cursor(p->doc,lab_textdoc_line_start(p->doc,line),false);fold_structure(p);
    /* the caret at the start of its first visible text, the line in view */
    const char *t=lab_textdoc_text(p->doc);size_t s=lab_textdoc_line_start(p->doc,line),e=lab_textdoc_line_end(p->doc,line);while(s<e&&t[s]==' ')s++;lab_textdoc_set_cursor(p->doc,s,false);
    p->reveal=true;p->goal=false;
}
static void fold_mark(LabCanvas *c,float x,float y,float h,LabColor color,bool open){   /* the chevron of the icon set: › folded, ⌄ open (11 points, in the 12 before the words) */
    lab_icon(c,open?LAB_ICON_DOWN:LAB_ICON_CHEVRON,(LabRect){x-1,y+(h-11)*.5f,11,11},color);
}
void lab_textpane_draw(LabTextPane *p,LabUi *u,LabCanvas *c,LabRect r,double now){
    const LabDesign *d=lab_design();LabTextDoc *doc=p->doc;const LabTextPaneStyle *st=p->styled?&p->style:NULL;
    p->rect=r;p->author_boxes=0;p->size=st&&st->size>0?st->size:d->t_mono;p->lh=st&&st->line_height>0?st->line_height:roundf(p->size*1.7f);p->caption=st&&st->note_size>0?st->note_size:d->t_caption;p->space=advance(' ',p->size);
    p->pad_top=st&&st->pad_top>0?st->pad_top:PAD_TOP_DEFAULT;p->has_keyboard=u->focus==p->id;
    size_t lines=lab_textdoc_lines(doc);unsigned digits=2;for(size_t v=lines;v>=100;v/=10)digits++;
    float number_size=st?p->size:d->t_caption;
    p->gutter=st&&st->gutter>0?fmaxf(st->gutter,roundf(16+digits*advance('0',number_size)+16)):roundf(14+digits*advance('0',d->t_caption)+18);p->text_x=r.x+p->gutter;p->text_w=fmaxf(0,r.w-p->gutter-18);
    if(st&&st->background.a>0)lab_rect(c,r,st->background);
    layout(p);
    float scale=c->scale>0?c->scale:1,content=p->pad_top+p->row_count*p->lh+PAD_BOTTOM,max_scroll=fmaxf(0,content-r.h);
    lab_ui_register(u,c,p->id,r,p->label);
    /* the pointer: the press of this frame when it began here, then the drag; a press on a fold marker or on the chevron of an owner opens or closes it */
    size_t fold_line;bool pressed=lab_ui_press(u,c,r);
    size_t note_line;
    if(pressed&&note_hit(p,u->click_x,u->click_y,&note_line)){u->claimed=true;p->action_pressed=true;p->action_line=note_line;}   /* a link: the caret stays */
    else if(pressed&&fold_hit(p,u->click_x,u->click_y,&fold_line)){u->claimed=true;lab_textpane_focus(p,u);lab_textpane_set_fold(p,fold_line,lab_textpane_folded(p,fold_line));layout(p);content=p->pad_top+p->row_count*p->lh+PAD_BOTTOM;max_scroll=fmaxf(0,content-r.h);}
    else if(pressed){
        u->claimed=true;lab_textpane_focus(p,u);
        size_t at=lab_textpane_offset_at(p,u->click_x,u->click_y);
        bool again=now-p->last_press<.45&&fabsf(u->click_x-p->press_x)<5&&fabsf(u->click_y-p->press_y)<5;
        p->clicks=again?p->clicks%3+1:1;p->last_press=now;p->press_x=u->click_x;p->press_y=u->click_y;
        if(p->clicks==2){lab_textdoc_word_at(doc,at,&p->drag_lo,&p->drag_hi);lab_textdoc_select(doc,p->drag_lo,p->drag_hi);}
        else if(p->clicks==3){size_t line=lab_textdoc_line_of(doc,at);p->drag_lo=lab_textdoc_line_start(doc,line);p->drag_hi=line+1<lines?lab_textdoc_line_start(doc,line+1):lab_textdoc_length(doc);lab_textdoc_select(doc,p->drag_lo,p->drag_hi);}
        else lab_textdoc_set_cursor(doc,at,p->press_shift);
        p->dragging=true;p->goal=false;
    }
    if(p->dragging){
        if(!u->down)p->dragging=false;
        else{float my=u->mouse_y;if(my<r.y)p->scroll-=fminf(p->lh,(r.y-my)*.5f);else if(my>r.y+r.h)p->scroll+=fminf(p->lh,(my-r.y-r.h)*.5f);
            p->scroll=fmaxf(0,fminf(max_scroll,p->scroll));
            size_t at=lab_textpane_offset_at(p,u->mouse_x,fmaxf(r.y+1,fminf(r.y+r.h-1,my)));
            if(p->clicks==1)lab_textdoc_set_cursor(doc,at,true);
            else{size_t lo,hi;if(p->clicks==2)lab_textdoc_word_at(doc,at,&lo,&hi);else{size_t line=lab_textdoc_line_of(doc,at);lo=lab_textdoc_line_start(doc,line);hi=line+1<lines?lab_textdoc_line_start(doc,line+1):lab_textdoc_length(doc);}
                if(lo<p->drag_lo)lab_textdoc_select(doc,p->drag_hi,lo);else lab_textdoc_select(doc,p->drag_lo,hi>p->drag_hi?hi:p->drag_hi);}}
    }
    bool focused=u->focus==p->id;
    if(p->reveal&&p->row_count){size_t ri=row_of_offset(p,lab_textdoc_cursor(doc));float top=p->pad_top+ri*p->lh,bottom=top+p->lh;
        if(top-p->lh<p->scroll)p->scroll=top-p->lh;if(bottom+p->lh>p->scroll+r.h)p->scroll=bottom+p->lh-r.h;p->reveal=false;}
    p->scroll=roundf(fmaxf(0,fminf(max_scroll,p->scroll))*scale)/scale;
    /* the rows */
    LabRect old=c->clip;c->clip=intersect(old,r);
    size_t lo,hi;lab_textdoc_selection(doc,&lo,&hi);size_t caret=lab_textdoc_cursor(doc),caret_row=row_of_offset(p,caret),caret_line=lab_textdoc_line_of(doc,caret);
    float y0=r.y+p->pad_top-p->scroll;size_t first=p->scroll>p->pad_top?(size_t)floorf((p->scroll-p->pad_top)/p->lh):0;
    bool blink=fmod(now,1.0)<.6;
    for(size_t i=first;i<p->row_count;i++){
        const Row *w=&p->rows[i];float y=y0+i*p->lh;if(y>=r.y+r.h)break;if(y+p->lh<=r.y)continue;
        if(y+p->lh>(float)c->height+.5f)break;   /* a pane that reaches the bottom of the window: a row that would leave it is not drawn half */
        bool partial=y<r.y-.01f||y+p->lh>r.y+r.h+.01f;if(partial&&c->log)c->log->suppress++;
        double since=w->line<p->changed_capacity?p->changed[w->line]:0;
        unsigned diff=w->line<p->diff_count?p->diff_kind[w->line]:0;
        if(diff==LAB_DIFF_ADDED||diff==LAB_DIFF_REMOVED){LabColor ink=diff==LAB_DIFF_ADDED?(st?st->success:d->success):(st?st->error:d->error);LabColor bg=st?st->background:d->surface;
            lab_rect(c,(LabRect){r.x,y,r.w,p->lh},mix(bg,ink,d->dark?.22f:.11f));if(w->kind==ROW_TEXT&&w->first)lab_rect(c,(LabRect){r.x,y,2,p->lh},ink);}   /* an agent's proposal: added green, removed red */
        if(p->highlight>=0&&(size_t)p->highlight==w->line&&w->kind==ROW_TEXT)lab_rect(c,(LabRect){r.x,y,r.w,p->lh},st?st->selection:d->hover);   /* the object selected in the scene */
        bool authored=false;
        if(since>0){double age=now-since;float a=age<GLOW_HOLD?1.f:age<GLOW_HOLD+GLOW_FADE?(float)(1-(age-GLOW_HOLD)/GLOW_FADE):0.f;
            if(a>0)lab_rect(c,(LabRect){r.x,y,r.w,p->lh},with_alpha(d->info_bg,a*(st?.6f:1)));
            if(age<MARK_SECONDS&&w->kind==ROW_TEXT){unsigned who=p->author&&w->line<p->changed_capacity?p->author[w->line]:0;
                LabRect mark={r.x+3,y+4,3,p->lh-8};lab_rect(c,mark,st?st->accent:d->accent);lab_ui_tooltip(u,(LabRect){r.x,y,p->gutter,p->lh},who?p->tip[who-1]:"Changed elsewhere");
                /* who: on the first row of each run of lines changed by the same author, in place of the line number */
                bool run_start=who&&w->first&&(w->line==0||w->line-1>=p->changed_capacity||p->author[w->line-1]!=who||!(p->changed[w->line-1]>0)||now-p->changed[w->line-1]>=MARK_SECONDS);
                if(run_start){float size=13,right=r.x+p->gutter-6,left=r.x+8;   /* the smallest size the canvas draws; a longer word is shortened, the tooltip has it whole */LabColor ink=st?st->accent:d->accent;const char *word=p->who[who-1];   /* the number's place and the room before it */
                    float ww=fminf(right-left,lab_font_width_w(LAB_FONT_UI,word,size,LAB_WEIGHT_SEMIBOLD)+1);float numr=r.x+p->gutter-16;if(right-ww>numr-ww)right=fmaxf(numr,left+ww);LabRect box={right-ww,y+(p->lh-size)*.5f-1,ww,size+4};
                    lab_text_fit_w(c,box,word,ink,size,LAB_FONT_UI,LAB_WEIGHT_SEMIBOLD);authored=true;
                    if(p->author_boxes<8){p->author_box[p->author_boxes]=(LabRect){r.x,y,p->gutter,p->lh};p->author_line[p->author_boxes++]=w->line;}}}}
        if(w->kind==ROW_TEXT){
            size_t a=lo>w->start?lo:w->start,b=hi<w->end?hi:w->end;bool newline=w->last&&hi>w->end&&lo<=w->end&&w->end<lab_textdoc_length(doc);
            if(lo!=hi&&(a<b||newline)&&a<=b){float xa=p->text_x+x_in_row(p,w,a),xb=p->text_x+x_in_row(p,w,b)+(newline?p->space*.6f:0);lab_rect(c,(LabRect){xa,y+1,xb-xa,p->lh-2},focused?(st?st->selection:d->selection):d->hover);}   /* a selection the keyboard has left stays, paler */
            if(w->first){char num[24];unsigned shown=w->line<p->diff_count?p->diff_number[w->line]:(unsigned)(w->line+1);if(shown)snprintf(num,sizeof num,"%u",shown);else num[0]=0;float nw=width_of(num,strlen(num),number_size);
                float ny=y+(p->lh-p->size)*.5f-1+lab_font_ascent(LAB_FONT_MONO,p->size)-lab_font_ascent(LAB_FONT_MONO,number_size);
                LabColor current=st?st->number_current:d->text,plain=st?st->number:d->disabled;
                if(!authored&&num[0])lab_text_size(c,r.x+p->gutter-16-nw,ny,num,focused&&w->line==caret_line?current:plain,number_size,LAB_FONT_MONO);
                if(diff==LAB_DIFF_ADDED||diff==LAB_DIFF_REMOVED){const char *sign=diff==LAB_DIFF_ADDED?"+":"\xE2\x88\x92";lab_text_size(c,r.x+8,ny,sign,diff==LAB_DIFF_ADDED?(st?st->success:d->success):(st?st->error:d->error),number_size,LAB_FONT_MONO);}
                if(p->fold_valid&&w->line<p->fold_lines&&p->details[w->line]){bool open=open_owner(p,w->line);LabColor fc=st?st->fold:d->muted;   /* the chevron of an owner, under the pointer only */
                    if(u->mouse_x<p->text_x+40&&u->mouse_x>=r.x&&u->mouse_y>=y&&u->mouse_y<y+p->lh)fold_mark(c,r.x+p->gutter-13,y,p->lh,fc,open);}}
            draw_text_row(p,c,w,y);
            for(size_t k=0;k<p->diag_count;k++){const LabTextDiagnostic *g=&p->diag[k];if(g->line!=w->line)continue;
                size_t ls=lab_textdoc_line_start(doc,w->line),le=lab_textdoc_line_end(doc,w->line),at=ls+g->column;if(at>le)at=le;
                size_t end=g->length?at+g->length:at;const char *t=lab_textdoc_text(doc);
                if(!g->length){while(end<le&&t[end]!=' ')end++;if(end==at&&at<le)end=at+1;
                    bool number=end>at&&((t[at]>='0'&&t[at]<='9')||t[at]=='-'||t[at]=='.');if(number&&end+1<le&&t[end]==' '&&t[end+1]!=' '&&t[end+1]!='"'){end++;while(end<le&&t[end]!=' '&&t[end]!=','&&t[end]!=')')end++;}}   /* a number and its unit */
                if(end>le)end=le;
                size_t sa=at>w->start?at:w->start,sb=end<w->end?end:w->end;
                if(sa<sb||(at==le&&w->last&&sa==sb&&sa==at)){float xa=p->text_x+x_in_row(p,w,sa),xb=sa<sb?p->text_x+x_in_row(p,w,sb):xa+p->space;squiggle(c,xa,xb,y+p->lh-5,d->error);}}
            if(w->last&&w->note_x>=0)for(size_t k=0;k<p->note_count;k++)if(p->notes[k].line==w->line){draw_note(p,c,&p->notes[k],p->text_x+w->note_x,y,p->text_w-w->note_x+1);break;}
            if(w->mark_x>=0)draw_mark(p,c,w,y,u);
            if(focused&&i==caret_row&&(blink||p->dragging)){float x=p->text_x+x_in_row(p,w,caret);lab_rect(c,(LabRect){roundf(x*scale)/scale,y+3,fmaxf(1.5f,2/scale),p->lh-6},d->accent);}
        }else if(w->kind==ROW_NOTE)draw_note(p,c,&p->notes[w->index],p->text_x+w->indent,y,p->text_w-w->indent);
        else if(w->kind==ROW_MARK)draw_mark(p,c,w,y,u);
        else{
            const LabTextDiagnostic *g=&p->diag[w->index];float x=p->text_x+w->indent,right=p->text_x+p->text_w;
            bool more=i+1<p->row_count&&p->rows[i+1].kind==ROW_DIAG&&p->rows[i+1].index==w->index;LabRect band={x-6,w->first?y+2:y,fmaxf(0,right-x+6),p->lh-(w->first?2:0)-(more?0:2)};
            lab_round_rect(c,band,w->first&&!more?5:2,d->error_bg);if(w->first)lab_icon(c,LAB_ICON_WARNING,(LabRect){x,y+(p->lh-12)*.5f,12,12},d->error);
            char part[200];snprintf(part,sizeof part,"%.*s",(int)(w->me-w->ms<199?w->me-w->ms:199),g->message+w->ms);
            lab_text_fit_w(c,(LabRect){x+18,y+(p->lh-p->caption)*.5f-1,fmaxf(0,right-x-24),p->caption+4},part,d->error,p->caption,LAB_FONT_UI,LAB_WEIGHT_MEDIUM);
            lab_ui_tooltip(u,band,g->message);
        }
        if(partial&&c->log)c->log->suppress--;
    }
    if(!lab_textdoc_length(doc)&&p->placeholder[0]&&!focused){float y=y0;if(y>=r.y&&y+p->lh<=r.y+r.h)lab_text_fit(c,(LabRect){p->text_x,y+(p->lh-d->t_body)*.5f-1,p->text_w,d->t_body+4},p->placeholder,d->muted,d->t_body,LAB_FONT_UI);}
    if(content>r.h+.5f){float track=r.h-8,th=fmaxf(24,track*r.h/content),ty=r.y+4+(max_scroll>0?(track-th)*p->scroll/max_scroll:0);lab_round_rect(c,(LabRect){r.x+r.w-7,ty,4,th},2,with_alpha(d->border_strong,.8f));}
    c->clip=old;
}
