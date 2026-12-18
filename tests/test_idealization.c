/* Phase 24D-D: the idealization of a study is visible and overridable.
     1. the rule of the core: a member more than 8 times longer than its cross-section is a beam, a linear buckling question of a member is a beam problem, anything else a solid;
     2. a study reports what it uses, which rule chose it, and whether it is inside the range where it is valid (a beam for a stocky member, a shell with thick walls: a warning, with the numbers);
     3. the choice is overridable: an edit of `idealization` that does not state its rule is recorded as the person's own; the rule is a label, never an input of a result (the dependency ignores it);
     4. the scope of the verdict names the idealization and the rule (LabScope.idealization, lab_scope_item_text), a mass has none, and the title of the verdict is the same as before. */
#include "task_support.h"
#include "lab/dependency.h"
#include "lab/idealization.h"
#include "lab/structural.h"
#include "lab/verification.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL idealization %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"command %d: %s\n",(int)c.kind,r.message);exit(1);}return r.id;}
static void set_parameter(LabEditor *e,const char *name,const char *expression){
 LabParameter q=*lab_parameter(lab_project(e),support_parameter(lab_project(e),name));snprintf(q.expression,sizeof q.expression,"%s",expression);apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.id=q.id,.parameter=q});
}
static LabId study_named(const LabProject *p,const char *prefix){for(size_t i=0;i<lab_structural_study_count(p);i++)if(!strncmp(lab_structural_study_at(p,i)->name,prefix,strlen(prefix)))return lab_structural_study_at(p,i)->id;CHECK(!"study");return 0;}
static LabId part_of(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==study)return lab_structural_region_at(p,i)->part;return 0;}

static void the_rule(void){
 LabEditor *e=lab_editor_create();CHECK(!lab_load(e,"examples/nonlinear-arc-length-demo.lab").code);const LabProject *p=lab_project(e);
 LabCadCache *cad=lab_cad_cache_create();
 LabId box=part_of(p,study_named(p,"Box 139.104 g lateral tip load, linear buckling")),strip=part_of(p,study_named(p,"Strip perfect"));
 LabIdealizationAdvice a;
 /* the Box: 250 mm long, 51.4 mm across: 4.9 times */
 CHECK(!lab_idealization_advice(p,cad,box,0,&a).code);CHECK(a.measured&&fabs(a.length-0.25)<1e-6&&fabs(a.cross-0.0514)<1e-6&&fabs(a.ratio-0.25/0.0514)<1e-6);
 CHECK(a.suggested==LAB_IDEAL_SOLID&&a.rule==LAB_IDEAL_RULE_COMPACT&&strstr(a.text,"Solid")&&strstr(a.text,"4.86"));
 CHECK(!lab_idealization_advice(p,cad,box,1,&a).code&&a.suggested==LAB_IDEAL_SOLID);
 CHECK(!lab_idealization_advice(p,cad,box,3,&a).code);CHECK(a.suggested==LAB_IDEAL_BEAM&&a.rule==LAB_IDEAL_RULE_BUCKLING&&strstr(a.text,"stocky")&&strstr(a.text,"local buckling"));   /* a beam for buckling, and it says it is stocky */
 /* the strip: 1 m long, 20 mm across: 50 times */
 CHECK(!lab_idealization_advice(p,cad,strip,0,&a).code);CHECK(a.suggested==LAB_IDEAL_BEAM&&a.rule==LAB_IDEAL_RULE_SLENDER&&strstr(a.text,"50")&&strstr(a.text,"Beam"));
 CHECK(!lab_idealization_advice(p,cad,strip,3,&a).code&&a.suggested==LAB_IDEAL_BEAM&&a.rule==LAB_IDEAL_RULE_BUCKLING&&!strstr(a.text,"stocky"));
 CHECK(!lab_idealization_advice(p,cad,987654321,0,&a).code&&!a.measured&&a.suggested==LAB_IDEAL_SOLID&&a.rule==LAB_IDEAL_RULE_NONE);   /* nothing to measure: no rule applies, and it says so */
 CHECK(strcmp(lab_idealization_kind_name(1),"beam")==0&&strcmp(lab_idealization_rule_name(LAB_IDEAL_RULE_SLENDER),"slender")==0);
 lab_cad_cache_destroy(cad);lab_editor_destroy(e);
}

