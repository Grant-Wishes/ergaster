#include "nonlinear_internal.h"
#include "lab/shell_plastic.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>

LabStructuralNonlinear lab_structural_nonlinear_defaults(LabId study){
    return (LabStructuralNonlinear){.study=study,.iterations=30,.increments=1000,.line_search=1,.initial_step=.1,.minimum_step=1e-5,.maximum_step=.25,.force_tolerance=1e-7,.displacement_tolerance=1e-8,.solver=LAB_NONLINEAR_SOLVER_AUTO,.stability_policy=LAB_STABILITY_POLICY_STOP_AT_CRITICAL,.critical_tolerance=1e-3,.direct_memory_mb=1024};
}
const char *lab_critical_kind_name(unsigned value){
 static const char *const names[]={"LIMIT_POINT","SIMPLE_BIFURCATION","MULTIPLE_BIFURCATION","INDETERMINATE"};
 return value<sizeof names/sizeof *names?names[value]:"UNKNOWN";
}
bool lab_nonlinear_termination_complete(unsigned value){return value==LAB_NONLINEAR_TERMINATION_COMPLETE||(value>=LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET&&value<=LAB_NONLINEAR_TERMINATION_MAX_CRITICAL_POINTS);}
const char *lab_equilibrium_stability_name(unsigned value){return value==LAB_STABILITY_STABLE?"STABLE":value==LAB_STABILITY_UNSTABLE?"UNSTABLE":"UNKNOWN";}
const char *lab_nonlinear_termination_name(unsigned value){
 static const char *const names[]={"COMPLETE","CRITICAL_POINT","STEP_TOO_SMALL","MAX_ITERATIONS","NO_CONVERGENCE","LAMBDA_TARGET","MAX_DISPLACEMENT","MAX_STEPS","MAX_PATH_LENGTH","LAMBDA_NONPOSITIVE","MAX_CRITICAL_POINTS","ARC_STEP_TOO_SMALL","ARC_NO_CONVERGENCE","ARC_CAPACITY"};
 return value<sizeof names/sizeof *names?names[value]:"UNKNOWN";
}
const char *lab_nonlinear_termination_for_code(LabCode code){
 return code==LAB_NONLINEAR_STEP_TOO_SMALL?lab_nonlinear_termination_name(LAB_NONLINEAR_TERMINATION_STEP_TOO_SMALL):
        code==LAB_NONLINEAR_MAX_ITERATIONS?lab_nonlinear_termination_name(LAB_NONLINEAR_TERMINATION_MAX_ITERATIONS):
        code==LAB_NONLINEAR_NONCONVERGENCE?lab_nonlinear_termination_name(LAB_NONLINEAR_TERMINATION_NO_CONVERGENCE):NULL;
}
const LabStructuralNonlinear *lab_nonlinear_settings(const LabProject *p,LabId study){
    for(size_t i=0;i<p->structural_nonlinears_count;i++)if(p->structural_nonlinears[i].study==study)return p->structural_nonlinears+i;
    return NULL;
}
const LabStructuralPlastic *lab_nonlinear_plastic(const LabProject *p,LabId material){
    for(size_t i=0;i<p->structural_plastics_count;i++)if(p->structural_plastics[i].material==material)return p->structural_plastics+i;
    return NULL;
}
static bool bounded(double x,double low,double high){return isfinite(x)&&x>=low&&x<=high;}
static int point_order(const void *a,const void *b){double x=((const LabPropertyPoint*)a)->temperature,y=((const LabPropertyPoint*)b)->temperature;return (x>y)-(x<y);}
/* Records have stable IDs, table order is explicitly by kelvin. Duplicate
   abscissas are rejected, so insertion order cannot alter interpolation. */
