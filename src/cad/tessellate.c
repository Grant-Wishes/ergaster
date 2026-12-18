#include "lab/evaluate.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct {LabVec2 p;LabId element;unsigned side;} Vertex;
typedef struct {Vertex *v;size_t count;} Ring;
void lab_cad_mesh_free(LabCadMesh *m){if(m){free(m->triangles);memset(m,0,sizeof *m);}}
static double orient(LabVec2 a,LabVec2 b,LabVec2 c){return lab_orient2d(a.x,a.y,b.x,b.y,c.x,c.y);}
static bool same(LabVec2 a,LabVec2 b){return fabs(a.x-b.x)<1e-12 && fabs(a.y-b.y)<1e-12;}
static bool inside(LabVec2 p,LabVec2 a,LabVec2 b,LabVec2 c){return orient(a,b,p)>=-1e-20 && orient(b,c,p)>=-1e-20 && orient(c,a,p)>=-1e-20;}
static unsigned segments(const LabCurve *c,unsigned quality){if(!c->arc)return 1;unsigned full=quality==0?24:quality==1?64:128;return (unsigned)fmax(2,ceil(fabs(c->sweep)*full/(2*LAB_PI)));}
static bool append(LabCadMesh *m,LabVec3 a,LabVec3 b,LabVec3 c,LabReference ref,bool flip){
    LabVec3 normal=lab_cross(lab_sub(b,a),lab_sub(c,a));if(lab_dot(normal,normal)<1e-40)return true;
    if(m->count==m->capacity){size_t capacity=m->capacity?m->capacity*2:256;if(capacity>4000000)return false;LabTriangle *v=realloc(m->triangles,capacity*sizeof *v);if(!v)return false;m->triangles=v;m->capacity=capacity;}
    m->triangles[m->count++]=(LabTriangle){a,flip?c:b,flip?b:c,ref};return true;
}
/* The 3D point of a profile point at the fraction t (0 start .. 1 end) of the sweep of a body, in the frame of its Part (Phase 24B-D2: also the kernel's own vertices, see measure.c). */
static LabVec3 vertex(const LabBody *b,LabVec2 p,double t);
LabVec3 lab_body_point(const LabBody *b,LabVec2 p,double t){return vertex(b,p,t);}
static LabVec3 vertex(const LabBody *b,LabVec2 p,double t){
    LabVec3 v=b->type==LAB_FEATURE_EXTRUDE?lab_plane_point(b->profile->plane,b->profile->offset,p.x,p.y,b->start+b->extent*t):lab_plane_point(b->profile->plane,0,p.x*cos(b->extent*t),p.y,-p.x*sin(b->extent*t));
    return lab_matrix_point(b->placement,v);
}
static bool reflected(LabMatrix m){return m.v[0]*(m.v[5]*m.v[10]-m.v[6]*m.v[9])-m.v[1]*(m.v[4]*m.v[10]-m.v[6]*m.v[8])+m.v[2]*(m.v[4]*m.v[9]-m.v[5]*m.v[8])<0;}
static bool captriangle(LabCadMesh *m,const LabBody *b,LabReference ref,LabVec2 a,LabVec2 d,LabVec2 c){
    bool flip=reflected(b->placement);bool extrude=b->type==LAB_FEATURE_EXTRUDE;
    if(extrude && b->extent<0)flip=!flip;
    ref.role=LAB_SURFACE_START;if(!append(m,vertex(b,a,0),vertex(b,d,0),vertex(b,c,0),ref,flip^extrude))return false;
    ref.role=LAB_SURFACE_END;return append(m,vertex(b,a,1),vertex(b,d,1),vertex(b,c,1),ref,flip^!extrude);
}
static bool crossing(LabVec2 a,LabVec2 b,LabVec2 c,LabVec2 d){
    if(same(a,c)||same(a,d)||same(b,c)||same(b,d))return false;
    double x=orient(a,b,c),y=orient(a,b,d),u=orient(c,d,a),v=orient(c,d,b);
    return ((x>0)!=(y>0)) && ((u>0)!=(v>0));
}
static bool ring_contains(const Ring *r,LabVec2 p){bool in=false;for(size_t i=0,j=r->count-1;i<r->count;j=i++) {LabVec2 a=r->v[i].p,b=r->v[j].p;if((a.y>p.y)!=(b.y>p.y) && a.x+(p.y-a.y)*(b.x-a.x)/(b.y-a.y)>p.x)in=!in;}return in;}
static bool bridge_visible(const Ring *poly,LabVec2 a,LabVec2 b,const Ring *rings,const LabProfile *profile,size_t outer){
    for(size_t i=0;i<poly->count;i++)if(crossing(a,b,poly->v[i].p,poly->v[(i+1)%poly->count].p))return false;
    for(size_t i=0;i<profile->count;i++)if(profile->loops[i].parent==(int)outer)for(size_t j=0;j<rings[i].count;j++)if(crossing(a,b,rings[i].v[j].p,rings[i].v[(j+1)%rings[i].count].p))return false;
    LabVec2 middle={(a.x+b.x)/2,(a.y+b.y)/2};if(!ring_contains(&rings[outer],middle))return false;
    for(size_t i=0;i<profile->count;i++)if(profile->loops[i].parent==(int)outer && ring_contains(&rings[i],middle))return false;
    return true;
}
static LabCode caps(LabCadMesh *m,const LabBody *b,LabReference ref,Ring *rings){
    const LabProfile *p=b->profile;
    for(size_t outer=0;outer<p->count;outer++)if(!(p->loops[outer].depth&1)){
        Ring poly={.count=rings[outer].count};poly.v=malloc(poly.count*sizeof *poly.v);if(!poly.v)return LAB_OOM;memcpy(poly.v,rings[outer].v,poly.count*sizeof *poly.v);
        for(size_t hole=0;hole<p->count;hole++)if(p->loops[hole].parent==(int)outer){
            const Ring *h=&rings[hole];size_t ai=SIZE_MAX,bi=0;double best=INFINITY;
            for(size_t a=0;a<poly.count;a++)for(size_t z=0;z<h->count;z++){double d=hypot(poly.v[a].p.x-h->v[z].p.x,poly.v[a].p.y-h->v[z].p.y);if(d<best && bridge_visible(&poly,poly.v[a].p,h->v[z].p,rings,p,outer)){ai=a;bi=z;best=d;}}
            if(ai==SIZE_MAX){free(poly.v);return LAB_EVALUATION;}
            Vertex *v=malloc((poly.count+h->count+2)*sizeof *v);if(!v){free(poly.v);return LAB_OOM;}size_t n=0;
            for(size_t i=0;i<=ai;i++)v[n++]=poly.v[i];
            for(size_t i=0;i<=h->count;i++)v[n++]=h->v[(bi+i)%h->count];
            v[n++]=poly.v[ai];for(size_t i=ai+1;i<poly.count;i++)v[n++]=poly.v[i];free(poly.v);poly=(Ring){v,n};
        }
        size_t remaining=poly.count,cursor=0,stalled=0;
        while(remaining>2){
            size_t a=cursor%remaining,z=(a+1)%remaining,c=(a+2)%remaining;LabVec2 av=poly.v[a].p,bv=poly.v[z].p,cv=poly.v[c].p;bool ear=orient(av,bv,cv)>1e-20;
            if(ear)for(size_t j=0;j<remaining;j++)if(j!=a&&j!=z&&j!=c && !same(poly.v[j].p,av)&&!same(poly.v[j].p,bv)&&!same(poly.v[j].p,cv)&&inside(poly.v[j].p,av,bv,cv)){ear=false;break;}
            if(ear){if(!captriangle(m,b,ref,av,bv,cv)){free(poly.v);return LAB_OOM;}memmove(&poly.v[z],&poly.v[z+1],(remaining-z-1)*sizeof *poly.v);remaining--;cursor=a? a-1:0;stalled=0;}
            else {cursor++;if(++stalled>remaining*2){free(poly.v);return LAB_EVALUATION;}}
        }free(poly.v);
    }
    return LAB_OK;
}
LabResult lab_tessellate(const LabEvaluatedFeature *f,unsigned quality,LabCadMesh *out){
    if(!f||!out||quality>2)return lab_result(LAB_INVALID,0,"mesh quality must be 0, 1 or 2");
    memset(out,0,sizeof *out);LabCode error=LAB_OK;
    for(size_t body=0;body<f->body_count;body++){
        const LabBody *b=&f->bodies[body];const LabProfile *p=b->profile;Ring *rings=calloc(p->count,sizeof *rings);if(!rings){error=LAB_OOM;break;}
        LabReference ref={.part=f->part,.feature=f->id,.generator=b->generator,.path=b->path};
        for(size_t i=0;i<p->count;i++){
            const LabLoop *l=&p->loops[i];size_t count=0;for(size_t j=0;j<l->count;j++)count+=segments(&l->curves[j],quality);
            rings[i].v=calloc(count,sizeof(Vertex));if(!rings[i].v){error=LAB_OOM;break;}
            for(size_t j=0;j<l->count;j++){unsigned n=segments(&l->curves[j],quality);for(unsigned k=0;k<n;k++)rings[i].v[rings[i].count++]=(Vertex){lab_curve_point(&l->curves[j],(double)k/n),l->curves[j].element,l->curves[j].side};}
        }
        bool extrude=b->type==LAB_FEATURE_EXTRUDE,full=!extrude&&fabs(b->extent-2*LAB_PI)<LAB_ANGULAR_TOL;
        if(!error && !full)error=caps(out,b,ref,rings);
        unsigned steps=extrude?1:(unsigned)fmax(2,ceil(b->extent/(2*LAB_PI)*(quality==0?24:quality==1?64:128)));
        bool flip=reflected(b->placement)^(!extrude || b->extent<0);
        for(size_t i=0;i<p->count && !error;i++)for(size_t j=0;j<rings[i].count && !error;j++){
            Vertex a=rings[i].v[j],d=rings[i].v[(j+1)%rings[i].count];ref.role=LAB_SURFACE_SIDE;ref.element=a.element;ref.side=a.side;
            for(unsigned k=0;k<steps;k++){
                double t=(double)k/steps,u=full&&k+1==steps?0:(double)(k+1)/steps;
                LabVec3 aa=vertex(b,a.p,t),bb=vertex(b,d.p,t),cc=vertex(b,d.p,u),dd=vertex(b,a.p,u);
                if(!append(out,aa,bb,cc,ref,flip)||!append(out,aa,cc,dd,ref,flip)){error=LAB_OOM;break;}
            }
        }
        for(size_t i=0;i<p->count;i++)free(rings[i].v);
        free(rings);if(error)break;
    }
    if(error)lab_cad_mesh_free(out);
    return lab_result(error,f->id,error==LAB_EVALUATION?"profile triangulation failed":error==LAB_OOM?"mesh allocation/size limit":"derived mesh generated");
}
bool lab_cad_ray(const LabCadMesh *m,LabVec3 o,LabVec3 d,double *distance,LabReference *ref){
    bool hit=false;double nearest=INFINITY;
    for(size_t i=0;i<m->count;i++){const LabTriangle *t=&m->triangles[i];LabVec3 e1=lab_sub(t->b,t->a),e2=lab_sub(t->c,t->a),h=lab_cross(d,e2);double det=lab_dot(e1,h);if(fabs(det)<1e-20)continue;LabVec3 s=lab_sub(o,t->a);double u=lab_dot(s,h)/det;if(u<0||u>1)continue;LabVec3 q=lab_cross(s,e1);double v=lab_dot(d,q)/det;if(v<0||u+v>1)continue;double depth=lab_dot(e2,q)/det;if(depth>=0&&depth<nearest){nearest=depth;if(ref)*ref=t->reference;hit=true;}}
    if(hit&&distance)*distance=nearest;
    return hit;
}
