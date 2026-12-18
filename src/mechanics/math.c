#include "runtime.h"
#include <math.h>
LabVec3 rv(const double a[3]) {
    return lab_vec(a[0],a[1],a[2]);
}
double norm(LabVec3 v) {
    return hypot(hypot(v.x,v.y),v.z);
}
LabQuat lab_quat_identity(void) {
    return (LabQuat) {
        1,0,0,0
    };
}
LabQuat conjugate(LabQuat q) {
    return (LabQuat) {
        q.w,-q.x,-q.y,-q.z
    };
}
LabQuat lab_quat_product(LabQuat a,LabQuat b) {
    return (LabQuat) {
        a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z,a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w
    };
}
LabQuat lab_quat_normalize(LabQuat q) {
    double n=hypot(hypot(q.w,q.x),hypot(q.y,q.z));
    if(!isfinite(n)||n<1e-100)return lab_quat_identity();
    return (LabQuat) {
        q.w/n,q.x/n,q.y/n,q.z/n
    };
}
LabVec3 lab_quat_rotate(LabQuat q,LabVec3 v) {
    LabVec3 u=lab_vec(q.x,q.y,q.z),t=lab_mul(lab_cross(u,v),2);
    return lab_add(v,lab_add(lab_mul(t,q.w),lab_cross(u,t)));
}
LabVec3 inertia_apply(const LabBodyState *b,LabVec3 v,bool inverse) {
    if(!b||b->motion!=LAB_DYNAMIC)return lab_vec(0,0,0);
    LabVec3 local=lab_quat_rotate(conjugate(b->orientation),v);
    const double *m=inverse?b->inverse_inertia:b->mass.inertia;
    return lab_quat_rotate(b->orientation,lab_vec(m[0]*local.x+m[1]*local.y+m[2]*local.z,m[3]*local.x+m[4]*local.y+m[5]*local.z,m[6]*local.x+m[7]*local.y+m[8]*local.z));
}
void body_impulse(LabBodyState *b,LabVec3 impulse,LabVec3 point) {
    if(!b||b->motion!=LAB_DYNAMIC)return;
    b->velocity=lab_add(b->velocity,lab_mul(impulse,b->inverse_mass));
    b->angular_velocity=lab_add(b->angular_velocity,inertia_apply(b,lab_cross(lab_sub(point,b->position),impulse),true));
}
LabVec3 point_velocity(const LabBodyState *b,LabVec3 p) {
    return b?lab_add(b->velocity,lab_cross(b->angular_velocity,lab_sub(p,b->position))):lab_vec(0,0,0);
}
LabMatrix lab_simulation_entity_matrix(const LabBodyState *b) {
    LabMatrix m=lab_identity();
    LabVec3 x=lab_quat_rotate(b->orientation,lab_vec(1,0,0)),y=lab_quat_rotate(b->orientation,lab_vec(0,1,0)),z=lab_quat_rotate(b->orientation,lab_vec(0,0,1)),t=lab_sub(b->position,lab_quat_rotate(b->orientation,b->initial_center));
    m.v[0]=x.x;
    m.v[4]=x.y;
    m.v[8]=x.z;
    m.v[1]=y.x;
    m.v[5]=y.y;
    m.v[9]=y.z;
    m.v[2]=z.x;
    m.v[6]=z.y;
    m.v[10]=z.z;
    m.v[3]=t.x;
    m.v[7]=t.y;
    m.v[11]=t.z;
    return lab_matrix_product(m,b->initial_world);
}
