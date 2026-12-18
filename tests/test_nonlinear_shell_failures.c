#include "reduced_fixture.h"
#include "lab/nonlinear.h"
static long fault=-1;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fault<0)return false;if(fault--==0){fault=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t s){return fail()?NULL:__real_calloc(n,s);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
static unsigned accepted,rejected;static bool stop;
static void progress(void *unused,const LabNonlinearIncrement *v){(void)unused;accepted+=v->accepted;rejected+=!v->accepted;}
static bool cancel(void *unused){(void)unused;return stop&&accepted>0;}
static LabResult run(ReducedFixture *f,LabStructuralResult **r){return lab_structural_solve_observed(lab_project(f->editor),f->cad,f->study,NULL,NULL,cancel,NULL,progress,NULL,r);}
int main(void){
 ReducedFixture f=reduced_fixture(2,0,.1,.1,.01,0,0,.1);reduced_bc(&f,0,0,63);LabId load_id=reduced_load(&f,6,0,0,100);
 LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f.study);n.geometric=1;n.initial_step=.5;n.maximum_step=.5;LabId settings=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
 LabStructuralResult *r=NULL;LabResult st=run(&f,&r);REQUIRE(!st.code&&r);double expected=r->diagnostics.maximum_displacement;lab_structural_result_destroy(r);r=NULL;
 uint64_t revision=lab_project_revision(lab_project(f.editor));bool complete=false;unsigned failures=0;
 for(long i=0;i<2000&&!complete;i++){fault=i;st=run(&f,&r);fault=-1;if(st.code){if(st.code!=LAB_OOM)fprintf(stderr,"fault %ld: %s\n",i,st.message);REQUIRE(st.code==LAB_OOM&&!r);failures++;}else{REQUIRE(fabs(r->diagnostics.maximum_displacement/expected-1)<1e-12);complete=true;}lab_structural_result_destroy(r);r=NULL;REQUIRE(lab_project_revision(lab_project(f.editor))==revision);}
 REQUIRE(complete&&failures>10);printf("nonlinear shell allocation failures %u: PASS\n",failures);
 accepted=rejected=0;stop=true;st=run(&f,&r);REQUIRE(st.code==LAB_CANCELLED&&!r&&accepted>0);stop=false;REQUIRE(lab_project_revision(lab_project(f.editor))==revision);puts("cancel after accepted increment: PASS");
 n.iterations=2;n.initial_step=.5;n.minimum_step=.25;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=settings,.structural_nonlinear=n});revision=lab_project_revision(lab_project(f.editor));accepted=rejected=0;st=run(&f,&r);REQUIRE(st.code==LAB_NONLINEAR_STEP_TOO_SMALL&&!r&&rejected>0&&lab_project_revision(lab_project(f.editor))==revision);
 n.iterations=30;n.minimum_step=1e-5;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=settings,.structural_nonlinear=n});st=run(&f,&r);REQUIRE(!st.code&&fabs(r->diagnostics.maximum_displacement/expected-1)<1e-12);lab_structural_result_destroy(r);r=NULL;puts("failed increments, rollback, clean repeat: PASS");
 /* Phase 25A: J2 is supported by the nonlinear shell (layered). What stays refused: branch switching of an arc-length study whose material is plastic (the secondary path of an elastoplastic structure is not that of the elastic tangent) */
 LabStructuralPlastic plastic={.material=f.material,.yield=250e6,.hardening=1e9,.plastic_limit=.1};LabId plastic_id=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic=plastic});
 {LabStructuralNonlinear arc=n;arc.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;arc.arc_lambda_target=1;arc.arc_branch_switch=1;
  REQUIRE(lab_apply(f.editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=settings,.structural_nonlinear=arc}).code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION);
  arc.arc_branch_switch=0;REQUIRE(!lab_apply(f.editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=settings,.structural_nonlinear=arc}).code);
  REQUIRE(lab_apply(f.editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=settings,.structural_nonlinear=n}).code==LAB_OK);}
 REQUIRE(!lab_apply(f.editor,&(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=plastic_id}).code);
 LabStructuralContact contact={.study=f.study,.region=f.region,.selector=1,.axis=0,.coordinate=.1,.tolerance=1e-9,.nx=1,.offset=.1};REQUIRE(lab_apply(f.editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_CONTACT,.structural_contact=contact}).code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION);
 LabStructuralLoad moment=*lab_structural_load(lab_project(f.editor),load_id);moment.type=4;moment.z=1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=load_id,.structural_load=moment});st=run(&f,&r);REQUIRE(st.code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION&&!r&&strstr(st.message,"couples"));
 reduced_free(&f);
 f=reduced_fixture(2,2,.1,.02,.03,.002,.003,.02);reduced_bc(&f,0,0,63);reduced_load(&f,6,1,0,0);s=*lab_structural_study(lab_project(f.editor),f.study);s.type=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});st=run(&f,&r);REQUIRE(st.code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION&&!r&&strstr(st.message,"offset"));
 reduced_free(&f);puts("nonlinear shell explicit J2/contact/couple/offset scope rejection: PASS");puts("nonlinear shell failure paths: PASS");return 0;
}
