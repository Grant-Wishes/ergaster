#include "reduced_fixture.h"
#include "lab/structural_metrics.h"
#include "lab/mode_tracking.h"
#include "lab/cross_fidelity.h"
#include "lab/verification.h"
#include "lab/submodel.h"
#include <string.h>
static long fail_after=-1;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
static bool cancel(void *p){(void)p;return true;}
static void reused_failures(void){
 for(unsigned representation=1;representation<=2;representation++){
  ReducedFixture f=reduced_fixture(representation,0,.2,.02,.01,0,0,.1);reduced_bc(&f,0,0,63);LabId load=reduced_load(&f,0,0,0,-1);
  LabStructuralWorkspace *workspace=lab_structural_workspace_create();REQUIRE(workspace);LabStructuralResult *r=NULL;
  REQUIRE(!lab_structural_solve_reusing(workspace,lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,NULL,NULL,&r).code);double displacement=r->diagnostics.maximum_displacement;lab_structural_result_destroy(r);r=NULL;
  LabStructuralLoad force=*lab_structural_load(lab_project(f.editor),load);force.z=-2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=load,.structural_load=force});
  REQUIRE(!lab_structural_solve_reusing(workspace,lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,NULL,NULL,&r).code);REQUIRE(r->solver.assembly_reused&&r->solver.reused&&fabs(r->diagnostics.maximum_displacement/displacement-2)<1e-7);lab_structural_result_destroy(r);r=NULL;
  LabStructuralSection section=*lab_structural_section(lab_project(f.editor),f.section);section.width*=1.1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.id=f.section,.structural_section=section});
  REQUIRE(!lab_structural_solve_reusing(workspace,lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,NULL,NULL,&r).code);REQUIRE(!r->solver.assembly_reused);lab_structural_result_destroy(r);r=NULL;
  REQUIRE(lab_structural_solve_reusing(workspace,lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,cancel,NULL,&r).code==LAB_CANCELLED&&!r);
  bool completed=false;unsigned failures=0;
  for(long i=0;i<1000&&!completed;i++){
   REQUIRE(!lab_structural_solve_reusing(workspace,lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,NULL,NULL,&r).code);lab_structural_result_destroy(r);r=NULL;
   fail_after=i;LabResult status=lab_structural_solve_reusing(workspace,lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,NULL,NULL,&r);fail_after=-1;
   if(status.code){REQUIRE(status.code==LAB_OOM&&!r);failures++;}else completed=true;lab_structural_result_destroy(r);r=NULL;
  }
  REQUIRE(completed);printf("PASS representation %u reused state faults %u, RHS reuse, section invalidation, cancellation recovery\n",representation,failures);lab_structural_workspace_destroy(workspace);reduced_free(&f);
 }
}
/* Evidence derivation under allocation faults: stress regions, recovery, mode sampling, cross-fidelity and a full
   tracked-mode refinement study either complete or fail cleanly with LAB_OOM; no project is corrupted. */
