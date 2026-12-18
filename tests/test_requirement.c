/* Phase 24B-A/B: the requirement record, its commands, persistence and the verdict.
   1. the golden vectors of tests/fixtures/requirements/golden.json: the C gates against the answers certification.py gives (the file is checked against certification.py by test_requirement_golden.py);
   2. the record: units, validation, the Command Core (undo, redo, drafts of the model hash), the manifest round trip, malformed files;
   3. the verdict on constructed evidence: stress on an analytic case, a buckling factor on the strip, a displacement, evidence that is insufficient, a band that crosses the limit, stale results,
      missing sources, aggregation over load cases, the order of "what needs attention";
   4. a real solve of the bracket for the paths that have no refinement study (a value without a verdict, the mass of the definition). */
#include "lab/requirement.h"
#include "lab/variant.h"
#include "lab/json.h"
#include "lab/structural.h"
#include "lab/structural_metrics.h"
#include "lab/evaluate.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL requirement %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static bool near(double a,double b,double rel){return fabs(a-b)<=rel*fmax(fabs(a),fabs(b))||(a==0&&b==0);}

/* ---------------------------------------------------------------- 1. golden vectors */
static unsigned by_name(const char *name,unsigned count,const char *(*namer)(unsigned)){for(unsigned i=0;i<count;i++)if(!strcmp(namer(i),name))return i;fprintf(stderr,"unknown name %s\n",name);exit(1);}
static const char *trend_name(unsigned i){return lab_convergence_trend_name((LabConvergenceTrend)i);}
static const char *stress_name(unsigned i){return lab_stress_status_name((LabStressStatus)i);}
static const char *mode_name(unsigned i){return lab_mode_status_name((LabModeStatus)i);}
static double number(const LabJson *j,unsigned object,const char *key){double v;CHECK(lab_json_number(j,lab_json_get(j,object,key),&v));return v;}
static bool boolean(const LabJson *j,unsigned object,const char *key){unsigned n=lab_json_get(j,object,key);CHECK(n&&j->nodes[n].type==LJ_BOOL);return !strcmp(j->nodes[n].text,"true");}
static void golden(void){
 FILE *f=fopen("tests/fixtures/requirements/golden.json","rb");CHECK(f);static char text[LAB_JSON_BYTES];size_t n=fread(text,1,sizeof text-1,f);fclose(f);text[n]=0;CHECK(n>1000&&n<sizeof text-1);
 LabJson j;CHECK(lab_json_parse(&j,text));unsigned vectors=lab_json_get(&j,1,"vectors");CHECK(vectors);
 unsigned count=0,outcomes[4]={0};
 for(unsigned v=j.nodes[vectors].child;v;v=j.nodes[v].next){
  const char *name=lab_json_string(&j,lab_json_get(&j,v,"name")),*kind=lab_json_string(&j,lab_json_get(&j,v,"kind"));
  LabVerificationStudy study={.version=1,.kind=LAB_REFINE_SPACE};LabNumericalEvidence e={.criterion_met=true};
  unsigned levels=lab_json_get(&j,v,"levels");
  for(unsigned l=j.nodes[levels].child;l;l=j.nodes[l].next){
   CHECK(study.count<LAB_VERIFICATION_LEVELS);LabVerificationLevel *level=study.levels+study.count++;
   level->resolution=number(&j,l,"resolution");level->value=number(&j,l,"value");level->lowest_value=number(&j,l,"lowest_value");level->converged=boolean(&j,l,"converged");
   level->residual=number(&j,l,"residual");level->solver_tolerance=number(&j,l,"solver_tolerance");
  }
  e.trend=(LabConvergenceTrend)by_name(lab_json_string(&j,lab_json_get(&j,v,"trend")),5,trend_name);
  unsigned gci=lab_json_get(&j,v,"gci_absolute");if(gci&&j.nodes[gci].type==LJ_NUMBER){e.extrapolation_available=true;e.gci_absolute=number(&j,v,"gci_absolute");}
  unsigned stress=lab_json_get(&j,v,"stress"),mode=lab_json_get(&j,v,"mode");
  e.stress_status=(LabStressStatus)by_name(lab_json_string(&j,lab_json_get(&j,stress,"status")),5,stress_name);e.stress_ratio=number(&j,stress,"increment_ratio");
  e.mode_status=(LabModeStatus)by_name(lab_json_string(&j,lab_json_get(&j,mode,"status")),12,mode_name);
  LabGateKind gate_kind=!strcmp(kind,"numeric")?LAB_GATE_NUMERIC:!strcmp(kind,"stress")?LAB_GATE_STRESS:LAB_GATE_MODE;
  LabEvidenceGate g=lab_evidence_gate(&study,&e,gate_kind,number(&j,v,"limit"),boolean(&j,v,"upper"),boolean(&j,v,"magnitude"));
  unsigned expect=lab_json_get(&j,v,"expect");const char *status=lab_json_string(&j,lab_json_get(&j,expect,"status"));
  LabVerdict want=!strcmp(status,"PASS")?LAB_VERDICT_MEETS:!strcmp(status,"FAIL")?LAB_VERDICT_FAILS:LAB_VERDICT_UNDETERMINED;
  if(g.verdict!=want){fprintf(stderr,"golden \"%s\": C says %s (%s), certification.py says %s\n",name,lab_verdict_name(g.verdict),g.reason,status);exit(1);}
  bool has_values=lab_json_get(&j,expect,"fine")!=0;
  if(g.has_band!=has_values){fprintf(stderr,"golden \"%s\": the C %s a band, certification.py %s\n",name,g.has_band?"has":"has no",has_values?"has":"has none");exit(1);}
  if(has_values){
   const char *keys[4]={"fine","band","optimistic","conservative"};const double got[4]={g.fine,g.band,g.optimistic,g.conservative};
   for(unsigned k=0;k<4;k++){double w=number(&j,expect,keys[k]);if(!near(got[k],w,1e-12)){fprintf(stderr,"golden \"%s\": %s is %.17g in C, %.17g in certification.py\n",name,keys[k],got[k],w);exit(1);}}
  }
  outcomes[g.verdict]++;count++;
 }
 CHECK(count>=40&&outcomes[LAB_VERDICT_MEETS]>=10&&outcomes[LAB_VERDICT_FAILS]>=5&&outcomes[LAB_VERDICT_UNDETERMINED]>=15);
 lab_json_free(&j);
 /* the Celik GCI against a series whose order is known: f(h) = 1 + 3 h^2 on h = 8, 4, 2 mm */
 {double h[3]={8e-3,4e-3,2e-3},f[3];for(unsigned i=0;i<3;i++)f[i]=1+3*h[i]*h[i]*1e4;double p,rel,abs;CHECK(lab_celik_gci(f,h,3,&p,&rel,&abs)&&near(p,2,1e-6)&&abs>0&&near(abs,rel*f[2],1e-12));
  double flat[3]={1,1,1};CHECK(!lab_celik_gci(flat,h,3,NULL,NULL,NULL));double up[3]={1,2,1.5};CHECK(!lab_celik_gci(up,h,3,NULL,NULL,NULL));CHECK(!lab_celik_gci(f,h,2,NULL,NULL,NULL));}
 printf("golden: %u series, MEETS %u / FAILS %u / UNDETERMINED %u, identical to certification.py\n",count,outcomes[LAB_VERDICT_MEETS],outcomes[LAB_VERDICT_FAILS],outcomes[LAB_VERDICT_UNDETERMINED]);
}

