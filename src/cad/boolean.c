/* v0.1 Booleans of profiles (docs/GEOMETRY.md, "Booleans"). A solid Boolean of two sweeps that is again one sweep (two extrusions on the same
   sketch plane, two coaxial revolutions) is the sweep of the 2D Boolean of their profiles; evaluate.c decides when that holds and refuses the
   rest. Here: the 2D Boolean of two profiles of lines and circular arcs, by the arrangement of their boundaries.
   1. Every curve of A and B is a source; its ends are vertices. Vertices closer than LAB_LINEAR_TOL are one vertex (the first coordinates win),
      so a point where A and B meet has one set of coordinates on both sides.
   2. Exact intersections of each A curve with each B curve (line-line by orientation, line-circle and circle-circle by the analytic roots;
      collinear lines and arcs of one circle by their overlap interval) split the sources; a tangency is one split point.
   3. The pieces between consecutive splits are classified against the other profile: ON (its endpoints and its middle on a piece of the other
      profile, the same or the opposite direction), else IN or OUT by the winding number of its middle point, computed in closed form for lines
      and arcs (no ray, so no ray through a vertex). A middle point within a few tolerances of the other boundary that is not ON is a
      near-coincidence the arrangement cannot decide: refused, never guessed.
   4. Union keeps A out, B out and A on-same; intersection A in, B in and A on-same; difference A out, B in reversed and A on-opposite.
   5. The kept pieces are chained by vertex. A vertex with two ways out is a result that touches itself at a point: refused (a sweep of it would
      have a zero-thickness edge). Consecutive pieces of one source are merged back, so a curve split by a touch stays one curve.
   6. A curve shorter than LAB_MIN_GEOMETRY (1 um) in the result is refused (the profile extraction refuses it too); then lab_profile_finish
      (moments, no crossings, nesting, orientation, bounds).
   Each result curve keeps the element and side of the curve it came from. Profiles in and out are oriented with the interior on the left. */
#include "lab/sketch.h"
#include "internal.h"
#include "compensated.h"
#include "profile_internal.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOL LAB_LINEAR_TOL
typedef struct {int input;LabCurve c;double *t;int *v;size_t n,cap;} Source;
enum {OUT,IN,SAME,OPPOSITE};
typedef struct {size_t source;double t0,t1;int v0,v1;int cls;bool keep,reversed,used;} Piece;
typedef struct {LabVec2 *v;size_t nv,cv;Source *s;size_t ns;Piece *p;size_t np,cp;LabId feature;LabResult error;} Arr;

static LabResult failf(LabCode code,LabId id,const char *format,...){
 LabResult r={.code=code,.id=id};va_list args;va_start(args,format);vsnprintf(r.message,sizeof r.message,format,args);va_end(args);return r;
}
static double dist(LabVec2 a,LabVec2 b){return hypot(a.x-b.x,a.y-b.y);}
static double mod2pi(double v){v=fmod(v,2*LAB_PI);return v<0?v+2*LAB_PI:v;}
static bool full_circle(const LabCurve *c){return c->arc&&fabs(c->sweep)>=2*LAB_PI-LAB_ANGULAR_TOL;}
/* the parameter (0..1) of the point of circle angle `angle` on arc c, or a value outside [0,1] when it is off the arc */
static double arc_param(const LabCurve *c,double angle){
 double d=mod2pi((angle-c->start)*(c->sweep>0?1:-1)),span=fabs(c->sweep);
 if(full_circle(c))return d/span;
 if(d<=span+LAB_ANGULAR_TOL)return fmin(d/span,1);
 if(d>=2*LAB_PI-LAB_ANGULAR_TOL)return 0;   /* just before the start */
 return -1;
}
static double param_of(const LabCurve *c,LabVec2 p){
 if(c->arc)return arc_param(c,atan2(p.y-c->center.y,p.x-c->center.x));
 double dx=c->b.x-c->a.x,dy=c->b.y-c->a.y;return ((p.x-c->a.x)*dx+(p.y-c->a.y)*dy)/(dx*dx+dy*dy);
}
static double length(const LabCurve *c){return c->arc?fabs(c->sweep)*c->radius:dist(c->a,c->b);}