static LabPropertyTable table(const LabProject *p,LabId material,unsigned property,LabPropertyPoint points[64]){
    LabPropertyTable t={.points=points};
    for(size_t i=0;i<p->structural_properties_count;i++){
        const LabStructuralProperty *v=p->structural_properties+i;
        if(v->material==material&&v->property==property){
            if(t.count==64){t.count=65;return t;}
            points[t.count++]=(LabPropertyPoint){v->temperature,v->value};t.range=v->range;
        }
    }
    qsort(points,t.count,sizeof *points,point_order);return t;
}
LabResult lab_nonlinear_properties(const LabProject *p,LabId material,double temperature,LabConstitutiveProperties *out,bool *clamped){
    const LabStructuralMaterial *m=lab_structural_material(p,material);
    if(!m||!out||!clamped||!isfinite(temperature)||temperature<=0)return lab_result(LAB_FEM_INVALID_MATERIAL,material,"invalid material/temperature");
    const LabStructuralPlastic *plastic=lab_nonlinear_plastic(p,material);
    LabConstitutiveProperties v={.young=m->young,.poisson=m->poisson,.thermal_strain=m->expansion*(temperature-m->reference_temperature)};
    if(plastic){v.plastic=true;v.yield=plastic->yield;v.hardening=plastic->hardening;v.plastic_limit=plastic->plastic_limit;}
    bool warning=false;
    for(unsigned property=0;property<4;property++){
        LabPropertyPoint points[64];LabPropertyTable t=table(p,material,property,points);if(!t.count)continue;
        bool clamped_property=false;double value;LabResult r;
        if(property==2)r=lab_property_integral(&t,m->reference_temperature,temperature,&value,&clamped_property);
        else r=lab_property_value(&t,temperature,&value,&clamped_property);
        if(r.code){r.id=material;return r;}warning|=clamped_property;
        switch(property){case 0:v.young=value;break;case 1:v.yield=value;break;case 2:v.thermal_strain=value;break;case 3:v.poisson=value;break;}
    }
    *out=v;*clamped=warning;return lab_result(LAB_OK,material,"local constitutive properties evaluated");
}
LabResult lab_nonlinear_validate(const LabProject *p){
#define REQUIRE(c,id,msg) do{if(!(c))return lab_result(LAB_INVALID,id,msg);}while(0)
    for(size_t i=0;i<p->structural_plastics_count;i++){
        const LabStructuralPlastic *v=p->structural_plastics+i;
        REQUIRE(lab_structural_material(p,v->material)&&bounded(v->yield,1,1e15)&&bounded(v->hardening,0,1e15)&&bounded(v->plastic_limit,1e-6,10)&&bounded(v->heat_fraction,0,1),v->id,"invalid J2 material parameters/reference");
        for(size_t j=0;j<i;j++)REQUIRE(p->structural_plastics[j].material!=v->material,v->id,"duplicate plastic material model");
    }
    for(size_t i=0;i<p->structural_properties_count;i++){
        const LabStructuralProperty *v=p->structural_properties+i;
        REQUIRE(lab_structural_material(p,v->material)&&v->property<=3&&v->range<=1&&bounded(v->temperature,.001,1e6),v->id,"invalid temperature property record");
        REQUIRE(v->property==0||v->property==1?bounded(v->value,1,1e15):v->property==2?bounded(v->value,-.01,.01):bounded(v->value,-.999,.4999),v->id,"property value outside supported physical range");
        size_t count=0;
        for(size_t j=0;j<p->structural_properties_count;j++){
            const LabStructuralProperty *w=p->structural_properties+j;if(w->material!=v->material||w->property!=v->property)continue;
            count++;REQUIRE(w->range==v->range&&(j==i||w->temperature!=v->temperature),v->id,"duplicate property temperature or inconsistent range policy");
        }
        REQUIRE(count<=64,v->id,"property table limit 64 points");
    }
    for(size_t i=0;i<p->structural_nonlinears_count;i++){
        const LabStructuralNonlinear *v=p->structural_nonlinears+i;const LabStructuralStudy *s=lab_structural_study(p,v->study);
        REQUIRE(s&&s->type==2&&(s->idealization!=2||v->geometric==1)&&v->geometric<=1&&v->line_search<=1&&v->iterations>=2&&v->iterations<=100&&v->increments>0&&v->increments<=10000,v->id,"invalid nonlinear study/settings");
        REQUIRE(v->solver<=LAB_NONLINEAR_SOLVER_ITERATIVE&&v->stability_policy<=LAB_STABILITY_POLICY_CONTINUE_FLAGGED&&(v->critical_tolerance==0||bounded(v->critical_tolerance,1e-9,.5))&&v->direct_memory_mb<=1048576,v->id,"invalid nonlinear solver / stability policy / critical tolerance / direct memory budget");
        REQUIRE(s->idealization==2||v->solver!=LAB_NONLINEAR_SOLVER_DIRECT,v->id,"direct LDLT with inertia is available for nonlinear shell studies only");
        REQUIRE(bounded(v->minimum_step,1e-9,1)&&bounded(v->maximum_step,v->minimum_step,1)&&bounded(v->initial_step,v->minimum_step,v->maximum_step)&&bounded(v->force_tolerance,1e-12,1e-3)&&bounded(v->displacement_tolerance,1e-12,1e-3),v->id,"invalid nonlinear increment/tolerances");
        for(size_t j=0;j<i;j++)REQUIRE(p->structural_nonlinears[j].study!=v->study,v->id,"duplicate nonlinear settings");
        REQUIRE(v->control<=LAB_NONLINEAR_CONTROL_ARC_LENGTH,v->id,"invalid nonlinear control (0 structural.path, 1 arc_length)");
        REQUIRE(v->shell_layers==0||(v->shell_layers>=3&&v->shell_layers<=LAB_SHELL_LAYER_LIMIT),v->id,"shell_layers must be 0 (default) or between 3 and 41");
        REQUIRE(v->control==LAB_NONLINEAR_CONTROL_PATH?!v->arc_initial&&!v->arc_minimum&&!v->arc_maximum&&!v->arc_iterations&&!v->arc_load_scale&&!v->arc_lambda_target&&!v->arc_max_displacement&&!v->arc_max_steps&&!v->arc_max_path&&!v->arc_allow_negative&&!v->arc_max_critical&&!v->arc_branch_switch&&!v->arc_localization:true,v->id,"arc-length settings are set but control is structural.path");
        if(v->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH){
            const double minimum=v->arc_minimum?v->arc_minimum:LAB_ARC_MINIMUM_DEFAULT,maximum=v->arc_maximum?v->arc_maximum:LAB_ARC_MAXIMUM_DEFAULT;
            REQUIRE(s->idealization==2&&v->geometric==1,v->id,"arc_length control is available for nonlinear shell studies only");
            REQUIRE(v->solver!=LAB_NONLINEAR_SOLVER_ITERATIVE,v->id,"arc_length control needs the direct LDLT solver (inertia classifies the critical points)");
            REQUIRE((v->arc_minimum==0||bounded(v->arc_minimum,1e-12,1))&&bounded(maximum,minimum,10)&&(v->arc_initial==0||bounded(v->arc_initial,minimum,maximum)),v->id,"invalid arc length (minimum <= initial <= maximum, all dimensionless)");
            REQUIRE((v->arc_iterations==0||(v->arc_iterations>=2&&v->arc_iterations<=v->iterations))&&(v->arc_load_scale==0||bounded(v->arc_load_scale,1e-12,1e12)),v->id,"invalid arc_length iteration target or load scale");
            REQUIRE(bounded(v->arc_lambda_target,0,1e12)&&bounded(v->arc_max_displacement,0,1e12)&&bounded(v->arc_max_path,0,1e9)&&v->arc_max_steps<=1000000,v->id,"invalid arc_length termination criterion");
            REQUIRE(v->arc_lambda_target>0||v->arc_max_displacement>0||v->arc_max_steps>0||v->arc_max_path>0,v->id,"arc_length control needs at least one termination criterion (arc_lambda_target, arc_max_displacement, arc_max_steps or arc_max_path)");
            REQUIRE(v->arc_allow_negative<=1&&v->arc_max_critical<=1000&&v->arc_branch_switch<=3&&(v->arc_localization==0||bounded(v->arc_localization,1e-9,.5)),v->id,"invalid arc_length negative-load switch, critical-point limit or branch switch");
            for(size_t j=0;j<p->structural_paths_count;j++)REQUIRE(p->structural_paths[j].study!=v->study,v->id,"arc_length control replaces structural.path: delete the path targets of this study (use arc_lambda_target)");
        }
    }
    for(size_t i=0;i<p->structural_paths_count;i++){
        const LabStructuralPath *v=p->structural_paths+i;const LabStructuralStudy *s=lab_structural_study(p,v->study);
        REQUIRE(s&&s->type==2&&v->sequence<64&&bounded(v->load,-1e6,1e6)&&bounded(v->displacement,-1e6,1e6)&&bounded(v->thermal,0,1e6),v->id,"invalid nonlinear load path");
        for(size_t j=0;j<i;j++)REQUIRE(p->structural_paths[j].study!=v->study||p->structural_paths[j].sequence!=v->sequence,v->id,"duplicate load path sequence");
    }
    for(size_t i=0;i<p->structural_contacts_count;i++){
        const LabStructuralContact *v=p->structural_contacts+i;const LabStructuralStudy *s=lab_structural_study(p,v->study);const LabStructuralRegion *r=lab_structural_region(p,v->region);
        REQUIRE(s&&s->type==2&&r&&r->study==v->study&&v->selector<=2&&v->role<=2&&v->axis<=2&&bounded(v->coordinate,-1e9,1e9)&&bounded(v->offset,-1e9,1e9)&&bounded(v->tolerance,1e-12,1e3)&&bounded(v->penalty,0,1e20),v->id,"invalid contact region/plane/settings");
        if(s->idealization)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,v->id,"nonlinear shell contact is not implemented");
        double length=hypot(hypot(v->nx,v->ny),v->nz);REQUIRE(isfinite(length)&&fabs(length-1)<1e-10,v->id,"contact plane requires unit normal");
        if(v->selector==0){const LabFeature *f=lab_feature(p,v->generator);REQUIRE(f&&f->part==r->part&&(!v->element||lab_cad_face_element(p,v->element)),v->id,"contact semantic reference missing");}
        if(lab_nonlinear_plastic(p,r->material))return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,v->id,"contact with plastic material is unvalidated");
        const LabStructuralNonlinear *settings=lab_nonlinear_settings(p,v->study);if(settings&&settings->geometric)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,v->id,"geometric contact is outside the validated contact regime");
    }
    for(size_t i=0;i<p->structural_regions_count;i++){
        const LabStructuralRegion *r=p->structural_regions+i;const LabStructuralStudy *s=lab_structural_study(p,r->study);const LabStructuralNonlinear *n=lab_nonlinear_settings(p,r->study);
        if(lab_nonlinear_plastic(p,r->material)){
            /* J2: a nonlinear solid study with small-strain geometry (Phase 14), or a nonlinear SHELL study (Phase 25A: layered plane-stress J2 in the corotational CR-MITC4, large rotations, small strains).
               Beams and finite-strain solids have no plasticity. A bifurcation of an elastoplastic path is not followed: branch switching needs the elastic tangent. */
            if(s->type!=2||s->idealization==1||(s->idealization==0&&n&&n->geometric))return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->id,"J2 requires a nonlinear solid study with small-strain geometry or a nonlinear shell study");
            if(s->idealization==2&&n&&n->arc_branch_switch)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->id,"branch switching is not available with a plastic material: the secondary path of an elastoplastic structure is not that of the elastic tangent");
        }
        if(s->type!=2||s->idealization)for(size_t j=0;j<p->structural_properties_count;j++)REQUIRE(p->structural_properties[j].material!=r->material,r->id,"temperature tables require explicit nonlinear solid analysis");
    }
#undef REQUIRE
    return lab_result(LAB_OK,0,"nonlinear structural definitions valid");
}
