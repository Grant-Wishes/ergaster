#include "lab/sketch.h"
#include "internal.h"
#include "compensated.h"
#include "profile_internal.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CURVE_LIMIT 4096
static bool near(LabVec2 a,LabVec2 b) {return hypot(a.x-b.x,a.y-b.y)<=LAB_LINEAR_TOL;}
static double cross(LabVec2 a,LabVec2 b) {return lab_cross_difference(a.x,b.y,a.y,b.x);}
static LabVec2 sub(LabVec2 a,LabVec2 b){return (LabVec2){a.x-b.x,a.y-b.y};}
LabVec3 lab_plane_point(LabPlane p,double o,double x,double y,double z) {
    if(p==LAB_XZ)return (LabVec3){x,-o-z,y};
    if(p==LAB_YZ)return (LabVec3){o+z,x,y};
    return (LabVec3){x,y,o+z};
}
LabVec2 lab_curve_point(const LabCurve *c,double t) {
    if(c->arc)return (LabVec2){c->center.x+c->radius*cos(c->start+c->sweep*t),c->center.y+c->radius*sin(c->start+c->sweep*t)};
    return (LabVec2){c->a.x+(c->b.x-c->a.x)*t,c->a.y+(c->b.y-c->a.y)*t};
}
void lab_profile_free(LabProfile *p){if(p){for(size_t i=0;i<p->count;i++)free(p->loops[i].curves);free(p->loops);memset(p,0,sizeof *p);}}
static LabCurve line(LabId id,unsigned side,LabVec2 a,LabVec2 b){return (LabCurve){.element=id,.side=side,.a=a,.b=b};}
static void reverse(LabCurve *c){LabVec2 t=c->a;c->a=c->b;c->b=t;if(c->arc){c->start+=c->sweep;c->sweep=-c->sweep;}}
static double angle_mod(double v){v=fmod(v,2*LAB_PI);return v<0?v+2*LAB_PI:v;}
static bool on_arc(const LabCurve *c,LabVec2 p) {
    double angle=atan2(p.y-c->center.y,p.x-c->center.x),delta=angle_mod((angle-c->start)*(c->sweep>0?1:-1));
    return fabs(c->sweep)>=2*LAB_PI-LAB_ANGULAR_TOL || delta<=fabs(c->sweep)+LAB_ANGULAR_TOL || delta>=2*LAB_PI-LAB_ANGULAR_TOL;
}
/* Analytic line/circle intersections. Long-double orientation avoids cancellation
   in line predicates; tolerance is applied in metres, never screen coordinates. */