static void the_report(void){
 LabEditor *e=lab_editor_create();CHECK(!lab_load(e,"examples/nonlinear-arc-length-demo.lab").code);
 const LabProject *p=lab_project(e);LabIdealizationReport d;
 LabId shell=study_named(p,"Box 139.104 g lateral tip load, linear buckling");
 /* a shell Box with 1.4 mm walls in a 25 mm section (5.6 %) is inside the range */
 CHECK(!lab_idealization_report(p,NULL,shell,&d).code);CHECK(d.present&&d.kind==LAB_IDEAL_SHELL&&d.rule==LAB_IDEAL_RULE_NONE&&d.measured&&d.in_range&&!d.advisory&&!d.warning[0]);
 CHECK(strstr(d.text,"Shell idealization")&&strstr(d.text,"no rule recorded")&&strstr(d.text,"4.86 times longer"));
 /* thick walls: outside the range of a shell */
 set_parameter(e,"tw","3.2 mm");set_parameter(e,"tf","3.2 mm");
 CHECK(!lab_idealization_report(lab_project(e),NULL,shell,&d).code);CHECK(!d.in_range&&strstr(d.warning,"Outside the range of the shell idealization")&&strstr(d.warning,"12.8"));
 lab_editor_destroy(e);
 /* a slender strip is a beam in range; shortened to a stocky block it is outside the range, strongly */
 e=support_editor();LabId beam=lab_structural_study_at(lab_project(e),0)->id;
 CHECK(!lab_idealization_report(lab_project(e),NULL,beam,&d).code);CHECK(d.kind==LAB_IDEAL_BEAM&&d.in_range&&d.measured&&fabs(d.ratio-50)<1e-9&&!d.warning[0]);
 set_parameter(e,"L","50 mm");
 CHECK(!lab_idealization_report(lab_project(e),NULL,beam,&d).code);CHECK(!d.in_range&&fabs(d.ratio-2.5)<1e-9&&strstr(d.warning,"Outside the range of the beam idealization")&&strstr(d.warning,"not a beam at all"));
 set_parameter(e,"L","100 mm");
 CHECK(!lab_idealization_report(lab_project(e),NULL,beam,&d).code);CHECK(!d.in_range&&fabs(d.ratio-5)<1e-9&&!strstr(d.warning,"not a beam at all"));
 /* a solid for a slender member is advisory: valid, with the rule's opinion (the strip's own length is back to 1 m) */
 {LabIdealizationReport solid;LabEditor *g=support_editor();LabId sid=lab_structural_study_at(lab_project(g),0)->id;LabCadCache *cad=lab_cad_cache_create();
  for(size_t i=0;i<lab_structural_bc_count(lab_project(g));i++){LabStructuralBC b=*lab_structural_bc_at(lab_project(g),i);if(b.study==sid){b.mask=7;apply(g,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=b.id,.structural_bc=b});}}
  LabStructuralStudy t=*lab_structural_study(lab_project(g),sid);t.type=0;t.idealization=0;apply(g,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=sid,.structural_study=t});
  CHECK(!lab_idealization_report(lab_project(g),cad,sid,&solid).code);CHECK(solid.kind==LAB_IDEAL_SOLID&&solid.in_range&&solid.advisory&&strstr(solid.warning,"the rule would use a beam"));lab_cad_cache_destroy(cad);lab_editor_destroy(g);}
 lab_editor_destroy(e);
}