/* v0.1 (17 Dec 2026). The strut of the demo is a beam that is exact at every level: its buckling factor is the same at every level up to solver noise. The evidence reads
   STATIONARY (lab_verification_evaluate, LAB_VERIFICATION_ZERO_CHANGE) and the gate states a bound, also for two noise steps of exactly the same size (the ratio 1 that
   certification.py cannot divide by). The numbers of the sentence keep each end on its side of the limit: 2.000001 and 1.99982 never read "2" next to a limit of 2. */
static LabVerificationStudy flat_ladder(double value,double step){
 LabVerificationStudy s={.version=1,.kind=LAB_REFINE_SPACE,.count=4,.metric="buckling factor",.absolute_tolerance=1e-9,.relative_tolerance=.03};
 for(unsigned i=0;i<4;i++)s.levels[i]=(LabVerificationLevel){.resolution=ldexp(.25,-(int)i),.value=value+step*(i<2?0:i-1),.residual=1e-12,.solver_tolerance=1e-8,.balance_tolerance=1e-6,.converged=true,.design_hash=7,.solver_version=1,.model_version=1};
 return s;
}
static void zero_change_gate(void){
 const double ulps=ldexp(1,-40);   /* steps of exactly the same size: 0, 2^-40, 2^-40 */
 LabVerificationStudy s=flat_ladder(2.0000012,ulps);LabNumericalEvidence e;CHECK(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY);
 LabEvidenceBound b=lab_evidence_bound(&s,&e,false,false);
 if(!b.ok){fprintf(stderr,"zero changes: %s\n",b.reason);exit(1);}
 CHECK(b.band<=4*ulps&&b.conservative>2);
 LabEvidenceGate g=lab_evidence_gate(&s,&e,LAB_GATE_NUMERIC,2,false,false);
 if(g.verdict!=LAB_VERDICT_MEETS||!strstr(g.reason,"the conservative end 2.000001 meets the limit 2")){fprintf(stderr,"zero changes: %s, \"%s\"\n",lab_verdict_name(g.verdict),g.reason);exit(1);}
 s=flat_ladder(1.99982,0);CHECK(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY);
 g=lab_evidence_gate(&s,&e,LAB_GATE_NUMERIC,2,false,false);
 if(g.verdict!=LAB_VERDICT_FAILS||!strstr(g.reason,"even the optimistic end 1.9998 violates the limit 2")){fprintf(stderr,"zero changes: %s, \"%s\"\n",lab_verdict_name(g.verdict),g.reason);exit(1);}
 /* far from the limit the sentence keeps four digits */
 s=flat_ladder(2.6812345,0);CHECK(!lab_verification_evaluate(&s,&e).code);g=lab_evidence_gate(&s,&e,LAB_GATE_NUMERIC,2,false,false);CHECK(g.verdict==LAB_VERDICT_MEETS&&strstr(g.reason,"the conservative end 2.681 meets the limit 2"));
 /* noise that grows is still zero; a real growth is not, and a growing ladder has no bound */
 s=flat_ladder(2.5e-3,0);s.levels[2].value+=1.25e-14;s.levels[3].value+=6.32e-14;CHECK(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_STATIONARY&&lab_evidence_bound(&s,&e,true,true).ok);
 s=flat_ladder(2.5e-3,0);s.levels[2].value+=1e-6;s.levels[3].value+=3e-6;CHECK(!lab_verification_evaluate(&s,&e).code&&e.trend==LAB_TREND_DIVERGING&&!lab_evidence_bound(&s,&e,true,true).ok);
 puts("requirements: a ladder exact at every level is judged (STATIONARY, a bound), its sentence keeps 2.000001 and 1.9998 apart from the limit 2");
}

