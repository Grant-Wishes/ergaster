/* The icons of the interface: the filled rounded set "B" chosen by the owner (assets/icons, drawn for Ergaster; licence: the repository's). tools/generate_icons.py turns the SVG
   files into a table of paths (icons.generated.h); here they are rasterised at the exact device pixel size, the first time a size is drawn, into the glyph atlas (src/render/font.c),
   and drawn as one quad in the colour of the caller: crisp at 16, 20 and 24 points and on the round buttons, on light and dark themes alike. No runtime asset, no dependency. */
#include "lab/icons.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "icons.generated.h"

static const char *names[LAB_ICON_COUNT]={"None","Part","Sketch","Wire","Code","Simulate","Analyze","Agent","Save","Open","Undo","Redo","Add","Delete","Search","Visibility","Pause","Reset","Step","Settings","Warning","Info","Confirm","Close","Expand","Collapse","Extrude","Revolve","Pattern","Measure","Frame","Light","Dark","System","Assembly","Material","Joint",
    "Stop","More","Export","Edit","Home","Assistant","Docs","History","Notes","Console","Unfold","Fold",
    "Meets","Fails","Undetermined","Not evaluated","Stale","Solving","Ready",
    "Cylinder","Profile","Plane","Cut","Union","Subtract","Intersect",
    "Line","Polyline","Rectangle","Circle","Arc","Fillet","Chamfer","Dimension","Construction",
    "Fixed","Clamped","Roller","Force","Pressure","Moment","Gravity","Temperature",
    "Static","Modal","Buckling","Convergence","Mesh","Safety","Deflection","Mass","Ask",
    "Battery","Motor","Pump","Pipe","Fluid","Spring","Flame"};
/* The glyph of every name: the earlier names draw the icon of the same meaning in the new set (Simulate is ▶, Analyze the result chart, Wire the resistor, Reset the reload arrow, Frame
   "fit everything"). */
