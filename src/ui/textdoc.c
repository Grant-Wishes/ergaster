#include "lab/textdoc.h"
#include "lab/utf8.h"
#include <stdlib.h>
#include <string.h>

/* The document model of the text pane (include/lab/textdoc.h). A contiguous buffer edited with memmove (a keystroke in a megabyte of text is a fraction of a millisecond),
   an index of the line starts rebuilt on demand, and an undo list of splices: each record is the bytes a splice removed and inserted at one offset, with the caret before and
   after, so undo and redo are exact whatever the edit was. */
enum { GROUP_NONE,GROUP_TYPE,GROUP_BACK,GROUP_DELETE };
enum { UNDO_LIMIT=4096,UNDO_DROP=512 };
typedef struct { size_t at,removed_n,inserted_n,cursor_before,anchor_before,cursor_after,anchor_after;char *removed,*inserted;int group; } Edit;
struct LabTextDoc {
    char *text;size_t length,capacity;
    size_t *starts,lines,starts_capacity;bool lines_valid;
    size_t cursor,anchor;uint64_t revision;
    Edit *edits;size_t count,done,edits_capacity;bool open;   /* open: the last record may still grow (a run of typing or of deletions) */
};

/* ---------- the buffer ---------- */
static bool reserve(LabTextDoc *d,size_t length){
    if(length+1<=d->capacity)return true;
    size_t cap=d->capacity?d->capacity:256;while(cap<length+1){if(cap>SIZE_MAX/2)return false;cap*=2;}
    char *p=realloc(d->text,cap);if(!p)return false;d->text=p;d->capacity=cap;return true;
}
/* Callers reserve first: a splice cannot fail. */
static void splice(LabTextDoc *d,size_t at,size_t remove,const char *insert,size_t n){
    memmove(d->text+at+n,d->text+at+remove,d->length-at-remove+1);
    if(n)memcpy(d->text+at,insert,n);
    d->length=d->length-remove+n;d->lines_valid=false;d->revision++;
}
static bool continuation(const LabTextDoc *d,size_t at){return at<d->length&&((unsigned char)d->text[at]&0xc0)==0x80;}
static size_t align(const LabTextDoc *d,size_t at){if(at>d->length)at=d->length;while(at&&continuation(d,at))at--;return at;}
static size_t prev_cp(const LabTextDoc *d,size_t at){if(!at)return 0;at--;while(at&&continuation(d,at))at--;return at;}
static size_t next_cp(const LabTextDoc *d,size_t at){if(at>=d->length)return d->length;at++;while(continuation(d,at))at++;return at;}
static bool index_lines(LabTextDoc *d){
    if(d->lines_valid)return true;
    size_t n=1;for(size_t i=0;i<d->length;i++)if(d->text[i]=='\n')n++;
    if(n>d->starts_capacity){size_t cap=d->starts_capacity?d->starts_capacity:64;while(cap<n)cap*=2;size_t *p=realloc(d->starts,cap*sizeof *p);if(!p)return false;d->starts=p;d->starts_capacity=cap;}
    size_t k=0;d->starts[k++]=0;for(size_t i=0;i<d->length;i++)if(d->text[i]=='\n')d->starts[k++]=i+1;
    d->lines=n;d->lines_valid=true;return true;
}

LabTextDoc *lab_textdoc_create(void){
    LabTextDoc *d=calloc(1,sizeof *d);if(!d)return NULL;
    if(!reserve(d,0)){free(d);return NULL;}
    d->text[0]=0;return d;
}
static void free_edits(LabTextDoc *d,size_t from,size_t to){for(size_t i=from;i<to;i++){free(d->edits[i].removed);free(d->edits[i].inserted);}}
void lab_textdoc_destroy(LabTextDoc *d){if(!d)return;free_edits(d,0,d->count);free(d->edits);free(d->starts);free(d->text);free(d);}
const char *lab_textdoc_text(const LabTextDoc *d){return d->text;}
size_t lab_textdoc_length(const LabTextDoc *d){return d->length;}
uint64_t lab_textdoc_revision(const LabTextDoc *d){return d->revision;}