/* ---- vertices and split points ---- */
static int vertex(Arr *r,LabVec2 p){
 for(size_t i=0;i<r->nv;i++)if(dist(r->v[i],p)<=TOL)return (int)i;
 if(r->nv==r->cv){size_t c=r->cv?2*r->cv:64;LabVec2 *v=realloc(r->v,c*sizeof *v);if(!v){r->error=failf(LAB_OOM,r->feature,"Boolean vertex allocation failed");return -1;}r->v=v;r->cv=c;}
 r->v[r->nv]=p;return (int)r->nv++;
}
static bool push(Arr *r,size_t source,double t,int v){
 Source *s=r->s+source;
 if(s->n==s->cap){size_t c=s->cap?2*s->cap:8;double *t2=realloc(s->t,c*sizeof *t2);if(!t2){r->error=failf(LAB_OOM,r->feature,"Boolean split allocation failed");return false;}s->t=t2;int *v2=realloc(s->v,c*sizeof *v2);if(!v2){r->error=failf(LAB_OOM,r->feature,"Boolean split allocation failed");return false;}s->v=v2;s->cap=c;}
 s->t[s->n]=t;s->v[s->n]=v;s->n++;return true;
}
/* a split of a source at the vertex `p` snaps to; one split per vertex (the seam of a whole circle is its split at 0 and at 1) */
static bool split(Arr *r,size_t source,double t,LabVec2 p){
 Source *s=r->s+source;int v=vertex(r,p);if(v<0)return false;
 for(size_t i=0;i<s->n;i++)if(s->v[i]==v)return true;
 return push(r,source,fmin(1,fmax(0,t)),v);
}
/* a point where curves i and j of the two profiles meet: split both, at the vertex the point snaps to */
static bool meet(Arr *r,size_t i,size_t j,LabVec2 p){
 int v=vertex(r,p);if(v<0)return false;p=r->v[v];
 return split(r,i,param_of(&r->s[i].c,p),p)&&split(r,j,param_of(&r->s[j].c,p),p);
}

