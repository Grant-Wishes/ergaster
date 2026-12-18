#include "lab/utf8.h"
#include "lab/render.h"
#include "lab/design.h"
#include "lab/sketch.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool lab_canvas_init(LabCanvas *c,size_t capacity) { *c=(LabCanvas){.capacity=capacity,.scale=1}; c->vertices=calloc(capacity,sizeof *c->vertices); if(!c->vertices)return false;if(!lab_font_acquire()){free(c->vertices);c->vertices=NULL;return false;}return true; }
void lab_canvas_destroy(LabCanvas *c) { free(c->vertices);lab_edges_destroy(c);lab_font_release(); memset(c,0,sizeof *c); }
void lab_canvas_reset(LabCanvas *c,int w,int h) { lab_font_frame();c->count=c->world_count=0; c->overflow=false; c->width=w; c->height=h;c->clip=(LabRect){0,0,(float)w,(float)h}; }
static void vertex(LabCanvas *c,const float p[4],LabColor color) {
    if(c->count>=c->capacity) { c->overflow=true; return; }
    LabVertex *v=&c->vertices[c->count++]; memcpy(v->position,p,sizeof v->position);
    v->uv[0]=.5f/LAB_ATLAS_W;v->uv[1]=.5f/LAB_ATLAS_H;
    v->color[0]=color.r; v->color[1]=color.g; v->color[2]=color.b; v->color[3]=color.a;
}
void lab_rect(LabCanvas *c,LabRect r,LabColor color) {
    if(c->width<=0 || c->height<=0 || r.w<=0 || r.h<=0) return;
    float right=fminf(r.x+r.w,c->clip.x+c->clip.w),bottom=fminf(r.y+r.h,c->clip.y+c->clip.h);r.x=fmaxf(r.x,c->clip.x);r.y=fmaxf(r.y,c->clip.y);r.w=right-r.x;r.h=bottom-r.y;if(r.w<=0||r.h<=0)return;
    float x=2*r.x/c->width-1,y=1-2*r.y/c->height,w=2*r.w/c->width,h=2*r.h/c->height;
    float p[4][4]={{x,y,0,1},{x+w,y,0,1},{x+w,y-h,0,1},{x,y-h,0,1}};
    static const int order[]={0,1,2,0,2,3}; for(int i=0;i<6;i++) vertex(c,p[order[i]],color);
}
/* Clip all screen primitives, including circles and rounded corners. Text and
   rectangles already obey the canvas clip; no overlay may escape its owner. */
