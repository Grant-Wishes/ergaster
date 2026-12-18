/* Phase 25A, part C: the collapse load factor as a requirement. A mesh ladder (metric 12) of the plastic strut of the B4 gate (L = 10, b = 1, t = 0.1, E = 1.2e6, yield 18, H = E/100, lateral end load 0.01):
   the located limit points of three meshes are a series like any other (band, GCI), a path that was stopped before any event is a lower bound, and the verdict follows the rules of
   docs/COLLAPSE_REQUIREMENT.md: MEETS only on the conservative end, FAILS only on the optimistic end, UNDETERMINED for everything the model cannot prove (a bifurcation, levels that disagree, an unbalanced
   work, an unknown stability, a path that was not followed far enough). */
#include "reduced_fixture.h"
#include "lab/collapse.h"
#include "lab/requirement.h"
#include "lab/verification.h"
#include "lab/platform.h"
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"collapse:%d %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct {ReducedFixture f;LabId verification;} Strut;
static Strut strut(double lambda_target,unsigned steps){
 Strut s={.f=reduced_fixture(2,0,10,1,.1,0,0,10./16)};ReducedFixture *f=&s.f;
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f->editor),f->material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f->material,.structural_material=mat});
 LabStructuralStudy st=*lab_structural_study(lab_project(f->editor),f->study);st.type=2;st.tolerance=1e-10;st.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=st});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=f->material,.yield=18,.hardening=1.2e4,.plastic_limit=.2}});
 LabId support=reduced_bc(f,0,0,63),load=reduced_load(f,6,-1,0,.01);
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strut root"}});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f->study);n.geometric=1;n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.force_tolerance=1e-9;n.displacement_tolerance=1e-10;n.shell_layers=11;n.increments=3000;
 n.arc_load_scale=2;n.arc_maximum=.1;n.arc_initial=.05;n.arc_lambda_target=lambda_target;n.arc_max_steps=steps;
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
 LabVerificationDefinition v={.version=1,.target=f->study,.domain=0,.kind=0,.levels=3,.metric=12,.initial=10./16,.ratio=1.5,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=.025};snprintf(v.name,sizeof v.name,"Collapse load factor");
 s.verification=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=v});
 return s;
}
typedef struct {LabId study,evidence;const LabVerificationResult *result;} Lookup;
static bool lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){const Lookup *l=user;memset(out,0,sizeof *out);if(study!=l->study||evidence!=l->evidence)return false;out->evidence=l->result;return true;}
static LabId requirement(Strut *s,double limit,unsigned sense,bool with_evidence){
 LabRequirement r={.version=1,.quantity=LAB_REQ_COLLAPSE_FACTOR,.sense=sense,.limit=limit,.count=1,.study={s->f.study},.evidence={with_evidence?s->verification:0}};snprintf(r.name,sizeof r.name,"Collapse load factor");
 LabCommand c={.kind=LAB_SET_REQUIREMENT,.requirement=r};LabResult st=lab_apply(s->f.editor,&c);if(st.code)return 0;return st.id;
}
static LabRequirementOutcome judge(Strut *s,LabId requirement_id,const LabVerificationResult *result){
 Lookup l={s->f.study,s->verification,result};LabRequirementOutcome o;
 CHECK(!lab_requirement_evaluate(lab_project(s->f.editor),lab_requirement(lab_project(s->f.editor),requirement_id),lookup,&l,&o).code);return o;
}
static LabVerificationResult *ladder(Strut *s){LabVerificationResult *r=NULL;LabResult st=lab_verification_execute(lab_project(s->f.editor),s->verification,NULL,NULL,&r);if(st.code)fprintf(stderr,"ladder: %s\n",st.message);CHECK(!st.code&&r);return r;}
static void show(const char *what,const LabRequirementOutcome *o){
 const LabRequirementCheck *c=o->cases+o->governing;
 printf("   %-46s %-12s %-12s value %.5f band %.2e margin %.3f confidence %s: %s\n",what,lab_verdict_name(o->verdict),lab_why_name(c->why),c->value,c->has_band?c->band:0,c->margin_ok?c->margin:0,lab_confidence_name(o->confidence),c->why_text);
}
int main(void){
 CHECK(LAB_SCOPE_COUNT<=32);   /* the scope sets of the task results are 32-bit */
 /* ---------------- a ladder that reaches the limit point at every level ---------------- */
 Strut s=strut(0,100);
 double started=lab_monotonic_seconds();LabVerificationResult *res=ladder(&s);
 printf("collapse ladder (16, 24, 36 elements), %.1f s\n",lab_monotonic_seconds()-started);
 const LabVerificationStudy *st=&res->study;CHECK(st->count==3);
 for(size_t i=0;i<st->count;i++){const LabVerificationLevel *l=st->levels+i;
  printf("   level %zu size %.4f: collapse load %.6f event %u (confirmed %d) yield %.4f reached %.6f stable %.6f kappa %.3e balance %.2e stalled %d\n",i,l->resolution,l->value,l->collapse_event,!!(l->collapse_flags&LAB_COLLAPSE_CONFIRMED),l->collapse_yield,l->collapse_reached,l->collapse_stable,l->collapse_kappa,l->collapse_balance,!!(l->collapse_flags&LAB_COLLAPSE_STALLED));
  CHECK(l->collapse_event==LAB_COLLAPSE_LIMIT_POINT&&(l->collapse_flags&LAB_COLLAPSE_CONFIRMED)&&!(l->collapse_flags&(LAB_COLLAPSE_LOWER_BOUND|LAB_COLLAPSE_STABILITY_UNKNOWN))&&l->collapse_balance<.01&&l->value>.37&&l->value<.38&&l->collapse_yield>0&&l->collapse_yield<l->value);}
 CHECK(st->levels[0].value>st->levels[1].value&&st->levels[1].value>st->levels[2].value);   /* the limit load falls with the mesh and the series converges */
 /* the evidence travels: store and load, identical */
 {char dir[]="build/collapse-evidence-XXXXXX";CHECK(mkdtemp(dir));char path[256];snprintf(path,sizeof path,"%s/e",dir);CHECK(!lab_verification_store(res,path).code);
  LabVerificationResult *back=NULL;CHECK(!lab_verification_load(path,&back).code&&back);
  for(size_t i=0;i<st->count;i++){const LabVerificationLevel *a=st->levels+i,*b=back->study.levels+i;CHECK(a->collapse_event==b->collapse_event&&a->collapse_flags==b->collapse_flags&&a->collapse_reached==b->collapse_reached&&a->collapse_stable==b->collapse_stable&&a->collapse_yield==b->collapse_yield&&a->collapse_kappa==b->collapse_kappa&&a->collapse_limit==b->collapse_limit&&a->collapse_balance==b->collapse_balance&&a->value==b->value);}
  lab_verification_destroy(back);puts("   the evidence container (LABVER09) round trip keeps every collapse field");}
 /* ---------------- verdicts ---------------- */
 puts("verdicts of the ladder of limit points (limit load ~0.375):");
 LabId easy=requirement(&s,.30,LAB_REQ_AT_LEAST,true),hard=requirement(&s,.50,LAB_REQ_AT_LEAST,true),close=requirement(&s,.3752,LAB_REQ_AT_LEAST,true),none=requirement(&s,.30,LAB_REQ_AT_LEAST,false);
 CHECK(easy&&hard&&close&&none);
 {LabRequirementOutcome o=judge(&s,easy,res);show("limit 0.30",&o);CHECK(o.verdict==LAB_VERDICT_MEETS&&o.confidence>=LAB_CONFIDENCE_CONVERGED&&o.cases->has_band&&!o.cases->lower_bound);
  const LabScope *sc=&o.cases->scope;bool j2=false,rot=false,perfect=false,imperf=false,fracture=false,instab=false,fatigue=false,bounded=false;
  for(unsigned i=0;i<sc->verified_count;i++){j2|=sc->verified[i]==LAB_SCOPE_ELASTOPLASTIC_J2;rot|=sc->verified[i]==LAB_SCOPE_LARGE_ROTATIONS;perfect|=sc->verified[i]==LAB_SCOPE_PERFECT_GEOMETRY;bounded|=sc->verified[i]==LAB_SCOPE_DISCRETIZATION_BOUNDED;}
  for(unsigned i=0;i<sc->not_verified_count;i++){imperf|=sc->not_verified[i]==LAB_SCOPE_NOT_IMPERFECTIONS;fracture|=sc->not_verified[i]==LAB_SCOPE_NOT_FRACTURE;instab|=sc->not_verified[i]==LAB_SCOPE_NOT_LOCAL_INSTABILITY;fatigue|=sc->not_verified[i]==LAB_SCOPE_NOT_FATIGUE;}
  CHECK(j2&&rot&&perfect&&bounded&&imperf&&fracture&&instab&&fatigue&&strstr(o.title,"Elastoplastic collapse load factor")&&strstr(o.title,"met"));
  puts("   scope: verified J2, large rotations, perfect geometry, bounded discretization; not verified imperfections, fracture, fatigue, local instabilities");}
 {LabRequirementOutcome o=judge(&s,hard,res);show("limit 0.50",&o);CHECK(o.verdict==LAB_VERDICT_FAILS&&o.cases->has_band);}
 {LabRequirementOutcome o=judge(&s,close,res);show("limit 0.3752 (inside the band)",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_BAND_STRADDLES);}
 {LabRequirementOutcome o=judge(&s,none,NULL);show("limit 0.30, nothing solved",&o);CHECK(o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases->why==LAB_WHY_NO_RESULT);}
 /* a level that disagrees with the others, an unbalanced work, an unknown stability, a bifurcation: UNDETERMINED, never FAILS */
 {LabVerificationResult copy=*res;copy.study.levels[0].collapse_event=LAB_COLLAPSE_NO_EVENT;copy.study.levels[0].collapse_flags=LAB_COLLAPSE_LOWER_BOUND|LAB_COLLAPSE_PATH_COMPLETE;
  LabRequirementOutcome o=judge(&s,hard,&copy);show("a level without event among limit points",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED);}
 {LabVerificationResult copy=*res;copy.study.levels[2].collapse_balance=.05;LabRequirementOutcome o=judge(&s,hard,&copy);show("work balance 5 % at a level",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_STATUS_NOT_ACCEPTED);}
 {LabVerificationResult copy=*res;copy.study.levels[1].collapse_flags|=LAB_COLLAPSE_STABILITY_UNKNOWN;LabRequirementOutcome o=judge(&s,easy,&copy);show("stability unknown at a level",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_STATUS_NOT_ACCEPTED);}
 {LabVerificationResult copy=*res;for(size_t i=0;i<3;i++){copy.study.levels[i].collapse_event=LAB_COLLAPSE_BIFURCATION;copy.study.levels[i].collapse_flags=(copy.study.levels[i].collapse_flags&~LAB_COLLAPSE_CONFIRMED)|LAB_COLLAPSE_LOWER_BOUND;copy.study.levels[i].value=.2+.0001*i;}
  LabRequirementOutcome o=judge(&s,easy,&copy);show("a bifurcation at 0.2 against a limit of 0.30",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED&&o.cases->why==LAB_WHY_STATUS_NOT_ACCEPTED);
  LabId low=requirement(&s,.15,LAB_REQ_AT_LEAST,true);o=judge(&s,low,&copy);show("... against a limit of 0.15 (stable beyond it)",&o);CHECK(o.verdict==LAB_VERDICT_MEETS&&o.cases->lower_bound&&!o.cases->has_band);
  bool lower=false;for(unsigned i=0;i<o.cases->scope.verified_count;i++)lower|=o.cases->scope.verified[i]==LAB_SCOPE_COLLAPSE_LOWER_BOUND;CHECK(lower);}
 {LabVerificationResult copy=*res;for(size_t i=0;i<3;i++){copy.study.levels[i].collapse_kappa=.004*pow(2.2,i);copy.study.levels[i].collapse_limit=.02;}
  LabRequirementOutcome o=judge(&s,easy,&copy);show("plastic strain doubling per level toward its allowable",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED);}
 /* the definitions that are refused */
 CHECK(!requirement(&s,.3,LAB_REQ_AT_MOST,true));   /* a capacity is at least */
 lab_verification_destroy(res);reduced_free(&s.f);
 /* ---------------- a path stopped before any event: a lower bound ---------------- */
 puts("a path stopped at load factor 0.30, before the limit point:");
 s=strut(.30,0);res=ladder(&s);
 for(size_t i=0;i<res->study.count;i++){const LabVerificationLevel *l=res->study.levels+i;printf("   level %zu: value %.6f event %u flags %u reached %.6f\n",i,l->value,l->collapse_event,l->collapse_flags,l->collapse_reached);
  CHECK(l->collapse_event==LAB_COLLAPSE_NO_EVENT&&(l->collapse_flags&LAB_COLLAPSE_LOWER_BOUND)&&(l->collapse_flags&LAB_COLLAPSE_PATH_COMPLETE)&&fabs(l->value-.30)<2e-3);}
 {LabId ok=requirement(&s,.25,LAB_REQ_AT_LEAST,true),short_=requirement(&s,.29,LAB_REQ_AT_LEAST,true);
  LabRequirementOutcome o=judge(&s,ok,res);show("limit 0.25 (path reached 0.30 on every mesh)",&o);CHECK(o.verdict==LAB_VERDICT_MEETS&&o.cases->lower_bound&&!o.cases->has_band&&o.confidence==LAB_CONFIDENCE_CONVERGED);
  o=judge(&s,short_,res);show("limit 0.29 (0.30 < 0.29 x 1.05)",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED);
  LabId impossible=requirement(&s,.5,LAB_REQ_AT_LEAST,true);o=judge(&s,impossible,res);show("limit 0.50 (the path never got there)",&o);CHECK(o.verdict==LAB_VERDICT_UNDETERMINED);}   /* never FAILS on a lower bound */
 lab_verification_destroy(res);reduced_free(&s.f);
 /* ---------------- the structural validation of the requirement ---------------- */
 {ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,1);   /* an elastic shell study */
  LabStructuralStudy sd=*lab_structural_study(lab_project(f.editor),f.study);sd.type=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=sd});
  LabRequirement r={.version=1,.quantity=LAB_REQ_COLLAPSE_FACTOR,.sense=LAB_REQ_AT_LEAST,.limit=1,.count=1,.study={f.study}};snprintf(r.name,sizeof r.name,"x");
  LabCommand c={.kind=LAB_SET_REQUIREMENT,.requirement=r};LabResult rs=lab_apply(f.editor,&c);CHECK(rs.code==LAB_INVALID&&strstr(rs.message,"plastic"));
  reduced_free(&f);}
 {double si;char unit[16];CHECK(!lab_requirement_parse_limit(LAB_REQ_COLLAPSE_FACTOR,"3",&si,unit).code&&si==3&&!unit[0]);CHECK(lab_requirement_parse_limit(LAB_REQ_COLLAPSE_FACTOR,"3 MPa",&si,unit).code);}
 puts("PASS collapse requirement: ladder, verdicts, lower bounds, scope, evidence container, refusals");return 0;
}