/* ---------- lines ---------- */
/* The index is a cache: a const query may build it (the fallback below answers from a scan when memory runs out). */
static bool lines_of(const LabTextDoc *d){return index_lines((LabTextDoc *)d);}
size_t lab_textdoc_lines(const LabTextDoc *d){if(lines_of(d))return d->lines;size_t n=1;for(size_t i=0;i<d->length;i++)n+=d->text[i]=='\n';return n;}
size_t lab_textdoc_line_start(const LabTextDoc *d,size_t line){
    if(lines_of(d))return line<d->lines?d->starts[line]:d->length;
    size_t at=0;for(size_t l=0;l<line&&at<d->length;at++)if(d->text[at]=='\n')l++;return at;
}
size_t lab_textdoc_line_end(const LabTextDoc *d,size_t line){
    size_t at=lab_textdoc_line_start(d,line);const char *nl=memchr(d->text+at,'\n',d->length-at);return nl?(size_t)(nl-d->text):d->length;
}
size_t lab_textdoc_line_of(const LabTextDoc *d,size_t offset){
    if(offset>d->length)offset=d->length;
    if(!lines_of(d)){size_t n=0;for(size_t i=0;i<offset;i++)n+=d->text[i]=='\n';return n;}
    size_t lo=0,hi=d->lines;while(hi-lo>1){size_t mid=(lo+hi)/2;if(d->starts[mid]<=offset)lo=mid;else hi=mid;}
    return lo;
}