/* ---- intersections, exact up to the rounding of the roots ---- */
static bool on_segment(const LabCurve *c,LabVec2 p){double t=param_of(c,p),l=length(c);return t>=-TOL/l&&t<=1+TOL/l;}
static bool on_curve(const LabCurve *c,LabVec2 p){
 if(!c->arc)return on_segment(c,p);
 double t=param_of(c,p);if(t>=0&&t<=1)return true;
 return dist(p,c->a)<=TOL||dist(p,c->b)<=TOL;
}
static bool line_line(Arr *r,size_t i,size_t j){
 const LabCurve *a=&r->s[i].c,*b=&r->s[j].c;double la=dist(a->a,a->b),lb=dist(b->a,b->b);
 /* signed distances of b's ends from line a and of a's ends from line b, by the robust orientation */
 double db0=lab_orient2d(a->a.x,a->a.y,a->b.x,a->b.y,b->a.x,b->a.y)/la,db1=lab_orient2d(a->a.x,a->a.y,a->b.x,a->b.y,b->b.x,b->b.y)/la;
 double da0=lab_orient2d(b->a.x,b->a.y,b->b.x,b->b.y,a->a.x,a->a.y)/lb,da1=lab_orient2d(b->a.x,b->a.y,b->b.x,b->b.y,a->b.x,a->b.y)/lb;
 if(fabs(db0)<=TOL&&fabs(db1)<=TOL){
  /* collinear: the ends of each that lie on the other bound the overlap */
  const LabVec2 ends[4]={a->a,a->b,b->a,b->b};
  for(unsigned k=0;k<4;k++)if(on_segment(a,ends[k])&&on_segment(b,ends[k])&&!meet(r,i,j,ends[k]))return false;
  return true;
 }
 /* an end of one on the other (a T or an L) */
 const LabVec2 ends[4]={a->a,a->b,b->a,b->b};const double side[4]={da0,da1,db0,db1};
 bool touched=false;
 for(unsigned k=0;k<4;k++)if(fabs(side[k])<=TOL&&on_segment(k<2?b:a,ends[k])){if(!meet(r,i,j,ends[k]))return false;touched=true;}
 if(touched)return true;
 if((db0>0)==(db1>0)||(da0>0)==(da1>0))return true;   /* no proper crossing */
 double t=db0/(db0-db1);   /* along b, from the signed distances: exact to rounding */
 LabVec2 p={b->a.x+(b->b.x-b->a.x)*t,b->a.y+(b->b.y-b->a.y)*t};
 return meet(r,i,j,p);
}
static bool line_arc(Arr *r,size_t i,size_t j){
 size_t li=r->s[i].c.arc?j:i,ai=r->s[i].c.arc?i:j;const LabCurve *l=&r->s[li].c,*c=&r->s[ai].c;
 double len=dist(l->a,l->b),h=lab_orient2d(l->a.x,l->a.y,l->b.x,l->b.y,c->center.x,c->center.y)/len;   /* signed distance of the centre */
 if(fabs(h)>c->radius+TOL)return true;
 LabVec2 d={(l->b.x-l->a.x)/len,(l->b.y-l->a.y)/len};double s=(c->center.x-l->a.x)*d.x+(c->center.y-l->a.y)*d.y;
 LabVec2 foot={l->a.x+d.x*s,l->a.y+d.y*s};
 double q=c->radius*c->radius-h*h,half=q>0?sqrt(q):0;
 if(fabs(fabs(h)-c->radius)<=TOL)half=0;   /* tangent: one point */
 /* ends of either curve on the other snap first */
 const LabVec2 ends[4]={l->a,l->b,c->a,c->b};
 for(unsigned k=0;k<4;k++){const LabCurve *other=k<2?c:l;if(full_circle(c)&&k>=2)continue;
  double off=other->arc?fabs(dist(ends[k],other->center)-other->radius):fabs(lab_orient2d(l->a.x,l->a.y,l->b.x,l->b.y,ends[k].x,ends[k].y)/len);
  if(off<=TOL&&on_curve(other,ends[k])&&!meet(r,li,ai,ends[k]))return false;}
 for(int sign=-1;sign<=1;sign+=2){
  LabVec2 p={foot.x+sign*half*d.x,foot.y+sign*half*d.y};
  if(on_segment(l,p)&&on_curve(c,p)&&!meet(r,li,ai,p))return false;
  if(half==0)break;
 }
 return true;
}
static bool arc_arc(Arr *r,size_t i,size_t j){
 const LabCurve *a=&r->s[i].c,*b=&r->s[j].c;double d=dist(a->center,b->center);
 if(d<=TOL&&fabs(a->radius-b->radius)<=TOL){
  /* one circle: the ends of each on the other bound the overlaps */
  const LabVec2 ends[4]={a->a,a->b,b->a,b->b};   /* the seam of a whole circle too: the two circles are then split at the same points */
  for(unsigned k=0;k<4;k++)if(on_curve(a,ends[k])&&on_curve(b,ends[k])&&!meet(r,i,j,ends[k]))return false;
  return true;
 }
 if(d>a->radius+b->radius+TOL||d<fabs(a->radius-b->radius)-TOL||d<=TOL)return true;
 const LabVec2 ends[4]={a->a,a->b,b->a,b->b};
 for(unsigned k=0;k<4;k++){const LabCurve *other=k<2?b:a;if((k<2&&full_circle(a))||(k>=2&&full_circle(b)))continue;
  if(fabs(dist(ends[k],other->center)-other->radius)<=TOL&&on_curve(other,ends[k])&&!meet(r,i,j,ends[k]))return false;}
 double x=(a->radius*a->radius-b->radius*b->radius+d*d)/(2*d),q=a->radius*a->radius-x*x,h=q>0?sqrt(q):0;
 if(fabs(d-(a->radius+b->radius))<=TOL||fabs(d-fabs(a->radius-b->radius))<=TOL)h=0;   /* tangent circles: one point */
 LabVec2 u={(b->center.x-a->center.x)/d,(b->center.y-a->center.y)/d},m={a->center.x+u.x*x,a->center.y+u.y*x};
 for(int sign=-1;sign<=1;sign+=2){
  LabVec2 p={m.x-sign*h*u.y,m.y+sign*h*u.x};
  if(on_curve(a,p)&&on_curve(b,p)&&!meet(r,i,j,p))return false;
  if(h==0)break;
 }
 return true;
}