static void screen_triangle(LabCanvas *c,float x,float y,float bx,float by,float cx,float cy,LabColor color){
    if(c->width<=0||c->height<=0||c->clip.w<=0||c->clip.h<=0)return;
    float points[12][2]={{x,y},{bx,by},{cx,cy}},next[12][2];unsigned count=3;
    for(unsigned edge=0;edge<4&&count;edge++){
        unsigned axis=edge/2,n=0;float limit=axis?(edge%2?c->clip.y+c->clip.h:c->clip.y):(edge%2?c->clip.x+c->clip.w:c->clip.x);
        for(unsigned i=0;i<count;i++){
            float *a=points[i],*b=points[(i+1)%count];bool ia=edge%2?a[axis]<=limit:a[axis]>=limit,ib=edge%2?b[axis]<=limit:b[axis]>=limit;
            if(ia){memcpy(next[n++],a,sizeof next[0]);}
            if(ia!=ib){float t=(limit-a[axis])/(b[axis]-a[axis]);next[n][0]=a[0]+t*(b[0]-a[0]);next[n++][1]=a[1]+t*(b[1]-a[1]);}
        }
        memcpy(points,next,n*sizeof next[0]);count=n;
    }
    for(unsigned i=1;i+1<count;i++){unsigned order[]={0,i,i+1};for(unsigned j=0;j<3;j++){float *q=points[order[j]];float p[4]={2*q[0]/c->width-1,1-2*q[1]/c->height,0,1};vertex(c,p,color);}}
}
void lab_line_2d(LabCanvas *c,float x,float y,float xx,float yy,float width,LabColor color){
    float dx=xx-x,dy=yy-y,length=hypotf(dx,dy);if(length<.001f)return;float ox=-dy/length*width*.5f,oy=dx/length*width*.5f;
    screen_triangle(c,x+ox,y+oy,x-ox,y-oy,xx-ox,yy-oy,color);screen_triangle(c,x+ox,y+oy,xx-ox,yy-oy,xx+ox,yy+oy,color);
}
void lab_circle(LabCanvas *c,float x,float y,float radius,LabColor color){for(unsigned k=0;k<24;k++){float a=k*(float)(2*LAB_PI/24),b=(k+1)*(float)(2*LAB_PI/24);screen_triangle(c,x,y,x+cosf(a)*radius,y+sinf(a)*radius,x+cosf(b)*radius,y+sinf(b)*radius,color);}}
void lab_round_rect(LabCanvas *c,LabRect r,float radius,LabColor color){
    radius=fmaxf(0,fminf(radius,fminf(r.w,r.h)*.5f));if(radius<.5f){lab_rect(c,r,color);return;}
    lab_rect(c,(LabRect){r.x+radius,r.y,r.w-2*radius,r.h},color);lab_rect(c,(LabRect){r.x,r.y+radius,r.w,r.h-2*radius},color);
    for(unsigned corner=0;corner<4;corner++){float x=r.x+(corner==0||corner==3?radius:r.w-radius),y=r.y+(corner<2?radius:r.h-radius);
        for(unsigned k=0;k<8;k++){float a=(float)(LAB_PI+corner*LAB_PI/2+k*LAB_PI/16),b=a+(float)(LAB_PI/16);screen_triangle(c,x,y,x+cosf(a)*radius,y+sinf(a)*radius,x+cosf(b)*radius,y+sinf(b)*radius,color);}}
}
static void log_text(LabCanvas *c,float x,float y,const char *text,float size,float requested,LabFontFace face,LabWeight weight,LabColor color){
    LabTextLog *log=c->log;if(!log||!*text)return;
    if(log->count>=log->capacity){size_t cap=log->capacity?log->capacity*2:2048;LabTextRecord *items=realloc(log->items,cap*sizeof *items);if(!items)return;log->items=items;log->capacity=(unsigned)cap;}
    LabTextRecord *r=&log->items[log->count++];r->x=x;r->y=y;r->w=lab_font_width_w(face,text,size,weight);r->h=size;r->clip=c->clip;r->color=color;r->face=face;r->requested=requested;{size_t k=strlen(text);if(k>=sizeof r->text){k=sizeof r->text-1;while(k&&((unsigned char)text[k]&0xc0)==0x80)k--;}memcpy(r->text,text,k);r->text[k]=0;}
    /* a glyph box outside the clip in force is a cut (one point of slack vertically: the em box is not the ink) */
    r->cut=x<c->clip.x-.5f||x+r->w>c->clip.x+c->clip.w+.5f||y<c->clip.y-1||y+size>c->clip.y+c->clip.h+1;if(strchr(text,'\n')||log->suppress)r->cut=false; /* text of a row that a scroll container shows partially is clipped on purpose */
    if(r->cut)log->cut++;
    if(x<-.5f||y<-1||x+r->w>c->width+.5f||y+size>c->height+1)log->outside_window++;
    /* text that is visible (inside the clip in force) over the reserved region: under the status bar or the console */
    {LabRect q=log->reserved;float x0=fmaxf(x,c->clip.x),y0=fmaxf(y,c->clip.y),x1=fminf(x+r->w,c->clip.x+c->clip.w),y1=fminf(y+size,c->clip.y+c->clip.h);
     if(q.w>0&&x1>x0&&y1>y0&&fminf(x1,q.x+q.w)-fmaxf(x0,q.x)>.5f&&fminf(y1,q.y+q.h)-fmaxf(y0,q.y)>.5f)log->under_reserved++;}
}
void lab_text_log_begin(LabCanvas *c,LabTextLog *log,LabRect reserved){log->count=log->cut=log->outside_window=log->under_reserved=log->suppress=0;log->reserved=reserved;c->log=log;}
void lab_text_log_end(LabCanvas *c){c->log=NULL;}
/* Text is placed on the device pixel grid: the baseline on a pixel row, each glyph rasterised at the exact device size (see src/render/font.c); the quads are whole device pixels and the texture coordinates
   texel exact, so the glyph reaches the screen as it was rasterised, at scale 1 and at scale 2. */
