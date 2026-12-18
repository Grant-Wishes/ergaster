/* Phase 24D-B, the HARD GATE of the validity of results: a result depends on the inputs that influence it and on nothing else (include/lab/dependency.h).
     1. adding a question (a study with its region, support and load, a verification study, a requirement) does not change the dependency of any other study or ladder; removing it does not either;
     2. changing the wall thickness changes the dependency of every structural study that uses the Part and of its ladders, and of no study of another Part;
     3. changing the mesh of one study changes the dependency of THAT study only, and not that of its own ladder (the ladder replaces the mesh at every level) nor that of any other study;
     4. names, labels, an unused parameter, a requirement, a variant and the verification study of another study do not matter; the thermal node a region refers to, the material and the loads do;
     5. real solves (the strip of tests/fixtures/task): the same evidence judged after a question was added is not stale and gives the same verdict; an edit of the limit does not stale it and
        flips the verdict; the thickness stales it; a single solve is stale when its own study's mesh changes and not when another's does;
     6. unknown is never current (a missing study, two unknowns). */
#include "task_support.h"
#include "lab/dependency.h"
#include "lab/structural.h"
#include "lab/verification.h"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL dependency %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#define MAXS 64
typedef struct {size_t count;LabId study[MAXS];LabDependency dep[MAXS];size_t ladders;LabId ladder[MAXS];LabDependency ladder_dep[MAXS];} Snapshot;
static Snapshot take(LabEditor *e){
 Snapshot s={0};const LabProject *p=lab_project(e);LabDependencyContext *c=lab_dependency_context_create(p);CHECK(c);
 for(size_t i=0;i<lab_structural_study_count(p)&&s.count<MAXS;i++){LabId id=lab_structural_study_at(p,i)->id;s.study[s.count]=id;s.dep[s.count]=lab_dependency_structural(c,id);CHECK(s.dep[s.count].known&&s.dep[s.count].precise);s.count++;}
 for(size_t i=0;i<lab_verification_study_count(p)&&s.ladders<MAXS;i++){const LabVerificationDefinition *v=lab_verification_study_at(p,i);s.ladder[s.ladders]=v->id;s.ladder_dep[s.ladders]=lab_dependency_verification(c,v->id);CHECK(s.ladder_dep[s.ladders].known);s.ladders++;}
 lab_dependency_context_destroy(c);return s;
}
static size_t index_of(const Snapshot *s,LabId id){for(size_t i=0;i<s->count;i++)if(s->study[i]==id)return i;CHECK(!"study not in the snapshot");return 0;}
static size_t ladder_of(const Snapshot *s,LabId id){for(size_t i=0;i<s->ladders;i++)if(s->ladder[i]==id)return i;CHECK(!"ladder not in the snapshot");return 0;}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"command %d: %s\n",(int)c.kind,r.message);exit(1);}return r.id;}
static LabId part_of(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==study)return lab_structural_region_at(p,i)->part;return 0;}
static LabId parameter(const LabProject *p,const char *name){for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,name))return lab_parameter_at(p,i)->id;CHECK(!"parameter");return 0;}
static void set_parameter(LabEditor *e,const char *name,const char *expression){
 LabParameter q=*lab_parameter(lab_project(e),parameter(lab_project(e),name));snprintf(q.expression,sizeof q.expression,"%s",expression);apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.id=q.id,.parameter=q});
}
static size_t changed_studies(const Snapshot *a,const Snapshot *b,LabId *which,size_t capacity){
 size_t n=0;for(size_t i=0;i<a->count;i++){size_t j=index_of(b,a->study[i]);if(!lab_dependency_equal(a->dep[i],b->dep[j])&&n<capacity)which[n++]=a->study[i];}return n;
}
static size_t changed_ladders(const Snapshot *a,const Snapshot *b,LabId *which,size_t capacity){
 size_t n=0;for(size_t i=0;i<a->ladders;i++){size_t j=ladder_of(b,a->ladder[i]);if(!lab_dependency_equal(a->ladder_dep[i],b->ladder_dep[j])&&n<capacity)which[n++]=a->ladder[i];}return n;
}
static bool same_all(const Snapshot *a,const Snapshot *b){LabId w[MAXS];return changed_studies(a,b,w,MAXS)==0&&changed_ladders(a,b,w,MAXS)==0;}
static bool in(const LabId *v,size_t n,LabId id){for(size_t i=0;i<n;i++)if(v[i]==id)return true;return false;}

