#include "readable_ui.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* UI-4 step 4b (docs/READABLE_MODEL.md, "Attribution and agent drafts"). Two things the person must see of what others do to the model:
   WHO. Every path that changes the live model outside the text says so right after its change (lab_readable_attribute): an API session by the identity it declared
   (never verified), the Assistant, a labscript command of the console, the scene, undo and redo, the chapters. The live sync then marks the lines that changed with that
   word in the gutter and keeps a short list of the latest changes under ⋯.
   WHAT AN AGENT PROPOSES. An API session works in an isolated draft (draft.create); while the draft is open its difference from the live model is shown in the text as an
   inline diff (added lines green, removed red, a changed line both), with a slim bar "GPT proposes 3 changes · Accept · Reject". Nothing touches the live model until the
   person clicks: Accept is draft.commit and Reject draft.discard, the same calls (and the same rule of Apply) as the Assistant's review of a session.
   AGENT CHANGES (a per-user setting): "Ask before applying" is the bar above; "Apply automatically" applies the draft without the bar once the session has been quiet
   for AUTO_SETTLE seconds (its burst of edits is over) and the rule of Apply allows it, so the change glows with its author, is in the recent changes and is one undo step like an
   accepted one. A draft that is not complete waits, and shows the bar when it stays so.
   STEP 4e: the session goes on. Accept and the automatic apply put what the draft holds beyond its base into the live model and keep the session open on the same draft
   (lab_agent_draft_apply, include/lab/agent.h): an agent that pauses and goes on calling tools never meets a finished session (with draft.commit it got INVALID_SESSION_STATE and had
   to open a new session, eight per host). Its own draft.commit, draft.discard or session.cancel still close it; a session whose provider said it is finished (AWAITING_REVIEW) is
   committed as before. A draft with nothing new follows the live model (lab_agent_draft_follow); one with changes made on an older model is never forced and never thrown away by
   itself: the bar says so and the person rejects it (or lets the agent go on). In "Apply automatically" a person who starts typing gets the agent's settled-or-not changes first,
   so that the two merge in the text instead of the draft going stale. The Engineering API, its schemas and its states are unchanged. */
static struct LabReadableUi *R(const LabApp *a){return a->readable;}
static LabSize px(float v){return LAB_PX(v);}

/* ---------- who ---------- */
void lab_readable_attribute(LabApp *a,const char *who,const char *tooltip){
    struct LabReadableUi *r=R(a);if(!r||!a->editor||!who)return;uint64_t rev=lab_project_revision(lab_project(a->editor));
    LabAttribution *at=NULL;for(unsigned i=0;i<LAB_ATTRIBUTIONS;i++)if(r->attribution[i].revision==rev&&rev)at=&r->attribution[i];   /* the same revision said again: the last word counts */
    if(!at){at=&r->attribution[r->attribution_next%LAB_ATTRIBUTIONS];r->attribution_next++;}
    at->revision=rev;snprintf(at->who,sizeof at->who,"%s",who);snprintf(at->tooltip,sizeof at->tooltip,"%s",tooltip&&*tooltip?tooltip:who);
}
void lab_readable_who(LabApp *a,uint64_t from,uint64_t to,char *who,size_t wc,char *tip,size_t tc,bool *automatic){
    struct LabReadableUi *r=R(a);size_t n=0,count=0;bool all_auto=true;if(wc)who[0]=0;if(tc)tip[0]=0;
    /* the attributions of the revisions in (from, to], oldest first, each author once */
    for(unsigned k=0;k<LAB_ATTRIBUTIONS;k++){const LabAttribution *at=&r->attribution[(r->attribution_next+k)%LAB_ATTRIBUTIONS];if(!at->revision||at->revision<=from||at->revision>to)continue;
        all_auto&=at->automatic;if(strstr(who,at->who))continue;
        if(!count){snprintf(who,wc,"%s",at->who);snprintf(tip,tc,"%s",at->tooltip);}
        else{n=strlen(who);snprintf(who+n,wc-n," + %s",at->who);if(count==1){char first[200];snprintf(first,sizeof first,"%s",tip);snprintf(tip,tc,"Changed by several: %s",first);}n=strlen(tip);snprintf(tip+n,tc-n," · %s",at->tooltip);}
        count++;}
    if(!count){snprintf(who,wc,"elsewhere");snprintf(tip,tc,"Changed elsewhere: no path said who");}
    if(automatic)*automatic=count&&all_auto;
}
void lab_readable_remember_change(LabApp *a,const char *who,const char *tip,const char *key,size_t line,size_t lines,bool automatic,const char *note){
    struct LabReadableUi *r=R(a);if(r->recent_count==LAB_RECENT)r->recent_count--;
    memmove(r->recent+1,r->recent,r->recent_count*sizeof *r->recent);r->recent_count++;
    LabRecentChange *c=&r->recent[0];*c=(LabRecentChange){.when=time(NULL),.line=line,.lines=lines,.automatic=automatic};
    snprintf(c->who,sizeof c->who,"%s",who);snprintf(c->tooltip,sizeof c->tooltip,"%s",tip);snprintf(c->key,sizeof c->key,"%s",key?key:"");snprintf(c->note,sizeof c->note,"%s",note?note:"");
}