static const unsigned short shape_of[LAB_ICON_COUNT]={0,LAB_ICON_SHAPE_PART,LAB_ICON_SHAPE_SKETCH,LAB_ICON_SHAPE_RESISTOR,LAB_ICON_SHAPE_CODE,LAB_ICON_SHAPE_RUN,LAB_ICON_SHAPE_RESULT,LAB_ICON_SHAPE_AGENT,
    LAB_ICON_SHAPE_SAVE,LAB_ICON_SHAPE_OPEN,LAB_ICON_SHAPE_UNDO,LAB_ICON_SHAPE_REDO,LAB_ICON_SHAPE_ADD,LAB_ICON_SHAPE_DELETE,LAB_ICON_SHAPE_SEARCH,LAB_ICON_SHAPE_EYE,LAB_ICON_SHAPE_PAUSE,
    LAB_ICON_SHAPE_RELOAD,LAB_ICON_SHAPE_STEP,LAB_ICON_SHAPE_SETTINGS,LAB_ICON_SHAPE_WARNING,LAB_ICON_SHAPE_INFO,LAB_ICON_SHAPE_CHECK,LAB_ICON_SHAPE_CLOSE,LAB_ICON_SHAPE_CHEVRON_RIGHT,
    LAB_ICON_SHAPE_CHEVRON_DOWN,LAB_ICON_SHAPE_EXTRUDE,LAB_ICON_SHAPE_REVOLVE,LAB_ICON_SHAPE_PATTERN,LAB_ICON_SHAPE_MEASURE,LAB_ICON_SHAPE_FIT,LAB_ICON_SHAPE_SUN,LAB_ICON_SHAPE_MOON,
    LAB_ICON_SHAPE_MONITOR,LAB_ICON_SHAPE_ASSEMBLY,LAB_ICON_SHAPE_MATERIAL,LAB_ICON_SHAPE_JOINT,
    LAB_ICON_SHAPE_STOP,LAB_ICON_SHAPE_MORE,LAB_ICON_SHAPE_EXPORT,LAB_ICON_SHAPE_EDIT,LAB_ICON_SHAPE_HOME,LAB_ICON_SHAPE_ASSISTANT,LAB_ICON_SHAPE_DOCS,LAB_ICON_SHAPE_HISTORY,LAB_ICON_SHAPE_NOTES,
    LAB_ICON_SHAPE_CONSOLE,LAB_ICON_SHAPE_UNFOLD,LAB_ICON_SHAPE_FOLD,
    LAB_ICON_SHAPE_MEETS,LAB_ICON_SHAPE_FAILS,LAB_ICON_SHAPE_UNDETERMINED,LAB_ICON_SHAPE_NOT_EVALUATED,LAB_ICON_SHAPE_STALE,LAB_ICON_SHAPE_SOLVING,LAB_ICON_SHAPE_READY,
    LAB_ICON_SHAPE_CYLINDER,LAB_ICON_SHAPE_PROFILE,LAB_ICON_SHAPE_PLANE,LAB_ICON_SHAPE_CUT,LAB_ICON_SHAPE_UNION,LAB_ICON_SHAPE_SUBTRACT,LAB_ICON_SHAPE_INTERSECT,
    LAB_ICON_SHAPE_LINE,LAB_ICON_SHAPE_POLYLINE,LAB_ICON_SHAPE_RECTANGLE,LAB_ICON_SHAPE_CIRCLE,LAB_ICON_SHAPE_ARC,LAB_ICON_SHAPE_FILLET,LAB_ICON_SHAPE_CHAMFER,LAB_ICON_SHAPE_DIMENSION,LAB_ICON_SHAPE_CONSTRUCTION,
    LAB_ICON_SHAPE_FIXED,LAB_ICON_SHAPE_CLAMPED,LAB_ICON_SHAPE_ROLLER,LAB_ICON_SHAPE_FORCE,LAB_ICON_SHAPE_PRESSURE,LAB_ICON_SHAPE_MOMENT,LAB_ICON_SHAPE_GRAVITY,LAB_ICON_SHAPE_TEMPERATURE,
    LAB_ICON_SHAPE_STATIC,LAB_ICON_SHAPE_MODAL,LAB_ICON_SHAPE_BUCKLING,LAB_ICON_SHAPE_CONVERGENCE,LAB_ICON_SHAPE_MESH,LAB_ICON_SHAPE_SAFETY,LAB_ICON_SHAPE_DEFLECTION,LAB_ICON_SHAPE_MASS,LAB_ICON_SHAPE_ASK,
    LAB_ICON_SHAPE_BATTERY,LAB_ICON_SHAPE_MOTOR,LAB_ICON_SHAPE_PUMP,LAB_ICON_SHAPE_PIPE,LAB_ICON_SHAPE_FLUID,LAB_ICON_SHAPE_SPRING,LAB_ICON_SHAPE_FLAME};
const char *lab_icon_name(LabIcon i){return i<LAB_ICON_COUNT?names[i]:"Unknown";}
LabIcon lab_icon_lookup(const char *name){for(unsigned i=1;i<LAB_ICON_COUNT;i++)if(!strcmp(name,names[i]))return (LabIcon)i;return LAB_ICON_NONE;}
const LabIconShape *lab_icon_shape(LabIcon i){return i>LAB_ICON_NONE&&i<LAB_ICON_COUNT?&icon_shapes[shape_of[i]]:NULL;}
unsigned lab_icon_shape_count(void){return LAB_ICON_SHAPE_COUNT;}
const LabIconShape *lab_icon_shape_at(unsigned i){return i<LAB_ICON_SHAPE_COUNT?&icon_shapes[i]:NULL;}
const LabIconShape *lab_icon_shape_named(const char *name){for(unsigned i=0;name&&i<LAB_ICON_SHAPE_COUNT;i++)if(!strcmp(icon_shapes[i].name,name))return &icon_shapes[i];return NULL;}

