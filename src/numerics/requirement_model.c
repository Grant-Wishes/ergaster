#include "lab/requirement.h"
#include "lab/nonlinear.h"
#include "lab/cad.h"
#include "lab/utf8.h"
#include "internal.h"
#include "text.h"
#include "requirement_internal.h"
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Phase 24B-A. The requirement record: accessors, the units of a limit, validation (invariants only: what must hold of any stored project) and the Command Core mutation (which also checks
   the semantics against the other records - the studies, the evidence, the material - because a command is the moment somebody can still be told). A requirement whose study or evidence is
   deleted later is not an invalid project: it evaluates to NOT_EVALUATED with the reason, the convention of `verification.target`. Specification: docs/REQUIREMENTS.md. */
size_t lab_requirement_count(const LabProject *p){return p?p->requirements_count:0;}
const LabRequirement *lab_requirement_at(const LabProject *p,size_t i){return p&&i<p->requirements_count?p->requirements+i:NULL;}
const LabRequirement *lab_requirement(const LabProject *p,LabId id){const LabIndexEntry *e=lab_index(p,id);return e&&e->kind==LAB_ID_REQUIREMENT?p->requirements+e->index:NULL;}
static const char *const quantity_names[LAB_REQ_QUANTITIES]={"stress","displacement","buckling_factor","frequency","temperature_max","mass","collapse_factor"};
const char *lab_requirement_quantity_name(unsigned q){return q<LAB_REQ_QUANTITIES?quantity_names[q]:"unknown";}
LabFormatKind lab_requirement_format_kind(unsigned q){
 static const LabFormatKind kinds[LAB_REQ_QUANTITIES]={LAB_FQ_STRESS,LAB_FQ_DISPLACEMENT,LAB_FQ_FACTOR,LAB_FQ_FREQUENCY,LAB_FQ_TEMPERATURE,LAB_FQ_MASS,LAB_FQ_FACTOR};
 return q<LAB_REQ_QUANTITIES?kinds[q]:LAB_FQ_FACTOR;
}

/* ---- the units of a limit: each quantity has a family; a unit of another family is refused ---- */
typedef struct {const char *symbol;double scale,offset;} Unit;   /* SI = number * scale + offset */
static const Unit stress_units[]={{"Pa",1,0},{"kPa",1e3,0},{"MPa",1e6,0},{"GPa",1e9,0},{"psi",6894.757293168361,0},{"ksi",6894757.293168361,0}};
static const Unit length_units[]={{"m",1,0},{"mm",1e-3,0},{"cm",1e-2,0},{"um",1e-6,0},{"in",0.0254,0},{"ft",0.3048,0}};
static const Unit factor_units[]={{"",1,0}};
static const Unit frequency_units[]={{"Hz",1,0},{"kHz",1e3,0},{"MHz",1e6,0},{"rpm",1.0/60,0}};
static const Unit temperature_units[]={{"K",1,0},{"C",1,273.15}};
static const Unit mass_units[]={{"kg",1,0},{"g",1e-3,0},{"mg",1e-6,0},{"t",1e3,0},{"lb",0.45359237,0}};
typedef struct {const Unit *units;unsigned count;} Family;
#define FAMILY(a) {a,(unsigned)(sizeof a/sizeof *a)}
static const Family families[LAB_REQ_QUANTITIES]={FAMILY(stress_units),FAMILY(length_units),FAMILY(factor_units),FAMILY(frequency_units),FAMILY(temperature_units),FAMILY(mass_units),FAMILY(factor_units)};
static const Unit *find_unit(unsigned quantity,const char *symbol){
 if(quantity>=LAB_REQ_QUANTITIES)return NULL;
 if(!strcmp(symbol,"\xC2\xB5m"))symbol="um";
 if(!strcmp(symbol,"degC")||!strcmp(symbol,"\xC2\xB0""C"))symbol="C";
 if((quantity==LAB_REQ_BUCKLING_FACTOR||quantity==LAB_REQ_COLLAPSE_FACTOR)&&(!strcmp(symbol,"x")||!strcmp(symbol,"1")))symbol="";
 for(unsigned i=0;i<families[quantity].count;i++)if(!strcmp(families[quantity].units[i].symbol,symbol))return families[quantity].units+i;
 return NULL;
}
static void fits(unsigned quantity,char *out,size_t capacity){
 out[0]=0;size_t n=0;
 for(unsigned i=0;i<families[quantity].count;i++){const char *s=families[quantity].units[i].symbol;n+=(size_t)snprintf(out+n,n<capacity?capacity-n:0,"%s%s",i?", ":"",*s?s:"(none)");}
}
LabResult lab_requirement_parse_limit(unsigned quantity,const char *text,double *si,char unit[16]){
 if(!text||!si||!unit||quantity>=LAB_REQ_QUANTITIES)return lab_result(LAB_INVALID,0,"invalid limit arguments");
 const char *c=text;while(isspace((unsigned char)*c))c++;
 char number[48];size_t n=0;while(*c&&strchr("0123456789.+-eE",*c)&&n<sizeof number-1)number[n++]=*c++;
 number[n]=0;double value;
 if(!lab_parse_double(number,&value)){return lab_result(LAB_INVALID,0,"limit must start with a decimal number");}
 while(isspace((unsigned char)*c))c++;
 char symbol[24];n=0;while(*c&&!isspace((unsigned char)*c)&&n<sizeof symbol-1)symbol[n++]=*c++;symbol[n]=0;
 while(isspace((unsigned char)*c))c++;
 if(*c)return lab_result(LAB_INVALID,0,"limit must be one number and one unit");
 const Unit *u=find_unit(quantity,symbol);
 if(!u){
  char list[128],message[192];fits(quantity,list,sizeof list);
  if(*symbol)snprintf(message,sizeof message,"unit \"%s\" does not fit %s; use %s",symbol,lab_requirement_quantity_name(quantity),list);
  else snprintf(message,sizeof message,"a limit on %s needs a unit; use %s",lab_requirement_quantity_name(quantity),list);
  return lab_result(LAB_INVALID,0,message);
 }
 *si=value*u->scale+u->offset;
 if(!isfinite(*si))return lab_result(LAB_INVALID,0,"limit is not finite");
 snprintf(unit,16,"%s",u->symbol);return lab_result(LAB_OK,0,"limit parsed");
}

