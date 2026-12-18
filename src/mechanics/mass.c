#include "lab/mechanics.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <string.h>
/* Green's theorem: integral x^a y^b dA = integral x^(a+1)y^b dy/(a+1).
   16 point Gauss-Legendre, split arcs at <= pi/4. No triangulation. */ static double moment(const LabProfile *p,unsigned a,unsigned b,bool *curved)  {
    static const double x[]= {
        .095012509837637440,.281603550779258913,.458016777657227386,.617876244402643748,.755404408355003034,.865631202387831744,.944575023073232576,.989400934991649933
    };
    static const double w[]= {
        .189450610455068496,.182603415044923589,.169156519395002538,.149595988816576733,.124628971255533872,.095158511682492785,.062253523938647893,.027152459411754095
    };
    LabSum sum={0,0};
    for(size_t l=0;l<p->count;l++)for(size_t e=0;e<p->loops[l].count;e++) {
        const LabCurve *c=&p->loops[l].curves[e];
        unsigned n=c->arc?(unsigned)ceil(fabs(c->sweep)/(LAB_PI/4)):1;
        *curved|=c->arc;
        for(unsigned j=0;j<n;j++)for(unsigned k=0;k<8;k++)for(int s=-1;s<=1;s+=2) {
            double t=(j+.5+.5*s*x[k])/n;
            LabVec2 v=lab_curve_point(c,t);
            double dy=c->arc?c->radius*c->sweep*cos(c->start+c->sweep*t):c->b.y-c->a.y;
            lab_sum_add(&sum,w[k]*pow(v.x,(int)a+1)*pow(v.y,(int)b)*dy/(2*n*(a+1)));
        }
    }
    return lab_sum_value(&sum);
}
static double determinant(LabMatrix m) {
    return m.v[0]*(m.v[5]*m.v[10]-m.v[6]*m.v[9])-m.v[1]*(m.v[4]*m.v[10]-m.v[6]*m.v[8])+m.v[2]*(m.v[4]*m.v[9]-m.v[5]*m.v[8]);
}
/* Transform raw volume moments. Accumulate around a nearby reference to avoid
   catastrophic cancellation for small bodies far from world origin. */ static void accumulate(double volume,const double first[3],const double second[9],LabMatrix m,LabVec3 origin,double *total,double f[3],double q[9]) {
    double d=fabs(determinant(m)),t[3]= {
        m.v[3]-origin.x,m.v[7]-origin.y,m.v[11]-origin.z
    },af[3]= {
        0
    };
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)af[i]+=m.v[4*i+j]*first[j];
    *total+=d*volume;
    for(int i=0;i<3;i++) {
        f[i]+=d*(af[i]+t[i]*volume);
        for(int j=0;j<3;j++) {
            double v=t[i]*t[j]*volume+t[i]*af[j]+af[i]*t[j];
            for(int k=0;k<3;k++)for(int h=0;h<3;h++)v+=m.v[4*i+k]*second[3*k+h]*m.v[4*j+h];
            q[3*i+j]+=d*v;
        }
    }
}
static LabMatrix plane_matrix(const LabProfile *p) {
    LabMatrix m=lab_identity();
    LabVec3 o=lab_plane_point(p->plane,p->offset,0,0,0),x=lab_sub(lab_plane_point(p->plane,p->offset,1,0,0),o),y=lab_sub(lab_plane_point(p->plane,p->offset,0,1,0),o),z=lab_sub(lab_plane_point(p->plane,p->offset,0,0,1),o);
    double a[3]= {
        x.x,x.y,x.z
    },b[3]= {
        y.x,y.y,y.z
    },c[3]= {
        z.x,z.y,z.z
    },t[3]= {
        o.x,o.y,o.z
    };
    for(int i=0;i<3;i++) {
        m.v[4*i]=a[i];
        m.v[4*i+1]=b[i];
        m.v[4*i+2]=c[i];
        m.v[4*i+3]=t[i];
    }
    return m;
}
LabResult lab_mass_properties(const LabProject *p,LabCadCache *cache,const LabRigidBodyDefinition *body,LabMassProperties *out) {
    if(!p||!body||!out||!lab_entity(p,body->entity))return lab_result(LAB_INVALID,0,"invalid mass property request");
    memset(out,0,sizeof *out);
    LabMatrix world=lab_entity_matrix(p,body->entity);
    LabVec3 origin=lab_matrix_point(world,lab_vec(0,0,0));
    if(body->mass_policy==LAB_MASS_MANUAL) {
        out->mass=body->mass;
        out->center=lab_matrix_point(world,lab_vec(body->center[0],body->center[1],body->center[2]));
        out->analytic=true;
        double in[9]= {
            body->inertia[0],body->inertia[3],body->inertia[4],body->inertia[3],body->inertia[1],body->inertia[5],body->inertia[4],body->inertia[5],body->inertia[2]
        };
        for(int k=0;k<3;k++) {
            double n=hypot(hypot(world.v[k],world.v[4+k]),world.v[8+k]);
            for(int i=0;i<3;i++)world.v[4*i+k]/=n;
        }
        for(int i=0;i<3;i++)for(int j=0;j<3;j++)for(int k=0;k<3;k++)for(int h=0;h<3;h++)out->inertia[3*i+j]+=world.v[4*i+k]*in[3*k+h]*world.v[4*j+h];
        return lab_result(LAB_OK,body->id,"manual mass and inertia");
    }
    const LabMaterial *mat=lab_material(p,lab_entity_material(p,body->entity));
    if(!mat)return lab_result(LAB_REFERENCE_MISSING,body->entity,"automatic mass requires material");
    double volume=0,f[3]= {
        0
    },q[9]= {
        0
    };
    bool curved=false;
    const LabComponent *box=lab_component(p,body->entity,LAB_GEOMETRY);
    if(box) {
        const double *s=box->value.box.size;
        double v=s[0]*s[1]*s[2],ff[3]= {
            0
        },qq[9]= {
            v*s[0]*s[0]/12,0,0,0,v*s[1]*s[1]/12,0,0,0,v*s[2]*s[2]/12
        };
        accumulate(v,ff,qq,world,origin,&volume,f,q);
    }
    else  {
        if(!cache)return lab_result(LAB_INVALID,body->id,"CAD cache required");
        LabResult r=lab_cad_update(cache,p);
        if(r.code)return r;
        for(size_t i=0;i<lab_cad_cache_count(cache);i++) {
            const LabEvaluatedFeature *v=lab_cad_cache_at(cache,i);
            if(v->part!=body->entity||!v->terminal)continue;
            if(v->status.code)return v->status;
            for(size_t j=0;j<v->body_count;j++) {
                const LabBody *b=&v->bodies[j];
                const LabProfile *pr=b->profile;
                double ff[3]= {
                    0
                },qq[9]= {
                    0
                },vol=0;
                double a=moment(pr,0,0,&curved),mx=moment(pr,1,0,&curved),my=moment(pr,0,1,&curved),xx=moment(pr,2,0,&curved),xy=moment(pr,1,1,&curved),yy=moment(pr,0,2,&curved);
                if(b->type==LAB_FEATURE_EXTRUDE) {
                    double l=fabs(b->extent),z=b->start+b->extent/2,z2=z*z+b->extent*b->extent/12;
                    vol=a*l;
                    ff[0]=mx*l;
                    ff[1]=my*l;
                    ff[2]=vol*z;
                    qq[0]=xx*l;
                    qq[4]=yy*l;
                    qq[8]=vol*z2;
                    qq[1]=qq[3]=xy*l;
                    qq[2]=qq[6]=mx*l*z;
                    qq[5]=qq[7]=my*l*z;
                }
                else  {
                    double angle=b->extent,s=sin(angle),c=cos(angle),xxx=moment(pr,3,0,&curved),xxy=moment(pr,2,1,&curved),xyy=moment(pr,1,2,&curved);
                    vol=angle*mx;
                    ff[0]=xx*s;
                    ff[1]=angle*xy;
                    ff[2]=-xx*(1-c);
                    qq[0]=xxx*(angle/2+sin(2*angle)/4);
                    qq[4]=angle*xyy;
                    qq[8]=xxx*(angle/2-sin(2*angle)/4);
                    qq[1]=qq[3]=xxy*s;
                    qq[2]=qq[6]=-xxx*s*s/2;
                    qq[5]=qq[7]=-xxy*(1-c);
                }
                LabMatrix m=lab_matrix_product(world,lab_matrix_product(b->placement,plane_matrix(pr)));
                accumulate(vol,ff,qq,m,origin,&volume,f,q);
            }
        }
    }
    if(!isfinite(volume)||volume<=0)return lab_result(LAB_EVALUATION,body->id,"no positive finite solid volume");
    double center[3]= {
        f[0]/volume,f[1]/volume,f[2]/volume
    },cov[9],trace=0;
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)cov[3*i+j]=(q[3*i+j]-volume*center[i]*center[j])*mat->density;
    for(int i=0;i<3;i++)trace+=cov[3*i+i];
    out->volume=volume;
    out->mass=volume*mat->density;
    out->center=lab_add(origin,lab_vec(center[0],center[1],center[2]));
    out->analytic=!curved;
    out->tolerance=curved?1e-10:0;
    for(int i=0;i<3;i++)for(int j=0;j<3;j++) {
        out->inertia[3*i+j]=(i==j?trace:0)-cov[3*i+j];
        if(!isfinite(out->inertia[3*i+j]))return lab_result(LAB_EVALUATION,body->id,"nonfinite integrated inertia");
    }
    double scale=fmax(out->inertia[0],fmax(out->inertia[4],out->inertia[8]));
    if(!isfinite(out->mass)||out->mass<=0||!isfinite(scale)||scale<=0)return lab_result(LAB_EVALUATION,body->id,"mass moments are nonpositive or out of numerical range");
    double a=out->inertia[0]/scale,b=out->inertia[4]/scale,c=out->inertia[8]/scale,d=out->inertia[1]/scale,e=out->inertia[2]/scale,off_yz=out->inertia[5]/scale;
    if(a<=0||a*b-d*d<=0||a*b*c+2*d*e*off_yz-a*off_yz*off_yz-b*e*e-c*d*d<=0)return lab_result(LAB_EVALUATION,body->id,"ill-conditioned mass moments; recenter geometry or use manual properties");
    return lab_result(LAB_OK,body->id,curved?"profile quadrature mass properties (relative target 1e-10)":"analytic polynomial mass properties");
}