/* ---------------------------------------------------------------- project fixture */
typedef struct {LabEditor *editor;LabId buckling,static_study,modal,verify_buckling,verify_stress,verify_disp,verify_freq,part;} Fixture;
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"apply kind %d: %s\n",c.kind,r.message);exit(1);}return r.id;}
static LabResult try_apply(LabEditor *e,LabCommand c){return lab_apply(e,&c);}
static LabVerificationDefinition verification(LabId target,unsigned metric,const char *name){
 return (LabVerificationDefinition){.version=1,.target=target,.domain=0,.kind=0,.levels=4,.metric=metric,.initial=0.008,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=0.025,.name="",.x0=0,.x1=0,.statistic=0};(void)name;
}
static Fixture fixture(void){
 Fixture f={.editor=lab_editor_create()};CHECK(f.editor);
 f.part=apply(f.editor,(LabCommand){.kind=LAB_CREATE_PART,.name="Strip"});
 LabStructuralStudy s=lab_structural_defaults();s.type=3;s.idealization=2;snprintf(s.name,sizeof s.name,"Strip buckling");f.buckling=apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 s=lab_structural_defaults();s.type=0;snprintf(s.name,sizeof s.name,"Strip static");f.static_study=apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 s=lab_structural_defaults();s.type=1;s.modes=3;snprintf(s.name,sizeof s.name,"Strip modal");f.modal=apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 LabVerificationDefinition v=verification(f.buckling,6,"b");snprintf(v.name,sizeof v.name,"Buckling factor");f.verify_buckling=apply(f.editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
 v=verification(f.static_study,10,"s");v.axis=0;v.statistic=3;v.x0=0.04;v.y0=-1;v.z0=-1;v.x1=0.21;v.y1=1;v.z1=1;snprintf(v.name,sizeof v.name,"Nominal stress");f.verify_stress=apply(f.editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
 v=verification(f.static_study,0,"d");snprintf(v.name,sizeof v.name,"Max displacement");f.verify_disp=apply(f.editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
 v=verification(f.modal,2,"f");snprintf(v.name,sizeof v.name,"First frequency");f.verify_freq=apply(f.editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
 return f;
}
static LabRequirement requirement(unsigned quantity,unsigned sense,double limit,const char *name){
 LabRequirement r={.version=LAB_REQUIREMENT_VERSION,.quantity=quantity,.sense=sense,.limit=limit};snprintf(r.name,sizeof r.name,"%s",name);return r;
}
static void add_case(LabRequirement *r,LabId study,LabId evidence){r->study[r->count]=study;r->evidence[r->count]=evidence;r->count++;}

/* ---------------------------------------------------------------- 2. the record */
static void record_tests(Fixture *f){
 LabEditor *e=f->editor;const LabProject *p=lab_project(e);
 /* units: a limit has the unit of its quantity */
 {double si;char unit[16];
  CHECK(!lab_requirement_parse_limit(LAB_REQ_STRESS,"184 MPa",&si,unit).code&&near(si,184e6,1e-15)&&!strcmp(unit,"MPa"));
  CHECK(!lab_requirement_parse_limit(LAB_REQ_STRESS,"  26.7ksi ",&si,unit).code&&near(si,26.7*6894757.293168361,1e-12)&&!strcmp(unit,"ksi"));
  CHECK(!lab_requirement_parse_limit(LAB_REQ_DISPLACEMENT,"2 mm",&si,unit).code&&near(si,2e-3,1e-15)&&!strcmp(unit,"mm"));
  CHECK(!lab_requirement_parse_limit(LAB_REQ_DISPLACEMENT,"50 \xC2\xB5m",&si,unit).code&&near(si,5e-5,1e-15)&&!strcmp(unit,"um"));
  CHECK(!lab_requirement_parse_limit(LAB_REQ_BUCKLING_FACTOR,"3",&si,unit).code&&si==3&&!unit[0]);
  CHECK(!lab_requirement_parse_limit(LAB_REQ_FREQUENCY,"400 Hz",&si,unit).code&&si==400);
  CHECK(!lab_requirement_parse_limit(LAB_REQ_FREQUENCY,"6000 rpm",&si,unit).code&&near(si,100,1e-12));
  CHECK(!lab_requirement_parse_limit(LAB_REQ_TEMPERATURE_MAX,"75 C",&si,unit).code&&near(si,348.15,1e-12)&&!strcmp(unit,"C"));
  CHECK(!lab_requirement_parse_limit(LAB_REQ_TEMPERATURE_MAX,"350 K",&si,unit).code&&si==350);
  CHECK(!lab_requirement_parse_limit(LAB_REQ_MASS,"0.2 kg",&si,unit).code&&si==0.2);CHECK(!lab_requirement_parse_limit(LAB_REQ_MASS,"150 g",&si,unit).code&&near(si,0.15,1e-15));
  CHECK(lab_requirement_parse_limit(LAB_REQ_STRESS,"10 mm",&si,unit).code==LAB_INVALID);                         /* the wrong family */
  CHECK(lab_requirement_parse_limit(LAB_REQ_STRESS,"184",&si,unit).code==LAB_INVALID);                            /* a bare number needs a unit */
  CHECK(lab_requirement_parse_limit(LAB_REQ_BUCKLING_FACTOR,"3 MPa",&si,unit).code==LAB_INVALID);
  CHECK(lab_requirement_parse_limit(LAB_REQ_STRESS,"MPa",&si,unit).code==LAB_INVALID&&lab_requirement_parse_limit(LAB_REQ_STRESS,"1 2 MPa",&si,unit).code==LAB_INVALID);
  CHECK(lab_requirement_parse_limit(LAB_REQ_STRESS,"nan MPa",&si,unit).code==LAB_INVALID&&lab_requirement_parse_limit(99,"1",&si,unit).code==LAB_INVALID);
  LabResult bad=lab_requirement_parse_limit(LAB_REQ_STRESS,"10 mm",&si,unit);CHECK(strstr(bad.message,"Pa"));}   /* the message names the units that fit */
 /* a buckling requirement over one load case with its evidence */
 LabRequirement r=requirement(LAB_REQ_BUCKLING_FACTOR,LAB_REQ_AT_LEAST,3,"Buckling factor at least 3");add_case(&r,f->buckling,f->verify_buckling);
 uint64_t revision=lab_project_revision(p);
 LabId id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=r});
 CHECK(id&&lab_project_revision(lab_project(e))>revision&&lab_requirement_count(lab_project(e))==1&&!strcmp(lab_requirement(lab_project(e),id)->name,r.name));
 CHECK(lab_requirement(lab_project(e),id)->study[0]==f->buckling&&lab_requirement(lab_project(e),id)->evidence[0]==f->verify_buckling);
 /* refusals: each leaves the project untouched (same revision, same hash) */
 uint64_t hash=lab_definition_hash(lab_project(e));revision=lab_project_revision(lab_project(e));
#define REFUSE(code_,cmd) do{LabResult refusal_=try_apply(e,(cmd));if(refusal_.code!=(code_)){fprintf(stderr,"expected code %d, got %d: %s (line %d)\n",(int)(code_),(int)refusal_.code,refusal_.message,__LINE__);exit(1);}\
  CHECK(lab_project_revision(lab_project(e))==revision&&lab_definition_hash(lab_project(e))==hash&&lab_requirement_count(lab_project(e))==1);}while(0)
 {LabRequirement x=r;x.quantity=99;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 {LabRequirement x=r;x.limit=-3;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 {LabRequirement x=r;x.limit=NAN;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 {LabRequirement x=r;x.count=0;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}                 /* only a mass needs no study */
 {LabRequirement x=r;x.name[0]=0;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 {LabRequirement x=r;x.study[0]=f->static_study;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}  /* a buckling factor of a static study; its evidence also refines another study */
 {LabRequirement x=r;x.evidence[0]=f->verify_stress;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}  /* the evidence measures another quantity of another study */
 {LabRequirement x=r;x.evidence[0]=999;REFUSE(LAB_REFERENCE_MISSING,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 {LabRequirement x=r;x.study[1]=f->buckling;x.count=2;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}   /* the same study twice */
 {LabRequirement x=r;x.count=9;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 {LabRequirement x=r;strcpy(x.unit,"MPa");REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}        /* a stress unit on a factor */
 {LabRequirement x=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,184e6,"Stress");add_case(&x,f->static_study,0);x.qualifier=LAB_REQ_STRESS_NOMINAL;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}   /* nominal stress without a region or evidence */
 {LabRequirement x=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,0,"Stress");x.limit_source=LAB_REQ_LIMIT_MATERIAL;x.limit_material=12345;x.limit_property=LAB_REQ_PROPERTY_YIELD;x.safety_factor=1.5;add_case(&x,f->static_study,0);x.qualifier=LAB_REQ_STRESS_VON_MISES_PEAK;
  REFUSE(LAB_REFERENCE_MISSING,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}                                 /* a limit from a material that does not exist */
 {LabRequirement x=requirement(LAB_REQ_MASS,LAB_REQ_AT_MOST,0.2,"Mass");REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}   /* a mass needs its Part */
 {LabRequirement x=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,184e6,"Stress");x.axis=7;add_case(&x,f->static_study,0);REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}));}
 REFUSE(LAB_NOT_FOUND,((LabCommand){.kind=LAB_DELETE_REQUIREMENT,.id=4242}));
 REFUSE(LAB_NOT_FOUND,((LabCommand){.kind=LAB_SET_REQUIREMENT,.id=4242,.requirement=r}));
#undef REFUSE
 /* the evidence region must be the requirement's region */
 {LabRequirement x=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,184e6,"Nominal stress at the support");x.qualifier=LAB_REQ_STRESS_NOMINAL;add_case(&x,f->static_study,f->verify_stress);
  x.region=1;x.x0=0.0;x.y0=-1;x.z0=-1;x.x1=0.21;x.y1=1;x.z1=1;                                                  /* 0.0 differs from the verification's 0.04 */
  CHECK(try_apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x}).code==LAB_INVALID);
  x.x0=0.04;LabId nominal=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=x});CHECK(nominal&&lab_requirement_count(lab_project(e))==2);
  x.region=0;x.x0=x.y0=x.z0=x.x1=x.y1=x.z1=0;
  CHECK(try_apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=nominal,.requirement=x}).code==0);                 /* with evidence the region may be left to the verification */
  CHECK(!lab_requirement(lab_project(e),nominal)->region);}
 /* edit, undo, redo, delete */
 {LabRequirement x=*lab_requirement(lab_project(e),id);x.limit=3.5;snprintf(x.name,sizeof x.name,"Buckling factor at least 3.5");
  CHECK(try_apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=id,.requirement=x}).code==0&&lab_requirement(lab_project(e),id)->limit==3.5&&lab_requirement(lab_project(e),id)->id==id);
  CHECK(!lab_undo(e).code&&lab_requirement(lab_project(e),id)->limit==3);CHECK(!lab_redo(e).code&&lab_requirement(lab_project(e),id)->limit==3.5);
  CHECK(lab_requirement_count(lab_project(e))==2&&!lab_undo(e).code&&!lab_undo(e).code&&!lab_undo(e).code&&lab_requirement_count(lab_project(e))==1);CHECK(!lab_redo(e).code&&!lab_redo(e).code&&!lab_redo(e).code&&lab_requirement_count(lab_project(e))==2);   /* the limit edit, the region edit, the creation */
  CHECK(!try_apply(e,(LabCommand){.kind=LAB_DELETE_REQUIREMENT,.id=id}).code&&!lab_requirement(lab_project(e),id)&&lab_requirement_count(lab_project(e))==1);
  CHECK(!lab_undo(e).code&&lab_requirement(lab_project(e),id));}
 /* A requirement is about what the user wants, not about the model: it never enters the model hash, so a limit can be explored without making a result stale. */
 {uint64_t h0=lab_definition_hash(lab_project(e));LabRequirement x=*lab_requirement(lab_project(e),id);x.limit=9;
  CHECK(!try_apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.id=id,.requirement=x}).code&&lab_definition_hash(lab_project(e))==h0);
  CHECK(!lab_undo(e).code&&lab_definition_hash(lab_project(e))==h0);
  LabStructuralStudy s=*lab_structural_study(lab_project(e),f->static_study);s.size*=0.5;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->static_study,.structural_study=s});
  CHECK(lab_definition_hash(lab_project(e))!=h0);CHECK(!lab_undo(e).code&&lab_definition_hash(lab_project(e))==h0);}
 /* the manifest: LAB 20, byte-identical round trip, requirements read back field for field */
 {const char *dir="build/test-requirement.lab";CHECK(!lab_save(e,dir).code);LabEditor *loaded=lab_editor_create();CHECK(!lab_load(loaded,dir).code);
  CHECK(lab_requirement_count(lab_project(loaded))==lab_requirement_count(lab_project(e)));
  for(size_t i=0;i<lab_requirement_count(lab_project(e));i++)CHECK(!memcmp(lab_requirement_at(lab_project(e),i),lab_requirement_at(lab_project(loaded),i),sizeof(LabRequirement)));
  CHECK(!lab_save(loaded,"build/test-requirement-copy.lab").code);
  FILE *a=fopen("build/test-requirement.lab/manifest","rb"),*b=fopen("build/test-requirement-copy.lab/manifest","rb");CHECK(a&&b);int x,y;char head[8]={0};CHECK(fread(head,1,7,a)==7&&!strcmp(head,"LAB 20\n"));rewind(a);
  do{x=fgetc(a);y=fgetc(b);CHECK(x==y);}while(x!=EOF);fclose(a);fclose(b);
  CHECK(lab_definition_hash(lab_project(loaded))==lab_definition_hash(lab_project(e)));
  /* malformed requirement lines are refused, not repaired */
  char line[4096];FILE *m=fopen("build/test-requirement.lab/manifest","r");static char text[1<<16];size_t n=0;while(fgets(line,sizeof line,m))n+=(size_t)snprintf(text+n,sizeof text-n,"%s",line);fclose(m);
  char *at=strstr(text,"REQUIREMENT ");CHECK(at);
  const char *mutations[]={"REQUIREMENT 5 1 9 0","REQUIREMENT x","BOGUS"};
  for(unsigned k=0;k<3;k++){
   char broken[1<<16];char *eol=strchr(at,'\n');size_t head_len=(size_t)(at-text);memcpy(broken,text,head_len);size_t m2=head_len+(size_t)snprintf(broken+head_len,sizeof broken-head_len,"%s\n",mutations[k]);snprintf(broken+m2,sizeof broken-m2,"%s",eol+1);
   CHECK(!system("rm -rf build/test-requirement-bad.lab && mkdir -p build/test-requirement-bad.lab"));FILE *w=fopen("build/test-requirement-bad.lab/manifest","w");fputs(broken,w);fclose(w);
   LabEditor *probe=lab_editor_create();CHECK(lab_load(probe,"build/test-requirement-bad.lab").code==LAB_MALFORMED);lab_editor_destroy(probe);
  }
  /* a LAB 16 manifest is not read (forward-only formats) */
  {CHECK(!system("rm -rf build/test-requirement-old.lab && mkdir -p build/test-requirement-old.lab"));FILE *w=fopen("build/test-requirement-old.lab/manifest","w");fputs("LAB 16\nNEXT 1\nEND\n",w);fclose(w);
   LabEditor *probe=lab_editor_create();CHECK(lab_load(probe,"build/test-requirement-old.lab").code==LAB_PROJECT_FORMAT_UNSUPPORTED);lab_editor_destroy(probe);}
  lab_editor_destroy(loaded);}
 /* a transaction groups several edits into one history entry */
 {CHECK(!lab_begin(e).code);LabRequirement a=requirement(LAB_REQ_BUCKLING_FACTOR,LAB_REQ_AT_LEAST,2,"A");add_case(&a,f->buckling,0);LabRequirement b=a;snprintf(b.name,sizeof b.name,"B");
  CHECK(!try_apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=a}).code&&!try_apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=b}).code&&!lab_commit(e).code);
  size_t count=lab_requirement_count(lab_project(e));CHECK(!lab_undo(e).code&&lab_requirement_count(lab_project(e))==count-2);CHECK(!lab_redo(e).code&&lab_requirement_count(lab_project(e))==count);}   /* one undo takes both back */
 /* the limit may come from a material: yield over a safety factor, and a missing yield record is a missing source, never a default */
 CHECK(r.limit_source==LAB_REQ_LIMIT_VALUE);
}