LabResult lab_requirement_limit(const LabProject *p,const LabRequirement *r,double *limit){
 if(!p||!r||!limit)return lab_result(LAB_INVALID,0,"invalid limit request");
 if(r->limit_source==LAB_REQ_LIMIT_VALUE){*limit=r->limit;return lab_result(LAB_OK,r->id,"stated limit");}
 if(!lab_structural_material(p,r->limit_material))return lab_result(LAB_REFERENCE_MISSING,r->limit_material,"the material of the limit no longer exists");
 for(size_t i=0;i<lab_structural_plastic_count(p);i++){
  const LabStructuralPlastic *plastic=lab_structural_plastic_at(p,i);
  if(plastic->material==r->limit_material){*limit=plastic->yield/r->safety_factor;return lab_result(LAB_OK,r->id,"yield stress over the safety factor");}
 }
 return lab_result(LAB_REFERENCE_MISSING,r->limit_material,"the material has no yield stress record (structural.plastic): there is no default");
}

/* ---- what a case must look like ---- */
bool lab_requirement_study_fits(const LabProject *p,const LabRequirement *r,LabId study,char *why,size_t capacity){
 if(r->target){
  const LabThermalFemStudy *heat=r->quantity==LAB_REQ_TEMPERATURE_MAX?lab_thermal_fem_study(p,study):NULL;
  LabId mesh=heat?heat->mesh_study:study;
  bool found=false;
  for(size_t i=0;i<lab_structural_region_count(p);i++){
   const LabStructuralRegion *region=lab_structural_region_at(p,i);
   if(region->study==mesh&&(region->part==r->target||region->id==r->target)){found=true;break;}
  }
  if(!found){snprintf(why,capacity,"target %" PRIu64 " is outside study %" PRIu64,r->target,study);return false;}
 }
 if(r->quantity==LAB_REQ_TEMPERATURE_MAX){if(lab_thermal_fem_study(p,study))return true;snprintf(why,capacity,"study %" PRIu64 " is not a thermal FEM study",study);return false;}
 const LabStructuralStudy *s=lab_structural_study(p,study);
 if(!s){snprintf(why,capacity,"study %" PRIu64 " is not a structural study",study);return false;}
 if(r->quantity==LAB_REQ_COLLAPSE_FACTOR){
  /* a collapse factor is read from an elastoplastic shell path with the arc length: a nonlinear shell study whose material has a plastic record */
  bool arc=false;
  for(size_t i=0;i<lab_structural_nonlinear_count(p);i++){const LabStructuralNonlinear *n=lab_structural_nonlinear_at(p,i);if(n->study==study)arc=n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH;}
  bool plastic=false;for(size_t i=0;i<lab_structural_region_count(p);i++){const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study!=study)continue;for(size_t k=0;k<lab_structural_plastic_count(p);k++)plastic|=lab_structural_plastic_at(p,k)->material==region->material;}
  if(s->type!=2||s->idealization!=2||!arc||!plastic){snprintf(why,capacity,"a collapse factor needs a nonlinear SHELL study with arc-length control whose material has a plastic record (structural.plastic); study %" PRIu64 " is not one",study);return false;}
  return true;
 }
 unsigned want=r->quantity==LAB_REQ_BUCKLING_FACTOR?3:r->quantity==LAB_REQ_FREQUENCY?1:0;   /* structural study type: 0 static, 1 modal, 3 linear buckling */
 if(s->type!=want){snprintf(why,capacity,"a %s requirement needs a %s study, study %" PRIu64 " has type %u",lab_requirement_quantity_name(r->quantity),want==3?"linear buckling":want==1?"modal":"static",study,s->type);return false;}
 return true;
}
static bool same_box(const LabVerificationDefinition *v,const LabRequirement *r){
 const double a[6]={v->x0,v->y0,v->z0,v->x1,v->y1,v->z1},b[6]={r->x0,r->y0,r->z0,r->x1,r->y1,r->z1};
 for(unsigned i=0;i<6;i++)if(fabs(a[i]-b[i])>1e-9)return false;
 return true;
}
LabResult lab_requirement_check_evidence(const LabProject *p,const LabRequirement *r,unsigned i){
 if(!p||!r||i>=r->count)return lab_result(LAB_INVALID,0,"invalid evidence check");
 LabId study=r->study[i];if(!r->evidence[i])return lab_result(LAB_OK,r->id,"no evidence linked");
 const LabVerificationDefinition *v=lab_verification_study(p,r->evidence[i]);
 if(!v)return lab_result(LAB_REFERENCE_MISSING,r->evidence[i],"the verification study does not exist");
 char why[200];
#define REFUSE(...) do{snprintf(why,sizeof why,__VA_ARGS__);return lab_result(LAB_INVALID,v->id,why);}while(0)
 if(v->target!=study)REFUSE("verification study %" PRIu64 " refines study %" PRIu64 ", not study %" PRIu64,v->id,v->target,study);
 if(v->kind!=0)REFUSE("verification study %" PRIu64 " does not refine the mesh: its band would not be a discretization error",v->id);
 if(r->quantity==LAB_REQ_TEMPERATURE_MAX){if(v->domain!=1||v->metric!=0)REFUSE("a temperature needs a thermal FEM verification of the maximum temperature (domain 1, metric 0)");return lab_result(LAB_OK,r->id,"compatible");}
 if(v->domain!=0)REFUSE("verification study %" PRIu64 " is not a structural one",v->id);
 switch(r->quantity){
 case LAB_REQ_STRESS:
  if(r->qualifier==LAB_REQ_STRESS_LINEARIZED)REFUSE("a linearized stress has no verification study in the core (it needs the local zone pipeline)");
  if(r->qualifier==LAB_REQ_STRESS_NOMINAL&&!(v->metric==10&&v->statistic==3&&v->axis==r->axis))REFUSE("a nominal stress along axis %u needs metric 10, statistic 3 (nominal support stress), axis %u",r->axis,r->axis);
  if(r->qualifier==LAB_REQ_STRESS_VON_MISES_PEAK&&!(v->metric==1||(v->metric==10&&v->axis==3&&v->statistic==0)))REFUSE("a von Mises peak needs metric 1 (global raw peak) or metric 10 with axis 3 and statistic 0 (regional maximum)");
  break;
 case LAB_REQ_DISPLACEMENT:
  if(r->qualifier==LAB_REQ_DISPLACEMENT_MAGNITUDE&&v->metric!=0)REFUSE("a displacement modulus needs metric 0 (maximum displacement)");
  if(r->qualifier!=LAB_REQ_DISPLACEMENT_MAGNITUDE&&!(v->metric==9&&v->axis==r->qualifier-LAB_REQ_DISPLACEMENT_X))REFUSE("a displacement component needs metric 9 (mean in the region) along the same axis");
  break;
 case LAB_REQ_BUCKLING_FACTOR:if(v->metric!=6)REFUSE("a buckling factor needs metric 6 (lowest positive buckling factor)");break;
 case LAB_REQ_FREQUENCY:if(v->metric!=2)REFUSE("a frequency needs metric 2 (natural frequency)");break;
 case LAB_REQ_COLLAPSE_FACTOR:if(v->metric!=12)REFUSE("a collapse factor needs metric 12 (collapse load factor of an elastoplastic shell path)");break;
 default:REFUSE("this quantity has no verification study");
 }
 if(r->region&&(v->metric==9||v->metric==10)&&!same_box(v,r))REFUSE("the region of the requirement differs from the region of verification study %" PRIu64 " (the band must belong to the quantity judged)",v->id);
#undef REFUSE
 return lab_result(LAB_OK,r->id,"compatible");
}