/* ---------- Agent changes: ask before applying, or apply automatically (per user, beside the appearance) ---------- */
#define AGENT_CHANGES_FILE "agent_changes.txt"
bool lab_readable_auto_apply(const LabApp *a){return R(a)&&R(a)->auto_apply;}
bool lab_readable_auto_load(void){char path[LAB_PATH_CAP],text[24]={0};if(!lab_state_path(path,sizeof path,AGENT_CHANGES_FILE))return false;FILE *f=fopen(path,"r");if(f){if(!fgets(text,sizeof text,f))text[0]=0;fclose(f);}return !strncmp(text,"Apply automatically",19);}
static bool auto_save(bool on){
    char path[LAB_PATH_CAP],temp[LAB_PATH_CAP];if(!lab_state_path(path,sizeof path,AGENT_CHANGES_FILE)||!lab_state_path(temp,sizeof temp,"agent_changes.tmp"))return false;
    FILE *f=fopen(temp,"w");if(!f)return false;bool ok=fprintf(f,"%s\n",on?"Apply automatically":"Ask before applying")>0;if(fclose(f))ok=false;if(ok)ok=rename(temp,path)==0;if(!ok)remove(temp);return ok;
}
LabResult lab_readable_set_auto_apply(LabApp *a,bool on,bool save){
    struct LabReadableUi *r=R(a);if(!r)return (LabResult){.code=LAB_NOT_FOUND,.message="no readable screen"};
    if(r->auto_apply!=on){r->auto_apply=on;r->review.auto_failed=false;r->review.quiet_since=lab_monotonic_seconds();memset(r->review.key,0,sizeof r->review.key);}
    if(save&&!auto_save(on))return (LabResult){.code=LAB_IO,.message="Could not save the Agent changes preference"};
    return (LabResult){.code=LAB_OK};
}