/* ---- classification ---- */
static LabVec2 piece_point(const Arr *r,const Piece *p,double f){
 const LabCurve *c=&r->s[p->source].c;double t=p->t0+(p->t1-p->t0)*f;
 if(!c->arc)return (LabVec2){r->v[p->v0].x+(r->v[p->v1].x-r->v[p->v0].x)*f,r->v[p->v0].y+(r->v[p->v1].y-r->v[p->v0].y)*f};
 return lab_curve_point(c,t);
}
/* winding number of `p` about the closed curves of profile `input` (lab_curve_winding: no ray, so no ray through a vertex) */
static double winding(const Arr *r,int input,LabVec2 p){
 double total=0;
 for(size_t k=0;k<r->ns;k++)if(r->s[k].input==input)total+=lab_curve_winding(&r->s[k].c,p);
 return total/(2*LAB_PI);
}
/* distance from `p` to the boundary of profile `input` */
static double boundary_distance(const Arr *r,int input,LabVec2 p){
 double best=INFINITY;
 for(size_t k=0;k<r->ns;k++){
  const Source *s=r->s+k;if(s->input!=input)continue;const LabCurve *c=&s->c;double d;
  if(c->arc){double t=arc_param(c,atan2(p.y-c->center.y,p.x-c->center.x));d=t>=0&&t<=1?fabs(dist(p,c->center)-c->radius):fmin(dist(p,c->a),dist(p,c->b));}
  else{double dx=c->b.x-c->a.x,dy=c->b.y-c->a.y,t=((p.x-c->a.x)*dx+(p.y-c->a.y)*dy)/(dx*dx+dy*dy);t=fmin(1,fmax(0,t));d=dist(p,(LabVec2){c->a.x+dx*t,c->a.y+dy*t});}
  best=fmin(best,d);
 }
 return best;
}
/* ON: another piece of the other profile with the same end vertices and the same middle point */
static int coincident(const Arr *r,const Piece *p){
 LabVec2 m=piece_point(r,p,.5);
 for(size_t k=0;k<r->np;k++){
  const Piece *q=r->p+k;if(r->s[q->source].input==r->s[p->source].input)continue;
  bool same=q->v0==p->v0&&q->v1==p->v1,opposite=q->v0==p->v1&&q->v1==p->v0;if(!same&&!opposite)continue;
  if(dist(piece_point(r,q,.5),m)>8*TOL)continue;
  if(p->v0==p->v1){const LabCurve *a=&r->s[p->source].c,*b=&r->s[q->source].c;return (a->sweep>0)==(b->sweep>0)?SAME:OPPOSITE;}   /* two whole circles */
  return same?SAME:OPPOSITE;
 }
 return -1;
}
static bool classify(Arr *r,Piece *p){
 int on=coincident(r,p);if(on>=0){p->cls=on;return true;}
 int other=1-r->s[p->source].input;double fractions[3]={.5,.25,.75};
 for(unsigned k=0;k<3;k++){
  LabVec2 m=piece_point(r,p,fractions[k]);
  if(boundary_distance(r,other,m)<=16*TOL)continue;
  p->cls=fabs(winding(r,other,m))>.5?IN:OUT;return true;
 }
 r->error=failf(LAB_EVALUATION,r->feature,"Boolean: the boundaries of the two bodies nearly coincide (closer than the tolerance, not identical); make them coincide or move one by at least 1 um");
 return false;
}

