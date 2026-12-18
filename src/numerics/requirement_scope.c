#include "requirement_internal.h"
#include "lab/structural.h"
#include "internal.h"
#include <string.h>

/* Phase 24B-B3. What a verdict covers and what it does not. A verdict is about one numerical experiment: the codes below say which one, so that no title can claim more ("holds") than
   the experiment established. The tables are the specification (docs/REQUIREMENTS.md); the order is the order a person reads them in. */
static const char *const names[LAB_SCOPE_COUNT]={
 [LAB_SCOPE_LINEAR_STABILITY]="linear_stability",[LAB_SCOPE_PERFECT_GEOMETRY]="perfect_geometry",[LAB_SCOPE_ELASTIC_MATERIAL]="elastic_material",[LAB_SCOPE_LINEAR_STATIC]="linear_static",
 [LAB_SCOPE_NOMINAL_NORMAL_STRESS]="nominal_normal_stress",[LAB_SCOPE_RAW_VON_MISES]="raw_von_mises",[LAB_SCOPE_MEAN_DISPLACEMENT_IN_REGION]="mean_displacement_in_region",
 [LAB_SCOPE_FREE_VIBRATION]="free_vibration",[LAB_SCOPE_THERMAL_FIELD]="thermal_field",[LAB_SCOPE_MASS_OF_DEFINITION]="mass_of_definition",[LAB_SCOPE_DISCRETIZATION_BOUNDED]="discretization_bounded",
 [LAB_SCOPE_LISTED_LOAD_CASES]="listed_load_cases",[LAB_SCOPE_IDEALIZATION]="idealization",
 [LAB_SCOPE_NOT_YIELD]="not_yield",[LAB_SCOPE_NOT_IMPERFECTIONS]="not_imperfections",[LAB_SCOPE_NOT_COLLAPSE]="not_collapse",[LAB_SCOPE_NOT_FATIGUE]="not_fatigue",
 [LAB_SCOPE_NOT_LOCAL_CONCENTRATIONS]="not_local_concentrations",[LAB_SCOPE_NOT_LOAD_INTRODUCTION]="not_load_introduction",[LAB_SCOPE_NOT_OTHER_LOAD_CASES]="not_other_load_cases",
 [LAB_SCOPE_NOT_SHEAR_COMBINATION]="not_shear_combination",[LAB_SCOPE_NOT_CODE_COMPLIANCE]="not_code_compliance",[LAB_SCOPE_NOT_PRELOAD]="not_preload",[LAB_SCOPE_NOT_MODEL_FORM]="not_model_form",
 [LAB_SCOPE_NOT_DYNAMIC_LOADS]="not_dynamic_loads",[LAB_SCOPE_NOT_MATERIAL_VARIATION]="not_material_variation",[LAB_SCOPE_NOT_DISCRETIZATION_ERROR]="not_discretization_error",
 [LAB_SCOPE_ELASTOPLASTIC_J2]="elastoplastic_j2",[LAB_SCOPE_LARGE_ROTATIONS]="large_rotations",[LAB_SCOPE_COLLAPSE_LOWER_BOUND]="collapse_lower_bound",
 [LAB_SCOPE_NOT_FRACTURE]="not_fracture",[LAB_SCOPE_NOT_LOCAL_INSTABILITY]="not_local_instability",
};
static const char *const texts[LAB_SCOPE_COUNT]={
 [LAB_SCOPE_LINEAR_STABILITY]="linear (eigenvalue) instability",[LAB_SCOPE_PERFECT_GEOMETRY]="perfect geometry",[LAB_SCOPE_ELASTIC_MATERIAL]="elastic material",
 [LAB_SCOPE_LINEAR_STATIC]="linear static response, small displacements",[LAB_SCOPE_NOMINAL_NORMAL_STRESS]="nominal normal stress extrapolated to the support, shear excluded",
 [LAB_SCOPE_RAW_VON_MISES]="raw von Mises stress at the element centroids",[LAB_SCOPE_MEAN_DISPLACEMENT_IN_REGION]="mean displacement over the stated region, not a maximum",
 [LAB_SCOPE_FREE_VIBRATION]="free vibration of the unloaded structure",[LAB_SCOPE_THERMAL_FIELD]="temperature field of the thermal FEM study as defined (its boundary conditions and duration)",
 [LAB_SCOPE_MASS_OF_DEFINITION]="mass from the evaluated solids and the declared density",[LAB_SCOPE_DISCRETIZATION_BOUNDED]="discretization error bounded by a mesh refinement study",
 [LAB_SCOPE_LISTED_LOAD_CASES]="only the load cases listed in the requirement",
 [LAB_SCOPE_IDEALIZATION]="the idealization of the study (solid, beam or shell) and the rule that chose it",
 [LAB_SCOPE_NOT_YIELD]="yielding and plasticity",[LAB_SCOPE_NOT_IMPERFECTIONS]="geometric and load imperfections",[LAB_SCOPE_NOT_COLLAPSE]="post-buckling behaviour and collapse load",
 [LAB_SCOPE_NOT_FATIGUE]="fatigue",[LAB_SCOPE_NOT_LOCAL_CONCENTRATIONS]="local stress concentrations (notches, welds, fillets not modelled)",
 [LAB_SCOPE_NOT_LOAD_INTRODUCTION]="the zone where the load is introduced and the supports",[LAB_SCOPE_NOT_OTHER_LOAD_CASES]="load cases that are not listed",
 [LAB_SCOPE_NOT_SHEAR_COMBINATION]="combination with the nominal shear stress",[LAB_SCOPE_NOT_CODE_COMPLIANCE]="compliance with a design code: the yield stress and the safety factor are declared by the user",
 [LAB_SCOPE_NOT_PRELOAD]="stress stiffening and preload",[LAB_SCOPE_NOT_MODEL_FORM]="model-form difference of the beam or shell idealization against the solid",
 [LAB_SCOPE_NOT_DYNAMIC_LOADS]="dynamic and impact loads",[LAB_SCOPE_NOT_MATERIAL_VARIATION]="variation of the material properties",
 [LAB_SCOPE_NOT_DISCRETIZATION_ERROR]="the numerical (discretization) error: no refinement study bounds it",
 [LAB_SCOPE_ELASTOPLASTIC_J2]="elastoplastic J2 material with isotropic hardening, within the declared plastic strain limit of the material; transverse shear and drilling kept elastic",
 [LAB_SCOPE_LARGE_ROTATIONS]="large rotations with small strains (geometric nonlinearity, corotational shell)",
 [LAB_SCOPE_COLLAPSE_LOWER_BOUND]="a lower bound for the discretized model: the path stayed stable and within the allowable plastic strain up to this load factor at every refinement level (no error band)",
 [LAB_SCOPE_NOT_FRACTURE]="fracture and damage, kinematic hardening (Bauschinger effect) and cyclic plasticity",
 [LAB_SCOPE_NOT_LOCAL_INSTABILITY]="local instabilities smaller than the mesh resolution",
};
const char *lab_scope_name(LabScopeCode code){return (unsigned)code<LAB_SCOPE_COUNT&&names[code]?names[code]:"unknown";}
const char *lab_scope_text(LabScopeCode code){return (unsigned)code<LAB_SCOPE_COUNT&&texts[code]?texts[code]:"unknown";}
const char *lab_scope_item_text(const LabScope *scope,bool verified,unsigned index){
 if(!scope||index>=(verified?scope->verified_count:scope->not_verified_count))return "";
 LabScopeCode code=verified?scope->verified[index]:scope->not_verified[index];
 if(code==LAB_SCOPE_IDEALIZATION&&scope->idealization.present)return scope->idealization.text;
 return lab_scope_text(code);
}
static void say(LabScope *s,LabScopeCode code,bool verified){
 unsigned *count=verified?&s->verified_count:&s->not_verified_count;LabScopeCode *list=verified?s->verified:s->not_verified;
 if(*count<LAB_SCOPE_ITEMS)list[(*count)++]=code;
}
void lab_requirement_scope(const LabProject *p,const LabRequirement *r,LabId study,bool bounded,bool lower_bound,LabScope *out){
 memset(out,0,sizeof *out);
 const LabStructuralStudy *s=r->quantity==LAB_REQ_TEMPERATURE_MAX||r->quantity==LAB_REQ_MASS?NULL:lab_structural_study(p,study);
 switch(r->quantity){
 case LAB_REQ_STRESS:
  say(out,LAB_SCOPE_LINEAR_STATIC,true);say(out,LAB_SCOPE_ELASTIC_MATERIAL,true);
  say(out,r->qualifier==LAB_REQ_STRESS_NOMINAL?LAB_SCOPE_NOMINAL_NORMAL_STRESS:LAB_SCOPE_RAW_VON_MISES,true);
  if(r->qualifier==LAB_REQ_STRESS_NOMINAL)say(out,LAB_SCOPE_NOT_SHEAR_COMBINATION,false);
  say(out,LAB_SCOPE_NOT_LOCAL_CONCENTRATIONS,false);say(out,LAB_SCOPE_NOT_LOAD_INTRODUCTION,false);say(out,LAB_SCOPE_NOT_FATIGUE,false);
  if(r->limit_source==LAB_REQ_LIMIT_MATERIAL)say(out,LAB_SCOPE_NOT_CODE_COMPLIANCE,false);
  break;
 case LAB_REQ_DISPLACEMENT:
  say(out,LAB_SCOPE_LINEAR_STATIC,true);say(out,LAB_SCOPE_ELASTIC_MATERIAL,true);
  if(r->qualifier!=LAB_REQ_DISPLACEMENT_MAGNITUDE)say(out,LAB_SCOPE_MEAN_DISPLACEMENT_IN_REGION,true);
  say(out,LAB_SCOPE_NOT_YIELD,false);say(out,LAB_SCOPE_NOT_DYNAMIC_LOADS,false);
  break;
 case LAB_REQ_BUCKLING_FACTOR:
  say(out,LAB_SCOPE_LINEAR_STABILITY,true);say(out,LAB_SCOPE_PERFECT_GEOMETRY,true);say(out,LAB_SCOPE_ELASTIC_MATERIAL,true);
  say(out,LAB_SCOPE_NOT_YIELD,false);say(out,LAB_SCOPE_NOT_IMPERFECTIONS,false);say(out,LAB_SCOPE_NOT_COLLAPSE,false);say(out,LAB_SCOPE_NOT_FATIGUE,false);say(out,LAB_SCOPE_NOT_LOAD_INTRODUCTION,false);
  break;
 case LAB_REQ_FREQUENCY:
  say(out,LAB_SCOPE_FREE_VIBRATION,true);say(out,LAB_SCOPE_ELASTIC_MATERIAL,true);
  say(out,LAB_SCOPE_NOT_PRELOAD,false);say(out,LAB_SCOPE_NOT_DYNAMIC_LOADS,false);
  break;
 case LAB_REQ_TEMPERATURE_MAX:
  say(out,LAB_SCOPE_THERMAL_FIELD,true);say(out,LAB_SCOPE_NOT_MATERIAL_VARIATION,false);
  break;
 case LAB_REQ_COLLAPSE_FACTOR:   /* Phase 25A: what the path of a layered J2 shell with large rotations established, and what it did not */
  say(out,LAB_SCOPE_ELASTOPLASTIC_J2,true);say(out,LAB_SCOPE_LARGE_ROTATIONS,true);say(out,LAB_SCOPE_PERFECT_GEOMETRY,true);
  if(lower_bound)say(out,LAB_SCOPE_COLLAPSE_LOWER_BOUND,true);
  say(out,LAB_SCOPE_NOT_IMPERFECTIONS,false);say(out,LAB_SCOPE_NOT_FRACTURE,false);say(out,LAB_SCOPE_NOT_FATIGUE,false);say(out,LAB_SCOPE_NOT_LOCAL_INSTABILITY,false);
  break;
 case LAB_REQ_MASS:
  say(out,LAB_SCOPE_MASS_OF_DEFINITION,true);
  return;   /* a mass is not about load cases or a mesh */
 default:break;
 }
 if(s&&s->idealization)say(out,LAB_SCOPE_NOT_MODEL_FORM,false);
 say(out,bounded?LAB_SCOPE_DISCRETIZATION_BOUNDED:LAB_SCOPE_NOT_DISCRETIZATION_ERROR,bounded);
 say(out,LAB_SCOPE_LISTED_LOAD_CASES,true);say(out,LAB_SCOPE_NOT_OTHER_LOAD_CASES,false);
 if(s){say(out,LAB_SCOPE_IDEALIZATION,true);(void)lab_idealization_report(p,NULL,study,&out->idealization);}   /* the records of the study say what is used and why; no geometry is evaluated for a verdict */
}
