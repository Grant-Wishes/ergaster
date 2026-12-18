#define LAB_GEOMETRY_IMPLEMENTATION
#include "lab/geometry.h"
#include "internal.h"
#include <float.h>
#include <math.h>

LabVec3 lab_normalize(LabVec3 v) { double n=sqrt(lab_dot(v,v)); return n>1e-20?lab_mul(v,1/n):lab_vec(0,0,0); }
static LabMatrix identity(void) { return (LabMatrix){{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}}; }
static LabMatrix product(LabMatrix a,LabMatrix b) {
    LabMatrix out={{0}};
    for(int i=0;i<4;i++) for(int j=0;j<4;j++) for(int k=0;k<4;k++) out.v[i*4+j]+=a.v[i*4+k]*b.v[k*4+j];
    return out;
}
LabVec3 lab_matrix_point(LabMatrix m,LabVec3 v) { return lab_vec(m.v[0]*v.x+m.v[1]*v.y+m.v[2]*v.z+m.v[3],m.v[4]*v.x+m.v[5]*v.y+m.v[6]*v.z+m.v[7],m.v[8]*v.x+m.v[9]*v.y+m.v[10]*v.z+m.v[11]); }
static LabMatrix transform(const LabTransform *t) {
    double x=t->rotation[0],y=t->rotation[1],z=t->rotation[2];
    LabMatrix rx={{1,0,0,0,0,cos(x),-sin(x),0,0,sin(x),cos(x),0,0,0,0,1}};
    LabMatrix ry={{cos(y),0,sin(y),0,0,1,0,0,-sin(y),0,cos(y),0,0,0,0,1}};
    LabMatrix rz={{cos(z),-sin(z),0,0,sin(z),cos(z),0,0,0,0,1,0,0,0,0,1}};
    LabMatrix s=identity(); s.v[0]=t->scale[0]; s.v[5]=t->scale[1]; s.v[10]=t->scale[2];
    LabMatrix out=product(product(product(rz,ry),rx),s);
    out.v[3]=t->position[0]; out.v[7]=t->position[1]; out.v[11]=t->position[2]; return out;
}
LabResult lab_evaluate_box(const LabProject *p,LabId id,LabEvaluatedBox *out) {
    if(!p || !out) return lab_result(LAB_INVALID,id,"invalid evaluation arguments");
    const LabComponent *g=lab_component(p,id,LAB_GEOMETRY);
    if(!g) return lab_result(LAB_NOT_FOUND,id,"no box geometry");
    *out=(LabEvaluatedBox){.source=id,.definition=g->value.box,.world=identity()};
    LabId ancestor=id; size_t depth=0;
    while(ancestor) {
        const LabComponent *t=lab_component(p,ancestor,LAB_TRANSFORM); const LabEntity *e=lab_entity(p,ancestor);
        if(!t || !e || ++depth>lab_entity_count(p)) return lab_result(LAB_INVARIANT,id,"invalid transform hierarchy");
        out->world=product(transform(&t->value.transform),out->world); ancestor=e->parent;
    }
    for(int i=0;i<16;i++) if(!isfinite(out->world.v[i]) || fabs(out->world.v[i])>1e100) return lab_result(LAB_INVALID,id,"evaluated transform exceeds geometry range");
    out->minimum=lab_vec(DBL_MAX,DBL_MAX,DBL_MAX); out->maximum=lab_mul(out->minimum,-1);
    for(int i=0;i<8;i++) {
        LabVec3 v=lab_vec((i&1?0.5:-0.5)*g->value.box.size[0],(i&2?0.5:-0.5)*g->value.box.size[1],(i&4?0.5:-0.5)*g->value.box.size[2]);
        v=out->corner[i]=lab_matrix_point(out->world,v);
        out->minimum=lab_vec(fmin(out->minimum.x,v.x),fmin(out->minimum.y,v.y),fmin(out->minimum.z,v.z));
        out->maximum=lab_vec(fmax(out->maximum.x,v.x),fmax(out->maximum.y,v.y),fmax(out->maximum.z,v.z));
    }
    return lab_result(LAB_OK,id,"box evaluated");
}
void lab_box_mesh(const LabEvaluatedBox *b,LabBoxMesh *out) {
    static const unsigned indices[36]={0,2,3,0,3,1,4,5,7,4,7,6,0,1,5,0,5,4,2,6,7,2,7,3,0,4,6,0,6,2,1,3,7,1,7,5};
    for(int i=0;i<36;i++) out->position[i]=b->corner[indices[i]];
}
bool lab_matrix_inverse(LabMatrix m,LabMatrix *out) {
    double a=m.v[0],b=m.v[1],c=m.v[2],d=m.v[4],e=m.v[5],f=m.v[6],g=m.v[8],h=m.v[9],i=m.v[10];
    double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    if(!isfinite(det) || fabs(det)<1e-100) return false;
    *out=(LabMatrix){{e*i-f*h,c*h-b*i,b*f-c*e,0,f*g-d*i,a*i-c*g,c*d-a*f,0,d*h-e*g,b*g-a*h,a*e-b*d,0,0,0,0,1}};
    for(int row=0;row<3;row++) for(int col=0;col<3;col++) out->v[row*4+col]/=det;
    LabVec3 t=lab_matrix_point(*out,lab_vec(m.v[3],m.v[7],m.v[11]));
    out->v[3]=-t.x; out->v[7]=-t.y; out->v[11]=-t.z; return true;
}
bool lab_box_hit(const LabEvaluatedBox *b,LabVec3 origin,LabVec3 direction,double *distance) {
    LabMatrix inv; if(!b || !distance || !lab_matrix_inverse(b->world,&inv)) return false;
    LabVec3 o=lab_matrix_point(inv,origin); LabVec3 d=lab_sub(lab_matrix_point(inv,lab_add(origin,direction)),o);
    double ov[3]={o.x,o.y,o.z},dv[3]={d.x,d.y,d.z},lo=0,hi=DBL_MAX;
    for(int k=0;k<3;k++) {
        double half=b->definition.size[k]*0.5;
        if(fabs(dv[k])<1e-15) { if(ov[k]<-half || ov[k]>half) return false; }
        else { double a=(-half-ov[k])/dv[k],z=(half-ov[k])/dv[k]; if(a>z) { double tmp=a;a=z;z=tmp; } lo=fmax(lo,a); hi=fmin(hi,z); if(lo>hi) return false; }
    }
    if(hi==DBL_MAX) return false;
    *distance=lo; return true;
}
LabId lab_pick(const LabProject *p,LabVec3 origin,LabVec3 direction) {
    LabId hit=0; double nearest=DBL_MAX;
    for(size_t i=0;i<lab_entity_count(p);i++) {
        const LabEntity *e=lab_entity_at(p,i); const LabComponent *d=lab_component(p,e->id,LAB_DISPLAY);
        if(!d || !d->value.display.visible) continue;
        LabEvaluatedBox b; double distance;
        if(!lab_evaluate_box(p,e->id,&b).code && lab_box_hit(&b,origin,direction,&distance) && distance<nearest) { nearest=distance; hit=e->id; }
    }
    return hit;
}