/* ---------------------------------------------------------------- the demo project: many studies, two Parts ---------------------------------------------------------------- */
static void demo_project(void){
 LabEditor *e=lab_editor_create();LabResult load=lab_load(e,"examples/nonlinear-arc-length-demo.lab");if(load.code){fprintf(stderr,"load: %s\n",load.message);exit(1);}
 const LabProject *p=lab_project(e);Snapshot base=take(e);CHECK(base.count>=10&&base.ladders>=4);
 /* two Parts: every dependency is different from every other study of another Part or settings, and stable when asked twice */
 Snapshot again=take(e);CHECK(same_all(&base,&again));
 LabId box_part=0,strip_part=0;LabId box_study=0,strip_study=0,box_material=0;
 for(size_t i=0;i<lab_structural_study_count(p);i++){const LabStructuralStudy *s=lab_structural_study_at(p,i);if(!strncmp(s->name,"Box",3)&&s->type==3&&!box_study)box_study=s->id;if(!strncmp(s->name,"Strip",5)&&!strip_study)strip_study=s->id;}
 CHECK(box_study&&strip_study);box_part=part_of(p,box_study);strip_part=part_of(p,strip_study);CHECK(box_part&&strip_part&&box_part!=strip_part);
 for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==box_study)box_material=lab_structural_region_at(p,i)->material;
 size_t box_count=0,strip_count=0;
 for(size_t i=0;i<lab_structural_study_count(p);i++){LabId id=lab_structural_study_at(p,i)->id;if(part_of(p,id)==box_part)box_count++;if(part_of(p,id)==strip_part)strip_count++;}
 CHECK(box_count>=6&&strip_count>=3);

 /* 1. add a question: study, region, support, load, ladder, requirement */
 LabStructuralStudy s=lab_structural_defaults();s.type=3;s.idealization=2;s.modes=6;s.size=.005;snprintf(s.name,sizeof s.name,"New question");
 LabId study=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 LabId region=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=box_part,.material=box_material,.temperature=293.15}});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=0,.coordinate=0,.tolerance=1e-8,.mask=7}});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.25,.tolerance=1e-8,.type=0,.x=-1000}});
 LabId ladder=apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification={.version=1,.target=study,.domain=0,.kind=0,.levels=3,.metric=6,.initial=.01,.ratio=2,.duration=1,.absolute_tolerance=1e-9,.relative_tolerance=.03,.name="new ladder"}});
 LabRequirement q=*lab_requirement_at(lab_project(e),0);q.id=0;snprintf(q.name,sizeof q.name,"A new requirement");LabId requirement=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=q});
 Snapshot added=take(e);
 CHECK(added.count==base.count+1&&added.ladders==base.ladders+1);
 LabId moved[MAXS];
 CHECK(changed_studies(&base,&added,moved,MAXS)==0);                                  /* HARD GATE: no study that was there is affected by a question that was added ... */
 CHECK(changed_ladders(&base,&added,moved,MAXS)==0);                                  /* ... nor any ladder */
 CHECK(added.dep[index_of(&added,study)].known&&added.ladder_dep[ladder_of(&added,ladder)].known);
 /* the new question depends on what it reads: the wall thickness (it is on the Box part) */
 /* 4. what does not matter */
 LabStructuralStudy renamed=*lab_structural_study(lab_project(e),study);snprintf(renamed.name,sizeof renamed.name,"Renamed question");apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=renamed});
 apply(e,(LabCommand){.kind=LAB_RENAME,.id=box_part,.name="Boom"});
 LabRequirement edited=*lab_requirement(lab_project(e),requirement);edited.limit=edited.limit*3+1;apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=requirement,.requirement=edited});
 {LabParameter unused={.part=box_part,.kind=LAB_LENGTH};snprintf(unused.name,sizeof unused.name,"unused_dimension");snprintf(unused.expression,sizeof unused.expression,"12 mm");apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.parameter=unused});}
 Snapshot after_labels=take(e);CHECK(same_all(&added,&after_labels));
 if(lab_variant_count(lab_project(e))==0){LabVariant v={0};snprintf(v.name,sizeof v.name,"A variant");v.count=1;v.parameter[0]=parameter(lab_project(e),"tw");snprintf(v.expression[0],sizeof v.expression[0],"1.9 mm");apply(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=v});}
 Snapshot after_variant=take(e);CHECK(same_all(&added,&after_variant));              /* a variant is not an input of the baseline's results */

 /* the delete path: the records of the question are deleted for good */
 LabEditor *f=lab_editor_create();CHECK(!lab_load(f,"examples/nonlinear-arc-length-demo.lab").code);
 s=lab_structural_defaults();s.type=3;s.idealization=2;s.size=.005;snprintf(s.name,sizeof s.name,"Gone");
 LabId gs=apply(f,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 LabId gr=apply(f,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=gs,.part=box_part,.material=box_material,.temperature=293.15}});
 LabId gb=apply(f,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=gs,.region=gr,.selector=1,.axis=0,.coordinate=0,.tolerance=1e-8,.mask=7}});
 Snapshot with=take(f);
 apply(f,(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=gb});apply(f,(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=gr});apply(f,(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=gs});
 Snapshot without=take(f);CHECK(without.count==base.count);CHECK(changed_studies(&base,&without,moved,MAXS)==0&&changed_ladders(&base,&without,moved,MAXS)==0);   /* removing it affects nothing either */
 CHECK(with.count==base.count+1);
 lab_editor_destroy(f);
 /* the undo path: the six commands of a question, undone, give back what there was */
 {LabEditor *u=lab_editor_create();CHECK(!lab_load(u,"examples/nonlinear-arc-length-demo.lab").code);Snapshot before=take(u);
  LabStructuralStudy us=lab_structural_defaults();us.type=3;us.idealization=2;us.size=.005;snprintf(us.name,sizeof us.name,"Undone");
  LabId ustudy=apply(u,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=us});LabId uregion=apply(u,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=ustudy,.part=box_part,.material=box_material,.temperature=293.15}});
  apply(u,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification={.version=1,.target=ustudy,.domain=0,.kind=0,.levels=3,.metric=6,.initial=.01,.ratio=2,.duration=1,.absolute_tolerance=1e-9,.relative_tolerance=.03,.name="undone ladder"}});
  CHECK(uregion);for(int i=0;i<3;i++)CHECK(!lab_undo(u).code);Snapshot undone=take(u);CHECK(undone.count==before.count&&same_all(&before,&undone));lab_editor_destroy(u);}

 /* 2. the wall thickness: every study on the Box part and its ladders, no study of the strip */
 set_parameter(e,"tw","1.55 mm");
 Snapshot thick=take(e);
 LabId studies_moved[MAXS],ladders_moved[MAXS];size_t ns=changed_studies(&after_variant,&thick,studies_moved,MAXS),nl=changed_ladders(&after_variant,&thick,ladders_moved,MAXS);
 const LabProject *q2=lab_project(e);
 size_t expect=0;for(size_t i=0;i<thick.count;i++)if(part_of(q2,thick.study[i])==box_part){expect++;CHECK(in(studies_moved,ns,thick.study[i]));}else CHECK(!in(studies_moved,ns,thick.study[i]));
 CHECK(ns==expect&&expect>=box_count);
 for(size_t i=0;i<thick.ladders;i++){const LabVerificationDefinition *v=lab_verification_study(q2,thick.ladder[i]);CHECK(v);
  if(part_of(q2,v->target)==box_part)CHECK(in(ladders_moved,nl,v->id));else CHECK(!in(ladders_moved,nl,v->id));}
 (void)strip_part;(void)nl;
 set_parameter(e,"tw",lab_parameter(lab_project(e),parameter(lab_project(e),"tw"))->expression);   /* the same value again */
 lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- the mesh of one study, the materials, the loads, the thermal node ---------------------------------------------------------------- */