static bool invalid_hit(const LabCurve *a,const LabCurve *b,LabVec2 p,bool adjacent) {
    if(a->arc && !on_arc(a,p))return false;
    if(b->arc && !on_arc(b,p))return false;
    return !(adjacent && (near(p,a->a)||near(p,a->b)) && (near(p,b->a)||near(p,b->b)));
}
static bool intersect(const LabCurve *a,const LabCurve *b,bool adjacent) {
    if(!a->arc && b->arc)return intersect(b,a,adjacent);
    if(!a->arc) {
        LabVec2 d=sub(a->b,a->a),e=sub(b->b,b->a),q=sub(b->a,a->a);double den=cross(d,e),scale=hypot(d.x,d.y)*hypot(e.x,e.y);
        if(fabs(den)>1e-14*scale) {
            double t=cross(q,e)/den,u=cross(q,d)/den;
            if(t<-1e-10||t>1+1e-10||u<-1e-10||u>1+1e-10)return false;
            return invalid_hit(a,b,lab_curve_point(a,t),adjacent);
        }
        if(fabs(cross(q,d))>LAB_LINEAR_TOL*hypot(d.x,d.y))return false;
        double dd=d.x*d.x+d.y*d.y,t=(q.x*d.x+q.y*d.y)/dd,u=t+(e.x*d.x+e.y*d.y)/dd;
        double lo=fmax(0,fmin(t,u)),hi=fmin(1,fmax(t,u));
        if(hi<lo-1e-10)return false;
        if((hi-lo)*sqrt(dd)>LAB_LINEAR_TOL)return true;
        return invalid_hit(a,b,lab_curve_point(a,(lo+hi)/2),adjacent);
    }
    if(!b->arc) {
        LabVec2 d=sub(b->b,b->a),q=sub(b->a,a->center);double aa=d.x*d.x+d.y*d.y,bb=2*(q.x*d.x+q.y*d.y),cc=q.x*q.x+q.y*q.y-a->radius*a->radius;
        double disc=bb*bb-4*aa*cc;if(disc<-1e-14*aa*a->radius*a->radius)return false;disc=sqrt(fmax(0,disc));
        double ts[2]={(-bb-disc)/(2*aa),(-bb+disc)/(2*aa)};
        for(unsigned i=0;i<2;i++)if(ts[i]>=-1e-10 && ts[i]<=1+1e-10 && invalid_hit(a,b,lab_curve_point(b,ts[i]),adjacent))return true;
        return false;
    }
    LabVec2 d=sub(b->center,a->center);double dist=hypot(d.x,d.y);
    if(dist<LAB_LINEAR_TOL) {
        if(fabs(a->radius-b->radius)>LAB_LINEAR_TOL)return false;
        /* Coincident arcs: shared endpoints allowed, overlapping interiors rejected. */
        if(on_arc(b,lab_curve_point(a,.5)) || on_arc(a,lab_curve_point(b,.5)))return true;
        return invalid_hit(a,b,a->a,adjacent)||invalid_hit(a,b,a->b,adjacent)||invalid_hit(a,b,b->a,adjacent)||invalid_hit(a,b,b->b,adjacent);
    }
    if(dist>a->radius+b->radius+LAB_LINEAR_TOL || dist<fabs(a->radius-b->radius)-LAB_LINEAR_TOL)return false;
    double x=(a->radius*a->radius-b->radius*b->radius+dist*dist)/(2*dist),h=sqrt(fmax(0,a->radius*a->radius-x*x));
    LabVec2 p={a->center.x+x*d.x/dist,a->center.y+x*d.y/dist};
    for(int sign=-1;sign<=1;sign+=2)if(invalid_hit(a,b,(LabVec2){p.x-sign*h*d.y/dist,p.y+sign*h*d.x/dist},adjacent))return true;
    return false;
}
/* Green integrals, exact for line segments and circular arcs, independent of tessellation. */
static void moments(LabLoop *l);
void lab_loop_moments(LabLoop *l){moments(l);}
static void moments(LabLoop *l) {
    l->area=l->perimeter=l->mx=l->my=l->qxx=l->qxy=0;
    for(size_t i=0;i<l->count;i++) {
        const LabCurve *c=&l->curves[i];double x=c->a.x,y=c->a.y,dx=c->b.x-x,dy=c->b.y-y;
        if(!c->arc) {
            l->area+=.5*cross(c->a,c->b);l->perimeter+=hypot(dx,dy);
            l->mx+=.5*dy*(x*x+x*dx+dx*dx/3);l->my-=.5*dx*(y*y+y*dy+dy*dy/3);
            l->qxx+=dy/3*(x*x*x+1.5*x*x*dx+x*dx*dx+dx*dx*dx/4);
            l->qxy+=.5*dy*(x*x*y+(x*x*dy+2*x*dx*y)/2+(2*x*dx*dy+dx*dx*y)/3+dx*dx*dy/4);
        } else {
            double a=c->start,b=a+c->sweep,r=c->radius,cx=c->center.x,cy=c->center.y;
            double sa=sin(a),sb=sin(b),ca=cos(a),cb=cos(b);
            double i1=sb-sa,i2=c->sweep/2+(sin(2*b)-sin(2*a))/4,i3=sb-sb*sb*sb/3-sa+sa*sa*sa/3;
            double i4=3*c->sweep/8+(sin(2*b)-sin(2*a))/4+(sin(4*b)-sin(4*a))/32;
            l->area+=.5*(r*cx*i1+r*cy*(ca-cb)+r*r*c->sweep);l->perimeter+=r*fabs(c->sweep);
            l->mx+=.5*r*(cx*cx*i1+2*cx*r*i2+r*r*i3);
            l->my+=.5*r*(cy*cy*(ca-cb)+2*cy*r*(c->sweep/2-(sin(2*b)-sin(2*a))/4)+r*r*(-cb+cb*cb*cb/3+ca-ca*ca*ca/3));
            l->qxx+=r/3*(cx*cx*cx*i1+3*cx*cx*r*i2+3*cx*r*r*i3+r*r*r*i4);
            l->qxy+=.5*r*(cy*(cx*cx*i1+2*cx*r*i2+r*r*i3)+r*(cx*cx*(sb*sb-sa*sa)/2+2*cx*r*(ca*ca*ca-cb*cb*cb)/3+r*r*(pow(ca,4)-pow(cb,4))/4));
        }
    }
}
static bool contains(const LabLoop *l,LabVec2 p) {
    unsigned hits=0;
    for(size_t i=0;i<l->count;i++) {
        const LabCurve *c=&l->curves[i];
        if(!c->arc) {if((c->a.y>p.y)!=(c->b.y>p.y) && c->a.x+(p.y-c->a.y)*(c->b.x-c->a.x)/(c->b.y-c->a.y)>p.x)hits++;}
        else {
            double y=(p.y-c->center.y)/c->radius;if(fabs(y)>=1)continue;
            double angles[2]={asin(y),LAB_PI-asin(y)};
            for(unsigned k=0;k<2;k++) {
                double t=angle_mod((angles[k]-c->start)*(c->sweep>0?1:-1))/fabs(c->sweep);
                if(t<1-1e-12 && c->center.x+c->radius*cos(angles[k])>p.x)hits++;
            }
        }
    }
    return (hits&1)!=0;
}
/* The angle (radians) curve c subtends at p, for a winding number without a ray (so no ray through a vertex or the seam of a circle): a line by
   the angle of its ends; an arc by its chord, plus a whole turn in the direction of its sweep when p lies in the circular segment between chord
   and arc. p must not be on the curve. A point on the chord inside the circle sees the arc subtend half a turn. */