/* ---- result ---- */
typedef struct {LabCurve c;size_t source;double t0,t1;} Out;
static LabCurve piece_curve(const Arr *r,const Piece *p){
 const Source *s=r->s+p->source;LabCurve c=s->c;c.a=r->v[p->v0];c.b=r->v[p->v1];
 if(c.arc){double start=c.start,sweep=c.sweep;c.start=start+sweep*p->t0;c.sweep=sweep*(p->t1-p->t0);}
 if(p->reversed){LabVec2 t=c.a;c.a=c.b;c.b=t;if(c.arc){c.start+=c.sweep;c.sweep=-c.sweep;}}
 return c;
}
LabResult lab_profile_boolean(const LabProfile *pa,const LabProfile *pb,LabBooleanOp op,LabId feature,LabProfile *out){
 if(!pa||!pb||!out)return lab_result(LAB_INVALID,feature,"null Boolean argument");
 memset(out,0,sizeof *out);out->plane=pa->plane;out->offset=pa->offset;
 Arr r={.feature=feature,.error=lab_result(LAB_OK,feature,"")};LabResult result=lab_result(LAB_OK,feature,"profile Boolean evaluated");
 Out *curves=NULL;size_t total=0;
 for(int input=0;input<2;input++){const LabProfile *pr=input?pb:pa;for(size_t i=0;i<pr->count;i++)total+=pr->loops[i].count;}
 r.s=calloc(total?total:1,sizeof *r.s);if(!r.s){result=failf(LAB_OOM,feature,"Boolean allocation failed");goto done;}
 for(int input=0;input<2;input++){const LabProfile *pr=input?pb:pa;
  for(size_t i=0;i<pr->count;i++)for(size_t k=0;k<pr->loops[i].count;k++){
   Source *s=r.s+r.ns++;s->input=input;s->c=pr->loops[i].curves[k];
   int va=vertex(&r,s->c.a);if(va<0||!push(&r,r.ns-1,0,va)){result=r.error;goto done;}
   if(full_circle(&s->c)?!push(&r,r.ns-1,1,va):!split(&r,r.ns-1,1,s->c.b)){result=r.error;goto done;}
  }}
 /* 2. intersections of every A curve with every B curve */
 for(size_t i=0;i<r.ns;i++)if(r.s[i].input==0)for(size_t j=0;j<r.ns;j++)if(r.s[j].input==1){
  const LabCurve *a=&r.s[i].c,*b=&r.s[j].c;bool ok;
  /* bounding boxes first */
  double ax0=fmin(a->a.x,a->b.x),ax1=fmax(a->a.x,a->b.x),ay0=fmin(a->a.y,a->b.y),ay1=fmax(a->a.y,a->b.y),bx0=fmin(b->a.x,b->b.x),bx1=fmax(b->a.x,b->b.x),by0=fmin(b->a.y,b->b.y),by1=fmax(b->a.y,b->b.y);
  if(a->arc){ax0=a->center.x-a->radius;ax1=a->center.x+a->radius;ay0=a->center.y-a->radius;ay1=a->center.y+a->radius;}
  if(b->arc){bx0=b->center.x-b->radius;bx1=b->center.x+b->radius;by0=b->center.y-b->radius;by1=b->center.y+b->radius;}
  if(ax1<bx0-TOL||bx1<ax0-TOL||ay1<by0-TOL||by1<ay0-TOL)continue;
  if(!a->arc&&!b->arc)ok=line_line(&r,i,j);else if(a->arc&&b->arc)ok=arc_arc(&r,i,j);else ok=line_arc(&r,i,j);
  if(!ok){result=r.error;goto done;}
 }
 /* 3. pieces */
 for(size_t i=0;i<r.ns;i++){
  Source *s=r.s+i;
  /* sort the splits by parameter (with their vertices) */
  for(size_t a=1;a<s->n;a++)for(size_t b=a;b>0&&s->t[b-1]>s->t[b];b--){double t=s->t[b];s->t[b]=s->t[b-1];s->t[b-1]=t;int v=s->v[b];s->v[b]=s->v[b-1];s->v[b-1]=v;}
  for(size_t k=0;k+1<s->n;k++){
   Piece p={.source=i,.t0=s->t[k],.t1=s->t[k+1],.v0=s->v[k],.v1=s->v[k+1]};
   if(p.v0==p.v1&&(p.t1-p.t0)*length(&s->c)<LAB_MIN_GEOMETRY)continue;   /* nothing between two splits at one vertex */
   if(r.np==r.cp){size_t c=r.cp?2*r.cp:64;Piece *v=realloc(r.p,c*sizeof *v);if(!v){result=failf(LAB_OOM,feature,"Boolean allocation failed");goto done;}r.p=v;r.cp=c;}
   r.p[r.np++]=p;
  }
 }
 /* 4. classify and keep */
 for(size_t k=0;k<r.np;k++)if(!classify(&r,r.p+k)){result=r.error;goto done;}
 size_t kept=0;
 for(size_t k=0;k<r.np;k++){
  Piece *p=r.p+k;bool a=r.s[p->source].input==0;
  switch(op){
  case LAB_BOOLEAN_UNION:p->keep=p->cls==OUT||(a&&p->cls==SAME);break;
  case LAB_BOOLEAN_INTERSECTION:p->keep=p->cls==IN||(a&&p->cls==SAME);break;
  case LAB_BOOLEAN_DIFFERENCE:p->keep=a?(p->cls==OUT||p->cls==OPPOSITE):p->cls==IN;p->reversed=!a;break;
  }
  if(p->keep)kept++;
 }
 if(!kept){result=failf(LAB_EVALUATION,feature,"Boolean: the result is empty");goto done;}
 /* 5. chain by vertex */
 curves=calloc(kept,sizeof *curves);out->loops=calloc(kept,sizeof *out->loops);if(!curves||!out->loops){result=failf(LAB_OOM,feature,"Boolean allocation failed");goto done;}
 for(size_t k=0;k<r.np;k++){
  const Piece *p=r.p+k;if(!p->keep)continue;int from=p->reversed?p->v1:p->v0;unsigned ways=0;
  for(size_t q=0;q<r.np;q++){const Piece *o=r.p+q;if(o->keep&&(o->reversed?o->v1:o->v0)==from)ways++;}
  if(ways>1){result=failf(LAB_EVALUATION,feature,"Boolean: the result touches itself at a point (%.6g mm, %.6g mm); a sweep of it would have an edge of zero thickness",r.v[from].x*1e3,r.v[from].y*1e3);goto done;}
 }
 for(size_t start=0;start<r.np;start++){
  if(!r.p[start].keep||r.p[start].used)continue;
  size_t n=0;Piece *p=r.p+start;int first=p->reversed?p->v1:p->v0;
  for(;;){
   p->used=true;curves[n++]=(Out){piece_curve(&r,p),p->source,p->reversed?p->t1:p->t0,p->reversed?p->t0:p->t1};
   int end=p->reversed?p->v0:p->v1;if(end==first)break;
   Piece *next=NULL;for(size_t q=0;q<r.np&&!next;q++){Piece *o=r.p+q;if(o->keep&&!o->used&&(o->reversed?o->v1:o->v0)==end)next=o;}
   if(!next){result=failf(LAB_EVALUATION,feature,"Boolean: the result boundary does not close at (%.6g mm, %.6g mm)",r.v[end].x*1e3,r.v[end].y*1e3);goto done;}
   p=next;
  }
  /* merge consecutive pieces of one source, cyclically */
  bool merged=true;
  while(merged&&n>1){
   merged=false;
   for(size_t k=0;k<n&&n>1;k++){
    Out *x=curves+k,*y=curves+(k+1)%n;if(x->source!=y->source)continue;
    const LabCurve *src=&r.s[x->source].c;bool seam=full_circle(src)&&((x->t1==1&&y->t0==0)||(x->t1==0&&y->t0==1));
    if(x->t1!=y->t0&&!seam)continue;
    if(x->c.arc){if(fabs(x->c.sweep+y->c.sweep)>2*LAB_PI+LAB_ANGULAR_TOL)continue;x->c.sweep+=y->c.sweep;}
    x->c.b=y->c.b;x->t1=y->t1;
    size_t drop=(k+1)%n;memmove(curves+drop,curves+drop+1,(n-drop-1)*sizeof *curves);n--;merged=true;
    if(drop<k)k--;
   }
  }
  LabLoop *l=&out->loops[out->count++];l->parent=-1;l->curves=calloc(n,sizeof *l->curves);if(!l->curves){result=failf(LAB_OOM,feature,"Boolean allocation failed");goto done;}
  for(size_t k=0;k<n;k++){
   l->curves[l->count++]=curves[k].c;
   if(length(&curves[k].c)<LAB_MIN_GEOMETRY){result=failf(LAB_EVALUATION,feature,"Boolean: the result has an edge of %.3g um, shorter than 1 um (the two bodies nearly line up); make them line up exactly or move one by at least 1 um",length(&curves[k].c)*1e6);goto done;}
  }
 }
 /* 6. the checks every profile passes */
 result=lab_profile_finish(out,feature);
 if(result.code){LabResult wrapped=failf(result.code,feature,"Boolean result: %s",result.message);result=wrapped;}
 else result=lab_result(LAB_OK,feature,"profile Boolean evaluated");
done:
 for(size_t i=0;i<r.ns;i++){free(r.s[i].t);free(r.s[i].v);}
 free(r.s);free(r.v);free(r.p);free(curves);
 if(result.code)lab_profile_free(out);
 return result;
}