static void mesh_and_inputs(void){
 LabEditor *e=lab_editor_create();CHECK(!lab_load(e,"examples/nonlinear-arc-length-demo.lab").code);
 const LabProject *p=lab_project(e);LabId study=0,other=0;
 for(size_t i=0;i<lab_verification_study_count(p);i++){const LabVerificationDefinition *v=lab_verification_study_at(p,i);if(v->domain==0&&v->kind==0&&v->metric==6){if(!study)study=v->target;else if(!other&&v->target!=study)other=v->target;}}
 CHECK(study&&other);
 Snapshot base=take(e);LabId moved[MAXS];
 /* 3. the mesh of one study: that study only; its own ladder replaces the mesh at every level, so the ladder keeps its dependency */
 LabStructuralStudy s=*lab_structural_study(p,study);s.size=s.size*.8;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=s});
 Snapshot mesh=take(e);size_t n=changed_studies(&base,&mesh,moved,MAXS);CHECK(n==1&&moved[0]==study);CHECK(changed_ladders(&base,&mesh,moved,MAXS)==0);
 /* the tolerance of the solver is NOT overridden by a mesh ladder: it changes the study and its ladder */
 s=*lab_structural_study(lab_project(e),study);s.tolerance=s.tolerance*.5;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=s});
 Snapshot tol=take(e);n=changed_studies(&mesh,&tol,moved,MAXS);CHECK(n==1&&moved[0]==study);
 size_t nl=changed_ladders(&mesh,&tol,moved,MAXS);CHECK(nl>=1);
 for(size_t i=0;i<nl;i++)CHECK(lab_verification_study(lab_project(e),moved[i])->target==study);
 /* the material of the Part: density, Young's modulus: every study on the Part */
 LabId material=0;for(size_t i=0;i<lab_structural_region_count(lab_project(e));i++)if(lab_structural_region_at(lab_project(e),i)->study==study)material=lab_structural_region_at(lab_project(e),i)->material;
 LabStructuralMaterial m=*lab_structural_material(lab_project(e),material);m.young*=1.01;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=material,.structural_material=m});
 Snapshot young=take(e);n=changed_studies(&tol,&young,moved,MAXS);CHECK(n>=2&&in(moved,n,study));
 /* a load of one study changes that study and the other studies of the same case are unaffected */
 LabId load=0;for(size_t i=0;i<lab_structural_load_count(lab_project(e));i++)if(lab_structural_load_at(lab_project(e),i)->study==study)load=lab_structural_load_at(lab_project(e),i)->id;
 LabStructuralLoad l=*lab_structural_load(lab_project(e),load);l.x*=1.5;l.y*=1.5;l.z*=1.5;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=load,.structural_load=l});
 Snapshot loaded=take(e);n=changed_studies(&young,&loaded,moved,MAXS);CHECK(n==1&&moved[0]==study);
 /* a support too */
 LabId bc=0;for(size_t i=0;i<lab_structural_bc_count(lab_project(e));i++)if(lab_structural_bc_at(lab_project(e),i)->study==other)bc=lab_structural_bc_at(lab_project(e),i)->id;
 LabStructuralBC b=*lab_structural_bc(lab_project(e),bc);b.coordinate+=1e-4;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=bc,.structural_bc=b});
 Snapshot supported=take(e);n=changed_studies(&loaded,&supported,moved,MAXS);CHECK(n==1&&moved[0]==other);
 /* the idealization section (a parameter it refers to): the wall thickness reaches a shell/beam section through its parameter too, so a Box study changes with tw even though its
    CAD is not what it solves: the section reads the number behind the reference */
 LabEditor *g=lab_editor_create();CHECK(!lab_load(g,"examples/nonlinear-arc-length-demo.lab").code);
 Snapshot before=take(g);
 LabId section=0;for(size_t i=0;i<lab_structural_section_count(lab_project(g));i++)if(lab_structural_section_at(lab_project(g),i)->web_parameter)section=lab_structural_section_at(lab_project(g),i)->id;
 CHECK(section);
 set_parameter(g,"tw","1.45 mm");Snapshot after=take(g);CHECK(changed_studies(&before,&after,moved,MAXS)>=6);
 /* unknown is never current */
 LabDependencyContext *c=lab_dependency_context_create(lab_project(g));
 LabDependency missing=lab_dependency_structural(c,987654321);CHECK(!missing.known&&!lab_dependency_equal(missing,missing));
 LabDependency thermal=lab_dependency_thermal_fem(c,987654321);CHECK(!thermal.known);
 LabDependency ladder=lab_dependency_verification(c,987654321);CHECK(!ladder.known);
 lab_dependency_context_destroy(c);
 lab_editor_destroy(g);lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- a region's thermal node ---------------------------------------------------------------- */