double lab_curve_winding(const LabCurve *c,LabVec2 p){
    LabVec2 a={c->a.x-p.x,c->a.y-p.y},b={c->b.x-p.x,c->b.y-p.y};bool whole=c->arc&&fabs(c->sweep)>=2*LAB_PI-LAB_ANGULAR_TOL;
    double sign=c->sweep>0?1:-1;
    if(!c->arc)return atan2(cross(a,b),a.x*b.x+a.y*b.y);
    bool disk=hypot(p.x-c->center.x,p.y-c->center.y)<c->radius;
    if(whole)return disk?2*LAB_PI*sign:0;
    double side=lab_orient2d(c->a.x,c->a.y,c->b.x,c->b.y,p.x,p.y);
    if(disk&&side==0)return LAB_PI*sign;
    double total=atan2(cross(a,b),a.x*b.x+a.y*b.y);
    if(disk){LabVec2 m=lab_curve_point(c,.5);double mid=lab_orient2d(c->a.x,c->a.y,c->b.x,c->b.y,m.x,m.y);if((side>0)==(mid>0))total+=2*LAB_PI*sign;}
    return total;
}
static bool encloses(const LabLoop *l,LabVec2 p){double total=0;for(size_t i=0;i<l->count;i++)total+=lab_curve_winding(&l->curves[i],p);return fabs(total)>LAB_PI;}
static LabResult failf(LabCode code,LabId id,const char *format,...){
    LabResult r={.code=code,.id=id};va_list args;va_start(args,format);vsnprintf(r.message,sizeof r.message,format,args);va_end(args);return r;
}
/* ---- corners: a fillet (tangent arc of radius r) or a chamfer (a line at setback d on both lines) replaces one line-line corner ----
   Applied after the loops are chained, in the order of the constraint table, before the checks of lab_profile_finish (which then see the new
   curves: a fillet too large to fit its lines is refused here, one that runs into other geometry there). The new curve carries the ID of the
   constraint as its element (side 0), so the swept face it makes is referenced like any other side. The Green moments stay exact: the new
   curve is a line or a circular arc. */
