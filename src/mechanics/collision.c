#include "runtime.h"
#include <math.h>
#include <string.h>
#include <time.h>
#include "lab/platform.h"
static double clock_seconds(void) {
    return lab_monotonic_seconds();
}
static LabVec3 shape_center(const Shape *s,const LabBodyState *b) {
    return lab_add(b->position,lab_quat_rotate(b->orientation,s->center));
}
static LabQuat rotation(const Shape *s,const LabBodyState *b) {
    return lab_quat_product(b->orientation,s->initial_rotation);
}
LabVec3 shape_support(const Shape *s,const LabBodyState *b,LabVec3 d) {
    LabQuat q=rotation(s,b);
    LabVec3 u=lab_quat_rotate(conjugate(q),d),v= {
        0
    };
    double n=norm(u),r=hypot(u.x,u.y);
    if(s->type==LAB_COLLIDER_BOX)v=lab_vec(u.x>=0?s->size.x/2:-s->size.x/2,u.y>=0?s->size.y/2:-s->size.y/2,u.z>=0?s->size.z/2:-s->size.z/2);
    else if(s->type==LAB_COLLIDER_SPHERE)v=n>1e-30?lab_mul(u,s->size.x/n):lab_vec(s->size.x,0,0);
    else if(s->type==LAB_COLLIDER_CAPSULE) {
        v=n>1e-30?lab_mul(u,s->size.x/n):lab_vec(s->size.x,0,0);
        v.z+=(u.z>=0?1:-1)*s->size.y/2;
    }
    else if(s->type==LAB_COLLIDER_CYLINDER)v=lab_vec(r>1e-30?s->size.x*u.x/r:0,r>1e-30?s->size.x*u.y/r:0,(u.z>=0?1:-1)*s->size.y/2);
    return lab_add(shape_center(s,b),lab_quat_rotate(q,v));
}
typedef struct  {
    LabVec3 p,a,b;
}
Support;
static Support support(const Shape *a,const LabBodyState *ba,const Shape *b,const LabBodyState *bb,LabVec3 n) {
    Support v;
    v.a=shape_support(a,ba,n);
    v.b=shape_support(b,bb,lab_mul(n,-1));
    v.p=lab_sub(v.a,v.b);
    return v;
}
static LabVec3 triple(LabVec3 a,LabVec3 b,LabVec3 c) {
    return lab_cross(lab_cross(a,b),c);
}
static LabVec3 perpendicular(LabVec3 a) {
    return lab_cross(a,fabs(a.x)<fabs(a.y)?lab_vec(1,0,0):lab_vec(0,1,0));
}
/* Newest simplex point is at index 0. Face reductions retain deterministic order. */ static bool simplex(Support *v,unsigned *count,LabVec3 *direction) {
    LabVec3 a=v[0].p,ao=lab_mul(a,-1),ab=lab_sub(v[1].p,a);
    if(*count==2) {
        if(lab_dot(ab,ao)>0) {
            *direction=triple(ab,ao,ab);
            if(norm(*direction)<1e-20)*direction=perpendicular(ab);
        }
        else {
            *count=1;
            *direction=ao;
        }
        return false;
    }
    LabVec3 ac=lab_sub(v[2].p,a),abc=lab_cross(ab,ac);
    if(*count==3) {
        if(lab_dot(lab_cross(abc,ac),ao)>0) {
            if(lab_dot(ac,ao)>0) {
                v[1]=v[2];
                *count=2;
                *direction=triple(ac,ao,ac);
            }
            else {
                *count=2;
                return simplex(v,count,direction);
            }
        }
        else if(lab_dot(lab_cross(ab,abc),ao)>0) {
            *count=2;
            return simplex(v,count,direction);
        }
        else if(lab_dot(abc,ao)>0)*direction=abc;
        else {
            Support t=v[1];
            v[1]=v[2];
            v[2]=t;
            *direction=lab_mul(abc,-1);
        }
        return false;
    }
    LabVec3 ad=lab_sub(v[3].p,a);
    LabVec3 normals[3]= {
        abc,lab_cross(ac,ad),lab_cross(ad,ab)
    };
    unsigned faces[3][2]= {
        {
            1,2
        }, {
            2,3
        }, {
            3,1
        }
    },opposite[3]= {
        3,1,2
    };
    for(unsigned i=0;i<3;i++) {
        LabVec3 n=normals[i];
        if(lab_dot(n,lab_sub(v[opposite[i]].p,a))>0)n=lab_mul(n,-1);
        if(lab_dot(n,ao)>1e-16) {
            Support b=v[faces[i][0]],c=v[faces[i][1]];
            v[1]=b;
            v[2]=c;
            *count=3;
            return simplex(v,count,direction);
        }
    }
    return true;
}
typedef struct  {
    unsigned a,b,c;
    LabVec3 normal;
    double distance;
}
Face;
static bool face_make(Face *f,Support *v,unsigned a,unsigned b,unsigned c,LabVec3 interior) {
    LabVec3 n=lab_cross(lab_sub(v[b].p,v[a].p),lab_sub(v[c].p,v[a].p));
    double l=norm(n);
    if(l<1e-20)return false;
    n=lab_mul(n,1/l);
    /* The origin can lie on a simplex face. Orient against a point strictly
       inside the tetrahedron, so roundoff (including fused arithmetic) cannot
       flip that face and break cancellation of the EPA horizon's shared edges. */
    if(lab_dot(n,lab_sub(interior,v[a].p))>0) {
        unsigned t=b;
        b=c;
        c=t;
        n=lab_mul(n,-1);
    }
    double d=lab_dot(n,v[a].p);
    *f=(Face) {
        a,b,c,n,d
    };
    return true;
}
static int convex_contact(const Shape *a,const LabBodyState *ba,const Shape *b,const LabBodyState *bb,LabVec3 *normal,double *depth,LabVec3 *point) {
    Support vertices[132];
    unsigned n=1;
    LabVec3 d=lab_sub(shape_center(b,bb),shape_center(a,ba));
    if(norm(d)<1e-15)d=lab_vec(1,0,0);
    vertices[0]=support(a,ba,b,bb,d);
    d=lab_mul(vertices[0].p,-1);
    bool hit=false;
    for(unsigned iter=0;iter<64;iter++) {
        if(norm(d)<1e-20)d=lab_vec(0,0,1);
        Support s=support(a,ba,b,bb,d);
        if(lab_dot(s.p,d)<0)return false;
        memmove(vertices+1,vertices,n*sizeof *vertices);
        vertices[0]=s;
        n++;
        if(simplex(vertices,&n,&d)) {
            hit=true;
            break;
        }
    }
    if(!hit||n!=4)return -1;
    LabVec3 interior=lab_mul(lab_add(lab_add(vertices[0].p,vertices[1].p),lab_add(vertices[2].p,vertices[3].p)),.25);
    Face faces[256];
    unsigned nf=0;
    unsigned initial[4][3]= {
        {
            0,1,2
        }, {
            0,3,1
        }, {
            0,2,3
        }, {
            1,3,2
        }
    };
    for(unsigned i=0;i<4;i++)if(face_make(&faces[nf],vertices,initial[i][0],initial[i][1],initial[i][2],interior))nf++;
    for(unsigned iter=0;iter<128&&nf;iter++) {
        unsigned best=0;
        for(unsigned i=1;i<nf;i++)if(faces[i].distance<faces[best].distance)best=i;
        Face f=faces[best];
        Support s=support(a,ba,b,bb,f.normal);
        double separation=lab_dot(s.p,f.normal)-f.distance;
        if(n==132||nf>240)return -1;
        if(separation<1e-8) {
            LabVec3 p=lab_mul(f.normal,f.distance),u=lab_sub(vertices[f.b].p,vertices[f.a].p),v=lab_sub(vertices[f.c].p,vertices[f.a].p),w=lab_sub(p,vertices[f.a].p);
            double uu=lab_dot(u,u),uv=lab_dot(u,v),vv=lab_dot(v,v),wu=lab_dot(w,u),wv=lab_dot(w,v),den=uu*vv-uv*uv;
            if(fabs(den)<1e-30)return -1;
            double y=(vv*wu-uv*wv)/den,z=(uu*wv-uv*wu)/den,x=1-y-z;
            LabVec3 pa=lab_add(lab_add(lab_mul(vertices[f.a].a,x),lab_mul(vertices[f.b].a,y)),lab_mul(vertices[f.c].a,z));
            LabVec3 pb=lab_add(lab_add(lab_mul(vertices[f.a].b,x),lab_mul(vertices[f.b].b,y)),lab_mul(vertices[f.c].b,z));
            *normal=f.normal;
            *depth=f.distance;
            *point=lab_mul(lab_add(pa,pb),.5);
            return true;
        }
        unsigned edges[768][2],ne=0;
        for(unsigned i=0;i<nf;) {
            Face f2=faces[i];
            if(lab_dot(f2.normal,lab_sub(s.p,vertices[f2.a].p))>1e-10) {
                unsigned ids[3]= {
                    f2.a,f2.b,f2.c
                };
                for(unsigned j=0;j<3;j++) {
                    unsigned aa=ids[j],bb2=ids[(j+1)%3];
                    bool removed=false;
                    for(unsigned k=0;k<ne;k++)if(edges[k][0]==bb2&&edges[k][1]==aa) {
                        edges[k][0]=edges[ne-1][0];
                        edges[k][1]=edges[ne-1][1];
                        ne--;
                        removed=true;
                        break;
                    }
                    if(!removed) {
                        edges[ne][0]=aa;
                        edges[ne++][1]=bb2;
                    }
                }
                faces[i]=faces[--nf];
            }
            else i++;
        }
        vertices[n]=s;
        for(unsigned i=0;i<ne&&nf<256;i++)if(face_make(&faces[nf],vertices,edges[i][0],edges[i][1],n,interior))nf++;
        n++;
    }
    return -1;
}
static LabVec3 box_vertex(const Shape *s,const LabBodyState *b,unsigned i) {
    return lab_add(shape_center(s,b),lab_quat_rotate(rotation(s,b),lab_vec((i&1?1:-1)*s->size.x/2,(i&2?1:-1)*s->size.y/2,(i&4?1:-1)*s->size.z/2)));
}
static size_t contact_hash(LabId a,LabId b,size_t capacity) {
    uint64_t h=a*UINT64_C(0x9e3779b97f4a7c15)^b*UINT64_C(0xbf58476d1ce4e5b9);
    h^=h>>32;
    return (size_t)h&(capacity-1);
}
static void add_contact(LabSimulationInstance *s,const Shape *a,const Shape *b,LabVec3 point,LabVec3 normal,double depth) {
    if(s->contact_count==s->contact_capacity)return;
    LabContact c= {
        .a=s->bodies[a->body].id,.b=s->bodies[b->body].id,.point=point,.normal=normal,.penetration=fmax(0,depth),.lifetime=1
    };
    double nearest=1e-6;
    for(size_t i=s->contact_heads[contact_hash(c.a,c.b,s->contact_hash_capacity)];i!=SIZE_MAX;i=s->contact_next[i]) {
        const LabContact *old=&s->old_contacts[i];
        double d=lab_dot(lab_sub(old->point,point),lab_sub(old->point,point));
        if(old->a==c.a&&old->b==c.b&&lab_dot(old->normal,normal)>.95&&d<nearest) {
            nearest=d;
            c.normal_impulse=old->normal_impulse;
            c.friction_impulse=old->friction_impulse;
            c.lifetime=old->lifetime+1;
        }
    }
    s->contacts[s->contact_count++]=c;
}
static void plane_contacts(LabSimulationInstance *s,const Shape *a,const Shape *b) {
    LabBodyState *ba=&s->bodies[a->body],*bb=&s->bodies[b->body];
    LabVec3 n=lab_quat_rotate(rotation(a,ba),lab_vec(0,0,1)),o=shape_center(a,ba);
    if(b->type==LAB_COLLIDER_BOX) {
        for(unsigned i=0;i<8;i++) {
            LabVec3 p=box_vertex(b,bb,i);
            double depth=lab_dot(lab_sub(o,p),n);
            if(depth>=-s->settings.slop)add_contact(s,a,b,lab_add(p,lab_mul(n,depth/2)),n,depth);
        }
        return;
    }
    if(b->type==LAB_COLLIDER_CYLINDER||b->type==LAB_COLLIDER_CAPSULE) {
        LabVec3 axis=lab_quat_rotate(rotation(b,bb),lab_vec(0,0,1));
        if(fabs(lab_dot(axis,n))<1e-6) {
            LabVec3 side=lab_sub(shape_center(b,bb),lab_mul(n,b->size.x));
            for(int k=-1;k<=1;k+=2) {
                LabVec3 p=lab_add(side,lab_mul(axis,k*b->size.y/2));
                double depth=lab_dot(lab_sub(o,p),n);
                if(depth>=-s->settings.slop)add_contact(s,a,b,lab_add(p,lab_mul(n,depth/2)),n,depth);
            }
            return;
        }
    }
    LabVec3 p=shape_support(b,bb,lab_mul(n,-1));
    double depth=lab_dot(lab_sub(o,p),n);
    if(depth>=-s->settings.slop)add_contact(s,a,b,lab_add(p,lab_mul(n,depth/2)),n,depth);
}
static unsigned clip_polygon(LabVec3 *vertices,unsigned count,LabVec3 normal,double distance) {
    LabVec3 out[16];
    unsigned n=0;
    for(unsigned i=0;i<count;i++) {
        LabVec3 a=vertices[i],b=vertices[(i+1)%count];
        double da=lab_dot(a,normal)-distance,db=lab_dot(b,normal)-distance;
        bool ina=da<=1e-10,inb=db<=1e-10;
        if(ina&&n<16)out[n++]=a;
        if(ina!=inb&&n<16)out[n++]=lab_add(a,lab_mul(lab_sub(b,a),da/(da-db)));
    }
    memcpy(vertices,out,n*sizeof *vertices);
    return n;
}
static void clipped_faces(LabSimulationInstance *s,const Shape *a,const Shape *b,LabVec3 normal) {
    const Shape *ref=a,*inc=b;
    LabBodyState *ba=&s->bodies[a->body],*bb=&s->bodies[b->body],*br=ba,*bi=bb;
    LabVec3 local_a=lab_quat_rotate(conjugate(rotation(a,ba)),normal),local_b=lab_quat_rotate(conjugate(rotation(b,bb)),normal);
    double aa[3]= {
        fabs(local_a.x),fabs(local_a.y),fabs(local_a.z)
    },ab[3]= {
        fabs(local_b.x),fabs(local_b.y),fabs(local_b.z)
    };
    double ma=fmax(aa[0],fmax(aa[1],aa[2])),mb=fmax(ab[0],fmax(ab[1],ab[2]));
    LabVec3 rn=normal;
    if(mb>ma) {
        ref=b;
        inc=a;
        br=bb;
        bi=ba;
        rn=lab_mul(normal,-1);
    }
    LabVec3 basis[3]= {
        {
            1,0,0
        }, {
            0,1,0
        }, {
            0,0,1
        }
    },ra[3],ia[3];
    double re[3]= {
        ref->size.x/2,ref->size.y/2,ref->size.z/2
    },ie[3]= {
        inc->size.x/2,inc->size.y/2,inc->size.z/2
    };
    unsigned ri=0,ii=0;
    for(unsigned i=0;i<3;i++) {
        ra[i]=lab_quat_rotate(rotation(ref,br),basis[i]);
        ia[i]=lab_quat_rotate(rotation(inc,bi),basis[i]);
        if(fabs(lab_dot(ra[i],rn))>fabs(lab_dot(ra[ri],rn)))ri=i;
        if(fabs(lab_dot(ia[i],rn))>fabs(lab_dot(ia[ii],rn)))ii=i;
    }
    rn=lab_mul(ra[ri],lab_dot(ra[ri],rn)>=0?1:-1);
    LabVec3 rc=shape_center(ref,br),ic=lab_sub(shape_center(inc,bi),lab_mul(ia[ii],lab_dot(ia[ii],rn)>=0?ie[ii]:-ie[ii]));
    unsigned iu=(ii+1)%3,iv=(ii+2)%3;
    LabVec3 vertices[16];
    int signs[4][2]= {
        {
            -1,-1
        }, {
            1,-1
        }, {
            1,1
        }, {
            -1,1
        }
    };
    for(unsigned i=0;i<4;i++)vertices[i]=lab_add(ic,lab_add(lab_mul(ia[iu],signs[i][0]*ie[iu]),lab_mul(ia[iv],signs[i][1]*ie[iv])));
    unsigned count=4;
    for(unsigned k=0;k<3;k++)if(k!=ri) {
        count=clip_polygon(vertices,count,ra[k],lab_dot(rc,ra[k])+re[k]);
        count=clip_polygon(vertices,count,lab_mul(ra[k],-1),-lab_dot(rc,ra[k])+re[k]);
    }
    /* At most four contacts selected by spatial spread, not arbitrary polygon order. */ LabVec3 candidates[16];
    double depths[16];
    unsigned valid=0;
    for(unsigned i=0;i<count;i++) {
        double depth=lab_dot(rc,rn)+re[ri]-lab_dot(vertices[i],rn);
        if(depth>=-s->settings.slop) {
            candidates[valid]=lab_add(vertices[i],lab_mul(rn,depth/2));
            depths[valid++]=depth;
        }
    }
    bool used[16]= {
        0
    };
    for(unsigned k=0;k<4&&k<valid;k++) {
        unsigned best=0;
        double score=-1;
        for(unsigned i=0;i<valid;i++)if(!used[i]) {
            double distance=k?INFINITY:depths[i];
            for(unsigned j=0;j<valid;j++)if(used[j])distance=fmin(distance,lab_dot(lab_sub(candidates[i],candidates[j]),lab_sub(candidates[i],candidates[j])));
            if(distance>score) {
                score=distance;
                best=i;
            }
        }
        used[best]=true;
        add_contact(s,a,b,candidates[best],normal,depths[best]);
    }
}
static void box_contacts(LabSimulationInstance *s,const Shape *a,const Shape *b) {
    LabBodyState *ba=&s->bodies[a->body],*bb=&s->bodies[b->body];
    LabVec3 axes[15],delta=lab_sub(shape_center(b,bb),shape_center(a,ba));
    LabQuat qa=rotation(a,ba),qb=rotation(b,bb);
    LabVec3 basis[3]= {
        {
            1,0,0
        }, {
            0,1,0
        }, {
            0,0,1
        }
    };
    for(int i=0;i<3;i++) {
        axes[i]=lab_quat_rotate(qa,basis[i]);
        axes[3+i]=lab_quat_rotate(qb,basis[i]);
    }
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)axes[6+3*i+j]=lab_cross(axes[i],axes[3+j]);
    double best=INFINITY;
    LabVec3 normal= {
        0
    };
    for(int i=0;i<15;i++) {
        double length=norm(axes[i]);
        if(length<1e-10)continue;
        LabVec3 n=lab_mul(axes[i],1/length);
        if(lab_dot(n,delta)<0)n=lab_mul(n,-1);
        double d=lab_dot(lab_sub(shape_support(a,ba,n),shape_support(b,bb,lab_mul(n,-1))),n);
        if(d<0)return;
        if(d<best) {
            best=d;
            normal=n;
        }
    }
    size_t start=s->contact_count;
    clipped_faces(s,a,b,normal);
    if(s->contact_count==start) {
        LabVec3 p=lab_mul(lab_add(shape_support(a,ba,normal),shape_support(b,bb,lab_mul(normal,-1))),.5);
        add_contact(s,a,b,p,normal,best);
    }
}
/* Exact Minkowski signed distance for coaxial-axis round primitives:
   cylinder core + axial segment + spherical radius. Sphere orientation is irrelevant. */ static bool parallel_round(const Shape *a,const LabBodyState *ba,const Shape *b,const LabBodyState *bb,bool *hit,LabVec3 *normal,double *depth,LabVec3 *point) {
    if(a->type==LAB_COLLIDER_BOX||b->type==LAB_COLLIDER_BOX)return false;
    LabVec3 za=lab_quat_rotate(rotation(a,ba),lab_vec(0,0,1)),zb=lab_quat_rotate(rotation(b,bb),lab_vec(0,0,1));
    if(a->type!=LAB_COLLIDER_SPHERE&&b->type!=LAB_COLLIDER_SPHERE&&fabs(lab_dot(za,zb))<1-1e-10)return false;
    LabVec3 axis=a->type==LAB_COLLIDER_SPHERE?zb:za,ca=shape_center(a,ba),cb=shape_center(b,bb),delta=lab_sub(cb,ca);
    double z=lab_dot(delta,axis);
    LabVec3 radial=lab_sub(delta,lab_mul(axis,z));
    double rho=norm(radial),core=0,radius=0,half=0,ha=0,hb=0;
    const Shape *shapes[2]= {
        a,b
    };
    for(unsigned i=0;i<2;i++) {
        const Shape *sh=shapes[i];
        if(sh->type==LAB_COLLIDER_CYLINDER)core+=sh->size.x;
        else radius+=sh->size.x;
        double h=sh->type==LAB_COLLIDER_SPHERE?0:sh->size.y/2;
        half+=h;
        if(i)hb=h;
        else ha=h;
    }
    double dr=rho-core,dz=fabs(z)-half,rx=fmax(0,dr),rz=fmax(0,dz),outside=hypot(rx,rz),signed_distance=outside+fmin(fmax(dr,dz),0);
    *depth=radius-signed_distance;
    *hit=*depth>=0;
    if(!*hit)return true;
    LabVec3 radial_axis=rho>1e-15?lab_mul(radial,1/rho):lab_normalize(perpendicular(axis));
    if(outside>1e-15)*normal=lab_add(lab_mul(radial_axis,rx/outside),lab_mul(axis,(z>=0?1:-1)*rz/outside));
    else *normal=dr>=dz?radial_axis:lab_mul(axis,z>=0?1:-1);
    *point=lab_mul(lab_add(shape_support(a,ba,*normal),shape_support(b,bb,lab_mul(*normal,-1))),.5);
    if(fabs(lab_dot(*normal,axis))<1e-8) {
        double az=lab_dot(ca,axis),bz=lab_dot(cb,axis),mid=(fmax(az-ha,bz-hb)+fmin(az+ha,bz+hb))/2;
        *point=lab_add(*point,lab_mul(axis,mid-lab_dot(*point,axis)));
    }
    return true;
}
static bool candidate_pair(void *context,LabId first,LabId second) {
    LabSimulationInstance *s=context;
    size_t a=(size_t)first-1,b=(size_t)second-1;
    if(s->bodies[s->shapes[a].body].motion!=LAB_DYNAMIC&&s->bodies[s->shapes[b].body].motion!=LAB_DYNAMIC)return true;
    for(size_t k=0;k<s->joint_count;k++) {
        const Joint *j=&s->joints[k];
        if((j->a==s->shapes[a].body&&j->b==s->shapes[b].body)||(j->a==s->shapes[b].body&&j->b==s->shapes[a].body))return true;
    }
    if(s->pair_count==s->pair_capacity)return false;
    s->pairs[s->pair_count++]=(Pair) {
        a,b
    };
    return true;
}
LabResult collision_update(LabSimulationInstance *s) {
    double start=clock_seconds();
    s->pair_count=0;
    for(size_t i=0;i<s->shape_count;i++) {
        const Shape *sh=&s->shapes[i];
        const LabBodyState *b=&s->bodies[sh->body];
        if(sh->type==LAB_COLLIDER_PLANE) {
            lab_broadphase_update(s->broad,i+1,(LabAabb) {
                lab_vec(-1e30,-1e30,-1e30),lab_vec(1e30,1e30,1e30)
            });
            continue;
        }
        LabVec3 lo=lab_vec(shape_support(sh,b,lab_vec(-1,0,0)).x,shape_support(sh,b,lab_vec(0,-1,0)).y,shape_support(sh,b,lab_vec(0,0,-1)).z),hi=lab_vec(shape_support(sh,b,lab_vec(1,0,0)).x,shape_support(sh,b,lab_vec(0,1,0)).y,shape_support(sh,b,lab_vec(0,0,1)).z),pad=lab_vec(s->settings.slop,s->settings.slop,s->settings.slop);
        LabResult updated=lab_broadphase_update(s->broad,i+1,(LabAabb) {
            lab_sub(lo,pad),lab_add(hi,pad)
        });
        if(updated.code)return updated;
    }
    LabResult broad=lab_broadphase_pairs(s->broad,candidate_pair,s);
    if(broad.code)return broad;
    s->diagnostics.broad_seconds=clock_seconds()-start;
    start=clock_seconds();
    LabContact *swap=s->old_contacts;
    s->old_contacts=s->contacts;
    s->contacts=swap;
    s->old_count=s->contact_count;
    s->contact_count=0;
    for(size_t i=0;i<s->contact_hash_capacity;i++)s->contact_heads[i]=SIZE_MAX;
    for(size_t i=0;i<s->old_count;i++) {
        size_t slot=contact_hash(s->old_contacts[i].a,s->old_contacts[i].b,s->contact_hash_capacity);
        s->contact_next[i]=s->contact_heads[slot];
        s->contact_heads[slot]=i;
    }
    for(size_t i=0;i<s->pair_count;i++) {
        const Shape *a=&s->shapes[s->pairs[i].a],*b=&s->shapes[s->pairs[i].b];
        if(a->type==LAB_COLLIDER_PLANE) {
            plane_contacts(s,a,b);
            continue;
        }
        if(b->type==LAB_COLLIDER_PLANE) {
            plane_contacts(s,b,a);
            continue;
        }
        if(a->type==LAB_COLLIDER_BOX&&b->type==LAB_COLLIDER_BOX) {
            box_contacts(s,a,b);
            continue;
        }
        LabVec3 n,p;
        double depth;
        if(a->type==LAB_COLLIDER_SPHERE&&b->type==LAB_COLLIDER_SPHERE) {
            LabVec3 ca=shape_center(a,&s->bodies[a->body]),cb=shape_center(b,&s->bodies[b->body]),d=lab_sub(cb,ca);
            double l=norm(d);
            depth=a->size.x+b->size.x-l;
            if(depth<0)continue;
            n=l>1e-15?lab_mul(d,1/l):lab_vec(1,0,0);
            p=lab_add(ca,lab_mul(n,a->size.x-depth/2));
            add_contact(s,a,b,p,n,depth);
        }
        else  {
            bool round_hit=false;
            if(parallel_round(a,&s->bodies[a->body],b,&s->bodies[b->body],&round_hit,&n,&depth,&p)) {
                if(round_hit)add_contact(s,a,b,p,n,depth);
                continue;
            }
            int hit=convex_contact(a,&s->bodies[a->body],b,&s->bodies[b->body],&n,&depth,&p);
            if(hit<0)return lab_result(LAB_EVALUATION,s->bodies[a->body].id,"convex GJK/EPA failed to converge; reduce overlap or revise collider");
            if(hit)add_contact(s,a,b,p,n,depth);
        }
    }
    s->diagnostics.narrow_seconds=clock_seconds()-start;
    s->diagnostics.pairs=s->pair_count;
    s->diagnostics.contacts=s->contact_count;
    s->diagnostics.maximum_penetration=0;
    for(size_t i=0;i<s->contact_count;i++)s->diagnostics.maximum_penetration=fmax(s->diagnostics.maximum_penetration,s->contacts[i].penetration);
    if(s->contact_count==s->contact_capacity)return lab_result(LAB_CONFLICT,0,"contact capacity exceeded");
    return lab_result(LAB_OK,0,"collision pipeline complete");
}