/* ---------- the recent changes, under ⋯ ---------- */
/* where a recent change is now: its first line when that line is still in its block, else the start of the block (found by its key after edits), else where it was */
static size_t recent_line(LabApp *a,const LabRecentChange *c){
    const LabTextDoc *d=lab_readable_doc(a);const char *text=lab_textdoc_text(d);long at=lab_readable_block_line(text,c->key);size_t line=c->line;
    if(at>=0){char key[200];lab_readable_block_key(text,c->line,key,sizeof key);if(strcmp(key,c->key))line=(size_t)at;}
    if(line>=lab_textdoc_lines(d))line=lab_textdoc_lines(d)?lab_textdoc_lines(d)-1:0;
    return line;
}
void lab_readable_recent_popover(LabApp *a,LabRect anchor){
    struct LabReadableUi *r=R(a);LabTree *t=a->overlay_tree;if(!lab_readable_pop_begin(a,"recent",anchor,LAB_PLACE_BELOW,380))return;
    lab_readable_pop_title(a,"RECENT CHANGES");
    if(!r->recent_count)lab_leaf(t,(LabNodeSpec){.text="Nothing yet",.pad=4,.ts={.size=lab_design()->t_caption,.color=lab_simple_style()->muted,.min_chars=6}});
    for(size_t i=0;i<r->recent_count&&i<8;i++){const LabRecentChange *c=&r->recent[i];char label[96],detail[64],when[16];struct tm tm;localtime_r(&c->when,&tm);strftime(when,sizeof when,"%H:%M:%S",&tm);
        if(c->note[0]){snprintf(label,sizeof label,"%.40s · not applied",c->who);snprintf(detail,sizeof detail,"%s · older model",when);lab_readable_menu_row(t,"recent-change",(unsigned)i,label,detail,LAB_ICON_WARNING,true);continue;}
        snprintf(label,sizeof label,"%.40s · %zu line%s",c->who,c->lines,c->lines==1?"":"s");
        snprintf(detail,sizeof detail,"%s%s · line %zu",when,c->automatic?" · auto":"",recent_line(a,c)+1);lab_readable_menu_row(t,"recent-change",(unsigned)i,label,detail,LAB_ICON_AGENT,true);}
    lab_readable_pop_end(a);
}
void lab_readable_recent_after(LabApp *a){
    struct LabReadableUi *r=R(a);unsigned i;
    if(lab_clicked_idx(a->overlay_tree,"recent-change",&i)&&i<r->recent_count){
        if(r->recent[i].note[0]){lab_ui_overlay_close(&a->ui,lab_id("recent"));lab_readable_warn(a,r->recent[i].note);return;}   /* nothing of it is in the text: its note is said again */
        size_t line=recent_line(a,&r->recent[i]);
        lab_ui_overlay_close(&a->ui,lab_id("recent"));r->review.hidden=true;lab_readable_reveal_line(a,line);
    }
}

/* ---------- an agent's draft as a diff ---------- */
typedef struct { const char *s;size_t n; } Line;
static size_t split(const char *text,Line **out){
    size_t n=1;for(const char *p=text;*p;p++)n+=*p=='\n';Line *v=malloc(n*sizeof *v);if(!v){*out=NULL;return 0;}
    size_t k=0;for(const char *p=text;;){const char *e=strchr(p,'\n');v[k++]=(Line){p,e?(size_t)(e-p):strlen(p)};if(!e)break;p=e+1;}
    *out=v;return k;
}
static bool same_line(Line x,Line y){return x.n==y.n&&!memcmp(x.s,y.s,x.n);}
typedef struct { char *text;size_t size,cap;unsigned char *kind;unsigned *number;size_t lines,line_cap;bool failed; } Diff;
static void emit(Diff *d,Line l,unsigned char kind,unsigned number){
    if(d->failed)return;
    if(d->lines==d->line_cap){size_t c=d->line_cap?d->line_cap*2:256;unsigned char *k=realloc(d->kind,c);if(!k){d->failed=true;return;}d->kind=k;unsigned *m=realloc(d->number,c*sizeof *m);if(!m){d->failed=true;return;}d->number=m;d->line_cap=c;}
    if(d->size+l.n+2>d->cap){size_t c=d->cap?d->cap:4096;while(c<d->size+l.n+2)c*=2;char *t=realloc(d->text,c);if(!t){d->failed=true;return;}d->text=t;d->cap=c;}
    if(d->lines)d->text[d->size++]='\n';memcpy(d->text+d->size,l.s,l.n);d->size+=l.n;d->text[d->size]=0;d->kind[d->lines]=kind;d->number[d->lines]=number;d->lines++;
}
/* The lines of `mine` and `proposed` interleaved: the common ones once, a removed line red, an added one green (the longest common subsequence of the lines between the common
   head and tail; a middle too large for it is shown as removed then added). Returns the number of changes (runs of lines that differ). */
