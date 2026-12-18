#include "lab/utf8.h"
#include "lab/ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

bool lab_contains(LabRect r,float x,float y){return x>=r.x&&y>=r.y&&x<r.x+r.w&&y<r.y+r.h;}
static size_t previous(const char *s,size_t at){if(at){at--;while(at&&((unsigned char)s[at]&0xc0)==0x80)at--;}return at;}
static size_t next(const char *s,size_t at){size_t n=strlen(s);if(at>=n)return n;uint32_t cp;size_t b=lab_utf8_decode(s+at,n-at,&cp);return at+(b?b:1);}
void lab_ui_clear_focus(LabUi *u){u->focus=u->commit=u->next_focus=0;u->edit[0]=0;u->cursor=u->anchor=0;u->select_all=false;}
static void selection(const LabUi *u,size_t *lo,size_t *hi){size_t n=strlen(u->edit);*lo=u->select_all?0:(u->cursor<u->anchor?u->cursor:u->anchor);*hi=u->select_all?n:(u->cursor>u->anchor?u->cursor:u->anchor);if(*lo>n)*lo=n;if(*hi>n)*hi=n;}
bool lab_ui_insert(LabUi *u,const char *text){size_t lo,hi,n=strlen(u->edit),bytes=strlen(text);selection(u,&lo,&hi);if(!lab_utf8_valid(text,bytes,true)||n-hi+lo+bytes>=sizeof u->edit)return false;memmove(u->edit+lo+bytes,u->edit+hi,n-hi+1);memcpy(u->edit+lo,text,bytes);u->cursor=u->anchor=lo+bytes;u->select_all=false;return true;}
void lab_ui_copy_selection(const LabUi *u,char *out,size_t cap){size_t lo,hi;selection(u,&lo,&hi);if(lo==hi){lo=0;hi=strlen(u->edit);}snprintf(out,cap,"%.*s",(int)(hi-lo),u->edit+lo);}
unsigned lab_ui_block_layer(const LabUi *u,float x,float y){unsigned top=0;for(unsigned i=0;i<u->blocker_count;i++)if(u->blockers[i].layer>top&&lab_contains(u->blockers[i].rect,x,y))top=u->blockers[i].layer;return top;}
bool lab_ui_hit(const LabUi *u,const LabCanvas *c,LabRect r){return lab_contains(r,u->mouse_x,u->mouse_y)&&lab_contains(c->clip,u->mouse_x,u->mouse_y)&&u->layer>=lab_ui_block_layer(u,u->mouse_x,u->mouse_y);}
bool lab_ui_press(const LabUi *u,const LabCanvas *c,LabRect r){return u->clicked&&lab_contains(r,u->click_x,u->click_y)&&lab_contains(c->clip,u->click_x,u->click_y)&&u->layer>=lab_ui_block_layer(u,u->click_x,u->click_y);}
void lab_ui_push_blocker(LabUi *u,LabRect rect,LabRect panel,unsigned layer,unsigned overlay){if(u->next_blocker_count<8)u->next_blockers[u->next_blocker_count++]=(LabUiBlocker){rect,panel,layer,overlay};}
void lab_ui_push_scroll_region(LabUi *u,LabRect rect,unsigned layer){if(u->next_scroll_region_count<16)u->next_scroll_regions[u->next_scroll_region_count++]=(LabUiRegion){rect,layer};}
/* ui6: the tooltip of the control at a point is held hidden (a press, a menu opening). When the last frame had no tooltip there (a press before the pointer rested), the hold waits at the point
   and takes the control whose tooltip comes up under it. */