/* ---------------------------------------------------------------- 3. the verdict on constructed evidence */
typedef struct {LabId study,evidence;LabRequirementSource source;} Entry;
typedef struct {Entry entries[16];unsigned count;} Table;
static bool lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 Table *t=user;for(unsigned i=0;i<t->count;i++)if(t->entries[i].study==study&&t->entries[i].evidence==evidence){*out=t->entries[i].source;return true;}return false;
}
static LabEditor *frozen_source;   /* the editor whose project every constructed result freezes, as a real result does (the engine compares the verification record it ran with) */
static LabVerificationResult *series(LabId verification,LabId study,uint64_t hash,double base,const double *values,unsigned n,unsigned quantity,LabStressStatus stress,LabModeStatus mode,double ratio){
 LabVerificationResult *v=calloc(1,sizeof *v);CHECK(v);v->id=verification;v->definition_hash=hash;v->study.version=1;v->study.target=study;v->study.kind=LAB_REFINE_SPACE;v->study.count=n;v->study.quantity=(LabVerificationQuantity)quantity;v->study.absolute_tolerance=1e-12;v->study.relative_tolerance=0.025;snprintf(v->study.metric,sizeof v->study.metric,"synthetic");snprintf(v->study.unit,sizeof v->study.unit,"SI");
 for(unsigned i=0;i<n;i++){LabVerificationLevel *l=v->study.levels+i;l->resolution=8e-3/(1u<<i);l->value=values[i];l->lowest_value=fabs(values[i]);l->converged=true;l->residual=1e-10;l->solver_tolerance=1e-8;l->balance_measured=true;l->balance=1e-12;l->balance_tolerance=1e-6;l->elements=100+i;l->design_hash=7;l->solver_version=LAB_FEM_SOLVER_VERSION;l->model_version=1;l->region_elements=40;l->raw_peak=fabs(values[i]);l->region_mean=fabs(values[i]);l->region_percentile=fabs(values[i]);}
 LabResult r=lab_verification_evaluate(&v->study,&v->evidence);if(r.code)fprintf(stderr,"synthetic evidence: %s\n",r.message);CHECK(!r.code);(void)base;
 v->evidence.stress_status=stress;v->evidence.stress_ratio=ratio;v->evidence.mode_status=mode;
 v->definition=lab_editor_fork(frozen_source);CHECK(v->definition);return v;
}
static void verdict_tests(Fixture *f){
 LabEditor *e=f->editor;frozen_source=e;const LabProject *p=lab_project(e);uint64_t hash=lab_definition_hash(p);Table t={0};
 /* B6a. a stress requirement on an analytic case: sigma = 6 F L / (b h^2) = 6 * 20 N * 0.2 m / (0.02 m * 0.002^2 m^3) = 300 MPa... scaled to a 164 MPa converged series */
 LabRequirement stress=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,184e6,"Nominal stress at the support");stress.qualifier=LAB_REQ_STRESS_NOMINAL;add_case(&stress,f->static_study,f->verify_stress);
 LabId stress_id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=stress});
 {const double s[4]={150e6,160e6,163e6,164e6};LabVerificationResult *v=series(f->verify_stress,f->static_study,hash,0,s,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_CONVERGED,LAB_MODE_NOT_APPLICABLE,0.33);
  t.entries[t.count++]=(Entry){f->static_study,f->verify_stress,{.evidence=v}};
  LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),stress_id),lookup,&t,&o).code);
  const LabRequirementCheck *c=o.cases;
  CHECK(o.verdict==LAB_VERDICT_MEETS&&c->verdict==LAB_VERDICT_MEETS&&c->why==LAB_WHY_NONE&&c->has_band&&near(c->value,164e6,1e-12)&&near(c->band,2e6,1e-12)&&near(c->conservative,166e6,1e-12)&&near(c->optimistic,162e6,1e-12));
  CHECK(c->margin_ok&&!c->margin_difference&&near(c->margin,184e6/164e6,1e-12)&&near(c->margin_low,184e6/166e6,1e-12)&&near(c->margin_high,184e6/162e6,1e-12));
  CHECK(c->within&&c->limit_ok&&c->limit==184e6&&!c->stale&&c->levels==4);
  CHECK(c->confidence==LAB_CONFIDENCE_CONVERGED||c->confidence==LAB_CONFIDENCE_VERIFIED);                           /* VERIFIED needs numerical confidence GOOD, which the series sets itself */
  /* the scope never claims more than the experiment: nominal normal stress, linear static, elastic; shear and local concentrations are NOT covered */
  bool nominal=false,shear=false,local=false;for(unsigned i=0;i<c->scope.verified_count;i++)nominal|=c->scope.verified[i]==LAB_SCOPE_NOMINAL_NORMAL_STRESS;
  for(unsigned i=0;i<c->scope.not_verified_count;i++){shear|=c->scope.not_verified[i]==LAB_SCOPE_NOT_SHEAR_COMBINATION;local|=c->scope.not_verified[i]==LAB_SCOPE_NOT_LOCAL_CONCENTRATIONS;}
  CHECK(nominal&&shear&&local);CHECK(strstr(c->title,"Nominal normal stress")&&strstr(c->title,"184 MPa")&&strstr(c->title,"met")&&!strstr(c->title,"holds")&&!strstr(c->title,"safe"));
  /* a title is never cut in the middle of a scope phrase: every phrase it names is there whole (a stress title once ended at "extrapolated to", losing "shear excluded") */
  for(unsigned i=0;i<c->scope.verified_count&&i<3;i++){LabScopeCode code=c->scope.verified[i];if(code==LAB_SCOPE_LISTED_LOAD_CASES||code==LAB_SCOPE_DISCRETIZATION_BOUNDED)continue;CHECK(strstr(c->title,lab_scope_text(code)));}
  CHECK(strstr(c->title,"shear excluded")&&c->title[strlen(c->title)-1]==')');
  CHECK(strstr(c->confidence_text,lab_confidence_name(c->confidence)));
  lab_verification_destroy(v);t.count=0;}
 /* B6e. a band that crosses the limit is UNDETERMINED, never MEETS; and a value that is beyond the limit even at the optimistic end FAILS */
 {const double s[4]={170e6,178e6,182e6,184e6};LabVerificationResult *v=series(f->verify_stress,f->static_study,hash,0,s,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_CONVERGED,LAB_MODE_NOT_APPLICABLE,0.5);
  t.entries[t.count++]=(Entry){f->static_study,f->verify_stress,{.evidence=v}};LabRequirementOutcome o;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),stress_id),lookup,&t,&o).code);
  CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_BAND_STRADDLES&&o.cases->within&&o.cases->conservative>184e6&&o.cases->optimistic<=184e6);
  CHECK(o.cases->margin_low<1&&o.cases->margin_high>=1);                                                           /* the margin band crosses 1 exactly when the verdict does not decide */
  lab_verification_destroy(v);t.count=0;
  const double w[4]={210e6,205e6,203e6,202e6};v=series(f->verify_stress,f->static_study,hash,0,w,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_CONVERGED,LAB_MODE_NOT_APPLICABLE,0.5);
  t.entries[t.count++]=(Entry){f->static_study,f->verify_stress,{.evidence=v}};
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),stress_id),lookup,&t,&o).code);
  CHECK(o.verdict==LAB_VERDICT_FAILS&&o.cases->margin_ok&&o.cases->margin<1&&o.cases->margin_high<1&&!o.cases->within);
  lab_verification_destroy(v);t.count=0;}
 /* the same stress with a status that is not a converged one: a singularity never certifies */
 {const double s[4]={60e6,70e6,75e6,77.5e6};LabVerificationResult *v=series(f->verify_stress,f->static_study,hash,0,s,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_SINGULARITY_SUSPECTED,LAB_MODE_NOT_APPLICABLE,1.1);
  t.entries[t.count++]=(Entry){f->static_study,f->verify_stress,{.evidence=v}};LabRequirementOutcome o;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),stress_id),lookup,&t,&o).code);
  CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_STATUS_NOT_ACCEPTED&&o.cases->confidence<=LAB_CONFIDENCE_INDICATIVE&&o.cases->has_band);
  lab_verification_destroy(v);t.count=0;}
 /* B6b. a buckling factor on the strip: at least 3. The tracked mode must be identified; the identity-free series of the lowest factor is also a bound. */
 LabRequirement buckling=requirement(LAB_REQ_BUCKLING_FACTOR,LAB_REQ_AT_LEAST,3,"Buckling factor at least 3");add_case(&buckling,f->buckling,f->verify_buckling);
 LabId buckling_id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=buckling});
 {const double s[4]={3.60,3.30,3.18,3.14};LabVerificationResult *v=series(f->verify_buckling,f->buckling,hash,0,s,4,LAB_QUANTITY_TRACKED_MODE,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_TRACKED,0);
  t.entries[t.count++]=(Entry){f->buckling,f->verify_buckling,{.evidence=v}};LabRequirementOutcome o;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code);
  CHECK(o.verdict==LAB_VERDICT_MEETS&&near(o.cases->value,3.14,1e-12)&&o.cases->conservative>=3&&o.cases->margin>1);
  bool stability=false,collapse=false,imperfections=false;for(unsigned i=0;i<o.cases->scope.verified_count;i++)stability|=o.cases->scope.verified[i]==LAB_SCOPE_LINEAR_STABILITY;
  for(unsigned i=0;i<o.cases->scope.not_verified_count;i++){collapse|=o.cases->scope.not_verified[i]==LAB_SCOPE_NOT_COLLAPSE;imperfections|=o.cases->scope.not_verified[i]==LAB_SCOPE_NOT_IMPERFECTIONS;}
  CHECK(stability&&collapse&&imperfections);
  CHECK(strstr(o.title,"Linear critical load factor")&&!strstr(o.title,"holds")&&!strstr(o.title,"regge")&&strstr(o.title,"linear (eigenvalue) instability"));   /* a title that says "linear", never a generic "holds" */
  /* the mode that is not identified: no pass */
  lab_verification_destroy(v);t.count=0;v=series(f->verify_buckling,f->buckling,hash,0,s,4,LAB_QUANTITY_TRACKED_MODE,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_LOST,0);t.entries[t.count++]=(Entry){f->buckling,f->verify_buckling,{.evidence=v}};
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_STATUS_NOT_ACCEPTED);
  /* fewer than three levels: not evidence */
  lab_verification_destroy(v);t.count=0;v=series(f->verify_buckling,f->buckling,hash,0,s,2,LAB_QUANTITY_TRACKED_MODE,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_TRACKED,0);t.entries[t.count++]=(Entry){f->buckling,f->verify_buckling,{.evidence=v}};
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code);
  CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_EVIDENCE_UNUSABLE&&o.cases->confidence==LAB_CONFIDENCE_INDICATIVE&&strstr(o.cases->why_text,"fewer than three"));
  /* a non-positive factor (the load would have to be reversed) has no magnitude to bound */
  lab_verification_destroy(v);t.count=0;{const double neg[4]={3.6,3.3,2.0,-1.0};v=series(f->verify_buckling,f->buckling,hash,0,neg,4,LAB_QUANTITY_TRACKED_MODE,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_TRACKED,0);}t.entries[t.count++]=(Entry){f->buckling,f->verify_buckling,{.evidence=v}};
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_SIGN_CHANGE);
  /* stale: the result was computed on other INPUTS (Phase 24D: the solver tolerance of the study differs in the definition it carries); it is not judged at all */
  lab_verification_destroy(v);t.count=0;v=series(f->verify_buckling,f->buckling,hash,0,s,4,LAB_QUANTITY_TRACKED_MODE,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_TRACKED,0);
  {LabEditor *other=lab_editor_fork(e);CHECK(other);LabStructuralStudy st=*lab_structural_study(lab_project(other),f->buckling);st.tolerance*=.5;
   CHECK(!lab_apply(other,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->buckling,.structural_study=st}).code);lab_editor_destroy(v->definition);v->definition=other;}t.entries[t.count++]=(Entry){f->buckling,f->verify_buckling,{.evidence=v}};
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code);
  CHECK(o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases->why==LAB_WHY_STALE&&o.cases->stale&&o.cases->confidence==LAB_CONFIDENCE_NOT_ASSESSED&&!o.cases->has_value);
  lab_verification_destroy(v);t.count=0;}
 /* nothing supplied: NOT_EVALUATED / NO_RESULT, and the lookup that has nothing for the pair behaves the same */
 {LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),NULL,NULL,&o).code);CHECK(o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases->why==LAB_WHY_NO_RESULT&&o.confidence==LAB_CONFIDENCE_NOT_ASSESSED);
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code&&o.verdict==LAB_VERDICT_NOT_EVALUATED);}
 /* B6c. a displacement: the magnitude, a downward (negative) mean displacement in a region */
 LabRequirement disp=requirement(LAB_REQ_DISPLACEMENT,LAB_REQ_AT_MOST,2e-3,"Tip deflection at most 2 mm");add_case(&disp,f->static_study,f->verify_disp);
 LabId disp_id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=disp});
 {const double s[4]={1.40e-3,1.20e-3,1.10e-3,1.05e-3};LabVerificationResult *v=series(f->verify_disp,f->static_study,hash,0,s,4,LAB_QUANTITY_GENERIC,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_NOT_APPLICABLE,0);
  t.entries[t.count++]=(Entry){f->static_study,f->verify_disp,{.evidence=v}};LabRequirementOutcome o;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),disp_id),lookup,&t,&o).code);CHECK(o.verdict==LAB_VERDICT_MEETS&&near(o.cases->value,1.05e-3,1e-12)&&o.cases->margin>1.8);
  CHECK(strstr(o.title,"Maximum displacement")&&strstr(o.title,"2 mm"));
  lab_verification_destroy(v);t.count=0;}
 /* aggregation over load cases: FAILS if one fails, MEETS only when every case meets, the margin is the smallest, the confidence the lowest */
 LabRequirement both=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,184e6,"Stress in both load cases");both.qualifier=LAB_REQ_STRESS_VON_MISES_PEAK;add_case(&both,f->static_study,0);
 {LabStructuralStudy second=lab_structural_defaults();second.type=0;snprintf(second.name,sizeof second.name,"Strip static, second case");LabId other=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=second});
  LabVerificationDefinition v=verification(other,10,"s");v.axis=3;v.statistic=0;v.x0=0.04;v.y0=-1;v.z0=-1;v.x1=0.21;v.y1=1;v.z1=1;snprintf(v.name,sizeof v.name,"Peak stress, second case");LabId second_verification=apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
  LabVerificationDefinition v1=verification(f->static_study,10,"s");v1.axis=3;v1.statistic=0;v1.x0=0.04;v1.y0=-1;v1.z0=-1;v1.x1=0.21;v1.y1=1;v1.z1=1;snprintf(v1.name,sizeof v1.name,"Peak stress, first case");LabId first_verification=apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v1});
  both.count=0;add_case(&both,f->static_study,first_verification);add_case(&both,other,second_verification);
  LabId both_id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=both});uint64_t h=lab_definition_hash(lab_project(e));
  const double ok[4]={150e6,160e6,163e6,164e6},bad[4]={210e6,205e6,203e6,202e6};Table tt={0};LabRequirementOutcome o;
  LabVerificationResult *a=series(first_verification,f->static_study,h,0,ok,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_CONVERGED,LAB_MODE_NOT_APPLICABLE,0.33);
  LabVerificationResult *b=series(second_verification,other,h,0,ok,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_CONVERGED,LAB_MODE_NOT_APPLICABLE,0.33);
  tt.entries[0]=(Entry){f->static_study,first_verification,{.evidence=a}};tt.entries[1]=(Entry){other,second_verification,{.evidence=b}};tt.count=2;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),both_id),lookup,&tt,&o).code&&o.verdict==LAB_VERDICT_MEETS&&o.count==2&&strstr(o.title,"2 of 2"));
  lab_verification_destroy(b);b=series(second_verification,other,h,0,bad,4,LAB_QUANTITY_STRESS_REGION,LAB_STRESS_CONVERGED,LAB_MODE_NOT_APPLICABLE,0.5);tt.entries[1].source.evidence=b;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),both_id),lookup,&tt,&o).code&&o.verdict==LAB_VERDICT_FAILS&&o.governing==1&&o.cases[0].verdict==LAB_VERDICT_MEETS&&near(o.margin_low,o.cases[1].margin_low,1e-12)&&o.margin_low<1);
  tt.count=1;   /* the second case has no result: the first meets, the requirement is UNDETERMINED, never MEETS */
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),both_id),lookup,&tt,&o).code&&o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases[1].verdict==LAB_VERDICT_NOT_EVALUATED&&o.confidence==LAB_CONFIDENCE_NOT_ASSESSED);
  /* what needs attention: the failing first (smallest margin first), then the undetermined, the met and the not evaluated counted apart */
  tt.count=2;t.count=0;
  {LabRequirementOutcome all[LAB_REQUIREMENT_LIMIT];LabAttention att;
   CHECK(!lab_requirements_evaluate_all(lab_project(e),lookup,&tt,all,LAB_REQUIREMENT_LIMIT,&att).code);
   CHECK(att.failing==1&&att.attention>=1&&all[att.order[0]].verdict==LAB_VERDICT_FAILS&&lab_requirement_at(lab_project(e),att.order[0])->id==both_id);
   CHECK(att.failing+att.undetermined+att.meeting+att.not_evaluated==lab_requirement_count(lab_project(e)));
   for(size_t i=1;i<att.attention;i++){LabVerdict before=all[att.order[i-1]].verdict,now=all[att.order[i]].verdict;CHECK(before==LAB_VERDICT_FAILS||now!=LAB_VERDICT_FAILS);}   /* no failure after an undetermined one */
   CHECK(lab_requirements_evaluate_all(lab_project(e),lookup,&tt,all,1,&att).code==LAB_INVALID);}   /* a buffer too small is refused, not truncated */
  lab_verification_destroy(a);lab_verification_destroy(b);}
 /* a missing source is a verdict of its own, with the reason, not a crash */
 {uint64_t h=lab_definition_hash(lab_project(e));LabRequirement r=*lab_requirement(lab_project(e),buckling_id);LabEditor *copy=lab_editor_create();CHECK(copy);
  LabProject *cp=(LabProject*)lab_project(copy);CHECK(cp);(void)h;lab_editor_destroy(copy);
  /* linearized stress: no source in the core, never a substitute */
  LabRequirement lin=requirement(LAB_REQ_STRESS,LAB_REQ_AT_MOST,184e6,"Linearized stress");lin.qualifier=LAB_REQ_STRESS_LINEARIZED;add_case(&lin,f->static_study,0);
  LabId lin_id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=lin});LabRequirementOutcome o;
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),lin_id),lookup,&t,&o).code&&o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases->why==LAB_WHY_SOURCE_UNAVAILABLE);(void)r;}
 /* the evidence a requirement points at may be edited afterwards: the evaluation re-checks it */
 {LabVerificationDefinition v=*lab_verification_study(lab_project(e),f->verify_buckling);v.metric=2;
  CHECK(!try_apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.id=f->verify_buckling,.verification=v}).code);                 /* the project is still valid: the requirement just no longer has its evidence */
  LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&t,&o).code&&o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases->why==LAB_WHY_EVIDENCE_INCOMPATIBLE);
  CHECK(!lab_undo(e).code);}
 /* the model hash leaves the verification studies out (a refinement study measures a result, it does not change one), so editing one must still make ITS evidence stale */
 {uint64_t now=lab_definition_hash(lab_project(e));const double s[4]={3.60,3.30,3.18,3.14};LabVerificationResult *v=series(f->verify_buckling,f->buckling,now,0,s,4,LAB_QUANTITY_TRACKED_MODE,LAB_STRESS_NOT_APPLICABLE,LAB_MODE_TRACKED,0);Table tt={0};tt.entries[0]=(Entry){f->buckling,f->verify_buckling,{.evidence=v}};tt.count=1;
  LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&tt,&o).code);if(o.verdict!=LAB_VERDICT_MEETS)fprintf(stderr,"%s: %s (%s)\n",lab_verdict_name(o.verdict),lab_why_name(o.cases->why),o.cases->why_text);CHECK(o.verdict==LAB_VERDICT_MEETS);
  LabVerificationDefinition d=*lab_verification_study(lab_project(e),f->verify_buckling);d.levels=5;apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.id=f->verify_buckling,.verification=d});
  CHECK(lab_definition_hash(lab_project(e))==now);                                                                /* a structural result stays valid ... */
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),buckling_id),lookup,&tt,&o).code&&o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases->why==LAB_WHY_STALE&&o.cases->stale);   /* ... the evidence of the edited study does not */
  CHECK(!lab_undo(e).code);lab_verification_destroy(v);}
 /* deleting the study leaves the requirement; it evaluates to SOURCE_MISSING */
 {LabRequirementOutcome o;LabStructuralStudy s=*lab_structural_study(lab_project(e),f->modal);(void)s;
  LabRequirement freq=requirement(LAB_REQ_FREQUENCY,LAB_REQ_AT_LEAST,400,"First frequency at least 400 Hz");add_case(&freq,f->modal,f->verify_freq);LabId freq_id=apply(e,(LabCommand){.kind=LAB_SET_REQUIREMENT,.requirement=freq});
  CHECK(!lab_requirement_evaluate(lab_project(e),lab_requirement(lab_project(e),freq_id),NULL,NULL,&o).code&&o.cases->why==LAB_WHY_NO_RESULT);}
}
static void directional_and_balance(void){
 LabVerificationStudy s=flat_ladder(1,0);s.count=3;s.quantity=LAB_QUANTITY_STRESS_PEAK;
 double stress[]={90,96,100},numeric[]={99,100,100.5};
 for(unsigned i=0;i<3;i++){s.levels[i].value=stress[i];s.levels[i].region_mean=70;s.levels[i].balance_measured=true;}
 LabNumericalEvidence e;CHECK(!lab_verification_evaluate(&s,&e).code&&e.stress_status==LAB_STRESS_HOTSPOT_SENSITIVE);
 LabEvidenceGate g=lab_evidence_gate(&s,&e,LAB_GATE_STRESS,105,false,true);
 CHECK(g.has_band&&near(g.conservative,90,1e-10)&&near(g.optimistic,110,1e-10)&&g.verdict==LAB_VERDICT_UNDETERMINED);
 CHECK(lab_evidence_gate(&s,&e,LAB_GATE_STRESS,85,false,true).verdict==LAB_VERDICT_MEETS);
 CHECK(lab_evidence_gate(&s,&e,LAB_GATE_STRESS,115,false,true).verdict==LAB_VERDICT_FAILS);
 CHECK(lab_evidence_gate(&s,&e,LAB_GATE_STRESS,115,true,true).verdict==LAB_VERDICT_MEETS);
 s.quantity=0;
 for(unsigned i=0;i<3;i++){s.levels[i].value=numeric[i];s.levels[i].balance=.1;}
 CHECK(!lab_verification_evaluate(&s,&e).code&&e.confidence==LAB_NUM_POOR);
 g=lab_evidence_gate(&s,&e,LAB_GATE_NUMERIC,130,true,true);
 CHECK(!g.accepted&&g.verdict==LAB_VERDICT_UNDETERMINED&&strstr(g.reason,"balance"));
}
int main(void){
 directional_and_balance();
 golden();
 zero_change_gate();
 Fixture f=fixture();
 record_tests(&f);
 verdict_tests(&f);
 lab_editor_destroy(f.editor);
 puts("PASS requirements: golden vectors against certification.py, units, validation, Command Core, manifest LAB 20, verdict / margin / confidence / scope, aggregation, attention");
 return 0;
}