static void glyph_quad(LabCanvas *c,const LabGlyphBitmap *b,int cx0,int cy0,int cx1,int cy1,float scale,LabColor color){
    int l=b->x>cx0?b->x:cx0,t=b->y>cy0?b->y:cy0,r=b->x+b->w<cx1?b->x+b->w:cx1,bt=b->y+b->h<cy1?b->y+b->h:cy1;if(r<=l||bt<=t)return;
    float fw=c->width*scale,fh=c->height*scale;
    float u0=b->u0+(float)(l-b->x)/LAB_ATLAS_W,v0=b->v0+(float)(t-b->y)/LAB_ATLAS_H,u1=b->u0+(float)(r-b->x)/LAB_ATLAS_W,v1=b->v0+(float)(bt-b->y)/LAB_ATLAS_H;
    float p[4][4]={{2*l/fw-1,1-2*t/fh,0,1},{2*r/fw-1,1-2*t/fh,0,1},{2*r/fw-1,1-2*bt/fh,0,1},{2*l/fw-1,1-2*bt/fh,0,1}};
    float uv[4][2]={{u0,v0},{u1,v0},{u1,v1},{u0,v1}};const unsigned order[]={0,1,2,0,2,3};
    for(unsigned k=0;k<6;k++){size_t before=c->count;vertex(c,p[order[k]],color);if(c->count>before)memcpy(c->vertices[before].uv,uv[order[k]],sizeof uv[0]);}
}
void lab_canvas_bitmap(LabCanvas *c,const LabGlyphBitmap *b,LabColor color){
    if(c->width<=0||c->height<=0||b->w<=0||b->h<=0)return;float scale=c->scale>0?c->scale:1;
    int cx0=(int)lroundf(c->clip.x*scale),cy0=(int)lroundf(c->clip.y*scale),cx1=(int)lroundf((c->clip.x+c->clip.w)*scale),cy1=(int)lroundf((c->clip.y+c->clip.h)*scale);
    glyph_quad(c,b,cx0,cy0,cx1,cy1,scale,color);
}
void lab_text_weight(LabCanvas *c,float x,float y,const char *text,LabColor color,float size,LabFontFace face,LabWeight weight){
    float requested=size;size=fmaxf(13,size);float start=x;size_t n=strlen(text);log_text(c,x,y,text,size,requested,face,weight,color);
    float scale=c->scale>0?c->scale:1,px=size*scale,ascent=lab_font_ascent(face,size);bool light=.299f*color.r+.587f*color.g+.114f*color.b>.5f;
    int cx0=(int)lroundf(c->clip.x*scale),cy0=(int)lroundf(c->clip.y*scale),cx1=(int)lroundf((c->clip.x+c->clip.w)*scale),cy1=(int)lroundf((c->clip.y+c->clip.h)*scale);
    float pen=x*scale;int baseline=(int)floorf((y+ascent)*scale+.5f);
    for(size_t at=0;at<n;){uint32_t cp;size_t bytes=lab_utf8_decode(text+at,n-at,&cp);if(!bytes){bytes=1;cp=0xfffd;}at+=bytes;
        if(cp=='\n'){x=start;y+=size*1.5f;pen=x*scale;baseline=(int)floorf((y+ascent)*scale+.5f);continue;}
        LabGlyph g=lab_font_glyph_w(face,cp,size,weight);float advance=g.advance;
        if(g.missing){float l=pen/scale+1,t=y+size*.2f,r=pen/scale+size*.55f,b=y+size*.9f,w=r-l,h=b-t;
            lab_rect(c,(LabRect){l,t,w,1},color);lab_rect(c,(LabRect){l,b-1,w,1},color);lab_rect(c,(LabRect){l,t,1,h},color);lab_rect(c,(LabRect){r-1,t,1,h},color);advance=size*.7f;}
        else{LabGlyphBitmap b;if(lab_font_bitmap(face,cp,px,weight,light,pen,baseline,&b)&&b.w>0&&b.h>0)glyph_quad(c,&b,cx0,cy0,cx1,cy1,scale,color);}
        pen+=advance*scale;
    }
}
void lab_text_size(LabCanvas *c,float x,float y,const char *text,LabColor color,float size,LabFontFace face){lab_text_weight(c,x,y,text,color,size,face,LAB_WEIGHT_REGULAR);}
void lab_text_fit_w(LabCanvas *c,LabRect r,const char *text,LabColor color,float size,LabFontFace face,LabWeight weight){
    size=fmaxf(13,size);LabRect old=c->clip;float right=fminf(r.x+r.w,old.x+old.w),bottom=fminf(r.y+r.h,old.y+old.h);c->clip=(LabRect){fmaxf(r.x,old.x),fmaxf(r.y,old.y),0,0};c->clip.w=fmaxf(0,right-c->clip.x);c->clip.h=fmaxf(0,bottom-c->clip.y);size_t n=lab_font_fit_w(face,text,size,r.w,weight);char shortened[1024];
    if(n<strlen(text)&&n<sizeof shortened-4){float ellipsis=lab_font_width_w(face,"…",size,weight);n=lab_font_fit_w(face,text,size,fmaxf(0,r.w-ellipsis),weight);if(n>sizeof shortened-4)n=sizeof shortened-4;memcpy(shortened,text,n);strcpy(shortened+n,"…");text=shortened;}
    lab_text_weight(c,r.x,r.y,text,color,size,face,weight);c->clip=old;
}
void lab_text_fit(LabCanvas *c,LabRect r,const char *text,LabColor color,float size,LabFontFace face){lab_text_fit_w(c,r,text,color,size,face,LAB_WEIGHT_REGULAR);}
void lab_text_bold(LabCanvas *c,float x,float y,const char *text,LabColor color,float size,LabFontFace face){lab_text_weight(c,x,y,text,color,size,face,LAB_WEIGHT_SEMIBOLD);}
void lab_text(LabCanvas *c,float x,float y,const char *text,LabColor color,float scale){lab_text_size(c,x,y,text,color,fmaxf(13,scale*11),LAB_FONT_UI);}
LabCamera lab_camera_default(void) { return (LabCamera){.target={0,0,0.3},.yaw=-1.05,.pitch=0.6,.distance=7}; }
static void basis(const LabCamera *c,LabVec3 *eye,LabVec3 *right,LabVec3 *up,LabVec3 *forward) {
    if(c->orthographic&&!c->free_ortho) {
        *right=lab_plane_point(c->plane,0,1,0,0);*up=lab_plane_point(c->plane,0,0,1,0);
        LabVec3 normal=lab_cross(*right,*up);*eye=lab_add(c->target,lab_mul(normal,c->distance));*forward=lab_mul(normal,-1);return;
    }
    *eye=lab_add(c->target,lab_mul(lab_vec(cos(c->yaw)*cos(c->pitch),sin(c->yaw)*cos(c->pitch),sin(c->pitch)),c->distance));
    *forward=lab_normalize(lab_sub(c->target,*eye)); *right=lab_normalize(lab_cross(*forward,lab_vec(0,0,1))); *up=lab_cross(*right,*forward);
}
void lab_camera_orbit(LabCamera *c,double dx,double dy) { c->yaw-=dx*0.008; c->pitch=fmax(-1.5,fmin(1.5,c->pitch+dy*0.008)); }
void lab_camera_pan(LabCamera *c,double dx,double dy,double height) {
    LabVec3 eye,right,up,fwd; basis(c,&eye,&right,&up,&fwd);
    double scale=2*c->distance*tan(0.45)/fmax(height,1); c->target=lab_add(c->target,lab_add(lab_mul(right,-dx*scale),lab_mul(up,dy*scale)));
}
void lab_camera_zoom(LabCamera *c,double amount) { c->distance=fmax(0.00001,fmin(1000,c->distance*exp(-amount*0.12))); }
static void clip(const LabCamera *c,LabRect vp,LabVec3 p,float out[4]) {
    LabVec3 eye,right,up,fwd; basis(c,&eye,&right,&up,&fwd); LabVec3 v=lab_sub(p,eye); double depth=lab_dot(v,fwd);
    double near=fmax(1e-7,c->distance*.001),far=fmax(1,c->distance*100);
    if(c->orthographic){out[0]=(float)(lab_dot(v,right)/(c->distance*tan(.45))/(vp.w/fmax(vp.h,1)));out[1]=(float)(lab_dot(v,up)/(c->distance*tan(.45)));out[2]=(float)((2*depth-far-near)/(far-near));out[3]=1;return;}
    out[0]=(float)(lab_dot(v,right)/tan(0.45)/(vp.w/fmax(vp.h,1))); out[1]=(float)(lab_dot(v,up)/tan(0.45));
    out[2]=(float)((far+near)/(far-near)*depth-2*far*near/(far-near)); out[3]=(float)depth;
}
void lab_camera_ray(const LabCamera *c,LabRect vp,double x,double y,LabVec3 *origin,LabVec3 *direction) {
    LabVec3 right,up,fwd; basis(c,origin,&right,&up,&fwd);
    double nx=(2*(x-vp.x)/fmax(vp.w,1)-1)*vp.w/fmax(vp.h,1)*tan(0.45),ny=(1-2*(y-vp.y)/fmax(vp.h,1))*tan(0.45);
    if(c->orthographic){*origin=lab_add(*origin,lab_add(lab_mul(right,nx*c->distance),lab_mul(up,ny*c->distance)));*direction=fwd;return;}
    *direction=lab_normalize(lab_add(fwd,lab_add(lab_mul(right,nx),lab_mul(up,ny))));
}
bool lab_camera_project(const LabCamera *c,LabRect vp,LabVec3 p,double *x,double *y) {
    float v[4]; clip(c,vp,p,v); if(v[3]<=0.00001f) return false;
    *x=vp.x+(v[0]/v[3]+1)*vp.w*0.5; *y=vp.y+(1-v[1]/v[3])*vp.h*0.5; return true;
}
void lab_render_line(LabCanvas *canvas,const LabCamera *cam,LabRect vp,LabVec3 a,LabVec3 b,LabColor color,float width) {
    float p[4],q[4]; clip(cam,vp,a,p); clip(cam,vp,b,q);
    if(p[3]<=0.00001f || q[3]<=0.00001f) return;
    float dx=(q[0]/q[3]-p[0]/p[3])*vp.w,dy=(q[1]/q[3]-p[1]/p[3])*vp.h,len=sqrtf(dx*dx+dy*dy);
    if(len<0.001f) return;
    float ox=-dy/len*width/vp.w,oy=dx/len*width/vp.h;
    float v[4][4]; memcpy(v[0],p,sizeof p);memcpy(v[1],p,sizeof p);memcpy(v[2],q,sizeof q);memcpy(v[3],q,sizeof q);
    for(int i=0;i<4;i++) { float sign=(i==0 || i==3)?1:-1; v[i][0]+=sign*ox*v[i][3];v[i][1]+=sign*oy*v[i][3];v[i][2]-=0.0000005f*v[i][3]; }
    static const int order[]={0,1,2,0,2,3}; for(int i=0;i<6;i++) vertex(canvas,v[order[i]],color);
}
void lab_render_scene(LabCanvas *c,const LabProject *p,LabId selected,const LabCamera *cam,LabRect vp) {
    size_t grid_start=c->count;double grid=pow(10,floor(log10(cam->distance/4)));
    for(int i=-10;i<=10;i++) {
        LabColor color=i%5?lab_design()->grid_minor:lab_design()->grid_major;
        lab_render_line(c,cam,vp,lab_vec(i*grid,-10*grid,0),lab_vec(i*grid,10*grid,0),color,i%5?.65f:1);
        lab_render_line(c,cam,vp,lab_vec(-10*grid,i*grid,0),lab_vec(10*grid,i*grid,0),color,i%5?.65f:1);
    }
    lab_render_line(c,cam,vp,lab_vec(0,0,0),lab_vec(4*grid,0,0),lab_design()->axis[0],1.2f);
    lab_render_line(c,cam,vp,lab_vec(0,0,0),lab_vec(0,4*grid,0),lab_design()->axis[1],1.2f);
    lab_render_line(c,cam,vp,lab_vec(0,0,0),lab_vec(0,0,4*grid),lab_design()->axis[2],1.2f);
    /* Reference geometry sits behind coplanar solids in depth only. */
    for(size_t i=grid_start;i<c->count;i++)c->vertices[i].position[2]+=3e-6f*c->vertices[i].position[3];
    for(size_t i=0;i<lab_entity_count(p);i++) {
        const LabEntity *entity=lab_entity_at(p,i); const LabComponent *display=lab_component(p,entity->id,LAB_DISPLAY);
        if(!display || !display->value.display.visible) continue;
        LabEvaluatedBox b; if(lab_evaluate_box(p,entity->id,&b).code) continue;
        if(fmax(fmax(fabs(b.maximum.x),fabs(b.maximum.y)),fabs(b.maximum.z))>1e8) continue;
        LabBoxMesh mesh; lab_box_mesh(&b,&mesh);
        for(int j=0;j<36;j+=3) {
            LabVec3 normal=lab_normalize(lab_cross(lab_sub(mesh.position[j+1],mesh.position[j]),lab_sub(mesh.position[j+2],mesh.position[j])));
            double light=0.35+0.65*fmax(0,lab_dot(normal,lab_normalize(lab_vec(-0.4,-0.6,1))));
            LabColor color={(float)(display->value.display.color[0]*light),(float)(display->value.display.color[1]*light),(float)(display->value.display.color[2]*light),1};
            for(int k=0;k<3;k++) { float v[4]; clip(cam,vp,mesh.position[j+k],v); vertex(c,v,color); }
        }
        LabColor edge=entity->id==selected?lab_design()->accent:lab_design()->edge;
        for(int j=0;j<8;j++) for(int k=0;k<3;k++) if(!(j&(1<<k))) lab_render_line(c,cam,vp,b.corner[j],b.corner[j|(1<<k)],edge,entity->id==selected?2:1);
    }
    c->world_count=c->count;
}