static void thermal_node(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);
 LabId study=lab_structural_study_at(p,0)->id;
 LabId part=part_of(p,study);
 LabThermalNode node={0};node.version=LAB_THERMAL_MODEL_VERSION;node.entity=part;snprintf(node.name,sizeof node.name,"Strip node");node.capacity=100;node.initial_temperature=300;node.maximum_temperature=500;
 LabId node_id=apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.thermal_node=node});
 LabStructuralRegion r=*lab_structural_region_at(lab_project(e),0);r.thermal_node=node_id;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.id=r.id,.structural_region=r});
 Snapshot with=take(e);
 node=*lab_thermal_node(lab_project(e),node_id);node.initial_temperature=350;apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.id=node_id,.thermal_node=node});   /* a job solves with the initial temperature of the node */
 Snapshot warm=take(e);LabId moved[MAXS];CHECK(changed_studies(&with,&warm,moved,MAXS)==1&&moved[0]==study);
 node.initial_temperature=350;snprintf(node.name,sizeof node.name,"A different label");apply(e,(LabCommand){.kind=LAB_SET_THERMAL_NODE,.id=node_id,.thermal_node=node});
 Snapshot label=take(e);CHECK(same_all(&warm,&label));
 lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- real solves: the verdicts ---------------------------------------------------------------- */