/* ---------- the rasteriser ---------- */
typedef struct { float x0,y0,x1,y1; } Seg;
typedef struct { Seg *v;size_t n,cap; } Segs;
typedef struct { float *v;size_t n,cap; } Points;   /* x, y pairs of the sub-path being flattened */
static bool push_seg(Segs *s,float x0,float y0,float x1,float y1){
    if(s->n==s->cap){size_t cap=s->cap?s->cap*2:64;Seg *v=realloc(s->v,cap*sizeof *v);if(!v)return false;s->v=v;s->cap=cap;}
    s->v[s->n++]=(Seg){x0,y0,x1,y1};return true;
}
static bool push_point(Points *p,float x,float y){
    if(p->n+2>p->cap){size_t cap=p->cap?p->cap*2:128;float *v=realloc(p->v,cap*sizeof *v);if(!v)return false;p->v=v;p->cap=cap;}
    p->v[p->n++]=x;p->v[p->n++]=y;return true;
}
/* A finished sub-path: its edges for the fill (always closed) and its segments for the stroke (closed by Z only; a lone M draws nothing). */
static bool finish(Points *p,bool closed,bool drawn,Segs *fill,Segs *stroke){
    size_t n=p->n/2;bool ok=true;
    if(n&&drawn){
        for(size_t i=0;i+1<n;i++){float *a=p->v+2*i,*b=a+2;ok=ok&&push_seg(stroke,a[0],a[1],b[0],b[1])&&push_seg(fill,a[0],a[1],b[0],b[1]);}
        if(n==1)ok=ok&&push_seg(stroke,p->v[0],p->v[1],p->v[0],p->v[1]);   /* a zero-length dash: a dot with round caps */
        float *l=p->v+2*(n-1);if(n>1&&(l[0]!=p->v[0]||l[1]!=p->v[1])){ok=ok&&push_seg(fill,l[0],l[1],p->v[0],p->v[1]);if(closed)ok=ok&&push_seg(stroke,l[0],l[1],p->v[0],p->v[1]);}
    }
    p->n=0;return ok;
}
/* The path of a layer in device pixels; cubics are split so that no chord is farther than a twentieth of a pixel from its curve (the error of a uniform split is at most 3/4 |second difference| / n²). */
static bool flatten(const LabIconLayer *l,float scale,Segs *fill,Segs *stroke){
    Points p={0};const float *q=l->points;float cx=0,cy=0;bool closed=false,drawn=false,ok=true;
    for(const char *v=l->verbs;*v&&ok;v++){
        switch(*v){
        case 'M':ok=finish(&p,closed,drawn,fill,stroke);closed=drawn=false;cx=q[0]*scale;cy=q[1]*scale;q+=2;ok=ok&&push_point(&p,cx,cy);break;
        case 'L':cx=q[0]*scale;cy=q[1]*scale;q+=2;drawn=true;ok=push_point(&p,cx,cy);break;
        case 'C':{float x1=q[0]*scale,y1=q[1]*scale,x2=q[2]*scale,y2=q[3]*scale,x3=q[4]*scale,y3=q[5]*scale;q+=6;drawn=true;
            float dd=fmaxf(hypotf(cx-2*x1+x2,cy-2*y1+y2),hypotf(x1-2*x2+x3,y1-2*y2+y3));int n=(int)ceilf(sqrtf(.75f*dd/.05f));if(n<1)n=1;if(n>100)n=100;
            for(int i=1;i<=n&&ok;i++){float t=(float)i/n,u=1-t;ok=push_point(&p,u*u*u*cx+3*u*u*t*x1+3*u*t*t*x2+t*t*t*x3,u*u*u*cy+3*u*u*t*y1+3*u*t*t*y2+t*t*t*y3);}
            cx=x3;cy=y3;break;}
        case 'Z':closed=true;break;
        default:ok=false;break;
        }
    }
    ok=ok&&finish(&p,closed,drawn,fill,stroke);free(p.v);return ok;
}
static float distance2(const Seg *s,float x,float y){
    float dx=s->x1-s->x0,dy=s->y1-s->y0,len=dx*dx+dy*dy,t=len>0?((x-s->x0)*dx+(y-s->y0)*dy)/len:0;if(t<0)t=0;if(t>1)t=1;
    float ex=s->x0+t*dx-x,ey=s->y0+t*dy-y;return ex*ex+ey*ey;
}
bool lab_icon_raster(const LabIconLayer *layers,unsigned count,int px,unsigned char *out){
    if(px<1||px>256||!out||(!layers&&count))return false;
    float *acc=calloc((size_t)px*px,sizeof *acc);if(!acc)return false;
    float scale=px/24.f;bool ok=true;
    for(unsigned li=0;li<count&&ok;li++){
        const LabIconLayer *l=&layers[li];Segs fill={0},stroke={0};
        bool filled=l->flags&LAB_ICON_LAYER_FILL,stroked=(l->flags&LAB_ICON_LAYER_STROKE)&&l->stroke_width>0,evenodd=l->flags&LAB_ICON_LAYER_EVENODD,knock=l->flags&LAB_ICON_LAYER_KNOCK;
        float half=l->stroke_width*.5f*scale,opacity=l->opacity<0?0:l->opacity>1?1:l->opacity;
        ok=flatten(l,scale,&fill,&stroke);
        if(ok&&(fill.n||stroke.n)){
            /* the pixels the layer can touch: its outline grown by the half width of the stroke and the one-pixel filter */
            float x0=INFINITY,y0=INFINITY,x1=-INFINITY,y1=-INFINITY;Segs *both[2]={&fill,&stroke};
            for(unsigned k=0;k<2;k++)for(size_t i=0;i<both[k]->n;i++){const Seg *s=&both[k]->v[i];x0=fminf(x0,fminf(s->x0,s->x1));y0=fminf(y0,fminf(s->y0,s->y1));x1=fmaxf(x1,fmaxf(s->x0,s->x1));y1=fmaxf(y1,fmaxf(s->y0,s->y1));}
            float grow=(stroked?half:0)+1;int i0=(int)floorf(x0-grow),j0=(int)floorf(y0-grow),i1=(int)ceilf(x1+grow),j1=(int)ceilf(y1+grow);
            if(i0<0)i0=0;if(j0<0)j0=0;if(i1>px)i1=px;if(j1>px)j1=px;
            for(int j=j0;j<j1;j++){float y=j+.5f;
                for(int i=i0;i<i1;i++){float x=i+.5f,sd=-INFINITY;
                    if(filled&&fill.n){float d2=INFINITY;int winding=0;
                        for(size_t k=0;k<fill.n;k++){const Seg *s=&fill.v[k];float d=distance2(s,x,y);if(d<d2)d2=d;
                            if((s->y0<=y)!=(s->y1<=y)){float t=(y-s->y0)/(s->y1-s->y0);if(s->x0+t*(s->x1-s->x0)>x)winding+=s->y1>s->y0?1:-1;}}
                        bool inside=evenodd?(winding&1)!=0:winding!=0;float d=sqrtf(d2);sd=inside?d:-d;}
                    if(stroked&&stroke.n){float d2=INFINITY;for(size_t k=0;k<stroke.n;k++){float d=distance2(&stroke.v[k],x,y);if(d<d2)d2=d;}sd=fmaxf(sd,half-sqrtf(d2));}
                    float cover=sd+.5f;if(cover<=0)continue;if(cover>1)cover=1;cover*=opacity;
                    float *a=&acc[(size_t)j*px+i];*a=knock?*a*(1-cover):*a+cover*(1-*a);
                }
            }
        }
        free(fill.v);free(stroke.v);
    }
    for(size_t i=0;ok&&i<(size_t)px*px;i++){float v=acc[i]*255+.5f;out[i]=(unsigned char)(v>255?255:v<0?0:v);}
    free(acc);return ok;
}

/* ---------- drawing ---------- */
static bool fill_shape(void *user,unsigned char *coverage,int w,int h){const LabIconShape *s=user;return w==h&&lab_icon_raster(s->layers,s->count,w,coverage);}
void lab_icon(LabCanvas *c,LabIcon icon,LabRect r,LabColor color){
    const LabIconShape *s=lab_icon_shape(icon);if(!s||c->width<=0||c->height<=0||color.a<=0)return;
    float scale=c->scale>0?c->scale:1;int px=(int)lroundf(fminf(r.w,r.h)*scale);if(px<4)return;if(px>200)px=200;
    bool light=.299f*color.r+.587f*color.g+.114f*color.b>.5f;
    uint64_t key=(uint64_t)(s-icon_shapes)|((uint64_t)px<<8)|((uint64_t)(light?1:0)<<16);
    LabGlyphBitmap b;if(!lab_font_atlas_bitmap(key,px,px,light,fill_shape,(void *)s,&b))return;
    b.x=(int)lroundf((r.x+r.w*.5f)*scale-px*.5f);b.y=(int)lroundf((r.y+r.h*.5f)*scale-px*.5f);   /* centred, on the device pixel grid */
    lab_canvas_bitmap(c,&b,color);
}