static unsigned diff_lines(const char *mine,const char *proposed,Diff *d,size_t *first){
    Line *A,*B;size_t na=split(mine,&A),nb=split(proposed,&B);unsigned hunks=0;*first=0;
    if(!A||!B){free(A);free(B);d->failed=true;return 0;}
    size_t head=0;while(head<na&&head<nb&&same_line(A[head],B[head]))head++;
    size_t tail=0;while(tail<na-head&&tail<nb-head&&same_line(A[na-1-tail],B[nb-1-tail]))tail++;
    for(size_t i=0;i<head;i++)emit(d,A[i],LAB_DIFF_SAME,(unsigned)i+1);
    size_t ma=na-head-tail,mb=nb-head-tail;bool in_change=false;
    unsigned *L=ma&&mb&&(double)(ma+1)*(double)(mb+1)<=4e6?calloc((ma+1)*(mb+1),sizeof *L):NULL;
    if(L){
        for(size_t i=ma;i-->0;)for(size_t j=mb;j-->0;)L[i*(mb+1)+j]=same_line(A[head+i],B[head+j])?L[(i+1)*(mb+1)+j+1]+1:(L[(i+1)*(mb+1)+j]>=L[i*(mb+1)+j+1]?L[(i+1)*(mb+1)+j]:L[i*(mb+1)+j+1]);
        size_t i=0,j=0;
        while(i<ma||j<mb){
            if(i<ma&&j<mb&&same_line(A[head+i],B[head+j])){emit(d,A[head+i],LAB_DIFF_SAME,(unsigned)(head+i)+1);i++;j++;in_change=false;continue;}
            if(!in_change){hunks++;if(hunks==1)*first=d->lines;in_change=true;}
            if(i<ma&&(j>=mb||L[(i+1)*(mb+1)+j]>=L[i*(mb+1)+j+1])){emit(d,A[head+i],LAB_DIFF_REMOVED,(unsigned)(head+i)+1);i++;}
            else{emit(d,B[head+j],LAB_DIFF_ADDED,0);j++;}
        }
    }else if(ma||mb){
        hunks=1;*first=d->lines;
        for(size_t i=0;i<ma;i++)emit(d,A[head+i],LAB_DIFF_REMOVED,(unsigned)(head+i)+1);
        for(size_t j=0;j<mb;j++)emit(d,B[head+j],LAB_DIFF_ADDED,0);
    }
    for(size_t k=0;k<tail;k++)emit(d,A[na-tail+k],LAB_DIFF_SAME,(unsigned)(na-tail+k)+1);
    free(L);free(A);free(B);return hunks;
}
static bool draft_open(const AgentSession *s){return s->draft&&!s->cancelled&&(s->state==AGENT_READY||s->state==AGENT_AWAITING_REVIEW)&&!lab_in_transaction(s->draft);}
/* The draft on show: the newest open one with edits since it last held nothing new (a session the window applied goes on, so an older one may be the one at work), else the
   newest open one (the cheap part of the rule of Apply: this runs every frame). */