typedef struct {const LabVerificationResult *evidence;const LabStructuralResult *result;} Held;
static bool held_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 Held *h=user;memset(out,0,sizeof *out);
 if(h->evidence&&h->evidence->id==evidence&&h->evidence->study.target==study){out->evidence=h->evidence;return true;}
 if(!evidence&&h->result&&h->result->study==study){out->result=h->result;return true;}
 return false;
}
static LabRequirementOutcome judge(LabEditor *e,const char *name,const Held *held){
 const LabProject *p=lab_project(e);const LabRequirement *r=lab_requirement(p,support_requirement(p,name));LabRequirementOutcome o;
 Held copy=*held;CHECK(!lab_requirement_evaluate(p,r,held_lookup,&copy,&o).code);return o;
}
static void real_verdicts(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);
 const LabRequirement *needed=lab_requirement(p,support_requirement(p,"Buckling factor at least 2"));
 LabVerificationResult *evidence=NULL;CHECK(!lab_verification_execute_compute(p,needed->evidence[0],NULL,NULL,1000000,LAB_COMPUTE_CPU,&evidence).code);
 Held held={evidence,NULL};
 LabRequirementOutcome first=judge(e,"Buckling factor at least 2",&held);
 CHECK(first.count==1&&!first.cases[0].stale&&first.verdict!=LAB_VERDICT_NOT_EVALUATED);
 /* add a question over the same Part: before this phase it staled every result; it must not */
 LabId study=lab_structural_study_at(p,0)->id,part=part_of(p,study),material=lab_structural_region_at(p,0)->material;
 LabStructuralStudy s=lab_structural_defaults();s.type=0;s.size=.1;snprintf(s.name,sizeof s.name,"Another question");
 LabId s2=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 LabId r2=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=s2,.part=part,.material=material,.temperature=293.15}});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=s2,.region=r2,.selector=1,.axis=0,.coordinate=0,.tolerance=1e-8,.mask=7}});
 apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification={.version=1,.target=s2,.domain=0,.kind=0,.levels=3,.metric=7,.initial=.1,.ratio=2,.duration=1,.absolute_tolerance=1e-9,.relative_tolerance=.03,.name="another ladder"}});
 LabRequirementOutcome second=judge(e,"Buckling factor at least 2",&held);
 CHECK(!second.cases[0].stale&&second.verdict==first.verdict&&second.confidence==first.confidence&&second.cases[0].value==first.cases[0].value&&second.cases[0].margin_low==first.cases[0].margin_low);
 /* the old identity (the whole model) did change: this is what the phase removed */
 CHECK(lab_definition_hash(lab_project(e))!=evidence->definition_hash);
 /* an edit of a limit does not stale the result and recomputes the verdict */
 LabRequirement edited=*lab_requirement(lab_project(e),needed->id);
 edited.limit=first.cases[0].value*0.5;apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=edited.id,.requirement=edited});
 LabRequirementOutcome easy=judge(e,"Buckling factor at least 2",&held);CHECK(!easy.cases[0].stale&&easy.verdict==LAB_VERDICT_MEETS);
 edited.limit=first.cases[0].value*2;apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=edited.id,.requirement=edited});
 LabRequirementOutcome hard=judge(e,"Buckling factor at least 2",&held);CHECK(!hard.cases[0].stale&&hard.verdict==LAB_VERDICT_FAILS);
 /* the mesh of the ladder's own target does not stale its evidence (the ladder replaces it) ... */
 LabStructuralStudy target=*lab_structural_study(lab_project(e),study);target.size*=.7;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=target});
 LabRequirementOutcome meshed=judge(e,"Buckling factor at least 2",&held);CHECK(!meshed.cases[0].stale);
 /* ... a single solve of that study is stale, a single solve of the other is not */
 LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *solve=NULL;
 LabStructuralStudy back=target;back.size/=.7;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=back});
 CHECK(!lab_structural_solve(lab_project(e),cad,study,NULL,&solve).code);
 Held single={NULL,solve};
 LabRequirementOutcome single_ok=judge(e,"Buckling factor at least 2",&single);CHECK(!single_ok.cases[0].stale||single_ok.cases[0].why!=LAB_WHY_STALE);
 target=*lab_structural_study(lab_project(e),study);target.size*=.7;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=target});
 /* a solve evaluated for a requirement with no evidence gives NOT_EVALUATED/STALE for its own study */
 LabRequirement bare=*lab_requirement(lab_project(e),needed->id);bare.evidence[0]=0;
 {LabRequirementOutcome o;Held hh=single;CHECK(!lab_requirement_evaluate(lab_project(e),&bare,held_lookup,&hh,&o).code);CHECK(o.cases[0].stale&&o.cases[0].why==LAB_WHY_STALE&&o.verdict==LAB_VERDICT_NOT_EVALUATED);}
 /* the other study (no relation) edited: the single solve is still current */
 LabStructuralStudy back2=*lab_structural_study(lab_project(e),study);back2.size/=.7;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=back2});
 LabStructuralStudy unrelated=*lab_structural_study(lab_project(e),s2);unrelated.size*=.5;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=s2,.structural_study=unrelated});
 {LabRequirementOutcome o;Held hh=single;CHECK(!lab_requirement_evaluate(lab_project(e),&bare,held_lookup,&hh,&o).code);CHECK(!o.cases[0].stale);}
 /* the wall: the thickness stales the evidence and the single solve */
 set_parameter(e,"t","2.2 mm");
 LabRequirementOutcome thick=judge(e,"Buckling factor at least 2",&held);CHECK(thick.cases[0].stale&&thick.cases[0].why==LAB_WHY_STALE&&thick.verdict==LAB_VERDICT_NOT_EVALUATED);
 {LabRequirementOutcome o;Held hh=single;CHECK(!lab_requirement_evaluate(lab_project(e),&bare,held_lookup,&hh,&o).code);CHECK(o.cases[0].stale);}
 set_parameter(e,"t","2 mm");   /* editing back makes it valid again, as before */
 LabRequirementOutcome valid=judge(e,"Buckling factor at least 2",&held);CHECK(!valid.cases[0].stale);
 /* evaluate_all agrees with evaluate */
 LabRequirementOutcome all[LAB_REQUIREMENT_LIMIT];LabAttention att;size_t n=lab_requirement_count(lab_project(e));
 Held again=held;CHECK(!lab_requirements_evaluate_all(lab_project(e),held_lookup,&again,all,n,&att).code);
 for(size_t i=0;i<n;i++)if(lab_requirement_at(lab_project(e),i)->id==needed->id)CHECK(!all[i].cases[0].stale);
 lab_structural_result_destroy(solve);lab_cad_cache_destroy(cad);lab_verification_destroy(evidence);lab_editor_destroy(e);
}

int main(void){
 demo_project();
 mesh_and_inputs();
 thermal_node();
 real_verdicts();
 printf("dependency: adding or removing a question changes no other dependency; the wall changes every study of its Part and no other; one study's mesh only that study (not its ladder); names, an unused parameter, a requirement, a variant do not matter; unknown is never current; real verdicts survive a new question, flip with the limit, go stale with the wall\n");
 return 0;
}
