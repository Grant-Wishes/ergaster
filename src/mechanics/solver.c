#include "runtime.h"
#include <math.h>
static double clamp(double v,double lo,double hi) {
    return fmax(lo,fmin(hi,v));
}
static LabVec3 axis_basis(LabVec3 n) {
    return lab_normalize(lab_cross(n,fabs(n.x)<.7?lab_vec(1,0,0):lab_vec(0,1,0)));
}
static double effective(const LabBodyState *a,const LabBodyState *b,LabVec3 pa,LabVec3 pb,LabVec3 n,bool angular) {
    LabVec3 ra=a?lab_cross(lab_sub(pa,a->position),n):lab_vec(0,0,0),rb=b?lab_cross(lab_sub(pb,b->position),n):lab_vec(0,0,0);
    if(angular)return lab_dot(n,lab_add(inertia_apply(a,n,true),inertia_apply(b,n,true)));
    return (a?a->inverse_mass:0)+(b?b->inverse_mass:0)+lab_dot(ra,inertia_apply(a,ra,true))+lab_dot(rb,inertia_apply(b,rb,true));
}
static void impulse(LabBodyState *a,LabBodyState *b,LabVec3 pa,LabVec3 pb,LabVec3 n,double value,bool angular) {
    LabVec3 p=lab_mul(n,value);
    if(angular) {
        if(a)a->angular_velocity=lab_sub(a->angular_velocity,inertia_apply(a,p,true));
        if(b)b->angular_velocity=lab_add(b->angular_velocity,inertia_apply(b,p,true));
    }
    else {
        body_impulse(a,lab_mul(p,-1),pa);
        body_impulse(b,p,pb);
    }
}
static double relative_velocity(const LabBodyState *a,const LabBodyState *b,LabVec3 pa,LabVec3 pb,LabVec3 n,bool angular) {
    if(angular)return lab_dot(lab_sub(b?b->angular_velocity:lab_vec(0,0,0),a?a->angular_velocity:lab_vec(0,0,0)),n);
    return lab_dot(lab_sub(point_velocity(b,pb),point_velocity(a,pa)),n);
}
static double joint_row(LabSimulationInstance *s,Joint *j,LabVec3 pa,LabVec3 pb,LabVec3 n,double error,bool angular,double lo,double hi) {
    LabBodyState *a=&s->bodies[j->a],*b=j->b==SIZE_MAX?NULL:&s->bodies[j->b];
    double k=effective(a,b,pa,pb,n,angular);
    if(k<1e-25)return 0;
    double velocity=relative_velocity(a,b,pa,pb,n,angular),bias=clamp(s->settings.bias*error/s->settings.dt,-10,10),lambda=clamp(-(velocity+bias)/k,lo,hi);
    impulse(a,b,pa,pb,n,lambda,angular);
    if(angular)j->reaction_angular=lab_add(j->reaction_angular,lab_mul(n,lambda));
    else j->reaction_linear=lab_add(j->reaction_linear,lab_mul(n,lambda));
    return fabs(velocity+bias);
}
static double point_block(LabSimulationInstance *s,Joint *j,LabVec3 pa,LabVec3 pb,LabVec3 error) {
    LabBodyState *a=&s->bodies[j->a],*b=j->b==SIZE_MAX?NULL:&s->bodies[j->b];
    LabVec3 ra=lab_sub(pa,a->position),rb=b?lab_sub(pb,b->position):lab_vec(0,0,0),basis[3]= {
        {
            1,0,0
        }, {
            0,1,0
        }, {
            0,0,1
        }
    },cols[3];
    for(int i=0;i<3;i++)cols[i]=lab_add(lab_mul(basis[i],a->inverse_mass+(b?b->inverse_mass:0)),lab_add(lab_cross(inertia_apply(a,lab_cross(ra,basis[i]),true),ra),lab_cross(inertia_apply(b,lab_cross(rb,basis[i]),true),rb)));
    double determinant=lab_dot(cols[0],lab_cross(cols[1],cols[2]));
    if(fabs(determinant)<1e-30)return 0;
    LabVec3 rhs=lab_mul(lab_add(lab_sub(point_velocity(b,pb),point_velocity(a,pa)),lab_mul(error,s->settings.bias/s->settings.dt)),-1);
    LabVec3 p=lab_vec(lab_dot(rhs,lab_cross(cols[1],cols[2]))/determinant,lab_dot(cols[0],lab_cross(rhs,cols[2]))/determinant,lab_dot(cols[0],lab_cross(cols[1],rhs))/determinant);
    body_impulse(a,lab_mul(p,-1),pa);
    body_impulse(b,p,pb);
    j->reaction_linear=lab_add(j->reaction_linear,p);
    return norm(rhs);
}
static void joint_geometry(LabSimulationInstance *s,Joint *j,LabVec3 *pa,LabVec3 *pb,LabVec3 *axis,LabVec3 *rotation_error) {
    const LabBodyState *a=&s->bodies[j->a],*b=j->b==SIZE_MAX?NULL:&s->bodies[j->b];
    *pa=lab_add(a->position,lab_quat_rotate(a->orientation,j->anchor_a));
    *pb=b?lab_add(b->position,lab_quat_rotate(b->orientation,j->anchor_b)):j->anchor_b;
    *axis=lab_quat_rotate(b?b->orientation:lab_quat_identity(),j->axis_b);
    LabQuat relative=lab_quat_product(b?b->orientation:lab_quat_identity(),conjugate(a->orientation));
    if(relative.w<0)relative=(LabQuat) {
        -relative.w,-relative.x,-relative.y,-relative.z
    };
    double n=hypot(hypot(relative.x,relative.y),relative.z),angle=2*atan2(n,relative.w);
    *rotation_error=n>1e-15?lab_mul(lab_vec(relative.x,relative.y,relative.z),angle/n):lab_vec(0,0,0);
    if(j->definition.type==LAB_JOINT_REVOLUTE) {
        double angle=-2*atan2(lab_dot(lab_vec(relative.x,relative.y,relative.z),*axis),relative.w);
        j->state.position+=remainder(angle-j->previous_angle,2*LAB_PI);
        j->previous_angle=angle;
        j->state.velocity=-relative_velocity(a,b,*pa,*pb,*axis,true);
    }
    else if(j->definition.type==LAB_JOINT_PRISMATIC) {
        j->state.position=lab_dot(lab_sub(*pa,*pb),*axis);
        j->state.velocity=-relative_velocity(a,b,*pa,*pb,*axis,false);
    }
    else if(j->definition.type==LAB_JOINT_DISTANCE) {
        j->state.position=norm(lab_sub(*pb,*pa));
        j->state.velocity=relative_velocity(a,b,*pa,*pb,lab_normalize(lab_sub(*pb,*pa)),false);
    }
}
static void actuators(LabSimulationInstance *s) {
    for(size_t i=0;i<s->joint_count;i++) {
        s->joints[i].state.effort=s->joints[i].motor_effort;
        s->joints[i].state.reaction_force=0;
        s->joints[i].state.reaction_torque=0;
        s->joints[i].reaction_linear=s->joints[i].reaction_angular=lab_vec(0,0,0);
        LabVec3 pa,pb,axis,error;
        joint_geometry(s,&s->joints[i],&pa,&pb,&axis,&error);
    }
    for(size_t i=0;i<s->definition.actuators_count;i++) {
        const LabActuatorDefinition *d=&s->definition.actuators[i];
        Joint *j=NULL;
        for(size_t k=0;k<s->joint_count;k++)if(s->joints[k].definition.id==d->joint)j=&s->joints[k];
        if(!j)continue;
        LabVec3 pa,pb,axis,error;
        joint_geometry(s,j,&pa,&pb,&axis,&error);
        double effort=s->targets[i];
        if(d->type==LAB_ACTUATOR_VELOCITY)effort=d->gain*(effort-j->state.velocity);
        if(d->type==LAB_ACTUATOR_SERVO)effort=d->gain*(effort-j->state.position)-2*sqrt(d->gain)*j->state.velocity;
        effort=clamp(effort,-d->maximum,d->maximum);
        j->state.effort+=effort;
        LabVec3 applied=lab_mul(axis,effort);
        if(j->definition.type==LAB_JOINT_REVOLUTE){s->bodies[j->a].applied_torque=lab_add(s->bodies[j->a].applied_torque,applied);if(j->b!=SIZE_MAX)s->bodies[j->b].applied_torque=lab_sub(s->bodies[j->b].applied_torque,applied);}
        else {s->bodies[j->a].applied_force=lab_add(s->bodies[j->a].applied_force,applied);if(j->b!=SIZE_MAX)s->bodies[j->b].applied_force=lab_sub(s->bodies[j->b].applied_force,applied);}
        impulse(&s->bodies[j->a],j->b==SIZE_MAX?NULL:&s->bodies[j->b],pa,pb,axis,-effort*s->settings.dt,j->definition.type==LAB_JOINT_REVOLUTE);
    }
    for(size_t i=0;i<s->joint_count;i++) {
        Joint *j=&s->joints[i];
        if(j->definition.damping>0&&(j->definition.type==LAB_JOINT_REVOLUTE||j->definition.type==LAB_JOINT_PRISMATIC)) {
            LabVec3 pa,pb,axis,error;
            joint_geometry(s,j,&pa,&pb,&axis,&error);
            LabBodyState *a=&s->bodies[j->a],*b=j->b==SIZE_MAX?NULL:&s->bodies[j->b];
            bool angular=j->definition.type==LAB_JOINT_REVOLUTE;
            double k=effective(a,b,pa,pb,axis,angular),value=j->definition.damping*j->state.velocity*s->settings.dt/(1+j->definition.damping*s->settings.dt*k);
            impulse(a,b,pa,pb,axis,value,angular);
        }
    }
}
void solve_constraints(LabSimulationInstance *s) {
    actuators(s);
    double dt=s->settings.dt;
    s->diagnostics.maximum_joint_error=0;
    for(size_t i=0;i<s->contact_count;i++) {
        LabContact *c=&s->contacts[i];
        LabBodyState *a=&s->bodies[body_index(s,c->a)],*b=&s->bodies[body_index(s,c->b)];
        double vn=relative_velocity(a,b,c->point,c->point,c->normal,false);
        LabMaterialPair pair=lab_material_interaction(&s->definition,a->material,b->material);
        c->restitution_bias=vn<-s->settings.restitution_threshold?-pair.restitution*vn:0;
        LabVec3 p=lab_add(lab_mul(c->normal,c->normal_impulse),c->friction_impulse);
        body_impulse(a,lab_mul(p,-1),c->point);
        body_impulse(b,p,c->point);
    }
    for(unsigned iteration=0;iteration<s->settings.iterations;iteration++) {
        double residual=0;s->diagnostics.friction_impulse_change=0;
        for(size_t i=0;i<s->contact_count;i++) {
            LabContact *c=&s->contacts[i];
            LabBodyState *a=&s->bodies[body_index(s,c->a)],*b=&s->bodies[body_index(s,c->b)];
            double k=effective(a,b,c->point,c->point,c->normal,false);
            if(k<1e-25)continue;
            double vn=relative_velocity(a,b,c->point,c->point,c->normal,false),target=fmax(c->restitution_bias,s->settings.bias*fmax(0,c->penetration-s->settings.slop)/dt);
            double old=c->normal_impulse;
            c->normal_impulse=fmax(0,old+(target-vn)/k);
            impulse(a,b,c->point,c->point,c->normal,c->normal_impulse-old,false);
            residual=fmax(residual,fabs(c->normal_impulse-old));
            LabVec3 u=axis_basis(c->normal),v=lab_cross(c->normal,u),friction=c->friction_impulse;
            double ku=effective(a,b,c->point,c->point,u,false),kv=effective(a,b,c->point,c->point,v,false);
            if(ku>1e-25)friction=lab_sub(friction,lab_mul(u,relative_velocity(a,b,c->point,c->point,u,false)/ku));
            if(kv>1e-25)friction=lab_sub(friction,lab_mul(v,relative_velocity(a,b,c->point,c->point,v,false)/kv));
            LabMaterialPair pair=lab_material_interaction(&s->definition,a->material,b->material);
            double length=norm(friction);
            if(length>pair.static_friction*c->normal_impulse&&length>0)friction=lab_mul(friction,pair.dynamic_friction*c->normal_impulse/length);
            LabVec3 change=lab_sub(friction,c->friction_impulse);
            s->diagnostics.friction_impulse_change=fmax(s->diagnostics.friction_impulse_change,norm(change));
            c->friction_impulse=friction;
            body_impulse(a,lab_mul(change,-1),c->point);
            body_impulse(b,change,c->point);
        }
        for(size_t i=0;i<s->joint_count;i++) {
            Joint *j=&s->joints[i];
            LabVec3 pa,pb,axis,rot;
            joint_geometry(s,j,&pa,&pb,&axis,&rot);
            LabVec3 delta=lab_sub(pb,pa),axes[3]= {
                {
                    1,0,0
                }, {
                    0,1,0
                }, {
                    0,0,1
                }
            };
            unsigned type=j->definition.type;
            j->state.error=0;
            j->state.at_limit=false;
            if(type==LAB_JOINT_DISTANCE) {
                double length=norm(delta);
                LabVec3 n=length>1e-15?lab_mul(delta,1/length):axis;
                double error=length-j->definition.distance;
                j->state.error=fabs(error);
                residual=fmax(residual,joint_row(s,j,pa,pb,n,error,false,-INFINITY,INFINITY));
            }
            else if(type==LAB_JOINT_PRISMATIC) {
                LabVec3 u=axis_basis(axis),v=lab_cross(axis,u);
                double eu=lab_dot(delta,u),ev=lab_dot(delta,v);
                j->state.error=hypot(eu,ev);
                residual=fmax(residual,joint_row(s,j,pa,pb,u,eu,false,-INFINITY,INFINITY));
                residual=fmax(residual,joint_row(s,j,pa,pb,v,ev,false,-INFINITY,INFINITY));
            }
            else  {
                j->state.error=norm(delta);
                residual=fmax(residual,point_block(s,j,pa,pb,delta));
            }
            if(type==LAB_JOINT_FIXED||type==LAB_JOINT_PRISMATIC)for(int k=0;k<3;k++)residual=fmax(residual,joint_row(s,j,pa,pb,axes[k],lab_dot(rot,axes[k]),true,-INFINITY,INFINITY));
            if(type==LAB_JOINT_REVOLUTE) {
                LabVec3 u=axis_basis(axis),v=lab_cross(axis,u);
                residual=fmax(residual,joint_row(s,j,pa,pb,u,lab_dot(rot,u),true,-INFINITY,INFINITY));
                residual=fmax(residual,joint_row(s,j,pa,pb,v,lab_dot(rot,v),true,-INFINITY,INFINITY));
            }
            if(j->definition.limited&&(type==LAB_JOINT_REVOLUTE||type==LAB_JOINT_PRISMATIC)) {
                double value=j->state.position,lower=j->definition.lower,upper=j->definition.upper;
                bool angular=type==LAB_JOINT_REVOLUTE;
                if(value<lower) {
                    j->state.at_limit=true;
                    residual=fmax(residual,joint_row(s,j,pa,pb,axis,lower-value,angular,-INFINITY,0));
                }
                else if(value>upper) {
                    j->state.at_limit=true;
                    residual=fmax(residual,joint_row(s,j,pa,pb,axis,upper-value,angular,0,INFINITY));
                }
            }
            s->diagnostics.maximum_joint_error=fmax(s->diagnostics.maximum_joint_error,j->state.error);
        }
        s->diagnostics.residual=residual;
    }
    s->diagnostics.contact_velocity_residual=0;
    for(size_t i=0;i<s->contact_count;i++){const LabContact *c=&s->contacts[i];const LabBodyState *a=&s->bodies[body_index(s,c->a)],*b=&s->bodies[body_index(s,c->b)];double target=fmax(c->restitution_bias,s->settings.bias*fmax(0,c->penetration-s->settings.slop)/dt),gap=relative_velocity(a,b,c->point,c->point,c->normal,false)-target;double residual=c->normal_impulse>1e-12?fabs(gap):fmax(0,-gap);s->diagnostics.contact_velocity_residual=fmax(s->diagnostics.contact_velocity_residual,residual);}
    for(size_t i=0;i<s->joint_count;i++) {
        s->joints[i].state.reaction_force=norm(s->joints[i].reaction_linear)/dt;
        s->joints[i].state.reaction_torque=norm(s->joints[i].reaction_angular)/dt;
    }
}

/* Sample generalized coordinates at the same end-of-step time as body poses. */
void measure_joints(LabSimulationInstance *s){
    s->diagnostics.maximum_joint_error=0;
    for(size_t i=0;i<s->joint_count;i++){
        Joint *j=&s->joints[i];LabVec3 pa,pb,axis,rotation;
        joint_geometry(s,j,&pa,&pb,&axis,&rotation);
        LabVec3 delta=lab_sub(pb,pa);
        if(j->definition.type==LAB_JOINT_DISTANCE)j->state.error=fabs(norm(delta)-j->definition.distance);
        else if(j->definition.type==LAB_JOINT_PRISMATIC)j->state.error=norm(lab_sub(delta,lab_mul(axis,lab_dot(delta,axis))));
        else j->state.error=norm(delta);
        j->state.at_limit=j->definition.limited&&(j->state.position<=j->definition.lower||j->state.position>=j->definition.upper);
        s->diagnostics.maximum_joint_error=fmax(s->diagnostics.maximum_joint_error,j->state.error);
    }
}