static LabResult corner(const LabSolvedSketch *s,LabProfile *out,const LabSolvedCorner *k){
    const LabSketchConstraint *d=&k->definition;bool fillet=d->type==LAB_FILLET;const char *what=fillet?"fillet":"chamfer";double size=k->value;
    if(!isfinite(size))return failf(LAB_EVALUATION,d->id,"%s: the %s does not evaluate to a length",what,fillet?"radius":"distance");
    if(size<LAB_MIN_GEOMETRY)return failf(LAB_EVALUATION,d->id,"%s: the %s must be at least 1 um",what,fillet?"radius":"distance");
    const LabSolvedElement *a=lab_solved_element(s,d->a),*b=d->b?lab_solved_element(s,d->b):NULL;
    if(!a||(d->b&&!b))return failf(LAB_REFERENCE_MISSING,d->id,"%s: corner element missing",what);
    const double *v=a->value;LabVec2 at;
    switch(a->definition.type){
    case LAB_SKETCH_LINE:if(d->a_point>1)return failf(LAB_EVALUATION,d->id,"%s: a line has ends 0 and 1",what);at=(LabVec2){v[2*d->a_point],v[2*d->a_point+1]};break;
    case LAB_SKETCH_POINT:at=(LabVec2){v[0],v[1]};break;
    case LAB_SKETCH_RECTANGLE:{if(d->a_point>3)return failf(LAB_EVALUATION,d->id,"%s: a rectangle has corners 1 to 4",what);
        const LabVec2 pts[4]={{v[0],v[1]},{v[0]+v[2],v[1]},{v[0]+v[2],v[1]+v[3]},{v[0],v[1]+v[3]}};at=pts[d->a_point];break;}
    default:return failf(LAB_EVALUATION,d->id,"%s: the corner is a line end, a polygon point or a rectangle corner; corners on arcs and circles are not supported in v0.1",what);
    }
    if(a->definition.construction)return failf(LAB_EVALUATION,d->id,"%s: the corner is on a construction element, not on the profile",what);
    if(b){
        if(b->definition.type!=LAB_SKETCH_LINE||d->b_point>1)return failf(LAB_EVALUATION,d->id,"%s: the second element must be a line end",what);
        if(!near(at,(LabVec2){b->value[2*d->b_point],b->value[2*d->b_point+1]}))return failf(LAB_EVALUATION,d->id,"%s: the two lines do not meet at the corner",what);
    }
    LabLoop *l=NULL;size_t i=0;
    for(size_t j=0;j<out->count&&!l;j++)for(size_t c=0;c<out->loops[j].count;c++)if(!out->loops[j].curves[c].arc&&near(out->loops[j].curves[c].b,at)){l=&out->loops[j];i=c;break;}
    if(!l){
        for(size_t j=0;j<out->count;j++)for(size_t c=0;c<out->loops[j].count;c++)if(near(out->loops[j].curves[c].b,at))return failf(LAB_EVALUATION,d->id,"%s: v0.1 rounds corners between two lines; this corner joins an arc",what);
        return failf(LAB_EVALUATION,d->id,"%s: the corner is not a vertex of the profile (a construction element, or a corner already rounded)",what);
    }
    size_t o=(i+1)%l->count;LabCurve *in=&l->curves[i],*next=&l->curves[o];
    if(next->arc||o==i)return failf(LAB_EVALUATION,d->id,"%s: v0.1 rounds corners between two lines; this corner joins an arc",what);
    LabId pair[2]={in->element,next->element};
    if(b&&!((pair[0]==d->a&&pair[1]==d->b)||(pair[0]==d->b&&pair[1]==d->a)))return failf(LAB_EVALUATION,d->id,"%s: the two lines do not meet at this corner of the profile",what);
    double lin=hypot(at.x-in->a.x,at.y-in->a.y),lout=hypot(next->b.x-at.x,next->b.y-at.y);
    LabVec2 u={(at.x-in->a.x)/lin,(at.y-in->a.y)/lin},w={(next->b.x-at.x)/lout,(next->b.y-at.y)/lout};
    double turn=lab_orient2d(in->a.x,in->a.y,at.x,at.y,next->b.x,next->b.y)/(lin*lout),along=u.x*w.x+u.y*w.y;   /* sin and cos of the turn */
    if(fabs(turn)<1e-9)return failf(LAB_EVALUATION,d->id,along>0?"%s: the corner is straight (180 deg): there is nothing to round":"%s: the lines fold back on each other",what);
    double phi=atan2(fabs(turn),-along),half=phi/2;   /* the angle between the two lines at the corner, 0 < phi < pi */
    double t=fillet?size/tan(half):size;               /* the setback along each line */
    double room=fmin(lin,lout);
    if(t>room+LAB_LINEAR_TOL)return failf(LAB_EVALUATION,d->id,"%s too large for this corner: it needs %.6g mm along each line, the shorter line has %.6g mm",what,t*1e3,room*1e3);
    bool eat_in=lin-t<=LAB_LINEAR_TOL,eat_out=lout-t<=LAB_LINEAR_TOL;
    if((!eat_in&&lin-t<LAB_MIN_GEOMETRY)||(!eat_out&&lout-t<LAB_MIN_GEOMETRY))return failf(LAB_EVALUATION,d->id,"%s would leave a line shorter than 1 um: make it %.6g mm (the whole line) or smaller",what,room*1e3);
    LabVec2 t1=eat_in?in->a:(LabVec2){at.x-u.x*t,at.y-u.y*t},t2=eat_out?next->b:(LabVec2){at.x+w.x*t,at.y+w.y*t};
    LabCurve made={.element=d->id,.side=0,.a=t1,.b=t2};
    if(fillet){
        LabVec2 bis={w.x-u.x,w.y-u.y};double bl=hypot(bis.x,bis.y);bis.x/=bl;bis.y/=bl;double reach=size/sin(half);
        made.arc=true;made.radius=size;made.center=(LabVec2){at.x+bis.x*reach,at.y+bis.y*reach};
        made.start=atan2(t1.y-made.center.y,t1.x-made.center.x);made.sweep=(turn>0?1:-1)*(LAB_PI-phi);
    }
    if(hypot(t2.x-t1.x,t2.y-t1.y)<LAB_MIN_GEOMETRY)return failf(LAB_EVALUATION,d->id,"%s smaller than 1 um at this corner",what);
    LabCurve *curves=calloc(l->count+1,sizeof *curves);if(!curves)return failf(LAB_OOM,d->id,"%s allocation failed",what);
    size_t n=0;
    for(size_t c=0;c<l->count;c++){
        if(c==i){if(!eat_in){curves[n]=*in;curves[n].b=t1;n++;}curves[n++]=made;continue;}
        if(c==o){if(!eat_out){curves[n]=*next;curves[n].a=t2;n++;}continue;}
        curves[n++]=l->curves[c];
    }
    if(n<2){free(curves);return failf(LAB_EVALUATION,d->id,"%s consumes the whole loop",what);}
    free(l->curves);l->curves=curves;l->count=n;
    return lab_result(LAB_OK,d->id,"corner applied");
}
LabResult lab_profile_extract(const LabSolvedSketch *s,LabProfile *out) {
    if(!s||!out)return lab_result(LAB_INVALID,0,"null profile argument");
    memset(out,0,sizeof *out);out->plane=s->plane;out->offset=s->offset;
    if(s->diagnostics.state>=LAB_SOLVE_CONFLICT)return lab_result(LAB_EVALUATION,s->feature,"cannot extract conflicting sketch");
    LabCurve *pool=calloc(CURVE_LIMIT,sizeof *pool);bool *used=calloc(CURVE_LIMIT,sizeof *used);size_t n=0;LabResult result=lab_result(LAB_EVALUATION,s->feature,"invalid profile");
    if(!pool||!used){result=lab_result(LAB_OOM,s->feature,"profile allocation failed");goto done;}
#define ADD(c) do {if(n==CURVE_LIMIT){result=lab_result(LAB_EVALUATION,s->feature,"profile curve limit");goto done;}pool[n++]=(c);}while(0)
    for(size_t i=0;i<s->count;i++) {
        const LabSolvedElement *e=&s->elements[i];const double *v=e->value;LabId id=e->definition.id;
        if(e->definition.construction || e->definition.type==LAB_SKETCH_POINT)continue;
        if(e->definition.type==LAB_SKETCH_LINE) {ADD(line(id,0,(LabVec2){v[0],v[1]},(LabVec2){v[2],v[3]}));}
        else if(e->definition.type==LAB_SKETCH_RECTANGLE) {
            if(v[2]<LAB_MIN_GEOMETRY || v[3]<LAB_MIN_GEOMETRY){result=lab_result(LAB_EVALUATION,id,"rectangle dimensions below supported scale");goto done;}
            LabVec2 pts[4]={{v[0],v[1]},{v[0]+v[2],v[1]},{v[0]+v[2],v[1]+v[3]},{v[0],v[1]+v[3]}};
            for(unsigned j=0;j<4;j++)ADD(line(id,j,pts[j],pts[(j+1)%4]));
        } else if(e->definition.type==LAB_SKETCH_POLYGON) {
            for(unsigned j=0;j<e->definition.point_count;j++) {
                const LabSolvedElement *a=lab_solved_element(s,e->definition.points[j]),*b=lab_solved_element(s,e->definition.points[(j+1)%e->definition.point_count]);
                if(!a||!b){result=lab_result(LAB_REFERENCE_MISSING,id,"polygon point missing");goto done;}
                ADD(line(id,j,(LabVec2){a->value[0],a->value[1]},(LabVec2){b->value[0],b->value[1]}));
            }
        } else {
            double sweep=e->definition.type==LAB_SKETCH_CIRCLE?2*LAB_PI:v[4];
            if(v[2]<LAB_MIN_GEOMETRY || fabs(sweep)<LAB_ANGULAR_TOL || fabs(sweep)>2*LAB_PI+LAB_ANGULAR_TOL){result=lab_result(LAB_EVALUATION,id,"invalid radius or arc sweep");goto done;}
            LabCurve c={.element=id,.arc=true,.center={v[0],v[1]},.radius=v[2],.start=e->definition.type==LAB_SKETCH_CIRCLE?0:v[3],.sweep=sweep};c.a=lab_curve_point(&c,0);c.b=lab_curve_point(&c,1);ADD(c);
        }
    }
    if(!n){result=lab_result(LAB_EVALUATION,s->feature,"sketch has no profile curves");goto done;}
    for(size_t i=0;i<n;i++)if(!pool[i].arc && hypot(pool[i].a.x-pool[i].b.x,pool[i].a.y-pool[i].b.y)<LAB_MIN_GEOMETRY){result=lab_result(LAB_EVALUATION,pool[i].element,"degenerate profile edge");goto done;}
    out->loops=calloc(n,sizeof *out->loops);if(!out->loops){result=lab_result(LAB_OOM,s->feature,"loop allocation failed");goto done;}
    for(size_t start=0;start<n;start++)if(!used[start]) {
        LabLoop *l=&out->loops[out->count++];l->parent=-1;l->curves=calloc(n,sizeof *l->curves);if(!l->curves){result=lab_result(LAB_OOM,s->feature,"curve allocation failed");goto done;}
        l->curves[l->count++]=pool[start];used[start]=true;
        while(!near(l->curves[l->count-1].b,l->curves[0].a)) {
            LabVec2 end=l->curves[l->count-1].b;size_t match=SIZE_MAX;bool flip=false;
            for(size_t j=0;j<n;j++)if(!used[j] && (near(end,pool[j].a)||near(end,pool[j].b))) {
                if(match!=SIZE_MAX){result=lab_result(LAB_EVALUATION,s->feature,"branched/ambiguous profile vertex");goto done;}
                match=j;flip=near(end,pool[j].b);
            }
            if(match==SIZE_MAX){result=lab_result(LAB_EVALUATION,s->feature,"open profile loop");goto done;}
            LabCurve c=pool[match];if(flip)reverse(&c);l->curves[l->count++]=c;used[match]=true;
        }
        moments(l);if(fabs(l->area)<LAB_MIN_GEOMETRY*LAB_MIN_GEOMETRY){result=lab_result(LAB_EVALUATION,s->feature,"zero-area profile");goto done;}
    }
    for(size_t k=0;k<s->corner_count;k++){result=corner(s,out,&s->corners[k]);if(result.code)goto done;}
    result=lab_profile_finish(out,s->feature);
done:
    free(pool);free(used);if(result.code)lab_profile_free(out);return result;
#undef ADD
}
/* The checks and measures every profile passes, extracted from a sketch or made by a Boolean: loop moments, no two curves crossing or touching
   (consecutive curves of a loop meet at their shared end only), nesting (depth, parent), orientation (even depth CCW, odd CW), totals, bounds. */
