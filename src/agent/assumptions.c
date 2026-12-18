#include "agent_internal.h"
#include "lab/idealization.h"
#include "lab/format.h"
#include "internal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Phase 24D-D. Engineering API v2: the idealization of a study and what a study assumes.
     structural.idealization.assess {part, question}   what the rule of the core says about a Part for a kind of question (static / modal / nonlinear / buckling): the idealization, the rule, the numbers
     structural.study.assumptions {id}                  the rows a person reads before trusting a verdict: material, supports, loads, idealization (with the rule that chose it and a warning when it is
                                                       outside its range), mesh and solver. Generated from the records of the study; no solve, no result
   and structural.study.set answers with the idealization it now has and its warning, if any. */
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
static bool id_arg(const LabJson *j,unsigned a,const char *key,LabId *out){return lab_json_id(j,lab_json_get(j,a,key),out);}
static void report_json(LabJsonWriter *w,const LabIdealizationReport *d){
 lab_json_write(w,"{\"kind\":");lab_json_quote(w,lab_idealization_kind_name(d->kind));lab_json_write(w,",\"rule\":");lab_json_quote(w,lab_idealization_rule_name(d->rule));
 lab_json_write(w,",\"in_range\":%s,\"advisory\":%s,\"text\":",d->in_range?"true":"false",d->advisory?"true":"false");lab_json_quote(w,d->text);lab_json_write(w,",\"warning\":");lab_json_quote(w,d->warning);
 if(d->measured)lab_json_write(w,",\"member\":{\"length\":%.17g,\"cross_section\":%.17g,\"ratio\":%.17g,\"slender_above\":%g}",d->length,d->cross,d->ratio,LAB_IDEAL_SLENDER_RATIO);
 lab_json_write(w,"}");
}
/* the answer of structural.study.set: the idealization it has now, with the warning of a choice outside its range */
void lab_agent_study_idealization(LabJsonWriter *w,const LabProject *p,LabId study){
 LabCadCache *cad=lab_cad_cache_create();LabIdealizationReport d;
 if(lab_idealization_report(p,cad,study,&d).code){lab_json_write(w,"{}");lab_cad_cache_destroy(cad);return;}
 lab_json_write(w,"{\"idealization\":");report_json(w,&d);lab_json_write(w,"}");lab_cad_cache_destroy(cad);
}
static void row(LabJsonWriter *w,bool *first,const char *key,const char *title,const char *text,const char *warning){
 lab_json_write(w,"%s{\"key\":",*first?"":",");*first=false;lab_json_quote(w,key);lab_json_write(w,",\"title\":");lab_json_quote(w,title);lab_json_write(w,",\"text\":");lab_json_quote(w,text);
 lab_json_write(w,",\"warning\":");lab_json_quote(w,warning?warning:"");lab_json_write(w,"}");
}
static const char *type_name(unsigned type){static const char *n[]={"linear static","free vibration","nonlinear static path","linear buckling"};return type<4?n[type]:"unknown";}
static LabResult assess_tool(const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId part;if(!id_arg(j,a,"part",&part))return res(LAB_INVALID,0,"part ID required");
 double type=0;unsigned n=lab_json_get(j,a,"question");const char *q=n?lab_json_string(j,n):NULL;
 if(q){if(!strcmp(q,"static"))type=0;else if(!strcmp(q,"modal"))type=1;else if(!strcmp(q,"nonlinear"))type=2;else if(!strcmp(q,"buckling"))type=3;else return res(LAB_INVALID,0,"question: static, modal, nonlinear or buckling");}
 if(!lab_entity(p,part))return res(LAB_NOT_FOUND,part,"no such part");
 LabCadCache *cad=lab_cad_cache_create();if(!cad)return res(LAB_OOM,0,"cad cache");
 LabIdealizationAdvice adv;LabResult r=lab_idealization_advice(p,cad,part,(unsigned)type,&adv);lab_cad_cache_destroy(cad);if(r.code)return r;
 lab_json_write(w,"{\"part\":\"%" PRIu64 "\",\"question\":\"%s\",\"rule\":{\"slender_above\":%g,\"thin_up_to\":%g,\"text\":",part,q?q:"static",LAB_IDEAL_SLENDER_RATIO,LAB_IDEAL_THIN_RATIO);
 lab_json_quote(w,"A member more than 8 times longer than its largest cross-section dimension is a beam; a linear buckling question of a member is a beam problem; anything else is a solid. A section whose walls are up to 10 % of its smallest dimension may be a shell.");
 lab_json_write(w,"},\"suggested\":");lab_json_quote(w,lab_idealization_kind_name(adv.suggested));lab_json_write(w,",\"rule_applied\":");lab_json_quote(w,lab_idealization_rule_name(adv.rule));
 lab_json_write(w,",\"text\":");lab_json_quote(w,adv.text);
 if(adv.measured)lab_json_write(w,",\"member\":{\"length\":%.17g,\"cross_section\":%.17g,\"ratio\":%.17g}",adv.length,adv.cross,adv.ratio);
 lab_json_write(w,",\"override\":\"set `idealization` (0 solid, 1 beam, 2 shell) of the study with structural.study.set: the change is recorded as the person's own choice (idealization_rule 1) and the answer carries the warning of a choice outside its range\"}");
 return res(LAB_OK,part,"idealization assessed");
}
/* Centroidal second moments in the extrusion sketch, including inner loops.
   qxx integrates x². Centre the sketch first to avoid subtracting two large
   moments, then rotate a quarter turn to integrate y² by the same rule. */