static void evidence_failures(void){
 const double lo[3]={-1,-1,-1},hi[3]={1,1,1};unsigned failures=0;
 ReducedFixture b=reduced_fixture(1,1,.25,.04,.03,.002,.003,.05);reduced_bc(&b,0,0,63);reduced_wall_resultant(&b,.002,.003,0,-1000);
 ReducedFixture f=reduced_fixture(2,1,.25,.04,.03,.002,.003,.025);reduced_bc(&f,0,0,63);reduced_wall_resultant(&f,.002,.003,0,-1000);
 LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.type=3;study.modes=3;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});
 LabStructuralResult *beam=reduced_solve(&b),*shell=reduced_solve(&f);
 for(unsigned which=0;which<5;which++){
  bool complete=false;
  for(long i=0;i<400&&!complete;i++){
   LabResult status;LabStressRegion region;LabModeSet set;double indicator;LabCrossFidelity report;LabShellCornerStress (*corners)[4]=NULL;
   LabFidelityRequest request={.result={beam,shell,NULL},.axis=2,.section_lo={.2499,-1,-1},.section_hi={.2501,1,1},.stress_lo={.02,-1,-1},.stress_hi={.2,1,1}};
   if(which==2)corners=calloc(shell->reduced->mesh.element_count,sizeof *corners);
   fail_after=i;
   switch(which){
    case 0:status=lab_structural_stress_region(shell,0,2,95,lo,hi,&region);break;
    case 1:status=lab_shell_recovery_error(shell,&indicator);break;
    case 2:status=corners?lab_shell_recover_corners(shell,corners):(LabResult){.code=LAB_OOM};break;
    case 3:status=lab_mode_sample(shell,&set);break;
    default:status=lab_cross_fidelity(&request,&report);
   }
   fail_after=-1;
   if(status.code){REQUIRE(status.code==LAB_OOM);failures++;}else{complete=true;if(which==3)lab_mode_set_free(&set);}
   free(corners);
  }
  REQUIRE(complete);
 }
 /* A whole tracked-mode refinement study under faults. */
 LabVerificationDefinition d={.version=1,.domain=0,.target=f.study,.levels=3,.metric=6,.initial=.1,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=.05,.name="faults"};
 LabId id=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=d});uint64_t revision=lab_project_revision(lab_project(f.editor));bool complete=false;
 for(long i=0;i<6000&&!complete;i+=7){
  LabVerificationResult *r=NULL;fail_after=i;LabResult status=lab_verification_execute_compute(lab_project(f.editor),id,NULL,NULL,1000,LAB_COMPUTE_CPU,&r);fail_after=-1;
  if(status.code){REQUIRE(!r&&(status.code==LAB_OOM||status.code==LAB_FEM_NONCONVERGENCE||status.code==LAB_INVALID));failures++;}else{complete=true;lab_verification_destroy(r);}
  REQUIRE(lab_project_revision(lab_project(f.editor))==revision);
 }
 REQUIRE(complete);
 lab_structural_result_destroy(beam);lab_structural_result_destroy(shell);reduced_free(&b);reduced_free(&f);
 printf("PASS evidence derivation (regions, recovery, mode sampling, cross-fidelity, tracked refinement) clean under %u allocation faults\n",failures);
}
/* Open-section evidence under allocation faults: the beam sampled on the shell wall grid, the modal pairing and the open-section comparison (Vlasov reference,
   declared idealization) either complete or fail cleanly with LAB_OOM, and the mode-cluster primitives reject their bad input without touching memory they do not own. */