static void hold_tip(LabUi *u,float x,float y){u->tip_hold=true;u->tip_hold_rect=u->hover_label[0]&&lab_contains(u->tip_rect,x,y)?u->tip_rect:(LabRect){x,y,0,0};}
void lab_ui_overlay_open(LabUi *u,unsigned id,unsigned layer,bool modal){
    for(unsigned i=0;i<u->overlay_count;i++)if(u->overlays[i].id==id)return;
    if(u->overlay_count>=4)return;
    u->overlays[u->overlay_count++]=(LabUiOverlay){id,layer,modal,u->frame};
    lab_ui_clear_focus(u);
    hold_tip(u,u->mouse_x,u->mouse_y);   /* a menu that opens never sits under the tooltip of the button that opened it */
}
void lab_ui_overlay_close(LabUi *u,unsigned id){for(unsigned i=0;i<u->overlay_count;i++)if(u->overlays[i].id==id){u->overlay_count=i;return;}}
bool lab_ui_overlay_is_open(const LabUi *u,unsigned id){for(unsigned i=0;i<u->overlay_count;i++)if(u->overlays[i].id==id)return true;return false;}
bool lab_ui_modal_open(const LabUi *u){for(unsigned i=0;i<u->overlay_count;i++)if(u->overlays[i].modal)return true;return false;}
LabUiScroll *lab_ui_scroll(LabUi *u,unsigned id){
    LabUiScroll *oldest=&u->scrolls[0];
    for(unsigned i=0;i<32;i++){if(u->scrolls[i].id==id){u->scrolls[i].used=u->frame;return &u->scrolls[i];}if(u->scrolls[i].used<oldest->used)oldest=&u->scrolls[i];}
    *oldest=(LabUiScroll){.id=id,.used=u->frame};return oldest; /* the least recently used offset is evicted: a container nobody has drawn for a long time restarts at the top */
}
static bool scroll_region_at(const LabUi *u,float x,float y){unsigned block=lab_ui_block_layer(u,x,y);for(unsigned i=0;i<u->scroll_region_count;i++)if(u->scroll_regions[i].layer>=block&&lab_contains(u->scroll_regions[i].rect,x,y))return true;return false;}
void lab_ui_event(LabUi *u,const LabEvent *e){
    u->consumed=false;
    if(e->kind<=LAB_EVENT_SCROLL){u->mouse_x=e->x;u->mouse_y=e->y;}
    if(e->kind==LAB_EVENT_DOWN&&e->button==0){u->clicked=true;u->down=true;u->click_x=e->x;u->click_y=e->y;}
    if(e->kind==LAB_EVENT_DOWN)hold_tip(u,e->x,e->y);   /* a press hides the tooltip of its control until the pointer leaves it */
    if(e->kind==LAB_EVENT_UP&&e->button==0)u->down=false;
    if(e->kind==LAB_EVENT_BLUR){lab_ui_clear_focus(u);u->clicked=false;u->down=false;}
    /* An open overlay owns the pointer and the keyboard: the event-time cascades of old code must not see these events. UP, MOVE and BLUR always pass (a drag must be able to end anywhere). */
    if(e->kind==LAB_EVENT_DOWN&&(u->overlay_count||lab_ui_block_layer(u,e->x,e->y)))u->consumed=true;
    if((e->kind==LAB_EVENT_KEY||e->kind==LAB_EVENT_TEXT)&&lab_ui_modal_open(u))u->consumed=true;
    if(e->kind==LAB_EVENT_SCROLL){
        if(scroll_region_at(u,e->x,e->y)){u->wheel+=e->scroll;u->wheel_x=e->x;u->wheel_y=e->y;u->wheel_pending=true;u->consumed=true;}
        else if(lab_ui_block_layer(u,e->x,e->y))u->consumed=true;
    }
    if(e->kind==LAB_EVENT_KEY&&e->key==LAB_KEY_ESCAPE&&!u->focus&&u->overlay_count){u->overlay_count--;u->consumed=true;return;}
    if(e->kind==LAB_EVENT_SCROLL&&lab_contains(u->text_rect,e->x,e->y)&&!u->consumed)u->text_scroll=fmaxf(0,u->text_scroll-e->scroll*3);
    if(!u->focus){if(e->kind==LAB_EVENT_KEY&&e->key==LAB_KEY_TAB&&u->field_count)u->next_focus=u->fields[e->shift?u->field_count-1:0];return;}
    if(e->kind==LAB_EVENT_KEY){
        size_t n=strlen(u->edit);if(u->cursor>n)u->cursor=n;if(u->anchor>n)u->anchor=n;
        if(e->key==LAB_KEY_ESCAPE)lab_ui_clear_focus(u);
        else if(e->action==LAB_ACTION_SELECT_ALL||(e->ctrl&&e->key=='A')){u->select_all=true;u->anchor=0;u->cursor=n;}
        else if(e->key==LAB_KEY_LEFT||e->key==LAB_KEY_RIGHT||e->key==LAB_KEY_HOME||e->key==LAB_KEY_END){
            size_t lo,hi;selection(u,&lo,&hi);bool selected=lo!=hi;
            if(e->key==LAB_KEY_HOME)u->cursor=0;else if(e->key==LAB_KEY_END)u->cursor=n;
            else if(selected&&!e->shift)u->cursor=e->key==LAB_KEY_LEFT?lo:hi;
            else u->cursor=e->key==LAB_KEY_LEFT?previous(u->edit,u->cursor):next(u->edit,u->cursor);
            if(!e->shift)u->anchor=u->cursor;
            u->select_all=false;
        }else if(e->key==LAB_KEY_UP||e->key==LAB_KEY_DOWN){
            size_t start=u->cursor;while(start&&u->edit[start-1]!='\n'&&u->edit[start-1]!=';')start--;size_t column=u->cursor-start;
            if(e->key==LAB_KEY_UP&&start){size_t target=previous(u->edit,start),end=target;while(target&&u->edit[target-1]!='\n'&&u->edit[target-1]!=';')target--;u->cursor=target+column<end?target+column:end;}
            if(e->key==LAB_KEY_DOWN){size_t end=u->cursor;while(end<n&&u->edit[end]!='\n'&&u->edit[end]!=';')end++;if(end<n){size_t target=end+1;end=target;while(end<n&&u->edit[end]!='\n'&&u->edit[end]!=';')end++;u->cursor=target+column<end?target+column:end;}}
            while(u->cursor<n&&((unsigned char)u->edit[u->cursor]&0xc0)==0x80)u->cursor++;
            if(!e->shift)u->anchor=u->cursor;
            u->select_all=false;
        }else if(e->key==LAB_KEY_BACKSPACE||e->key==LAB_KEY_DELETE){
            size_t lo,hi;selection(u,&lo,&hi);if(lo==hi){if(e->key==LAB_KEY_BACKSPACE)u->anchor=previous(u->edit,u->cursor);else u->anchor=next(u->edit,u->cursor);}lab_ui_insert(u,"");
        }else if(e->key==LAB_KEY_ENTER&&!e->ctrl&&(u->text_id==7300||e->shift)&&u->focus==u->text_id)lab_ui_insert(u,"\n");
        else if(e->key==LAB_KEY_ENTER||e->key==LAB_KEY_TAB){u->commit=u->focus;snprintf(u->submitted,sizeof u->submitted,"%s",u->edit);if(e->key==LAB_KEY_TAB)for(size_t i=0;i<u->field_count;i++)if(u->fields[i]==u->focus)u->next_focus=u->fields[(i+u->field_count+(e->shift?-1:1))%u->field_count];}
        else if(e->key==LAB_KEY_PAGE_UP||e->key==LAB_KEY_PAGE_DOWN)u->text_scroll=fmaxf(0,u->text_scroll+(e->key==LAB_KEY_PAGE_UP?-12:12));
    }
    if(e->kind==LAB_EVENT_TEXT&&e->character>=32&&e->character!=127&&!e->ctrl){char text[5]={0};if(lab_utf8_encode(e->character,text))lab_ui_insert(u,text);}
}
void lab_ui_begin(LabUi *u){
    u->field_count=0;u->control_count=0;u->controls_overflow=false;u->tooltip[0]=0;u->tooltip_rect=(LabRect){0};u->text_rect=(LabRect){0};u->focus_seen=false;u->layer=0;
    /* A press outside the topmost open overlay dismisses it and is swallowed, decided here from the overlay drawn in the previous frame, before any widget can use the press. */
    if(u->clicked&&u->overlay_count){
        LabUiOverlay *top=&u->overlays[u->overlay_count-1];bool inside=false;
        for(unsigned i=0;i<u->blocker_count;i++)if(u->blockers[i].overlay==top->id&&lab_contains(u->blockers[i].panel,u->click_x,u->click_y))inside=true;
        if(!inside){u->overlay_count--;u->clicked=false;}
    }
}
void lab_ui_end(LabUi *u){
    if(u->clicked&&!u->claimed)lab_ui_clear_focus(u);
    /* a focused field of the layout engine that was not declared this frame (its overlay closed, its row left the list) cannot keep the keyboard */
    if(u->focus>=0x80000000u&&!u->focus_seen)lab_ui_clear_focus(u);
    u->clicked=false;u->claimed=false;u->commit=0;u->wheel=0;u->wheel_pending=false;
    memcpy(u->blockers,u->next_blockers,sizeof u->blockers);u->blocker_count=u->next_blocker_count;u->next_blocker_count=0;
    memcpy(u->scroll_regions,u->next_scroll_regions,sizeof u->scroll_regions);u->scroll_region_count=u->next_scroll_region_count;u->next_scroll_region_count=0;
    u->frame++;
}
static void record(LabUi *u,const LabCanvas *c,unsigned id,LabRect r,const char *label){
    if(u->control_count>=sizeof u->controls/sizeof u->controls[0]){u->controls_overflow=true;return;}
    LabUiControl *k=&u->controls[u->control_count++];k->id=id;k->rect=r;k->layer=u->layer;snprintf(k->label,sizeof k->label,"%s",label);
    float x=fmaxf(r.x,c->clip.x),y=fmaxf(r.y,c->clip.y),right=fminf(r.x+r.w,c->clip.x+c->clip.w),bottom=fminf(r.y+r.h,c->clip.y+c->clip.h);k->visible=right>x&&bottom>y;
}
void lab_ui_register(LabUi *u,const LabCanvas *c,unsigned id,LabRect r,const char *label){record(u,c,id,r,label);}
bool lab_ui_find(const LabUi *u,const char *label,unsigned id,LabRect *r){
    const LabUiControl *fallback=NULL;
    for(unsigned i=0;i<u->control_count;i++){const LabUiControl *k=&u->controls[i];
        if(!((id&&id==k->id)||(!id&&label&&!strcmp(label,k->label))))continue;
        if(k->visible&&k->layer>=lab_ui_block_layer(u,k->rect.x+k->rect.w*.5f,k->rect.y+k->rect.h*.5f)){*r=k->rect;return true;}
        if(!fallback)fallback=k;
    }
    if(fallback){*r=fallback->rect;return true;}return false;
}
void lab_ui_tooltip(LabUi *u,LabRect r,const char *text){if(lab_contains(r,u->mouse_x,u->mouse_y)&&u->layer>=lab_ui_block_layer(u,u->mouse_x,u->mouse_y)){snprintf(u->tooltip,sizeof u->tooltip,"%s",text);u->tooltip_rect=r;}}
void lab_ui_finish(LabUi *u,LabCanvas *c){
    if(strcmp(u->tooltip,u->hover_label)){snprintf(u->hover_label,sizeof u->hover_label,"%s",u->tooltip);u->hover_since=lab_monotonic_seconds();}
    u->tip_rect=u->tooltip[0]?u->tooltip_rect:(LabRect){0};u->tooltip_shown=false;
    /* held since a press or a menu that opened: released once the pointer is off that control; then the hover delay starts again */
    if(u->tip_hold&&u->tip_hold_rect.w<=0){   /* waiting at the point of the press: the control whose tooltip is there now, or no hold once the pointer has moved off the point */
        if(u->tooltip[0]&&lab_contains(u->tooltip_rect,u->tip_hold_rect.x,u->tip_hold_rect.y))u->tip_hold_rect=u->tooltip_rect;
        else if(hypotf(u->mouse_x-u->tip_hold_rect.x,u->mouse_y-u->tip_hold_rect.y)>4)u->tip_hold=false;}
    else if(u->tip_hold&&!lab_contains(u->tip_hold_rect,u->mouse_x,u->mouse_y)){u->tip_hold=false;u->hover_label[0]=0;}
    if(u->tip_hold||u->down)u->hover_since=lab_monotonic_seconds();   /* nothing while a button is held (a drag) */
    if(*u->tooltip&&lab_monotonic_seconds()-u->hover_since>.55){u->tooltip_shown=true;
        const LabDesign *d=lab_design();float w=fminf(400,lab_font_width(LAB_FONT_UI,u->tooltip,13)+26);char lines[8][160];unsigned count=0;const char *p=u->tooltip;
        while(*p&&count<8){size_t n=lab_font_fit(LAB_FONT_UI,p,13,w-24);if(!n)n=1;if(p[n]){size_t word=n;while(word>1&&p[word]!=' ')word--;if(word>1)n=word;}snprintf(lines[count++],160,"%.*s",(int)n,p);p+=n;while(*p==' ')p++;}
        float h=16+count*19;LabRect r={fmaxf(8,fminf(u->mouse_x+12,c->width-w-8)),fmaxf(8,fminf(u->mouse_y+24,c->height-h-8)),w,h};lab_round_rect(c,r,5,d->border_strong);lab_round_rect(c,lab_inset(r,1),4,d->raised);
        for(unsigned i=0;i<count;i++)lab_text_size(c,r.x+12,r.y+8+19*i,lines[i],d->text,13,LAB_FONT_UI);
    }
}
static void readable(char *out,size_t cap,const char *s){bool lowercase=false;for(const char *p=s;*p;p++)if(islower((unsigned char)*p)){lowercase=true;break;}snprintf(out,cap,"%s",s);if(!lowercase&&strlen(out)>3&&strncmp(s,"ADC",3)&&strncmp(s,"PWM",3)&&strncmp(s,"GPIO",4)&&strncmp(s,"DAC",3)&&strncmp(s,"DC",2)&&strncmp(s,"I/O",3))for(size_t i=1;out[i];i++)out[i]=(char)tolower((unsigned char)out[i]);}
bool lab_ui_icon_button(LabUi *u,LabCanvas *c,LabRect r,LabIcon icon,const char *label,const char *help,bool selected){
    const LabDesign *d=lab_design();bool hover=lab_ui_hit(u,c,r);record(u,c,0,r,help?help:label);lab_ui_tooltip(u,r,help?help:label);
    lab_round_rect(c,r,d->radius,d->border);lab_round_rect(c,lab_inset(r,1),d->radius-1,selected?d->selection:hover?d->hover:d->raised);
    if(selected)lab_rect(c,(LabRect){r.x+8,r.y+r.h-2,r.w-16,2},d->accent);
    float x=r.x+10;if(icon){lab_icon(c,icon,(LabRect){x,r.y+(r.h-17)/2,17,17},selected?d->accent:d->muted);x+=24;}
    if(label&&*label){char display[256];readable(display,sizeof display,label);lab_text_fit(c,(LabRect){x,r.y+(r.h-d->body)/2-1,fmaxf(0,r.x+r.w-8-x),d->body+4},display,selected?d->accent:d->text,d->body,LAB_FONT_UI);}
    if(lab_ui_press(u,c,r)){u->claimed=true;lab_ui_clear_focus(u);return true;}return false;
}
bool lab_ui_button(LabUi *u,LabCanvas *c,LabRect r,const char *label,bool selected){const char *display=label;
    if(!strcmp(label,"Generate FEM"))display="Mesh";
    else if(!strcmp(label,"Refine / solve"))display="Refine";
    else if(!strcmp(label,"Mesh edges"))display="Edges";
    else if(!strcmp(label,"FEM nodes"))display="Nodes";
    else if(!strcmp(label,"Normals/frame"))display="Normals";
    return lab_ui_icon_button(u,c,r,LAB_ICON_NONE,display,label,selected);}