/* ---- invariants of a stored requirement ---- */
static bool finite_box(const LabRequirement *r){
 const double v[6]={r->x0,r->y0,r->z0,r->x1,r->y1,r->z1};
 for(unsigned i=0;i<6;i++)if(!isfinite(v[i])||fabs(v[i])>1e9)return false;
 return r->x0<r->x1&&r->y0<r->y1&&r->z0<r->z1;
}
LabResult lab_variant_validate(const LabProject *p);
LabResult lab_requirement_validate(const LabProject *p){
 if(p->requirements_count>LAB_REQUIREMENT_LIMIT)return lab_result(LAB_INVALID,0,"requirement limit 64");
 for(size_t i=0;i<p->requirements_count;i++){
  const LabRequirement *r=p->requirements+i;bool bad=false;
  bad|=r->version!=LAB_REQUIREMENT_VERSION||r->quantity>=LAB_REQ_QUANTITIES||r->sense>LAB_REQ_AT_LEAST||r->limit_source>LAB_REQ_LIMIT_MATERIAL||!lab_name_valid(r->name);
  bad|=(r->quantity==LAB_REQ_STRESS?r->qualifier>LAB_REQ_STRESS_VON_MISES_PEAK:r->quantity==LAB_REQ_DISPLACEMENT?r->qualifier>LAB_REQ_DISPLACEMENT_Z:r->qualifier!=0);
  bad|=r->axis>2||(r->quantity!=LAB_REQ_STRESS&&r->axis!=0)||r->region>1||(r->region?!finite_box(r):(r->x0!=0||r->y0!=0||r->z0!=0||r->x1!=0||r->y1!=0||r->z1!=0));
  if(r->limit_source==LAB_REQ_LIMIT_VALUE)bad|=!isfinite(r->limit)||!(r->limit>0)||r->limit>1e30||r->limit_material||r->limit_property||r->safety_factor!=0;
  else bad|=r->quantity!=LAB_REQ_STRESS||!r->limit_material||r->limit_property!=LAB_REQ_PROPERTY_YIELD||!isfinite(r->safety_factor)||r->safety_factor<1||r->safety_factor>1000||r->limit!=0;
  bad|=r->quantity==LAB_REQ_COLLAPSE_FACTOR&&(r->sense!=LAB_REQ_AT_LEAST||r->limit_source!=LAB_REQ_LIMIT_VALUE);   /* a capacity: the load factor must be at least the limit, and the limit is a number */
  bad|=r->count>LAB_REQUIREMENT_CASES||(r->quantity==LAB_REQ_MASS?(r->count!=0||!r->target):r->count==0);
  for(unsigned k=0;k<LAB_REQUIREMENT_CASES&&!bad;k++){
   if(k>=r->count){bad|=r->study[k]||r->evidence[k];continue;}
   bad|=!r->study[k]||(r->study[k]==r->evidence[k]);
   for(unsigned j=0;j<k;j++)bad|=r->study[j]==r->study[k];
  }
  bad|=memchr(r->unit,0,sizeof r->unit)==NULL||(r->unit[0]&&!find_unit(r->quantity,r->unit));
  if(bad)return lab_result(LAB_INVALID,r->id,"invalid requirement record");
 }
 return lab_variant_validate(p);
}