/* ---------- caret and selection ---------- */
size_t lab_textdoc_cursor(const LabTextDoc *d){return d->cursor;}
size_t lab_textdoc_anchor(const LabTextDoc *d){return d->anchor;}
void lab_textdoc_selection(const LabTextDoc *d,size_t *lo,size_t *hi){*lo=d->cursor<d->anchor?d->cursor:d->anchor;*hi=d->cursor<d->anchor?d->anchor:d->cursor;}
void lab_textdoc_break_undo(LabTextDoc *d){d->open=false;}
void lab_textdoc_set_cursor(LabTextDoc *d,size_t offset,bool extend){d->cursor=align(d,offset);if(!extend)d->anchor=d->cursor;d->open=false;}
void lab_textdoc_select(LabTextDoc *d,size_t anchor,size_t cursor){d->anchor=align(d,anchor);d->cursor=align(d,cursor);d->open=false;}
void lab_textdoc_select_all(LabTextDoc *d){lab_textdoc_select(d,0,d->length);}
static bool word_byte(unsigned char c){return c>=0x80||c=='_'||c=='.'||(c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z');}
static size_t word_left(const LabTextDoc *d,size_t at){
    while(at&&!word_byte((unsigned char)d->text[prev_cp(d,at)]))at=prev_cp(d,at);
    while(at&&word_byte((unsigned char)d->text[prev_cp(d,at)]))at=prev_cp(d,at);
    return at;
}
static size_t word_right(const LabTextDoc *d,size_t at){
    while(at<d->length&&!word_byte((unsigned char)d->text[at]))at=next_cp(d,at);
    while(at<d->length&&word_byte((unsigned char)d->text[at]))at=next_cp(d,at);
    return at;
}
void lab_textdoc_word_at(const LabTextDoc *d,size_t offset,size_t *lo,size_t *hi){
    offset=align(d,offset);size_t a=offset,b=offset;
    while(a&&word_byte((unsigned char)d->text[prev_cp(d,a)]))a=prev_cp(d,a);
    while(b<d->length&&word_byte((unsigned char)d->text[b]))b=next_cp(d,b);
    *lo=a;*hi=b;
}
void lab_textdoc_move(LabTextDoc *d,LabTextMove m,bool extend){
    size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);size_t at=d->cursor,line=lab_textdoc_line_of(d,at);
    switch(m){
    case LAB_MOVE_LEFT:at=(lo!=hi&&!extend)?lo:prev_cp(d,at);break;
    case LAB_MOVE_RIGHT:at=(lo!=hi&&!extend)?hi:next_cp(d,at);break;
    case LAB_MOVE_WORD_LEFT:at=word_left(d,at);break;
    case LAB_MOVE_WORD_RIGHT:at=word_right(d,at);break;
    case LAB_MOVE_LINE_START:{size_t s=lab_textdoc_line_start(d,line),text=s;while(text<d->length&&d->text[text]==' ')text++;   /* first to the text after the indentation, then to the column 0 */
        at=(at!=text&&text<lab_textdoc_line_end(d,line))?text:s;break;}
    case LAB_MOVE_LINE_END:at=lab_textdoc_line_end(d,line);break;
    case LAB_MOVE_DOC_START:at=0;break;
    case LAB_MOVE_DOC_END:at=d->length;break;
    }
    d->cursor=at;if(!extend)d->anchor=at;d->open=false;
}

/* ---------- undo records ---------- */
static char *copy_bytes(const char *s,size_t n){char *p=malloc(n+1);if(!p)return NULL;if(n)memcpy(p,s,n);p[n]=0;return p;}
static bool grow_bytes(char **s,size_t n,const char *add,size_t m,bool front){
    char *p=realloc(*s,n+m+1);if(!p)return false;
    if(front){memmove(p+m,p,n+1);memcpy(p,add,m);}else{memcpy(p+n,add,m);p[n+m]=0;}
    *s=p;return true;
}
/* Records the splice [lo, hi) -> ins before it is made (the removed bytes are still in the buffer). */
static bool record(LabTextDoc *d,size_t lo,size_t hi,const char *ins,size_t n,int group,size_t cursor_after){
    free_edits(d,d->done,d->count);d->count=d->done;
    if(d->open&&group!=GROUP_NONE&&d->count){
        Edit *e=&d->edits[d->count-1];bool joined=false;
        if(e->group==group){
            if(group==GROUP_TYPE&&!e->removed_n&&lo==hi&&lo==e->at+e->inserted_n&&!(n==1&&ins[0]==' '&&e->inserted_n&&e->inserted[e->inserted_n-1]!=' '))   /* a word and the spaces after it */
                joined=grow_bytes(&e->inserted,e->inserted_n,ins,n,false)&&(e->inserted_n+=n,true);
            else if(group==GROUP_BACK&&!e->inserted_n&&!n&&hi==e->at)joined=grow_bytes(&e->removed,e->removed_n,d->text+lo,hi-lo,true)&&(e->removed_n+=hi-lo,e->at=lo,true);
            else if(group==GROUP_DELETE&&!e->inserted_n&&!n&&lo==e->at)joined=grow_bytes(&e->removed,e->removed_n,d->text+lo,hi-lo,false)&&(e->removed_n+=hi-lo,true);
        }
        if(joined){e->cursor_after=e->anchor_after=cursor_after;return true;}
    }
    if(d->count==d->edits_capacity){size_t cap=d->edits_capacity?d->edits_capacity*2:64;Edit *p=realloc(d->edits,cap*sizeof *p);if(!p)return false;d->edits=p;d->edits_capacity=cap;}
    Edit e={.at=lo,.removed_n=hi-lo,.inserted_n=n,.cursor_before=d->cursor,.anchor_before=d->anchor,.cursor_after=cursor_after,.anchor_after=cursor_after,.group=group};
    e.removed=copy_bytes(d->text+lo,hi-lo);e.inserted=copy_bytes(ins,n);
    if(!e.removed||!e.inserted){free(e.removed);free(e.inserted);return false;}
    d->edits[d->count++]=e;d->done=d->count;
    if(d->count>UNDO_LIMIT){free_edits(d,0,UNDO_DROP);memmove(d->edits,d->edits+UNDO_DROP,(d->count-UNDO_DROP)*sizeof *d->edits);d->count-=UNDO_DROP;d->done=d->count;}
    d->open=group!=GROUP_NONE;
    return true;
}
/* One edit of the person: [lo, hi) becomes `ins`, recorded, the caret after it. */
static bool change(LabTextDoc *d,size_t lo,size_t hi,const char *ins,size_t n,int group,size_t cursor_after){
    if(lo==hi&&!n)return false;
    if(!reserve(d,d->length-(hi-lo)+n))return false;
    if(!record(d,lo,hi,ins,n,group,cursor_after))return false;
    splice(d,lo,hi-lo,ins,n);d->cursor=d->anchor=cursor_after;return true;
}
bool lab_textdoc_can_undo(const LabTextDoc *d){return d->done>0;}
bool lab_textdoc_can_redo(const LabTextDoc *d){return d->done<d->count;}
bool lab_textdoc_undo(LabTextDoc *d){
    if(!d->done)return false;Edit *e=&d->edits[d->done-1];
    if(!reserve(d,d->length-e->inserted_n+e->removed_n))return false;
    splice(d,e->at,e->inserted_n,e->removed,e->removed_n);d->cursor=e->cursor_before;d->anchor=e->anchor_before;d->done--;d->open=false;return true;
}
bool lab_textdoc_redo(LabTextDoc *d){
    if(d->done>=d->count)return false;Edit *e=&d->edits[d->done];
    if(!reserve(d,d->length-e->removed_n+e->inserted_n))return false;
    splice(d,e->at,e->removed_n,e->inserted,e->inserted_n);d->cursor=e->cursor_after;d->anchor=e->anchor_after;d->done++;d->open=false;return true;
}

/* ---------- editing ---------- */
/* Carriage returns and control characters dropped, a tab as two spaces; NULL when the text is not UTF-8. */
static char *clean(const char *text,size_t *out_n){
    size_t n=strlen(text),tabs=0;
    for(size_t i=0;i<n;){uint32_t cp;size_t b=lab_utf8_decode(text+i,n-i,&cp);if(!b)return NULL;tabs+=cp=='\t';i+=b;}   /* well-formed UTF-8, or nothing */
    char *p=malloc(n+tabs+1);if(!p)return NULL;size_t k=0;
    for(size_t i=0;i<n;i++){unsigned char c=(unsigned char)text[i];if(c=='\t'){p[k++]=' ';p[k++]=' ';}else if(c=='\n'||(c>=32&&c!=127))p[k++]=(char)c;}
    p[k]=0;*out_n=k;return p;
}
bool lab_textdoc_insert(LabTextDoc *d,const char *text){
    size_t n;char *s=clean(text,&n);if(!s)return false;
    size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);
    bool single=lo==hi&&n&&!memchr(s,'\n',n);
    bool ok=(lo==hi&&!n)?true:change(d,lo,hi,s,n,single?GROUP_TYPE:GROUP_NONE,lo+n);
    free(s);return ok;
}
bool lab_textdoc_newline(LabTextDoc *d){
    size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);size_t start=lab_textdoc_line_start(d,lab_textdoc_line_of(d,lo)),indent=0;
    while(start+indent<lo&&d->text[start+indent]==' ')indent++;
    char *s=malloc(indent+2);if(!s)return false;s[0]='\n';memset(s+1,' ',indent);s[indent+1]=0;
    d->open=false;bool ok=change(d,lo,hi,s,indent+1,GROUP_NONE,lo+indent+1);d->open=false;free(s);return ok;
}
bool lab_textdoc_backspace(LabTextDoc *d,bool word){
    size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);
    if(lo!=hi)return change(d,lo,hi,"",0,GROUP_NONE,lo);
    if(!lo)return false;
    size_t from=prev_cp(d,lo);
    if(word)from=word_left(d,lo);
    else{size_t start=lab_textdoc_line_start(d,lab_textdoc_line_of(d,lo)),spaces=lo-start;bool blank=true;for(size_t i=start;i<lo;i++)if(d->text[i]!=' ')blank=false;
        if(blank&&spaces>=2)from=lo-((spaces-1)%2+1);}   /* back to the previous indentation stop */
    return change(d,from,lo,"",0,word?GROUP_NONE:GROUP_BACK,from);
}
bool lab_textdoc_delete(LabTextDoc *d,bool word){
    size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);
    if(lo!=hi)return change(d,lo,hi,"",0,GROUP_NONE,lo);
    if(lo>=d->length)return false;
    size_t to=word?word_right(d,lo):next_cp(d,lo);
    return change(d,lo,to,"",0,word?GROUP_NONE:GROUP_DELETE,lo);
}
bool lab_textdoc_indent(LabTextDoc *d,bool outdent){
    size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);
    size_t first=lab_textdoc_line_of(d,lo),last=lab_textdoc_line_of(d,hi);
    if(last>first&&hi==lab_textdoc_line_start(d,last))last--;   /* a selection that ends at the start of a line does not take that line */
    if(lo==hi&&!outdent){size_t col=lo-lab_textdoc_line_start(d,first),n=2-col%2;return change(d,lo,lo,"  ",n,GROUP_NONE,lo+n);}   /* to the next stop of two spaces */
    size_t a=lab_textdoc_line_start(d,first),b=lab_textdoc_line_end(d,last),removed_first=0;
    char *s=malloc((b-a)+2*(last-first+1)+1);if(!s)return false;size_t k=0;
    for(size_t line=first;line<=last;line++){
        size_t s0=lab_textdoc_line_start(d,line),e0=lab_textdoc_line_end(d,line);
        if(outdent){size_t sp=0;while(sp<2&&s0+sp<e0&&d->text[s0+sp]==' ')sp++;if(line==first)removed_first=sp;memcpy(s+k,d->text+s0+sp,e0-s0-sp);k+=e0-s0-sp;}
        else{if(e0>s0){s[k++]=' ';s[k++]=' ';}memcpy(s+k,d->text+s0,e0-s0);k+=e0-s0;}
        if(line<last)s[k++]='\n';
    }
    if(k==b-a&&!memcmp(s,d->text+a,k)){free(s);return false;}
    size_t caret=lo==hi?(lo-a>=removed_first?lo-removed_first:a):a+k;
    bool ok=change(d,a,b,s,k,GROUP_NONE,caret);if(ok&&lo!=hi){d->anchor=a;d->cursor=a+k;}   /* the indented lines stay selected */
    free(s);return ok;
}
char *lab_textdoc_copy(const LabTextDoc *d){size_t lo,hi;lab_textdoc_selection(d,&lo,&hi);return copy_bytes(d->text+lo,hi-lo);}

bool lab_textdoc_replace(LabTextDoc *d,const char *text){
    size_t n=strlen(text);if(!lab_utf8_valid(text,n,true))return false;
    size_t line=lab_textdoc_line_of(d,d->cursor),column=d->cursor-lab_textdoc_line_start(d,line);
    size_t aline=lab_textdoc_line_of(d,d->anchor),acolumn=d->anchor-lab_textdoc_line_start(d,aline);
    if(!reserve(d,n))return false;
    memcpy(d->text,text,n+1);d->length=n;d->lines_valid=false;d->revision++;
    free_edits(d,0,d->count);d->count=d->done=0;d->open=false;
    size_t lines=lab_textdoc_lines(d);
    if(line>=lines){line=lines-1;column=SIZE_MAX;}
    if(aline>=lines){aline=lines-1;acolumn=SIZE_MAX;}
    size_t s=lab_textdoc_line_start(d,line),e=lab_textdoc_line_end(d,line);d->cursor=align(d,column>e-s?e:s+column);
    s=lab_textdoc_line_start(d,aline);e=lab_textdoc_line_end(d,aline);d->anchor=align(d,acolumn>e-s?e:s+acolumn);
    return true;
}