static long draft_session(LabApp *a){
    LabAgentHost *h=lab_app_agent_host(a);if(!h)return -1;long newest=-1;
    for(size_t i=lab_agent_session_count(h);i-->0;){const AgentSession *s=&h->sessions[i];if(!draft_open(s))continue;if(newest<0)newest=(long)i;if(lab_project_revision(lab_project(s->draft))!=s->synced_draft)return (long)i;}
    return newest;
}
/* The window applies an agent's draft (Accept, or automatically): the session goes on with the same draft; one whose provider said it is finished is committed. */
static LabResult apply_draft(LabApp *a,size_t index,bool *applied){
    LabAgentHost *h=lab_app_agent_host(a);*applied=false;if(!h||index>=lab_agent_session_count(h))return (LabResult){.code=LAB_NOT_FOUND,.message="no such session"};
    if(h->sessions[index].state==AGENT_AWAITING_REVIEW){LabResult r=lab_app_agent_call(a,index,"draft.commit","{}");*applied=!r.code;return r;}
    return lab_agent_draft_apply(h,index,applied);
}
/* The folding of the proposal: an unchanged detail line under its unchanged line is folded as in the person's text; a changed line is always on show. */
void lab_readable_review_owners(void *user,const char *text,size_t lines,int *owner){
    (void)text;const LabApp *a=user;const struct LabReadableUi *r=R(a);for(size_t i=0;i<lines&&i<r->review_owners;i++)owner[i]=r->review_owner[i];
}
static void review_folding(LabApp *a,const unsigned char *kind,const unsigned *number,size_t lines){
    struct LabReadableUi *r=R(a);const LabTextStructure *st=lab_readable_structure(a);int *owner=realloc(r->review_owner,(lines?lines:1)*sizeof *owner);if(!owner){r->review_owners=0;return;}
    r->review_owner=owner;r->review_owners=lines;long *map=calloc(st->count+1,sizeof *map);   /* a line of the person's text -> its line in the proposal */
    for(size_t i=0;i<lines;i++)owner[i]=-1;
    if(!map)return;
    for(size_t i=0;i<st->count;i++)map[i]=-1;
    for(size_t i=0;i<lines;i++)if(number[i]&&number[i]-1<st->count)map[number[i]-1]=(long)i;
    for(size_t i=0;i<lines;i++){if(kind[i]!=LAB_DIFF_SAME||!number[i]||number[i]-1>=st->count)continue;const LabReadableLine *l=&st->line[number[i]-1];
        if(l->kind==LAB_LINE_DETAIL&&l->owner>=0&&(size_t)l->owner<st->count){long o=map[l->owner];if(o>=0&&o<(long)i&&kind[o]==LAB_DIFF_SAME)owner[i]=(int)o;}}
    free(map);
}
bool lab_readable_reviewing(const LabApp *a){const struct LabReadableUi *r=R(a);return r&&r->review.on&&!r->review.hidden&&!r->review.waiting&&r->review.changes>0;}
/* No proposal on show any more (applied, rejected, or no open draft). */
static void review_close(LabApp *a){
    struct LabReadableUi *r=R(a);if(r->review.on){lab_readable_focus_review(a,false);lab_textpane_set_diff(r->review_pane,NULL,NULL,0);lab_textdoc_replace(lab_textpane_doc(r->review_pane),"");}r->review=(LabReview){.session=-1};
}
/* The revision of the attribution just recorded was applied without the person's Accept. */
static void mark_automatic(LabApp *a){struct LabReadableUi *r=R(a);uint64_t rev=lab_project_revision(lab_project(a->editor));for(unsigned i=0;i<LAB_ATTRIBUTIONS;i++)if(r->attribution[i].revision==rev)r->attribution[i].automatic=true;}
/* "Apply automatically": once the session has been quiet for AUTO_SETTLE seconds, what its draft holds beyond the model goes in when the rule of Apply allows it, and the
   session goes on; a draft made on an older model is never forced (the bar shows it), one that is not complete waits for the bar. While it is left to apply by itself, nothing of
   it is on show (`waiting`). `now_too`: the person is about to apply typing, the agent's changes go in first, settled or not. */