void lab_render_triangle(LabCanvas *c,const LabCamera *cam,LabRect vp,LabVec3 a,LabVec3 b,LabVec3 d,LabColor color){
    LabVec3 normal=lab_normalize(lab_cross(lab_sub(b,a),lab_sub(d,a)));
    LabVec3 key=lab_normalize(lab_vec(-.35,-.55,1)),fill=lab_normalize(lab_vec(.8,.2,.5));
    double light=.48+.34*fmax(0,lab_dot(normal,key))+.12*fmax(0,lab_dot(normal,fill))+.06*fmax(0,normal.z);
    color.r*=(float)light;color.g*=(float)light;color.b*=(float)light;LabVec3 pts[3]={a,b,d};
    for(unsigned k=0;k<3;k++){float v[4];clip(cam,vp,pts[k],v);vertex(c,v,color);}
}
void lab_render_triangle_flat(LabCanvas *c,const LabCamera *cam,LabRect vp,LabVec3 a,LabVec3 b,LabVec3 d,LabColor color){LabVec3 pts[3]={a,b,d};for(unsigned k=0;k<3;k++){float v[4];clip(cam,vp,pts[k],v);vertex(c,v,color);}}
void lab_render_shadow(LabCanvas *c,const LabCamera *cam,LabRect vp,LabVec3 lo,LabVec3 hi){
    if(lo.z<-.001||hi.z<.001)return;
    double x=(lo.x+hi.x)*.5+lo.z*.25,y=(lo.y+hi.y)*.5+lo.z*.18;
    double rx=fmax(.005,(hi.x-lo.x)*.6),ry=fmax(.005,(hi.y-lo.y)*.6);LabColor color=lab_design()->shadow;
    for(unsigned i=0;i<32;i++){double a=i*2*LAB_PI/32,b=(i+1)*2*LAB_PI/32;LabVec3 points[]={lab_vec(x,y,.000001),lab_vec(x+rx*cos(a),y+ry*sin(a),.000001),lab_vec(x+rx*cos(b),y+ry*sin(b),.000001)};for(unsigned j=0;j<3;j++){float v[4];clip(cam,vp,points[j],v);v[2]+=1e-6f*v[3];vertex(c,v,color);}}
}