/* ---- the command: a requirement is checked against the rest of the project when it is set ---- */
static LabResult semantic(const LabProject *p,const LabRequirement *r){
 char why[200];
 if(r->target&&!lab_entity(p,r->target)){const LabIndexEntry *e=lab_index(p,r->target);if(!e||e->kind!=LAB_ID_SREGION)return lab_result(LAB_REFERENCE_MISSING,r->target,"the target is neither a Part nor a structural region");}
 if(r->quantity==LAB_REQ_MASS){const LabEntity *part=lab_entity(p,r->target);if(!part||part->type!=LAB_PART)return lab_result(LAB_INVALID,r->target,"a mass requirement needs the Part it limits as its target");}
 if(r->limit_source==LAB_REQ_LIMIT_MATERIAL){double limit;LabResult l=lab_requirement_limit(p,r,&limit);if(l.code)return l;}
 if(r->quantity==LAB_REQ_STRESS&&r->qualifier==LAB_REQ_STRESS_NOMINAL&&!r->region&&r->count>0){
  for(unsigned i=0;i<r->count;i++)if(!r->evidence[i])return lab_result(LAB_INVALID,r->id,"a nominal stress is read in a region: give the region, or link the verification study that carries it");
 }
 if(r->quantity==LAB_REQ_DISPLACEMENT&&r->qualifier!=LAB_REQ_DISPLACEMENT_MAGNITUDE)
  for(unsigned i=0;i<r->count;i++)if(!r->evidence[i]&&!r->region)return lab_result(LAB_INVALID,r->id,"a displacement component is the mean over a region: give the region, or link the verification study");
 for(unsigned i=0;i<r->count;i++){
  if(!lab_requirement_study_fits(p,r,r->study[i],why,sizeof why))return lab_result(LAB_INVALID,r->study[i],why);
  LabResult e=lab_requirement_check_evidence(p,r,i);if(e.code)return e;
 }
 if(r->unit[0]&&!find_unit(r->quantity,r->unit)){char list[128],message[192];fits(r->quantity,list,sizeof list);snprintf(message,sizeof message,"unit \"%s\" does not fit %s; use %s",r->unit,lab_requirement_quantity_name(r->quantity),list);return lab_result(LAB_INVALID,r->id,message);}
 return lab_result(LAB_OK,r->id,"requirement consistent with the project");
}
LabResult lab_variant_mutate(LabProject *p,const LabCommand *c);
LabResult lab_requirement_mutate(LabProject *p,const LabCommand *c){
 if(c->kind>=LAB_SET_VARIANT)return lab_variant_mutate(p,c);
 for(size_t i=0;i<p->requirements_count;i++)if(p->requirements[i].id==c->id){
  if(c->kind==LAB_DELETE_REQUIREMENT){memmove(p->requirements+i,p->requirements+i+1,(p->requirements_count-i-1)*sizeof *p->requirements);p->requirements_count--;return lab_result(LAB_OK,c->id,"requirement deleted");}
  LabRequirement r=c->requirement;r.id=c->id;LabResult s=semantic(p,&r);if(s.code)return s;
  p->requirements[i]=r;return lab_result(LAB_OK,c->id,"requirement edited");
 }
 if(c->id||c->kind!=LAB_SET_REQUIREMENT)return lab_result(LAB_NOT_FOUND,c->id,"requirement missing");
 if(p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
 if(p->requirements_count>=LAB_REQUIREMENT_LIMIT)return lab_result(LAB_CONFLICT,0,"requirement limit 64");
 LabRequirement r=c->requirement;r.id=0;LabResult s=semantic(p,&r);if(s.code)return s;
 r.id=p->next_id++;LabResult a=lab_append_requirements(p,&r);a.id=r.id;return a;
}