LabResult lab_profile_finish(LabProfile *out,LabId feature){
    for(size_t i=0;i<out->count;i++){LabLoop *l=&out->loops[i];l->depth=0;l->parent=-1;moments(l);if(fabs(l->area)<LAB_MIN_GEOMETRY*LAB_MIN_GEOMETRY)return lab_result(LAB_EVALUATION,feature,"zero-area profile");}
    out->area=out->perimeter=out->mx=out->my=out->qxx=out->qxy=0;
    for(size_t i=0;i<out->count;i++)for(size_t j=i;j<out->count;j++) {
        LabLoop *a=&out->loops[i],*b=&out->loops[j];
        for(size_t u=0;u<a->count;u++)for(size_t v=i==j?u+1:0;v<b->count;v++) {
            bool adjacent=i==j && (v==u+1 || (u==0 && v==a->count-1));
            if(intersect(&a->curves[u],&b->curves[v],adjacent))return lab_result(LAB_EVALUATION,feature,"intersecting/touching profile boundaries");
        }
    }
    out->minimum=(LabVec2){INFINITY,INFINITY};out->maximum=(LabVec2){-INFINITY,-INFINITY};
    for(size_t i=0;i<out->count;i++) {
        LabLoop *l=&out->loops[i];double parent_area=INFINITY;
        for(size_t j=0;j<out->count;j++)if(j!=i && encloses(&out->loops[j],l->curves[0].a)) {   /* winding, not a ray: aligned seams and vertices are common */
            l->depth++;double area=fabs(out->loops[j].area);if(area<parent_area){parent_area=area;l->parent=(int)j;}
        }
        if((l->area>0)!=(l->depth%2==0)){for(size_t k=0;k<l->count/2;k++){LabCurve t=l->curves[k];l->curves[k]=l->curves[l->count-1-k];l->curves[l->count-1-k]=t;}for(size_t k=0;k<l->count;k++)reverse(&l->curves[k]);moments(l);}
        out->area+=l->area;out->perimeter+=l->perimeter;out->mx+=l->mx;out->my+=l->my;out->qxx+=l->qxx;out->qxy+=l->qxy;
        for(size_t k=0;k<l->count;k++) {
            LabCurve *c=&l->curves[k];LabVec2 points[6]={c->a,c->b};unsigned count=2;
            if(c->arc)for(unsigned q=0;q<4;q++){LabVec2 pt={c->center.x+c->radius*cos(q*LAB_PI/2),c->center.y+c->radius*sin(q*LAB_PI/2)};if(on_arc(c,pt))points[count++]=pt;}
            for(unsigned q=0;q<count;q++){out->minimum.x=fmin(out->minimum.x,points[q].x);out->minimum.y=fmin(out->minimum.y,points[q].y);out->maximum.x=fmax(out->maximum.x,points[q].x);out->maximum.y=fmax(out->maximum.y,points[q].y);}
        }
    }
    if(out->area<=LAB_MIN_GEOMETRY*LAB_MIN_GEOMETRY)return lab_result(LAB_EVALUATION,feature,"empty profile region");
    return lab_result(LAB_OK,feature,"profile evaluated");
}

bool lab_profile_contains(const LabProfile *p,LabVec2 point){bool in=false;for(size_t i=0;i<p->count;i++)if(contains(p->loops+i,point))in=!in;return in;}
