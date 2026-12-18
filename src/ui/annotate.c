#include "lab/annotate.h"
#include "lab/design.h"
#include "lab/ui.h"
#include <math.h>
#include <string.h>

typedef struct { float dx,dy; } Direction;
static const Direction directions[]={{1,-1},{-1,-1},{1,1},{-1,1},{0,-1},{0,1},{1,0},{-1,0}};
static const float distances[]={30,52,78};
static const float offsets[]={26,-26,46,-46,70,-70};
enum { MARGIN=4 };

void lab_annot_begin(LabAnnotations *s,LabRect viewport,float text_size){*s=(LabAnnotations){.viewport=viewport,.text_size=fmaxf(13,text_size)};}
int lab_annot_add(LabAnnotations *s,const LabAnnotation *a){
    if(s->count>=LAB_ANNOT_MAX)return -1;
    LabAnnotation *out=&s->items[s->count];*out=*a;out->visible=false;out->text[sizeof out->text-1]=0;return (int)s->count++;
}
void lab_annot_avoid(LabAnnotations *s,LabRect r){if(s->reserved_count<LAB_ANNOT_RESERVED_MAX)s->reserved[s->reserved_count++]=r;}

static float overlap_area(LabRect a,LabRect b){
    float w=fminf(a.x+a.w,b.x+b.w)-fmaxf(a.x,b.x),h=fminf(a.y+a.h,b.y+b.h)-fmaxf(a.y,b.y);
    return w>0&&h>0?w*h:0;
}
static float outside_area(LabRect r,LabRect box){return r.w*r.h-overlap_area(r,box);}
static LabRect pill(const LabAnnotations *s,const char *text){
    float size=s->text_size;return (LabRect){0,0,lab_font_width(LAB_FONT_UI,text,size)+16,roundf(size*1.3f)+8};
}
static float cost(const LabAnnotations *s,const LabRect *placed,unsigned placed_count,LabRect r){
    LabRect box={s->viewport.x+MARGIN,s->viewport.y+MARGIN,fmaxf(0,s->viewport.w-2*MARGIN),fmaxf(0,s->viewport.h-2*MARGIN)};
    float total=outside_area(r,box)*4;
    for(unsigned i=0;i<placed_count;i++)total+=overlap_area(r,placed[i]);
    for(unsigned i=0;i<s->reserved_count;i++)total+=overlap_area(r,s->reserved[i]);
    return total<1?0:total; /* below one square point is rounding of the rectangle arithmetic */
}
/* Nearest point of the rectangle to (x,y): the end of a leader line. */
static void nearest(LabRect r,float x,float y,float *ox,float *oy){*ox=fminf(r.x+r.w,fmaxf(r.x,x));*oy=fminf(r.y+r.h,fmaxf(r.y,y));}