static void auto_apply(LabApp *a,long index,const char *why_now){
    struct LabReadableUi *r=R(a);LabReview *v=&r->review;char who[64],tip[240];snprintf(who,sizeof who,"%s",v->who);bool applied=false;
    LabResult res=apply_draft(a,(size_t)index,&applied);
    if(res.code==LAB_CONFLICT){memset(v->key,0,sizeof v->key);return;}   /* the model moved on (or a transaction): the next frame looks again, the bar says why */
    if(res.code){v->auto_failed=true;v->waiting=false;char m[240];snprintf(m,sizeof m,"Not applied automatically: %.180s",res.message);lab_readable_say(a,m,true);return;}
    if(applied){snprintf(tip,sizeof tip,"%s — declared by the client, not verified · its draft, applied automatically%s (Agent changes: Apply automatically)",who,why_now?why_now:"");lab_readable_attribute(a,who,tip);mark_automatic(a);}
    memset(v->key,0,sizeof v->key);   /* the draft now holds nothing new: recomputed at the next frame */
}
static void auto_tick(LabApp *a,long index,double now){
    struct LabReadableUi *r=R(a);LabReview *v=&r->review;v->waiting=false;
    if(!r->auto_apply||!v->on||v->session!=index||v->auto_failed||!v->current)return;   /* made on an older model: the bar says so, the person decides */
    bool settled=now-v->quiet_since>=AUTO_SETTLE;
    if(settled&&!v->valid){   /* complete it may become (its experiments end): look again now and then; until then the bar says why */
        static double looked;if(now-looked>1){looked=now;bool open,current;v->valid=as_session_applicable(a,(size_t)index,&open,&current);v->current=current;if(v->valid)v->why[0]=0;}
        if(!v->valid)return;
    }
    v->waiting=true;
    if(!settled||!v->records||(lab_readable_dirty(a)&&!r->failed)||r->conflict||lab_in_transaction(a->editor))return;
    auto_apply(a,index,NULL);
}
/* Before the person's typing is applied (Apply automatically): an agent's changes on the live model go in first and merge in the text, instead of being left on an older model. */
void lab_readable_review_before_apply(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r||!r->auto_apply||!r->review.on||r->review.session<0||!r->review.current||!r->review.valid||!r->review.records||r->review.auto_failed)return;
    if(lab_in_transaction(a->editor))return;auto_apply(a,r->review.session," while you were typing");
}
void lab_readable_review_tick(LabApp *a){
    struct LabReadableUi *r=R(a);LabAgentHost *h=lab_app_agent_host(a);double now=lab_monotonic_seconds();
    for(size_t i=0;h&&i<lab_agent_session_count(h);i++)(void)lab_agent_draft_follow(h,i);   /* a draft with nothing new follows the model: what the agent does next is on the live model */
    long index=draft_session(a);
    if(index<0){review_close(a);return;}
    const AgentSession *s=&h->sessions[index];LabTextDoc *doc=lab_readable_doc(a);
    {uint64_t act=((uint64_t)(index+1)<<56)^((uint64_t)s->state<<48)^((uint64_t)s->calls<<24)^lab_project_revision(lab_project(s->draft));   /* the session's last edit or call: the start of the quiet */
     if(r->review.session!=index||r->review.activity!=act){if(r->review.session!=index)r->review.auto_failed=false;r->review.activity=act;r->review.quiet_since=now;}}
    uint64_t key[6]={(uint64_t)index+1,lab_project_revision(lab_project(s->draft)),lab_project_revision(lab_project(a->editor)),r->review.on&&r->review.hidden?r->review.key[3]:lab_textdoc_revision(doc),(uint64_t)r->depth,(uint64_t)s->state};   /* hidden: the person's typing does not recompute it */
    if(r->review.on&&!memcmp(key,r->review.key,sizeof key)){auto_tick(a,index,now);return;}
    bool fresh=!r->review.on||r->review.session!=index||(!r->review.changes&&!r->review.records);   /* a new proposal, or the next one of a session that goes on */
    char *theirs=lab_readable_format(lab_project(s->draft),r->depth);char *proposed=theirs?lab_readable_merge_preview(a,theirs):NULL;free(theirs);
    if(!proposed)return;   /* out of memory: the next frame tries again */
    Diff d={0};size_t first=0;unsigned hunks=diff_lines(lab_textdoc_text(doc),proposed,&d,&first);free(proposed);
    if(d.failed){free(d.text);free(d.kind);free(d.number);return;}
    LabReview v=r->review;memcpy(v.key,key,sizeof key);v.on=true;v.session=index;v.changes=hunks;v.records=(unsigned)lab_agent_draft_changes(h,(size_t)index);v.first=first;
    bool open,current;v.valid=as_session_applicable(a,(size_t)index,&open,&current);v.current=current;
    as_session_who(s,v.who,sizeof v.who);snprintf(v.tooltip,sizeof v.tooltip,"%s — declared by the client, not verified · its isolated draft, not in the model until you accept it",v.who);
    v.why[0]=0;if(!current)snprintf(v.why,sizeof v.why,"made on an older model: it is never forced. Reject it, or let the agent go on and decide then");else if(!v.valid)snprintf(v.why,sizeof v.why,r->auto_apply?"not ready yet: it applies by itself once its experiments and its verification are finished":"not ready to apply: its experiments or its verification are not finished");
    if(fresh)v.hidden=lab_textpane_focused(r->model,&a->ui);   /* a person typing is not interrupted: the bar offers to show it */
    r->review=v;
    review_folding(a,d.kind,d.number,d.lines);
    LabTextDoc *rd=lab_textpane_doc(r->review_pane);lab_textdoc_replace(rd,d.text?d.text:"");lab_textpane_set_diff(r->review_pane,d.kind,d.number,d.lines);lab_textpane_set_folding(r->review_pane,lab_readable_review_owners,a);
    if(fresh&&hunks){lab_textpane_show_line(r->review_pane,first,lab_monotonic_seconds());}
    free(d.text);free(d.kind);free(d.number);
    auto_tick(a,index,now);
}