static bool has_code(const LabScope *s,bool verified,LabScopeCode code){unsigned n=verified?s->verified_count:s->not_verified_count;for(unsigned i=0;i<n;i++)if((verified?s->verified[i]:s->not_verified[i])==code)return true;return false;}
static void the_override(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);LabId id=lab_structural_study_at(p,0)->id;
 LabStructuralStudy s=*lab_structural_study(p,id);CHECK(s.idealization==1&&s.idealization_rule==LAB_IDEAL_RULE_NONE);
 LabDependency before=lab_study_dependency(p,id);CHECK(before.known);
 /* the rule is a label: stating it changes nothing that is solved */
 s.idealization_rule=LAB_IDEAL_RULE_SLENDER;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=s});
 CHECK(lab_structural_study(lab_project(e),id)->idealization_rule==LAB_IDEAL_RULE_SLENDER);
 CHECK(lab_dependency_equal(before,lab_study_dependency(lab_project(e),id)));
 /* an edit of the idealization that does not state its rule is the person's choice */
 s=*lab_structural_study(lab_project(e),id);s.idealization=2;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=s});
 CHECK(lab_structural_study(lab_project(e),id)->idealization==2&&lab_structural_study(lab_project(e),id)->idealization_rule==LAB_IDEAL_RULE_USER);
 CHECK(!lab_dependency_equal(before,lab_study_dependency(lab_project(e),id)));                  /* the idealization is an input; the rule is not */
 /* ... unless the edit states one */
 s=*lab_structural_study(lab_project(e),id);s.idealization=1;s.idealization_rule=LAB_IDEAL_RULE_SLENDER;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=s});
 CHECK(lab_structural_study(lab_project(e),id)->idealization==1&&lab_structural_study(lab_project(e),id)->idealization_rule==LAB_IDEAL_RULE_SLENDER&&lab_dependency_equal(before,lab_study_dependency(lab_project(e),id)));
 /* an edit of something else leaves the rule alone */
 s=*lab_structural_study(lab_project(e),id);s.tolerance*=2;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=s});
 CHECK(lab_structural_study(lab_project(e),id)->idealization_rule==LAB_IDEAL_RULE_SLENDER);
 /* an invalid rule is refused */
 s=*lab_structural_study(lab_project(e),id);s.idealization_rule=9;LabCommand bad={.kind=LAB_SET_STRUCTURAL_STUDY,.id=id,.structural_study=s};CHECK(lab_apply(e,&bad).code);
 /* the manifest keeps it */
 CHECK(!lab_save(e,"build/test-idealization.lab").code);LabEditor *f=lab_editor_create();CHECK(!lab_load(f,"build/test-idealization.lab").code);
 CHECK(lab_structural_study(lab_project(f),id)->idealization_rule==LAB_IDEAL_RULE_SLENDER);lab_editor_destroy(f);
 lab_editor_destroy(e);
}
static bool lookup_one(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 const LabVerificationResult *x=user;memset(out,0,sizeof *out);
 if(x&&x->id==evidence&&x->study.target==study){out->evidence=x;return true;}
 return false;
}
static void the_scope(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);
 const LabRequirement *r=lab_requirement(p,support_requirement(p,"Buckling factor at least 2"));
 LabVerificationResult *v=NULL;CHECK(!lab_verification_execute_compute(p,r->evidence[0],NULL,NULL,1000000,LAB_COMPUTE_CPU,&v).code);
 LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(p,r,lookup_one,v,&o).code);
 const LabRequirementCheck *c=o.cases;
 CHECK(c->scope.idealization.present&&c->scope.idealization.kind==LAB_IDEAL_BEAM&&c->scope.idealization.rule==LAB_IDEAL_RULE_NONE&&c->scope.idealization.in_range);
 CHECK(has_code(&c->scope,true,LAB_SCOPE_IDEALIZATION)&&has_code(&c->scope,false,LAB_SCOPE_NOT_MODEL_FORM));
 const char *sentence=NULL;for(unsigned i=0;i<c->scope.verified_count;i++)if(c->scope.verified[i]==LAB_SCOPE_IDEALIZATION)sentence=lab_scope_item_text(&c->scope,true,i);
  CHECK(sentence&&strstr(sentence,"Beam idealization")&&strstr(sentence,"no rule recorded")&&strstr(sentence,"50 times longer than its cross-section"));
 CHECK(!strstr(c->title,"idealization")&&!strstr(c->title,"Beam"));                                          /* the title says what it said before */
 /* a stocky strip: the verdict, even one that could not be judged, carries the warning of the study it is about */
 set_parameter(e,"L","60 mm");
 {const LabProject *q=lab_project(e);const LabRequirement *rq=lab_requirement(q,support_requirement(q,"Buckling factor at least 2"));LabRequirementOutcome o2;CHECK(!lab_requirement_evaluate(q,rq,NULL,NULL,&o2).code);
  CHECK(o2.verdict==LAB_VERDICT_NOT_EVALUATED&&!o2.cases->scope.idealization.in_range&&strstr(o2.cases->scope.idealization.warning,"Outside the range of the beam idealization")&&fabs(o2.cases->scope.idealization.ratio-3)<1e-9);}
 /* a mass has no idealization */
 {const LabRequirement *m=lab_requirement(lab_project(e),support_requirement(lab_project(e),"Mass at most 1 kg"));LabRequirementOutcome om;CHECK(!lab_requirement_evaluate(lab_project(e),m,NULL,NULL,&om).code);CHECK(!om.cases->scope.idealization.present&&!has_code(&om.cases->scope,true,LAB_SCOPE_IDEALIZATION));}
 lab_verification_destroy(v);lab_editor_destroy(e);
}
int main(void){
 the_rule();
 the_report();
 the_override();
 the_scope();
 printf("idealization: rule, report, override and scope\n");
 return 0;
}