bool lab_ui_toggle(LabUi *u,LabCanvas *c,LabRect r,const char *label,bool *value){bool hit=lab_ui_icon_button(u,c,r,*value?LAB_ICON_CHECK:LAB_ICON_NONE,label,label,*value);if(hit)*value=!*value;return hit;}
bool lab_ui_section(LabUi *u,LabCanvas *c,unsigned id,LabRect r,const char *label,LabIcon icon){unsigned i=0;while(i<u->section_count&&u->section_ids[i]!=id)i++;if(i==u->section_count&&i<64){u->section_ids[i]=id;u->section_closed[i]=false;u->section_count++;}if(i>=64)return true;bool open=!u->section_closed[i];const LabDesign *d=lab_design();lab_rect(c,(LabRect){r.x,r.y+r.h-1,r.w,1},d->border);lab_icon(c,open?LAB_ICON_DOWN:LAB_ICON_CHEVRON,(LabRect){r.x,r.y+8,14,14},d->muted);lab_icon(c,icon,(LabRect){r.x+21,r.y+7,16,16},d->muted);lab_text_fit(c,(LabRect){r.x+45,r.y+7,r.w-45,20},label,d->text,d->body,LAB_FONT_UI);record(u,c,id,r,label);if(lab_ui_press(u,c,r)){u->claimed=true;u->section_closed[i]=!u->section_closed[i];}return !u->section_closed[i];}
bool lab_ui_tree_row(LabUi *u,LabCanvas *c,LabRect r,LabIcon icon,const char *label,unsigned depth,bool selected,bool expanded,bool warning){const LabDesign *d=lab_design();bool hover=lab_ui_hit(u,c,r);if(selected||hover)lab_round_rect(c,r,5,selected?d->selection:d->hover);if(selected)lab_rect(c,(LabRect){r.x,r.y+6,2,r.h-12},d->accent);float x=r.x+8+depth*14;lab_icon(c,expanded?LAB_ICON_DOWN:LAB_ICON_CHEVRON,(LabRect){x,r.y+9,12,12},d->muted);lab_icon(c,icon,(LabRect){x+17,r.y+7,16,16},warning?d->warning:selected?d->accent:d->muted);lab_text_fit(c,(LabRect){x+41,r.y+7,fmaxf(0,r.x+r.w-x-49),20},label,d->text,14,LAB_FONT_UI);if(warning)lab_icon(c,LAB_ICON_WARNING,(LabRect){r.x+r.w-18,r.y+9,12,12},d->warning);record(u,c,0,r,label);lab_ui_tooltip(u,r,label);if(lab_ui_press(u,c,r)){u->claimed=true;lab_ui_clear_focus(u);return true;}return false;}
static bool focus_field(LabUi *u,const LabCanvas *c,unsigned id,LabRect r,const char *value){
    if(u->field_count<96)u->fields[u->field_count++]=id;
    record(u,c,id,r,"");
    if(lab_ui_press(u,c,r)||u->next_focus==id){u->claimed=true;if(u->focus!=id){u->focus=id;snprintf(u->edit,sizeof u->edit,"%s",value);u->cursor=strlen(u->edit);u->anchor=0;u->select_all=true;}u->next_focus=0;}if(u->focus==id)u->focus_seen=true;return u->focus==id;
}
static bool submit(LabUi *u,unsigned id,char *out,size_t cap){if(u->commit!=id)return false;snprintf(out,cap,"%s",u->submitted);u->commit=0;u->select_all=true;u->anchor=0;u->cursor=strlen(u->edit);return true;}
static LabRect intersection(LabRect a,LabRect b){float x=fmaxf(a.x,b.x),y=fmaxf(a.y,b.y);return (LabRect){x,y,fmaxf(0,fminf(a.x+a.w,b.x+b.w)-x),fmaxf(0,fminf(a.y+a.h,b.y+b.h)-y)};}
bool lab_ui_field_display(LabUi *u,LabCanvas *c,unsigned id,LabRect r,const char *value,const char *display,LabFontFace shown_face,char *out,size_t cap){
    bool focus=focus_field(u,c,id,r,value);const LabDesign *d=lab_design();lab_round_rect(c,r,5,focus?d->accent:d->border);lab_round_rect(c,lab_inset(r,1),4,d->raised);
    const char *text=focus?u->edit:value;float size=d->t_body;LabFontFace face=display?shown_face:LAB_FONT_UI;LabRect content={r.x+8,r.y+(r.h-size)/2-1,fmaxf(0,r.w-16),size+4};LabRect old=c->clip;c->clip=intersection(content,old);
    size_t lo,hi;selection(u,&lo,&hi);char prefix[1024];float offset=0;
    if(focus){snprintf(prefix,sizeof prefix,"%.*s",(int)u->cursor,text);float caret=lab_font_width(face,prefix,size);offset=fmaxf(0,caret-content.w+2);
        snprintf(prefix,sizeof prefix,"%.*s",(int)lo,text);float l=lab_font_width(face,prefix,size);snprintf(prefix,sizeof prefix,"%.*s",(int)hi,text);float h=lab_font_width(face,prefix,size);
        if(hi>lo)lab_rect(c,(LabRect){content.x+l-offset,content.y,h-l,size+3},d->selection);
        lab_text_size(c,content.x-offset,content.y,text,d->text,size,face);if(fmod(lab_monotonic_seconds(),1)<.6)lab_rect(c,(LabRect){content.x+caret-offset,content.y,1.5f,size+2},d->accent);
    }else lab_text_fit(c,content,display?display:text,d->text,size,face);c->clip=old;
    lab_ui_tooltip(u,r,"Enter to apply · Escape to cancel · Tab for next field");return submit(u,id,out,cap);
}
bool lab_ui_field(LabUi *u,LabCanvas *c,unsigned id,LabRect r,const char *value,char *out,size_t cap){return lab_ui_field_display(u,c,id,r,value,NULL,LAB_FONT_UI,out,cap);}
void lab_ui_text_diagnostic(LabUi *u,long byte,const char *text){u->diag_at=byte<0?0:(size_t)byte+1;snprintf(u->diag_text,sizeof u->diag_text,"%s",byte<0||!text?"":text);}
bool lab_ui_textarea(LabUi *u,LabCanvas *c,unsigned id,LabRect r,const char *value,char *out,size_t cap){
    bool focus=focus_field(u,c,id,r,value);const LabDesign *d=lab_design();u->text_rect=r;u->text_id=id;lab_round_rect(c,r,6,focus?d->accent:d->border);lab_round_rect(c,lab_inset(r,1),5,d->raised);
    bool code=r.h>120;const char *source=focus?u->edit:value;float size=code?d->t_mono:d->t_body,line_height=roundf(size*1.5f);LabFontFace face=code?LAB_FONT_MONO:LAB_FONT_UI;
    float gutter=code?ceilf(lab_font_width(LAB_FONT_MONO,"000",d->t_caption))+24:0,x0=r.x+(code?gutter+12:12),x=x0,y=r.y+12-floorf(u->text_scroll)*line_height;
    if(code){lab_rect(c,(LabRect){r.x+1,r.y+1,gutter,r.h-2},d->secondary);lab_rect(c,(LabRect){r.x+1+gutter,r.y+1,1,r.h-2},d->border);}
    LabRect old=c->clip;c->clip=intersection(lab_inset(r,3),old);size_t lo,hi;selection(u,&lo,&hi);unsigned line=1;bool first=true;
    bool pending=false;float flag_y=0;   /* the line that carries the diagnostic: the message goes after its last character */
    float number_lift=code?lab_font_ascent(LAB_FONT_MONO,size)-lab_font_ascent(LAB_FONT_MONO,d->t_caption):0;
    #define END_LINE() do{if(pending){float left=x+16,width=r.x+r.w-12-left;if(width>96)lab_text_fit(c,(LabRect){left,flag_y,width,size+4},u->diag_text,d->error,d->t_caption,LAB_FONT_UI);pending=false;}}while(0)
    for(size_t i=0,n=strlen(source);i<=n;){
        if(first&&code){char number[24];snprintf(number,sizeof number,"%u",line);if(y>=r.y&&y+size<r.y+r.h)lab_text_size(c,r.x+gutter-12-lab_font_width(LAB_FONT_MONO,number,d->t_caption),y+number_lift,number,d->muted,d->t_caption,LAB_FONT_MONO);first=false;}
        if(focus&&i==u->cursor&&y>=r.y&&y+size<r.y+r.h)lab_rect(c,(LabRect){x,y,1.5f,size+3},d->accent);
        if(i==n){if(code&&u->diag_at&&i==u->diag_at-1){float w=size*.6f;for(float k=0;k<w;k+=3)lab_line_2d(c,x+k,y+size+3+((int)(k/3)&1),x+fminf(w,k+3),y+size+3+(((int)(k/3)+1)&1),1.2f,d->error);lab_circle(c,r.x+10,y+size*.5f,3,d->error);pending=true;flag_y=y;}END_LINE();break;}
        uint32_t cp;size_t bytes=lab_utf8_decode(source+i,n-i,&cp);if(!bytes){bytes=1;cp=0xfffd;}float advance=lab_font_glyph(face,cp,size).advance;
        if(code&&cp==' '&&x==x0)advance=0;   /* a space that would start a line (after the break at ';') takes no room */
        if(x+advance>r.x+r.w-12){END_LINE();x=x0;y+=line_height;line++;first=true;}
        if(code&&u->diag_at&&i==u->diag_at-1){float w=fmaxf(advance,size*.6f);for(float k=0;k<w;k+=3)lab_line_2d(c,x+k,y+size+3+((int)(k/3)&1),x+fminf(w,k+3),y+size+3+(((int)(k/3)+1)&1),1.2f,d->error);
            lab_circle(c,r.x+10,y+size*.5f,3,d->error);pending=true;flag_y=y;}
        char ch[5]={0};memcpy(ch,source+i,bytes);LabColor color=d->text;if(code){if(isdigit((unsigned char)source[i])||source[i]=='.')color=d->plot[1];else if(source[i]=='_'||isalpha((unsigned char)source[i]))color=d->plot[0];else if(strchr("+-*/=<>!",source[i]))color=d->plot[3];}
        if(y>=r.y&&y+size<r.y+r.h){if(focus&&i>=lo&&i<hi)lab_rect(c,(LabRect){x,y,advance,size+4},d->selection);if(cp!='\n')lab_text_size(c,x,y,ch,color,size,face);}
        x+=advance;if(cp=='\n'||(code&&cp==';')){END_LINE();x=x0;y+=line_height;line++;first=true;}i+=bytes;
    }
    #undef END_LINE
    u->text_scroll=fminf(u->text_scroll,fmaxf(0,line-(r.h-24)/line_height));c->clip=old;lab_ui_tooltip(u,r,code?"Enter adds a line · Cmd+Enter validates · Arrow keys move the caret":"Enter applies · Escape cancels");return submit(u,id,out,cap);
}

bool lab_ui_enabled_button(LabUi *u,LabCanvas *c,LabRect r,const char *label,bool enabled){
    if(enabled)return lab_ui_button(u,c,r,label,false);
    lab_round_rect(c,r,lab_design()->radius,lab_design()->secondary);
    lab_text_fit(c,(LabRect){r.x+10,r.y+6,r.w-20,r.h-8},label,lab_design()->disabled,14,LAB_FONT_UI);
    lab_ui_tooltip(u,r,"Unavailable in the current state");return false;
}
bool lab_ui_quantity(LabUi *u,LabCanvas *c,unsigned id,LabRect r,double *value,const char *unit){
    char raw[96],out[128],display[96];snprintf(raw,sizeof raw,"%.17g %s",*value,unit);
    lab_format_quantity(display,sizeof display,*value,unit);
    /* the formatted value is what is drawn; the raw %.17g text only seeds the editor (it used to be drawn first and painted over, L21) */
    bool edited=lab_ui_field_display(u,c,id,r,raw,display,LAB_FONT_MONO,out,sizeof out);
    if(edited){double parsed;if(lab_parse_quantity(out,unit,&parsed)){*value=parsed;return true;}u->quantity_error=true;}
    return false;
}
