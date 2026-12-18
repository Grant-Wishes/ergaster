#include "lab/nonlinear.h"
#include "internal.h"
#include <math.h>
#include <string.h>

LabResult lab_property_validate(const LabPropertyTable *t){
    if(!t||!t->points||!t->count||t->count>LAB_PROPERTY_TABLE_LIMIT||(unsigned)t->range>LAB_PROPERTY_CLAMP)
        return lab_result(LAB_INVALID,0,"invalid bounded temperature-property table");
    for(size_t i=0;i<t->count;i++){
        if(!isfinite(t->points[i].temperature)||t->points[i].temperature<=0||
           !isfinite(t->points[i].value)||(i&&t->points[i].temperature<=t->points[i-1].temperature))
            return lab_result(LAB_INVALID,0,"property table needs finite values and strictly increasing positive kelvin temperatures");
    }
    return lab_result(LAB_OK,0,"temperature-property table valid");
}
static double interpolate(const LabPropertyTable *t,double temperature){
    if(temperature<=t->points[0].temperature)return t->points[0].value;
    if(temperature>=t->points[t->count-1].temperature)return t->points[t->count-1].value;
    size_t lo=0,hi=t->count-1;
    while(hi-lo>1){size_t mid=lo+(hi-lo)/2;if(temperature<t->points[mid].temperature)hi=mid;else lo=mid;}
    double fraction=(temperature-t->points[lo].temperature)/(t->points[hi].temperature-t->points[lo].temperature);
    return (1-fraction)*t->points[lo].value+fraction*t->points[hi].value;
}
LabResult lab_property_value(const LabPropertyTable *t,double temperature,double *value,bool *clamped){
    LabResult r=lab_property_validate(t);if(r.code)return r;
    if(!value||!clamped||!isfinite(temperature)||temperature<=0)return lab_result(LAB_INVALID,0,"invalid property temperature/output");
    bool outside=temperature<t->points[0].temperature||temperature>t->points[t->count-1].temperature;
    if(outside&&t->range==LAB_PROPERTY_REJECT)return lab_result(LAB_FEM_INVALID_MATERIAL,0,"temperature outside property table; extrapolation forbidden");
    *value=interpolate(t,temperature);*clamped=outside;
    return lab_result(LAB_OK,0,"piecewise linear property evaluated");
}
LabResult lab_property_integral(const LabPropertyTable *t,double from,double to,double *integral,bool *clamped){
    if(!integral||!clamped)return lab_result(LAB_INVALID,0,"missing property integral output");
    double a,b;bool ca,cb;LabResult r=lab_property_value(t,from,&a,&ca);if(r.code)return r;
    r=lab_property_value(t,to,&b,&cb);if(r.code)return r;
    double lo=fmin(from,to),hi=fmax(from,to),sum=0,x=lo,y=interpolate(t,lo);
    for(size_t i=0;i<t->count;i++)if(t->points[i].temperature>lo&&t->points[i].temperature<hi){
        double next=t->points[i].temperature,v=t->points[i].value;
        sum+=(next-x)*(.5*y+.5*v);x=next;y=v;
    }
    sum+=(hi-x)*(.5*y+.5*interpolate(t,hi));
    if(!isfinite(sum))return lab_result(LAB_FEM_INVALID_MATERIAL,0,"nonfinite integrated property");
    *integral=from>to?-sum:sum;*clamped=ca||cb;return lab_result(LAB_OK,0,"exact piecewise linear property integral");
}
static double equivalent(const double s[6]){
    return sqrt(1.5*(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]+2*(s[3]*s[3]+s[4]*s[4]+s[5]*s[5])));
}
LabResult lab_material_trial(const LabConstitutiveProperties *p,const double strain[6],const LabMaterialState *old,LabMaterialTrial *out){
    if(!p||!strain||!old||!out||!isfinite(p->young)||p->young<=0||!isfinite(p->poisson)||p->poisson<=-1||p->poisson>=.5||
       !isfinite(p->yield)||p->yield<0||(p->plastic&&p->yield<=0)||!isfinite(p->hardening)||p->hardening<0||
       !isfinite(p->thermal_strain)||!isfinite(p->plastic_limit)||p->plastic_limit<0)
        return lab_result(LAB_FEM_INVALID_MATERIAL,0,"invalid isotropic constitutive properties");
    if(!isfinite(old->equivalent_plastic_strain)||old->equivalent_plastic_strain<0||!isfinite(old->plastic_work)||old->plastic_work<0||!isfinite(old->dissipation)||old->dissipation<0)
        return lab_result(LAB_INVALID,0,"invalid committed material history");
    double elastic[6],trial_stress[6]={0},dev[6],d[6][6];
    LabResult status=lab_fem_constitutive(p->young,p->poisson,d);if(status.code)return status;
    for(unsigned i=0;i<6;i++){
        if(!isfinite(strain[i])||!isfinite(old->plastic_strain[i]))return lab_result(LAB_INVALID,0,"nonfinite constitutive strain/history");
        elastic[i]=strain[i]-old->plastic_strain[i]-(i<3?p->thermal_strain:0);
    }
    double trace=old->plastic_strain[0]+old->plastic_strain[1]+old->plastic_strain[2];
    if(fabs(trace)>1e-10*fmax(1,old->equivalent_plastic_strain))return lab_result(LAB_INVALID,0,"J2 plastic strain must be isochoric");
    if(!p->plastic&&(old->equivalent_plastic_strain>0||old->plastic_work>0))return lab_result(LAB_INVALID,0,"elastic material cannot consume plastic history");
    for(unsigned i=0;i<6;i++)for(unsigned j=0;j<6;j++)trial_stress[i]+=d[i][j]*elastic[j];
    double mean=(trial_stress[0]+trial_stress[1]+trial_stress[2])/3;
    for(unsigned i=0;i<6;i++)dev[i]=trial_stress[i]-(i<3?mean:0);
    double q=equivalent(dev),mu=p->young/(2*(1+p->poisson)),bulk=p->young/(3*(1-2*p->poisson));
    LabMaterialTrial r={.state=*old};memcpy(r.stress,trial_stress,sizeof r.stress);memcpy(r.tangent,d,sizeof d);
    r.yield_stress=p->yield+p->hardening*old->equivalent_plastic_strain;
    if(p->plastic&&q>r.yield_stress){
        double increment=(q-r.yield_stress)/(3*mu+p->hardening),factor=1-3*mu*increment/q;
        r.yielded=true;r.state.equivalent_plastic_strain+=increment;
        for(unsigned i=0;i<6;i++){
            r.state.plastic_strain[i]+=(i<3?1.5:3)*increment*dev[i]/q;
            r.stress[i]=factor*dev[i]+(i<3?mean:0);
            for(unsigned j=0;j<6;j++){
                double volumetric=i<3&&j<3?bulk:0;
                r.tangent[i][j]=volumetric+factor*(d[i][j]-volumetric)
                    -9*mu*mu*(1/(3*mu+p->hardening)-increment/q)*dev[i]*dev[j]/(q*q);
            }
        }
        double hardening_work=.5*p->hardening*increment*(2*old->equivalent_plastic_strain+increment);
        r.state.dissipation+=p->yield*increment;
        r.state.plastic_work+=p->yield*increment+hardening_work;
        r.yield_stress=p->yield+p->hardening*r.state.equivalent_plastic_strain;
    }
    for(unsigned i=0;i<6;i++){
        elastic[i]=strain[i]-r.state.plastic_strain[i]-(i<3?p->thermal_strain:0);
        r.elastic_energy+=.5*r.stress[i]*elastic[i];
        dev[i]=r.stress[i]-(i<3?mean:0);
    }
    r.equivalent_stress=equivalent(dev);
    r.consistency_residual=p->plastic?(r.yielded?fabs(r.equivalent_stress-r.yield_stress):fmax(0,r.equivalent_stress-r.yield_stress)):0;
    r.hardening_energy=.5*p->hardening*r.state.equivalent_plastic_strain*r.state.equivalent_plastic_strain;
    r.validity_warning=p->plastic_limit>0&&r.state.equivalent_plastic_strain>p->plastic_limit;
    if(!isfinite(r.elastic_energy)||!isfinite(r.hardening_energy)||!isfinite(r.state.plastic_work)||!isfinite(r.equivalent_stress)||
       r.consistency_residual>1e-10*fmax(1,r.yield_stress))return lab_result(LAB_MATERIAL_RETURN_MAPPING_FAILED,0,"material return mapping failed; committed history unchanged");
    for(unsigned i=0;i<6;i++)for(unsigned j=0;j<6;j++)if(!isfinite(r.tangent[i][j]))return lab_result(LAB_EVALUATION,0,"nonfinite material tangent");
    *out=r;return lab_result(LAB_OK,0,"isotropic material trial evaluated; not committed");
}
