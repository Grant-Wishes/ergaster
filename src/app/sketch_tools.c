#include "sketch_tools.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* UI-4 step 4e: the geometry of the sketch mode (sketch_tools.h). Nothing here knows the window: the sketch mode passes the pointer in sketch coordinates. */
static size_t push(LabSketchAnchor *out,size_t n,size_t cap,double x,double y,LabSketchSnapKind kind){if(n<cap)out[n]=(LabSketchAnchor){{x,y},kind};return n+1;}
size_t lab_sketch_anchors(const LabSolvedSketch *s,LabSketchAnchor *out,size_t cap){
    size_t n=0;if(!s)return 0;
    for(size_t i=0;i<s->count;i++){const LabSolvedElement *e=&s->elements[i];const double *v=e->value;
        switch(e->definition.type){
        case LAB_SKETCH_POINT:n=push(out,n,cap,v[0],v[1],LAB_SK_END);break;
        case LAB_SKETCH_LINE:n=push(out,n,cap,v[0],v[1],LAB_SK_END);n=push(out,n,cap,v[2],v[3],LAB_SK_END);n=push(out,n,cap,(v[0]+v[2])*.5,(v[1]+v[3])*.5,LAB_SK_MID);break;
        case LAB_SKETCH_RECTANGLE:{double x[4]={v[0],v[0]+v[2],v[0]+v[2],v[0]},y[4]={v[1],v[1],v[1]+v[3],v[1]+v[3]};
            for(unsigned k=0;k<4;k++)n=push(out,n,cap,x[k],y[k],LAB_SK_END);
            for(unsigned k=0;k<4;k++)n=push(out,n,cap,(x[k]+x[(k+1)%4])*.5,(y[k]+y[(k+1)%4])*.5,LAB_SK_MID);break;}
        case LAB_SKETCH_CIRCLE:n=push(out,n,cap,v[0],v[1],LAB_SK_CENTER);break;
        case LAB_SKETCH_ARC:n=push(out,n,cap,v[0],v[1],LAB_SK_CENTER);n=push(out,n,cap,v[0]+v[2]*cos(v[3]),v[1]+v[2]*sin(v[3]),LAB_SK_END);n=push(out,n,cap,v[0]+v[2]*cos(v[3]+v[4]),v[1]+v[2]*sin(v[3]+v[4]),LAB_SK_END);break;
        case LAB_SKETCH_POLYGON:{   /* the vertices are point elements (anchored above); the middles of its sides here */
            const LabSketchElement *d=&e->definition;for(unsigned k=0;k<d->point_count;k++){const LabSolvedElement *p=lab_solved_element(s,d->points[k]),*q=lab_solved_element(s,d->points[(k+1)%d->point_count]);
                if(p&&q)n=push(out,n,cap,(p->value[0]+q->value[0])*.5,(p->value[1]+q->value[1])*.5,LAB_SK_MID);}break;}
        }
    }
    return n<cap?n:cap;
}
LabSketchGrid lab_sketch_grid(double span,double cells){
    double mm=span*1e3/(cells>1?cells:1);if(!(mm>0)||!isfinite(mm))return (LabSketchGrid){1,0};
    int e=(int)floor(log10(mm));double base=pow(10,e),f=mm/base;int m=f<1.5?1:f<3.5?2:f<7.5?5:10;if(m==10){m=1;e++;}
    if(e<-3){e=-3;m=1;}if(e>5){e=5;m=1;}   /* 1 um .. 100 m */
    return (LabSketchGrid){m,e};
}
static double pow10i(int e){double v=1;for(int i=0;i<e;i++)v*=10;return v;}
double lab_sketch_grid_step(LabSketchGrid g){int k=g.exponent-3;return k>=0?g.mantissa*pow10i(k):g.mantissa/pow10i(-k);}
/* What the CAD expression "<d> mm" evaluates to: the decimal d read by strtod, times 0.001 (src/cad/parameters.c). A value of this form is written back as "<d> mm" exactly. */
static double mm_value(double mm){char b[48];snprintf(b,sizeof b,"%.12g",mm);return strtod(b,NULL)*0.001;}
double lab_sketch_grid_round(double v,LabSketchGrid g){
    double step=lab_sketch_grid_step(g);if(!(step>0))return v;double k=round(v/step);if(k==0)return 0;
    double units=k*g.mantissa;return mm_value(g.exponent>=0?units*pow10i(g.exponent):units/pow10i(-g.exponent));   /* k·m·10^e mm, the decimal, then as the expression reads it */
}
double lab_sketch_tidy(double v){
    if(!isfinite(v)||v==0)return v;double mm=fabs(v)*1e3;char b[48];
    for(int p=0;p<=9;p++){snprintf(b,sizeof b,"%.*f",p,mm);double w=strtod(b,NULL)*0.001;if(fabs(w-fabs(v))<=1e-13)return v<0?-w:w;}
    return v;
}
static double dist(LabVec2 a,LabVec2 b){return hypot(a.x-b.x,a.y-b.y);}
LabSketchSnap lab_sketch_snap(LabVec2 p,const LabSketchAnchor *a,size_t n,double radius,LabSketchGrid grid,bool grid_on){
    LabSketchSnap s={.point=p,.kind=LAB_SK_FREE};
    /* a point of the sketch: the nearest within the radius, the stronger kind first when two are about as near */
    long best=-1;double bd=radius;
    for(size_t i=0;i<n;i++){double d=dist(p,a[i].p);if(d>radius)continue;
        double score=d-(a[i].kind==LAB_SK_END?.35*radius:a[i].kind==LAB_SK_CENTER?.2*radius:0);if(best<0||score<bd){bd=score;best=(long)i;}}
    if(best>=0){s.point=a[best].p;s.kind=a[best].kind;return s;}
    /* the guides: the x of a point (a vertical line through it) and the y of a point (a horizontal one), the nearest of each */
    long gx=-1,gy=-1;double dx=radius*.6,dy=radius*.6;
    for(size_t i=0;i<n;i++){if(a[i].kind==LAB_SK_MID)continue;double ex=fabs(p.x-a[i].p.x),ey=fabs(p.y-a[i].p.y);if(ex<dx){dx=ex;gx=(long)i;}if(ey<dy){dy=ey;gy=(long)i;}}
    s.point=p;if(grid_on){s.point.x=lab_sketch_grid_round(p.x,grid);s.point.y=lab_sketch_grid_round(p.y,grid);s.kind=LAB_SK_GRID;}
    if(gx>=0){s.point.x=a[gx].p.x;s.vertical=true;s.from_x=a[gx].p;s.kind=LAB_SK_ALIGN;}
    if(gy>=0){s.point.y=a[gy].p.y;s.horizontal=true;s.from_y=a[gy].p;s.kind=LAB_SK_ALIGN;}
    return s;
}
LabPolylineKind lab_sketch_polyline(const LabVec2 *c,size_t count,double tol,LabVec2 *out,size_t *n){
    *n=0;LabVec2 pts[LAB_POLYGON_POINTS+2];size_t k=0;
    for(size_t i=0;i<count;i++){if(k&&dist(c[i],pts[k-1])<=tol)continue;if(k==LAB_POLYGON_POINTS+1){*n=0;return LAB_POLY_TOO_MANY;}pts[k++]=c[i];}
    if(k>=4&&dist(pts[k-1],pts[0])<=tol){memcpy(out,pts,(k-1)*sizeof *pts);*n=k-1;return LAB_POLY_POLYGON;}   /* closed on the first point: the polygon of the points before it */
    if(k>LAB_POLYGON_POINTS){*n=0;return LAB_POLY_TOO_MANY;}
    if(k<2)return LAB_POLY_NOTHING;
    memcpy(out,pts,k*sizeof *pts);*n=k;return LAB_POLY_LINES;
}
bool lab_sketch_arc3(LabVec2 a,LabVec2 b,LabVec2 c,LabVec2 *center,double *radius,double *start,double *sweep){
    double d=2*(a.x*(b.y-c.y)+b.x*(c.y-a.y)+c.x*(a.y-b.y)),scale=fmax(dist(a,b),fmax(dist(b,c),dist(a,c)));
    if(!(scale>0)||fabs(d)<1e-6*scale*scale)return false;
    double aa=a.x*a.x+a.y*a.y,bb=b.x*b.x+b.y*b.y,cc=c.x*c.x+c.y*c.y;
    LabVec2 o={(aa*(b.y-c.y)+bb*(c.y-a.y)+cc*(a.y-b.y))/d,(aa*(c.x-b.x)+bb*(a.x-c.x)+cc*(b.x-a.x))/d};
    double ta=atan2(a.y-o.y,a.x-o.x),tb=atan2(b.y-o.y,b.x-o.x),tc=atan2(c.y-o.y,c.x-o.x);
    double ab=fmod(tb-ta+4*LAB_PI,2*LAB_PI),ac=fmod(tc-ta+4*LAB_PI,2*LAB_PI);   /* counterclockwise from a: through c before b, or the other way round */
    *center=o;*radius=dist(o,a);
    if(ac<ab){*start=ta;*sweep=ab;}else{*start=tb;*sweep=2*LAB_PI-ab;}   /* the element is counterclockwise: from b when the arc turns clockwise from a */
    return *sweep>0;
}
double lab_sketch_segment_distance(LabVec2 p,LabVec2 a,LabVec2 b){
    double dx=b.x-a.x,dy=b.y-a.y,l2=dx*dx+dy*dy;if(!(l2>0))return dist(p,a);double t=((p.x-a.x)*dx+(p.y-a.y)*dy)/l2;t=t<0?0:t>1?1:t;return hypot(p.x-a.x-t*dx,p.y-a.y-t*dy);
}