/* ---- copies and rigid in-plane maps ---- */
LabResult lab_profile_copy(const LabProfile *in,LabProfile *out){
 memset(out,0,sizeof *out);*out=*in;out->loops=NULL;out->count=0;
 out->loops=calloc(in->count?in->count:1,sizeof *out->loops);if(!out->loops)return lab_result(LAB_OOM,0,"profile copy allocation failed");
 for(size_t i=0;i<in->count;i++){
  LabLoop *l=&out->loops[out->count++];*l=in->loops[i];l->curves=calloc(in->loops[i].count?in->loops[i].count:1,sizeof *l->curves);
  if(!l->curves){lab_profile_free(out);return lab_result(LAB_OOM,0,"profile copy allocation failed");}
  memcpy(l->curves,in->loops[i].curves,in->loops[i].count*sizeof *l->curves);
 }
 return lab_result(LAB_OK,0,"profile copied");
}
LabResult lab_profile_transform(const LabProfile *in,double c,double s,bool reflect,double tx,double ty,LabProfile *out){
 LabResult r=lab_profile_copy(in,out);if(r.code)return r;
 double m=reflect?-1:1;
#define MAP(p) ((LabVec2){c*(p).x-s*m*(p).y+tx,s*(p).x+c*m*(p).y+ty})
 for(size_t i=0;i<out->count;i++){
  LabLoop *l=&out->loops[i];
  for(size_t k=0;k<l->count;k++){
   LabCurve *q=&l->curves[k];q->a=MAP(q->a);q->b=MAP(q->b);
   if(q->arc){q->center=MAP(q->center);double dir=reflect?-q->start:q->start;q->start=dir+atan2(s,c);if(reflect)q->sweep=-q->sweep;}
  }
  if(reflect){
   /* a reflection turns the interior to the right: reverse each loop */
   for(size_t k=0;k<l->count/2;k++){LabCurve t=l->curves[k];l->curves[k]=l->curves[l->count-1-k];l->curves[l->count-1-k]=t;}
   for(size_t k=0;k<l->count;k++){LabCurve *q=&l->curves[k];LabVec2 t=q->a;q->a=q->b;q->b=t;if(q->arc){q->start+=q->sweep;q->sweep=-q->sweep;}}
  }
 }
#undef MAP
 r=lab_profile_finish(out,0);if(r.code){lab_profile_free(out);return r;}
 return lab_result(LAB_OK,0,"profile moved");
}