static void profile_json(LabJsonWriter *w,const LabCadCache *cad,LabId part){
 LabMeasurements m;
 if(lab_cad_measure(cad,part,&m).code||m.bodies!=1)return;
 for(size_t i=0;i<lab_cad_cache_count(cad);i++){
  const LabEvaluatedFeature *f=lab_cad_cache_at(cad,i);
  if(!f->terminal||f->part!=part||!f->body_count)continue;
  const LabBody *body=&f->bodies[0];const LabProfile *p=body->profile;
  if(body->type!=LAB_FEATURE_EXTRUDE||!p||!(p->area>0))return;
  double x=p->mx/p->area,y=p->my/p->area;
  LabProfile centred={0},rotated={0};
  if(lab_profile_transform(p,1,0,false,-x,-y,&centred).code)return;
  if(!lab_profile_transform(p,0,1,false,y,-x,&rotated).code){
   double ix=rotated.qxx,iy=centred.qxx;
   if(isfinite(ix)&&isfinite(iy)&&ix>0&&iy>0)
    lab_json_write(w,",\"extrusion_profile\":{\"axes\":\"centroidal sketch x,y (not necessarily beam axes)\","
                     "\"area_m2\":%.17g,\"Ixx_m4\":%.17g,\"Iyy_m4\":%.17g}",p->area,ix,iy);
   lab_profile_free(&rotated);
  }
  lab_profile_free(&centred);return;
 }
}
static LabResult assumptions_tool(const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"study ID required");
 const LabStructuralStudy *s=lab_structural_study(p,id);if(!s)return res(LAB_NOT_FOUND,id,"structural study not found");
 LabCadCache *cad=lab_cad_cache_create();LabIdealizationReport d;(void)lab_idealization_report(p,cad,id,&d);
 lab_json_write(w,"{\"study\":\"%" PRIu64 "\",\"name\":",id);lab_json_quote(w,s->name);lab_json_write(w,",\"type\":");lab_json_quote(w,type_name(s->type));lab_json_write(w,",\"rows\":[");bool first=true;char text[512];
 /* material */
 text[0]=0;size_t n=0;
 for(size_t i=0;i<lab_structural_region_count(p)&&n<300;i++){const LabStructuralRegion *r=lab_structural_region_at(p,i);if(r->study!=id)continue;
  const LabEntity *part=lab_entity(p,r->part);const LabStructuralMaterial *m=lab_structural_material(p,r->material);const LabMaterial *b=m?lab_material(p,m->material):NULL;
  LabFormatted e={0};if(m)lab_format_value(LAB_FQ_STRESS,m->young,-1,&e);
  n+=(size_t)snprintf(text+n,sizeof text-n,"%s%s: %s, Young's modulus %s, Poisson %.3g, density %.5g kg/m3 (%s)",n?"; ":"",part?part->name:"part",b?b->name:"material",e.text,m?m->poisson:0.0,b?b->density:0.0,m&&m->provenance[0]?m->provenance:"no provenance declared");}
 row(w,&first,"material","Material",n?text:"No region: the study has no part yet",n?NULL:"The study has no region.");
 /* supports */
 unsigned supports=0;for(size_t i=0;i<lab_structural_bc_count(p);i++)supports+=lab_structural_bc_at(p,i)->study==id;
 snprintf(text,sizeof text,"%u support%s (a fixed or restrained region of a part; translations%s)",supports,supports==1?"":"s",s->idealization?" and rotations restrained as stated":"");
 row(w,&first,"supports","Supports",text,supports?NULL:"The study has no support: a static solve is singular.");
 /* loads */
 unsigned loads=0;double total[3]={0};for(size_t i=0;i<lab_structural_load_count(p);i++){const LabStructuralLoad *l=lab_structural_load_at(p,i);if(l->study!=id)continue;loads++;if(l->type==0||l->type==6){total[0]+=l->x;total[1]+=l->y;total[2]+=l->z;}}
 {LabFormatted f={0};lab_format_value(LAB_FQ_FORCE,sqrt(total[0]*total[0]+total[1]*total[1]+total[2]*total[2]),-1,&f);
  snprintf(text,sizeof text,"%u load%s; the force applied adds up to %s%s",loads,loads==1?"":"s",f.text,s->type==3?" (the reference load that the buckling factor multiplies)":"");}
 row(w,&first,"loads","Loads",text,(loads||s->type==1)?NULL:"The study has no load.");
 /* idealization */
 row(w,&first,"idealization","Idealization",d.text,d.warning);
 /* mesh and solver */
 {LabFormatted size={0};lab_format_value(LAB_FQ_LENGTH,s->size,-1,&size);
  snprintf(text,sizeof text,"element size %s, refinement %u, element order %s, solver tolerance %.3g; the numerical error is bounded only by a convergence study (verification study) of this study",size.text,s->refinement,s->element_order==2?"quadratic":s->element_order==1?"linear":"default",s->tolerance);}
 row(w,&first,"mesh","Mesh and solver",text,NULL);
 /* convergence evidence */
 unsigned ladders=0;for(size_t i=0;i<lab_verification_study_count(p);i++)ladders+=lab_verification_study_at(p,i)->target==id;
 snprintf(text,sizeof text,"%u convergence stud%s linked to this study",ladders,ladders==1?"y":"ies");
 row(w,&first,"evidence","Convergence evidence",text,ladders?NULL:"Without a convergence study no verdict is possible: one solve never bounds its own error.");
 lab_json_write(w,"],\"idealization\":");report_json(w,&d);
 if(cad&&s->idealization==LAB_IDEAL_BEAM){
  LabId part=0;unsigned regions=0;
  for(size_t i=0;i<lab_structural_region_count(p);i++){
   const LabStructuralRegion *r=lab_structural_region_at(p,i);
   if(r->study==id){part=r->part;regions++;}
  }
  if(regions==1)profile_json(w,cad,part);
 }
 lab_cad_cache_destroy(cad);lab_json_write(w,"}");
 return res(LAB_OK,id,"study assumptions");
}
LabResult lab_agent_assumptions(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 (void)h;(void)s;
 if(!strcmp(name,"structural.idealization.assess"))return assess_tool(p,j,a,w);
 if(!strcmp(name,"structural.study.assumptions"))return assumptions_tool(p,j,a,w);
 return res(LAB_NOT_FOUND,0,"unknown tool");
}