static void open_section_failures(void){
 ReducedFixture f[2];LabStructuralResult *stat[2],*modal[2];unsigned failures=0;
 for(unsigned rep=1;rep<=2;rep++){
  ReducedFixture *x=f+rep-1;*x=reduced_fixture(rep,2,.25,.04,.04,.003,.003,.02);reduced_bc(x,0,0,63);
  reduced_apply(x->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=x->study,.region=x->region,.selector=4,.type=6,.tolerance=1e-6,.px=.25,.hx=1e-6,.hy=.0015+1e-7,.hz=.02,.z=-1000}});
  stat[rep-1]=reduced_solve(x);
  LabStructuralStudy s=*lab_structural_study(lab_project(x->editor),x->study);s.type=1;s.modes=4;reduced_apply(x->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=x->study,.structural_study=s});
  modal[rep-1]=reduced_solve(x);REQUIRE(modal[rep-1]->mode_count==4);
 }
 for(unsigned which=0;which<2;which++){
  bool complete=false;
  for(long i=0;i<3000&&!complete;i++){
   LabResult status;LabModeSet set;LabCrossFidelity report;
   LabFidelityRequest request={.result={stat[0],stat[1],NULL},.modal={modal[0],modal[1]},.axis=2,.section_lo={.2499,-1,-1},.section_hi={.2501,1,1},.stress_lo={.04,-1,-1},.stress_hi={.2,1,1}};
   fail_after=i;
   status=which==0?lab_mode_sample_walls(modal[0],&set):lab_cross_fidelity(&request,&report);
   fail_after=-1;
   if(status.code){REQUIRE(status.code==LAB_OOM);failures++;}else{complete=true;if(which==0)lab_mode_set_free(&set);else REQUIRE(report.open_section&&report.pair_count>0&&report.mismatches==0);}
  }
  REQUIRE(complete);
 }
 /* Bad input to the subspace primitives. */
 LabModeSet a,b;REQUIRE(!lab_mode_sample(modal[1],&a).code&&!lab_mode_sample_walls(modal[0],&b).code&&a.samples==b.samples);
 const unsigned two[2]={0,1},nine[9]={0,1,2,3,0,1,2,3,0};double mn,mean;unsigned ra,rb;
 REQUIRE(lab_mode_subspace(&a,two,2,&b,two,2,&mn,&mean,&ra,&rb).code==LAB_OK&&mn>=0&&mn<=1&&ra>=1&&rb>=1);
 REQUIRE(lab_mode_subspace(&a,nine,9,&b,two,2,&mn,&mean,&ra,&rb).code==LAB_INVALID&&lab_mode_subspace(&a,two,0,&b,two,2,&mn,&mean,&ra,&rb).code==LAB_INVALID&&lab_mode_subspace(NULL,two,2,&b,two,2,&mn,&mean,&ra,&rb).code==LAB_INVALID);
 const unsigned out_of_range[1]={99};REQUIRE(lab_mode_subspace(&a,out_of_range,1,&b,two,2,&mn,&mean,&ra,&rb).code==LAB_INVALID&&lab_mode_capture(&a,out_of_range,1,&b,0)==0&&lab_mode_capture(&a,two,2,&b,99)==0&&lab_mode_capture(NULL,two,2,&b,0)==0);
 lab_mode_set_free(&a);lab_mode_set_free(&b);
 for(unsigned k=0;k<2;k++){lab_structural_result_destroy(stat[k]);lab_structural_result_destroy(modal[k]);reduced_free(f+k);}
 printf("PASS open-section evidence (wall-grid sampling, modal pairing, open-section comparison, subspace input checks) clean under %u allocation faults\n",failures);
}
static void transfer_failures(void){
 ReducedFixture f=reduced_fixture(2,1,.03,.012,.016,.002,.002,.006);reduced_bc(&f,0,0,63);reduced_load(&f,6,0,0,-1);
 LabStructuralStudy settings=lab_structural_defaults();settings.element_order=2;settings.size=.006;
 LabId local=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=settings});LabId region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=local,.part=1,.material=f.material,.temperature=293.15}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=local,.region=region,.selector=1,.axis=0,.coordinate=0,.mask=7,.tolerance=1e-9}});
 LabId sub=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel={.study=local,.region=region,.global_study=f.study,.global_region=f.region,.begin=0,.end=.6,.mapping_tolerance=1e-8,.cut_policy=2,.name="transfer allocation faults"}});
 LabStructuralResult *g=reduced_solve(&f),*r=NULL;REQUIRE(!lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,LAB_COMPUTE_CPU,NULL,NULL,&r).code);
 unsigned char *fixed=calloc(r->diagnostics.dofs,1);REQUIRE(fixed);bool complete=false;unsigned failures=0;
 for(long i=0;i<1000&&!complete;i++){
  free(r->submodel);r->submodel=NULL;memset(fixed,0,r->diagnostics.dofs);memset(r->force,0,r->diagnostics.dofs*sizeof(double));memset(r->displacement,0,r->diagnostics.dofs*sizeof(double));
  fail_after=i;LabResult status=lab_submodel_apply(lab_project(f.editor),g,r,fixed);fail_after=-1;
  if(status.code){if(status.code!=LAB_OOM)fprintf(stderr,"transfer fault %ld: %s\n",i,status.message);REQUIRE(status.code==LAB_OOM);failures++;}else complete=true;
 }
 REQUIRE(complete&&failures>0);free(fixed);lab_structural_result_destroy(r);lab_structural_result_destroy(g);reduced_free(&f);printf("PASS transfer provenance, cut selection and mixed quadrature under %u allocation faults; junction projection uses bounded stack storage\n",failures);
}
int main(void){
 transfer_failures();reused_failures();evidence_failures();open_section_failures();unsigned failures=0;
 for(unsigned representation=1;representation<=2;representation++){
  ReducedFixture f=reduced_fixture(representation,0,.2,.02,.01,0,0,.1);reduced_bc(&f,0,0,63);reduced_load(&f,0,-1,0,0);
  LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.type=3;study.modes=1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});
  REQUIRE(!lab_cad_update(f.cad,lab_project(f.editor)).code);uint64_t revision=lab_project_revision(lab_project(f.editor));bool complete=false;
  for(long i=0;i<2500&&!complete;i++){
   LabStructuralResult *r=NULL;fail_after=i;LabResult status=lab_structural_solve(lab_project(f.editor),f.cad,f.study,NULL,&r);fail_after=-1;
   if(status.code){if(status.code!=LAB_OOM)fprintf(stderr,"fault %u/%ld %s\n",representation,i,status.message);REQUIRE(status.code==LAB_OOM&&!r);failures++;}else complete=true;
   lab_structural_result_destroy(r);REQUIRE(lab_project_revision(lab_project(f.editor))==revision);
  }
  REQUIRE(complete);LabStructuralResult *r=NULL;REQUIRE(lab_structural_solve_controlled(lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,cancel,NULL,&r).code==LAB_CANCELLED&&!r);
  r=reduced_solve(&f);char directory[]="tmp/phase18/fault-XXXXXX",path[256],binary[300];REQUIRE(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);REQUIRE(!lab_structural_store(r,path).code);
  complete=false;for(long i=0;i<1000&&!complete;i++){LabStructuralResult *copy=NULL;fail_after=i;LabResult status=lab_structural_load_result(path,&copy);fail_after=-1;if(status.code){REQUIRE(status.code==LAB_OOM&&!copy);failures++;}else complete=true;lab_structural_result_destroy(copy);}REQUIRE(complete);
  snprintf(binary,sizeof binary,"%s/results.bin",path);FILE *file=fopen(binary,"rb");REQUIRE(file&&!fseek(file,0,SEEK_END));long bytes=ftell(file);REQUIRE(bytes>0&&bytes<1000000&&!fseek(file,0,SEEK_SET));unsigned char *original=malloc((size_t)bytes),*mutation=malloc((size_t)bytes);REQUIRE(original&&mutation&&fread(original,1,(size_t)bytes,file)==(size_t)bytes&&!fclose(file));
  for(unsigned i=0;i<96;i++){memcpy(mutation,original,(size_t)bytes);mutation[(i*101)%(size_t)bytes]^=(unsigned char)(1u<<(i%8));file=fopen(binary,"wb");REQUIRE(file&&fwrite(mutation,1,(size_t)bytes,file)==(size_t)bytes&&!fclose(file));LabStructuralResult *copy=NULL;REQUIRE(lab_structural_load_result(path,&copy).code&&!copy);}
  free(original);free(mutation);lab_structural_result_destroy(r);
  LabStructuralSection section=*lab_structural_section(lab_project(f.editor),f.section);section.height=-1;REQUIRE(lab_apply(f.editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.id=f.section,.structural_section=section}).code);REQUIRE(lab_project_revision(lab_project(f.editor))==revision);
  reduced_free(&f);
 }
 printf("PASS reduced structural allocation faults %u; cancellation; immutable definition; buckling result roundtrip and 192 binary mutations\n",failures);
}