static bool place_point(const LabAnnotations *s,LabAnnotation *a,const LabRect *placed,unsigned placed_count,float *best_cost){
    LabRect size=pill(s,a->text),best=size;float best_value=INFINITY;
    for(unsigned d=0;d<3;d++)for(unsigned k=0;k<8;k++){
        float sx=directions[k].dx,sy=directions[k].dy,dist=distances[d];
        LabRect r=size;
        r.x=a->ax+(sx>0?dist:sx<0?-dist-size.w:-size.w*.5f);
        r.y=a->ay+(sy>0?dist:sy<0?-dist-size.h:-size.h*.5f);
        float value=cost(s,placed,placed_count,r);
        if(value<best_value){best_value=value;best=r;if(value==0)goto done;}
    }
done:
    a->rect=best;nearest(best,a->ax,a->ay,&a->lx1,&a->ly1);a->lx0=a->ax;a->ly0=a->ay;*best_cost=best_value;return best_value==0;
}
static bool place_dimension(const LabAnnotations *s,LabAnnotation *a,const LabRect *placed,unsigned placed_count,float *best_cost){
    LabRect size=pill(s,a->text),best=size;float best_value=INFINITY,bx0=0,by0=0,bx1=0,by1=0;
    float dx=a->bx-a->ax,dy=a->by-a->ay,length=hypotf(dx,dy);
    float nx=length>.001f?-dy/length:0,ny=length>.001f?dx/length:-1;
    if(ny>0||(ny==0&&nx<0)){nx=-nx;ny=-ny;} /* the first candidate offsets upwards */
    for(unsigned k=0;k<6;k++){
        float off=offsets[k];float x0=a->ax+nx*off,y0=a->ay+ny*off,x1=a->bx+nx*off,y1=a->by+ny*off;
        LabRect r=size;r.x=(x0+x1)*.5f-size.w*.5f;r.y=(y0+y1)*.5f-size.h*.5f;
        float value=cost(s,placed,placed_count,r);
        if(value<best_value){best_value=value;best=r;bx0=x0;by0=y0;bx1=x1;by1=y1;if(value==0)break;}
    }
    a->rect=best;a->lx0=bx0;a->ly0=by0;a->lx1=bx1;a->ly1=by1;*best_cost=best_value;return best_value==0;
}
void lab_annot_place(LabAnnotations *s,const LabCamera *camera){
    unsigned order[LAB_ANNOT_MAX];
    for(unsigned i=0;i<s->count;i++){
        LabAnnotation *a=&s->items[i];double x,y;order[i]=i;a->visible=false;
        bool ok=lab_camera_project(camera,s->viewport,a->a,&x,&y);a->ax=(float)x;a->ay=(float)y;
        if(a->kind==LAB_ANNOT_DIMENSION){bool ok2=lab_camera_project(camera,s->viewport,a->b,&x,&y);a->bx=(float)x;a->by=(float)y;ok=ok&&ok2;}
        else{a->bx=a->ax;a->by=a->ay;}
        a->visible=ok;
        if(ok){
            /* an anchor inside the viewport is required for labels; a dimension may run partly off screen but not entirely */
            bool in_a=lab_contains(s->viewport,a->ax,a->ay),in_b=lab_contains(s->viewport,a->bx,a->by);
            a->visible=a->kind==LAB_ANNOT_DIMENSION?(in_a||in_b):in_a;
        }
    }
    /* highest priority first, creation order within a priority (insertion sort keeps it stable) */
    for(unsigned i=1;i<s->count;i++){unsigned v=order[i];int j=(int)i-1;while(j>=0&&s->items[order[j]].priority<s->items[v].priority){order[j+1]=order[j];j--;}order[j+1]=v;}
    LabRect placed[LAB_ANNOT_MAX];unsigned placed_count=0;
    for(unsigned n=0;n<s->count;n++){
        LabAnnotation *a=&s->items[order[n]];if(!a->visible)continue;
        float value;bool clear=a->kind==LAB_ANNOT_DIMENSION?place_dimension(s,a,placed,placed_count,&value):place_point(s,a,placed,placed_count,&value);
        if(!clear&&a->priority<LAB_ANNOT_PINNED){a->visible=false;continue;}
        /* a pinned label that found no free place is kept inside the viewport at its least bad position */
        LabRect box={s->viewport.x+MARGIN,s->viewport.y+MARGIN,fmaxf(0,s->viewport.w-2*MARGIN),fmaxf(0,s->viewport.h-2*MARGIN)};
        float dx=0,dy=0;
        if(a->rect.x<box.x)dx=box.x-a->rect.x;else if(a->rect.x+a->rect.w>box.x+box.w)dx=box.x+box.w-a->rect.x-a->rect.w;
        if(a->rect.y<box.y)dy=box.y-a->rect.y;else if(a->rect.y+a->rect.h>box.y+box.h)dy=box.y+box.h-a->rect.y-a->rect.h;
        a->rect.x+=dx;a->rect.y+=dy;
        placed[placed_count++]=a->rect;
    }
}
unsigned lab_annot_hit(const LabAnnotations *s,float x,float y){
    for(unsigned i=s->count;i-->0;){const LabAnnotation *a=&s->items[i];if(a->visible&&a->id&&lab_contains(a->rect,x,y))return a->id;}
    for(unsigned i=s->count;i-->0;){
        const LabAnnotation *a=&s->items[i];if(!a->visible||!a->id)continue;
        float dx=a->lx1-a->lx0,dy=a->ly1-a->ly0,l2=dx*dx+dy*dy;if(l2<.01f)continue;
        float t=fmaxf(0,fminf(1,((x-a->lx0)*dx+(y-a->ly0)*dy)/l2));
        if(hypotf(x-a->lx0-t*dx,y-a->ly0-t*dy)<=4)return a->id;
    }
    return 0;
}
void lab_annot_draw(const LabAnnotations *s,LabCanvas *c,unsigned hovered,unsigned selected){
    const LabDesign *d=lab_design();
    for(unsigned i=0;i<s->count;i++){
        const LabAnnotation *a=&s->items[i];if(!a->visible)continue;
        bool active=a->id&&(a->id==hovered||a->id==selected);LabColor line=active?d->accent:d->info;
        if(a->kind==LAB_ANNOT_DIMENSION){
            lab_line_2d(c,a->ax,a->ay,a->lx0,a->ly0,1,line);lab_line_2d(c,a->bx,a->by,a->lx1,a->ly1,1,line);
            lab_line_2d(c,a->lx0,a->ly0,a->lx1,a->ly1,1.4f,line);
            float dx=a->lx1-a->lx0,dy=a->ly1-a->ly0,l=hypotf(dx,dy);
            if(l>.5f){float nx=-dy/l*4,ny=dx/l*4;lab_line_2d(c,a->lx0-nx,a->ly0-ny,a->lx0+nx,a->ly0+ny,1.4f,line);lab_line_2d(c,a->lx1-nx,a->ly1-ny,a->lx1+nx,a->ly1+ny,1.4f,line);}
        }else{
            lab_line_2d(c,a->lx0,a->ly0,a->lx1,a->ly1,1.2f,line);lab_circle(c,a->ax,a->ay,3,line);
        }
        LabRect r=a->rect;lab_round_rect(c,r,r.h*.5f,line);lab_round_rect(c,lab_inset(r,1),r.h*.5f-1,active?d->selection:d->raised);
        lab_text_fit(c,(LabRect){r.x+8,r.y+4,r.w-16,r.h-8},a->text,d->text,s->text_size,LAB_FONT_UI);
    }
}