/* "GPT proposes 3 changes · Accept · Reject": a slim bar over the text, in the colours of the screen */
static void flat_button(LabTree *t,const char *id,const char *words,const char *tooltip,LabColor fill,LabColor ink,LabColor hover,bool enabled,bool outline){
    const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.h=px(26),.padx=12,.cross=LAB_CROSS_CENTER,.main=LAB_MAIN_CENTER,.fill=fill,.fill_hover=enabled?hover:fill,.stroke=outline?k->card_border:(LabColor){0},.radius=5,
        .flags=LAB_NODE_INTERACTIVE|(enabled?0:LAB_NODE_DISABLED),.label=words,.tooltip=tooltip});
    lab_leaf(t,(LabNodeSpec){.text=words,.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=enabled?ink:lab_simple_mix(ink,fill,.5f),.min_chars=4}});
    lab_close(t);
}
void lab_readable_review_bar(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r->review.on||r->review.waiting||(!r->review.changes&&!r->review.records))return;
    LabTree *t=a->tree;const LabDesign *d=lab_design();const LabSimpleStyle *k=lab_simple_style();const LabReview *v=&r->review;
    char what[160];
    if(v->changes)snprintf(what,sizeof what,"proposes %u change%s",v->changes,v->changes==1?"":"s");
    else snprintf(what,sizeof what,"proposes %u change%s the text does not show",v->records,v->records==1?"":"s");
    lab_open(t,(LabNodeSpec){.id="review-bar",.axis=LAB_LAY_ROW,.padx=12,.pady=7,.gap=8,.cross=LAB_CROSS_CENTER,.fill=lab_simple_mix(k->pane,k->keyword,d->dark?.16f:.07f),.tooltip=v->tooltip});
    lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_AGENT,.icon_size=14,.ts={.color=k->keyword}});
    lab_open(t,(LabNodeSpec){.id="review-words",.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.gap=0});
    lab_open(t,(LabNodeSpec){.id="review-line",.axis=LAB_LAY_ROW,.gap=4,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="review-who",.text=v->who,.w=LAB_FIT_MAX(150),.tooltip=v->tooltip,.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->hint_strong,.min_chars=3}});
    lab_leaf(t,(LabNodeSpec){.id="review-what",.text=what,.w=LAB_GROW(1),.ts={.size=d->t_caption,.color=k->hint,.min_chars=8}});
    lab_close(t);
    if(v->why[0])lab_leaf(t,(LabNodeSpec){.id="review-why",.text=!v->current?"Made on an older model":"Not ready yet",.tooltip=v->why,.ts={.size=d->t_caption-1,.color=k->warn,.min_chars=6}});   /* ui6: a short word; why in full is the tooltip */
    lab_close(t);
    if(v->changes)flat_button(t,"review-toggle",v->hidden?"Show":"Hide",v->hidden?"Show the proposal in the text":"Back to your text (the proposal stays here)",(LabColor){0},k->info,lab_simple_mix(k->pane,k->info,.10f),true,false);
    flat_button(t,"review-reject","Reject","Discard the draft: the model stays as it is",k->card,k->hint_strong,lab_simple_mix(k->card,k->error,.08f),true,true);
    flat_button(t,"review-accept","Accept",v->valid?"Apply the draft to the model as one undo step; the agent can go on":v->why,k->ok,k->on_round,lab_simple_mix(k->ok,(LabColor){0,0,0,1},.10f),v->valid,false);
    lab_close(t);
    lab_leaf(t,(LabNodeSpec){.id="review-rule",.h=px(1),.fill=k->rule,.flags=LAB_NODE_DECORATION});
}
LabResult lab_readable_review_decide(LabApp *a,bool accept){
    struct LabReadableUi *r=R(a);if(!r->review.on||r->review.session<0)return (LabResult){.code=LAB_NOT_FOUND,.message="no proposal on show"};
    size_t index=(size_t)r->review.session;char who[64],tip[240],said[200];snprintf(who,sizeof who,"%s",r->review.who);
    lab_readable_apply_now(a);   /* the person's typing first: the merge then keeps it */
    LabResult res;
    if(accept){
        if(!as_session_applicable(a,index,NULL,NULL))return (LabResult){.code=LAB_CONFLICT,.message="This proposal cannot be applied now: it was made on an older model, or it is not complete"};
        bool applied=false;res=apply_draft(a,index,&applied);   /* the session goes on: the agent may still be at work */
        if(!res.code&&applied){snprintf(tip,sizeof tip,"%s — declared by the client, not verified · its proposal, accepted by you",who);lab_readable_attribute(a,who,tip);}   /* the live sync says what changed */
        if(!res.code){memset(r->review.key,0,sizeof r->review.key);r->review.changes=r->review.records=0;lab_readable_focus_review(a,false);return res;}
    }else{
        res=lab_app_agent_call(a,index,"draft.discard","{}");
        if(!res.code){snprintf(said,sizeof said,"Rejected: %.60s's draft is discarded, the model is unchanged",who);lab_readable_say(a,said,false);}
    }
    if(res.code){lab_readable_say(a,res.message,true);lab_readable_focus_review(a,false);memset(r->review.key,0,sizeof r->review.key);}
    else review_close(a);
    return res;
}
void lab_readable_review_after_run(LabApp *a){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;
    if(lab_clicked(t,"review-toggle")){r->review.hidden=!r->review.hidden;if(!r->review.hidden){lab_readable_apply_now(a);memset(r->review.key,0,sizeof r->review.key);lab_readable_review_tick(a);lab_textpane_show_line(r->review_pane,r->review.first,lab_monotonic_seconds());}else lab_readable_focus_review(a,false);}
    if(lab_clicked(t,"review-accept"))(void)lab_readable_review_decide(a,true);
    if(lab_clicked(t,"review-reject"))(void)lab_readable_review_decide(a,false);
}
