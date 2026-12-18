#include "nonlinear_curves_view.h"
#include "engineering_fields.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Drawing of the equilibrium-path chart. The data and its rules are in nonlinear_curves.c; nothing here decides what is stable, critical or complete. */
static LabColor faded(LabColor c,float a){c.a*=a;return c;}
static LabColor stability_color(unsigned stability){const LabDesign *d=lab_design();return stability==LAB_STABILITY_STABLE?d->success:stability==LAB_STABILITY_UNSTABLE?d->error:d->muted;}
static LabColor end_color(LabCurveEnd end){const LabDesign *d=lab_design();return end==LAB_CURVE_END_COMPLETE?d->success:end==LAB_CURVE_END_CRITICAL?d->warning:d->error;}
/* A segment of a styled polyline: `on` / `off` pixels of dash pattern (off = 0: solid); the phase runs on across the vertices so that a dash is not restarted at every point. */
static void styled_segment(LabCanvas *c,float x0,float y0,float x1,float y1,float width,LabColor color,float on,float off,float *phase){
    float dx=x1-x0,dy=y1-y0,length=hypotf(dx,dy);if(length<1e-3f)return;
    if(off<=0){lab_line_2d(c,x0,y0,x1,y1,width,color);return;}
    float period=on+off,position=0;
    while(position<length){
        float p=fmodf(*phase,period);
        if(p<on){float piece=fminf(on-p,length-position);lab_line_2d(c,x0+dx*position/length,y0+dy*position/length,x0+dx*(position+piece)/length,y0+dy*(position+piece)/length,width,color);position+=piece;*phase+=piece;}
        else{float skip=fminf(period-p,length-position);position+=skip;*phase+=skip;}
    }
}
static void stability_style(unsigned stability,float *width,float *on,float *off){
    if(stability==LAB_STABILITY_STABLE){*width=2.6f;*on=1;*off=0;}
    else if(stability==LAB_STABILITY_UNSTABLE){*width=2.6f;*on=9;*off=6;}
    else{*width=2.2f;*on=2;*off=5;}
}
static void draw_run(LabCanvas *c,const LabPlotTransform *t,const LabCurveModel *m,const LabCurveRun *run,float alpha){
    float width,on,off,phase=0;stability_style(run->stability,&width,&on,&off);LabColor color=faded(stability_color(run->stability),alpha);
    bool have=false;float px=0,py=0;
    for(size_t i=0;i<run->count;i++){
        const LabCurvePoint *p=m->points+run->first+i;float qx,qy;
        if(!lab_plot_point(t,p->x,p->y,&qx,&qy)){have=false;continue;}
        if(have)styled_segment(c,px,py,qx,qy,width,color,on,off,&phase);
        px=qx;py=qy;have=true;
    }
    if(run->count==1&&have)lab_circle(c,px,py,width,color);
}
static void ring(LabCanvas *c,float x,float y,float r,float width,LabColor color){
    for(unsigned i=0;i<16;i++){float a=(float)i*.39269908f,b=(float)(i+1)*.39269908f;lab_line_2d(c,x+r*cosf(a),y+r*sinf(a),x+r*cosf(b),y+r*sinf(b),width,color);}
}
/* One marker shape per kind, readable in one colour: circle limit point, diamond simple bifurcation, square multiple bifurcation, ring "?" indeterminate. */
static void draw_marker_shape(LabCanvas *c,float x,float y,unsigned kind,LabColor color,float radius){
    const LabDesign *d=lab_design();
    if(kind==LAB_CRITICAL_LIMIT_POINT){lab_circle(c,x,y,radius,color);lab_circle(c,x,y,radius-3,d->raised);lab_circle(c,x,y,radius-5,color);}
    else if(kind==LAB_CRITICAL_SIMPLE_BIFURCATION||kind==LAB_CURVE_MARKER_INERTIA){
        float r=radius+2;lab_line_2d(c,x,y-r,x+r,y,2.4f,color);lab_line_2d(c,x+r,y,x,y+r,2.4f,color);lab_line_2d(c,x,y+r,x-r,y,2.4f,color);lab_line_2d(c,x-r,y,x,y-r,2.4f,color);lab_circle(c,x,y,2.6f,color);}
    else if(kind==LAB_CRITICAL_MULTIPLE_BIFURCATION){
        float r=radius;lab_line_2d(c,x-r,y-r,x+r,y-r,2.4f,color);lab_line_2d(c,x+r,y-r,x+r,y+r,2.4f,color);lab_line_2d(c,x+r,y+r,x-r,y+r,2.4f,color);lab_line_2d(c,x-r,y+r,x-r,y-r,2.4f,color);lab_rect(c,(LabRect){x-2.5f,y-2.5f,5,5},color);}
    else{ring(c,x,y,radius,2.2f,color);lab_text_size(c,x-3.5f,y-7,"?",color,13,LAB_FONT_UI);}
}
static const char *marker_short_name(unsigned kind){return kind==LAB_CRITICAL_LIMIT_POINT?"limit point":kind==LAB_CRITICAL_SIMPLE_BIFURCATION?"simple bifurcation":kind==LAB_CRITICAL_MULTIPLE_BIFURCATION?"multiple bifurcation (cluster)":kind==LAB_CURVE_MARKER_INERTIA?"inertia change (not classified)":"indeterminate";}
void lab_curve_view_destroy(LabCurveView *v){if(!v)return;lab_curve_free(&v->model);memset(v,0,sizeof *v);}
bool lab_curve_view_marker_position(const LabCurveView *v,size_t marker,float *x,float *y){
    if(!v||!v->built||marker>=v->model.marker_count)return false;
    const LabCurveMarker *k=v->model.markers+marker;return lab_plot_point(&v->transform,k->x,k->y,x,y);
}
static bool axis_available(const LabNonlinearResult *n,LabCurveX x){
    if(x==LAB_CURVE_X_ARC_LENGTH)return n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH;
    if(x==LAB_CURVE_X_CONTROL){for(size_t i=0;i<n->increment_count;i++)if(n->increments[i].accepted&&n->increments[i].displacement!=0)return true;return false;}
    return true;
}
static LabCurveX next_axis(const LabNonlinearResult *n,LabCurveX x){for(unsigned i=1;i<=LAB_CURVE_X_COUNT;i++){LabCurveX candidate=(LabCurveX)((x+i)%LAB_CURVE_X_COUNT);if(axis_available(n,candidate))return candidate;}return x;}
static void ensure_model(LabCurveView *v,const LabNonlinearResult *n){
    if(v->source!=n){lab_curve_free(&v->model);v->built=false;v->source=n;v->x=lab_curve_default_x(n);v->y=lab_curve_default_y(n);v->branch=LAB_CURVE_BRANCH_ALL;v->marker=SIZE_MAX;}
    if(v->built&&v->source_increments==n->increment_count&&v->built_x==v->x&&v->built_y==v->y)return;
    lab_curve_free(&v->model);v->built=false;
    if(lab_curve_build(n,v->x,v->y,&v->model).code)return;
    v->built=true;v->source_increments=n->increment_count;v->built_x=v->x;v->built_y=v->y;
    if(v->marker!=SIZE_MAX&&v->marker>=v->model.marker_count)v->marker=SIZE_MAX;
    if(v->marker==SIZE_MAX&&v->model.marker_count)v->marker=0;
}
/* Wrapped text inside a width, returns the next y. */
static float paragraph(LabCanvas *c,float x,float y,float width,const char *text,LabColor color,float size,float leading,unsigned max_lines){
    const char *p=text;unsigned lines=0;
    while(*p&&lines<max_lines){
        size_t n=lab_font_fit(LAB_FONT_UI,p,size,width);if(!n)n=1;
        if(p[n]){size_t word=n;while(word>1&&p[word]!=' ')word--;if(word>1)n=word;}
        char line[320];if(n>=sizeof line)n=sizeof line-1;memcpy(line,p,n);line[n]=0;
        lab_text_size(c,x,y,line,color,size,LAB_FONT_UI);y+=leading;p+=n;while(*p==' ')p++;lines++;
    }
    return y;
}
void lab_curve_view_draw(LabApp *a,LabCurveView *v,const LabNonlinearResult *n,LabRect area){
    const LabDesign *d=lab_design();LabCanvas *c=&a->canvas;
    if(!n||area.w<420||area.h<300)return;
    ensure_model(v,n);
    lab_round_rect(c,area,d->radius,d->surface);
    if(!v->built){lab_text_size(c,area.x+16,area.y+16,"The equilibrium path of this result cannot be drawn.",d->warning,14,LAB_FONT_UI);return;}
    const LabCurveModel *m=&v->model;
    float x=area.x+14,right=area.x+area.w-14,y=area.y+12;
    /* header: title, then the controls in a row that wraps */
    lab_text_size(c,x,y+4,"Equilibrium path",d->text,15,LAB_FONT_UI);
    float cx=x+136,row=y;v->leave=false;
    char label[200];
    #define PLACE(width,rect) LabRect rect;{float w_=(width);if(cx+w_>right){cx=x;row+=30;}rect=(LabRect){cx,row,w_,26};cx+=w_+6;}
    {PLACE(104,r);if(lab_ui_button(&a->ui,c,r,"Other views",false))v->leave=true;}
    snprintf(label,sizeof label,"x: %s%s%s",lab_curve_x_name(m->xaxis),*lab_curve_x_unit(m->xaxis)?" ":"",lab_curve_x_unit(m->xaxis));
    {PLACE(lab_font_width(LAB_FONT_UI,label,14)+40,r);if(lab_ui_button(&a->ui,c,r,label,false)){v->x=next_axis(n,v->x);ensure_model(v,n);m=&v->model;}}
    snprintf(label,sizeof label,"y: %s",lab_curve_y_name(m->yaxis));
    {PLACE(lab_font_width(LAB_FONT_UI,label,14)+40,r);if(lab_ui_button(&a->ui,c,r,label,false))v->y=(LabCurveY)((v->y+1)%LAB_CURVE_Y_COUNT);}
    if(m->branch_mask>1){
        {PLACE(60,r);if(lab_ui_button(&a->ui,c,r,"All",v->branch==LAB_CURVE_BRANCH_ALL))v->branch=LAB_CURVE_BRANCH_ALL;}
        static const char *const chip[]={"Fundamental","+mode","−mode"};
        for(unsigned b=0;b<LAB_ARC_BRANCH_LIMIT;b++)if(m->branch_mask&(1u<<b)){PLACE(lab_font_width(LAB_FONT_UI,chip[b],14)+40,r);if(lab_ui_button(&a->ui,c,r,chip[b],v->branch==b))v->branch=b;}
    }
    if(m->rejected_count){PLACE(160,r);char text[64];snprintf(text,sizeof text,"Rejected × %zu",m->rejected_count);lab_ui_toggle(&a->ui,c,r,text,&v->rejected);}
    y=row+36;
    /* the ending: a banner the colour of the ending, never green unless the path is complete */
    {
        LabColor color=end_color(m->end);float height=22+(m->detail[0]?36:0);
        lab_round_rect(c,(LabRect){x,y,right-x,height},5,d->secondary);lab_rect(c,(LabRect){x,y,4,height},color);
        lab_text_fit(c,(LabRect){x+14,y+3,right-x-24,20},m->headline,color,14,LAB_FONT_UI);
        if(m->detail[0])paragraph(c,x+14,y+25,right-x-26,m->detail,d->muted,12,16,2);
        y+=height+8;
    }
    /* plot */
    /* The legend and the list of critical points need height; in a short area (a small window, Large text) they would run under the bottom edge and be cut, so they give way to a one-line note: the plot and the verdict of the ending stay. */
    float wanted=m->marker_count?196:100;bool footer_fits=area.y+area.h-y>=wanted+34+120;float footer=footer_fits?wanted:34;
    LabRect plot={x+92,y+8,right-x-92-12,fmaxf(80,area.y+area.h-footer-y-34)};
    double x0=m->x_min,x1=m->x_max,y0=m->y_min,y1=m->y_max;
    if(x0>=0)x0=0;
    if(y0>=0)y0=0;
    double xs=x1-x0,ys=y1-y0;if(!(xs>0))xs=fmax(1e-12,fabs(x1));if(!(ys>0))ys=fmax(1e-12,fabs(y1));
    x1+=.04*xs;y1+=.06*ys;if(x0<0)x0-=.04*xs;if(y0<0)y0-=.06*ys;
    LabPlotTransform t={.x0=x0,.x1=x1>x0?x1:x0+1e-12,.y0=y0,.y1=y1>y0?y1:y0+1e-12,.rect=plot};v->transform=t;
    lab_scientific_axes(c,&t,"",lab_curve_x_unit(m->xaxis),lab_curve_y_unit(m->yaxis));
    lab_text_size(c,plot.x+plot.w-lab_font_width(LAB_FONT_UI,lab_curve_x_name(m->xaxis),12),plot.y+plot.h+28,lab_curve_x_name(m->xaxis),d->muted,12,LAB_FONT_UI);
    lab_text_size(c,x,plot.y-2,m->yaxis==LAB_CURVE_Y_LOAD?"λ":"R",d->muted,13,LAB_FONT_UI);
    /* paths: the other branches are dimmed, not hidden */
    for(int pass=0;pass<2;pass++)for(size_t r=0;r<m->run_count;r++){
        bool selected=v->branch==LAB_CURVE_BRANCH_ALL||v->branch==m->runs[r].branch;if((pass==0)==selected)continue;
        draw_run(c,&t,m,m->runs+r,selected?1.f:.28f);
    }
    if(v->rejected)for(size_t i=0;i<m->rejected_count;i++){float qx,qy;if(lab_plot_point(&t,m->rejected[i].x,m->rejected[i].y,&qx,&qy)){LabColor color=faded(d->warning,.9f);lab_line_2d(c,qx-3,qy-3,qx+3,qy+3,1.6f,color);lab_line_2d(c,qx-3,qy+3,qx+3,qy-3,1.6f,color);}}
    /* branch labels at the end of each branch, and the start of the secondary ones */
    for(unsigned b=0;b<LAB_ARC_BRANCH_LIMIT;b++){
        if(!(m->branch_mask&(1u<<b)))continue;
        size_t first=SIZE_MAX,last=SIZE_MAX;for(size_t i=0;i<m->point_count;i++)if(m->points[i].branch==b){if(first==SIZE_MAX)first=i;last=i;}
        if(last==SIZE_MAX)continue;
        float qx,qy;
        if(b&&lab_plot_point(&t,m->points[first].x,m->points[first].y,&qx,&qy))ring(c,qx,qy,3.5f,1.4f,d->text);
        if(m->branch_mask>1&&lab_plot_point(&t,m->points[last].x,m->points[last].y,&qx,&qy)){const char *tag=b==0?"F":b==1?"+":"−";lab_text_size(c,fminf(qx+8,plot.x+plot.w-12),qy-8,tag,d->text,13,LAB_FONT_UI);}
    }
    /* critical points */
    for(size_t i=0;i<m->marker_count;i++){
        const LabCurveMarker *k=m->markers+i;float qx,qy;if(!lab_plot_point(&t,k->x,k->y,&qx,&qy))continue;
        bool selected=v->marker==i;LabColor color=selected?d->accent:d->warning;
        if(k->range_only){float ya,yb;if(lab_plot_point(&t,k->x,k->lambda_lo,&qx,&ya)&&lab_plot_point(&t,k->x,k->lambda_hi,&qx,&yb)){lab_line_2d(c,qx,ya,qx,yb,3,color);lab_line_2d(c,qx-6,ya,qx+6,ya,2,color);lab_line_2d(c,qx-6,yb,qx+6,yb,2,color);}}
        if(selected)lab_circle(c,qx,qy,13,faded(d->accent,.28f));
        draw_marker_shape(c,qx,qy,k->kind,color,6);
        char number[24];snprintf(number,sizeof number,"%zu",i+1);lab_text_size(c,qx+10,qy-17,number,d->text,12,LAB_FONT_UI);
        LabRect hit={qx-11,qy-11,22,22};
        char tip[160];snprintf(tip,sizeof tip,"#%zu %s, λ = %.6g (click for the tests)",i+1,marker_short_name(k->kind),k->lambda);lab_ui_tooltip(&a->ui,hit,tip);
        if(a->ui.clicked&&lab_contains(hit,a->ui.mouse_x,a->ui.mouse_y)){v->marker=i;a->ui.claimed=true;}
    }
    /* the end of the path */
    {
        float qx,qy;
        if(m->point_count&&lab_plot_point(&t,m->end_x,m->end_y,&qx,&qy)){
            LabColor color=end_color(m->end);
            if(m->end==LAB_CURVE_END_COMPLETE)lab_rect(c,(LabRect){qx-4,qy-4,8,8},color);
            else if(m->end==LAB_CURVE_END_CRITICAL){lab_line_2d(c,qx,qy-10,qx,qy+10,3,color);lab_line_2d(c,qx-7,qy-10,qx+7,qy-10,2,color);}
            else{ring(c,qx,qy,7,2.2f,color);lab_line_2d(c,qx-4,qy-4,qx+4,qy+4,2.2f,color);lab_line_2d(c,qx-4,qy+4,qx+4,qy-4,2.2f,color);}
            lab_ui_tooltip(&a->ui,(LabRect){qx-10,qy-12,20,24},m->headline);
        }
    }
    /* footer: legend on the left, critical points on the right */
    float fy=plot.y+plot.h+50,half=(right-x)*.44f,bottom=area.y+area.h-2;   /* nothing of the footer is drawn that would run under the bottom edge */
    if(!footer_fits){lab_text_fit(c,(LabRect){x,plot.y+plot.h+34,right-x,20},"The legend and the critical points need a taller window.",d->muted,13,LAB_FONT_UI);return;}
    {
        float lx=x,ly=fy;static const unsigned order[]={LAB_STABILITY_STABLE,LAB_STABILITY_UNSTABLE,LAB_STABILITY_UNKNOWN};
        static const char *const words[]={"STABLE  (solid)","UNSTABLE  (dashed)","UNKNOWN  (dotted)"};
        for(unsigned i=0;i<3&&ly+16<=bottom;i++){float width,on,off,phase=0;stability_style(order[i],&width,&on,&off);styled_segment(c,lx,ly+8,lx+46,ly+8,width,stability_color(order[i]),on,off,&phase);lab_text_size(c,lx+54,ly,words[i],d->text,12,LAB_FONT_UI);ly+=18;}
        float by=ly+4;
        {   /* the shapes that occur in this path, with their meaning (the numbers beside them are those of the list) */
            bool present[LAB_CURVE_MARKER_INERTIA+1]={false};for(size_t i=0;i<m->marker_count;i++)present[m->markers[i].kind<=LAB_CURVE_MARKER_INERTIA?m->markers[i].kind:LAB_CRITICAL_INDETERMINATE]=true;
            static const unsigned kinds[]={LAB_CRITICAL_LIMIT_POINT,LAB_CRITICAL_SIMPLE_BIFURCATION,LAB_CRITICAL_MULTIPLE_BIFURCATION,LAB_CRITICAL_INDETERMINATE,LAB_CURVE_MARKER_INERTIA};
            for(unsigned i=0;i<5;i++)if(present[kinds[i]]&&by+16<=bottom){draw_marker_shape(c,lx+22,by+8,kinds[i],d->warning,5);lab_text_size(c,lx+54,by,marker_short_name(kinds[i]),d->text,12,LAB_FONT_UI);by+=18;}
            if(m->rejected_count&&v->rejected&&by+16<=bottom){lab_line_2d(c,lx+17,by+3,lx+27,by+13,1.6f,d->warning);lab_line_2d(c,lx+17,by+13,lx+27,by+3,1.6f,d->warning);lab_text_size(c,lx+54,by,"rejected attempt",d->text,12,LAB_FONT_UI);by+=18;}
        }
        if(m->branch_mask>1){by+=4;for(unsigned b=0;b<LAB_ARC_BRANCH_LIMIT;b++)if((m->branch_mask&(1u<<b))&&by+18<=bottom){char line[160];lab_curve_branch_line(m,b,line,sizeof line);lab_text_fit(c,(LabRect){lx,by,half,18},line,d->muted,12,LAB_FONT_UI);by+=17;}}
    }
    if(m->marker_count){
        float rx=x+half+16,ry=fy-4;
        for(size_t i=0;i<m->marker_count&&i<6;i++){
            char text[64];snprintf(text,sizeof text,"#%zu %s",i+1,m->markers[i].kind==LAB_CURVE_MARKER_INERTIA?"inertia change":lab_critical_kind_name(m->markers[i].kind));
            float w=lab_font_width(LAB_FONT_UI,text,13)+22;if(rx+w>right){rx=x+half+16;ry+=28;}
            if(ry+24>bottom)break;
            if(lab_ui_button(&a->ui,c,(LabRect){rx,ry,w,24},text,v->marker==i))v->marker=i;
            rx+=w+6;
        }
        if(v->marker!=SIZE_MAX&&v->marker<m->marker_count){
            char lines[6][200];size_t count=lab_curve_marker_lines(m,v->marker,lines,6);float ly=ry+32;
            for(size_t i=0;i<count&&ly+32<=bottom;i++)ly=paragraph(c,x+half+16,ly,right-x-half-46,lines[i],i?d->muted:d->text,12,15,2)+1;
        }
    }
}
