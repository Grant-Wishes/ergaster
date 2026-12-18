#include "reduced_fixture.h"
#include "lab/compute_result.h"
#include "lab/platform.h"
#include <string.h>
int main(int argc,char **argv){
 LabComputeDevice device={0};LabComputeStatus discovery=lab_compute_device(&device);
 bool checking=argc>1&&!strcmp(argv[1],"--check");
 if(argc>1&&!checking){
  double h=strtod(argv[1],NULL);unsigned type=argc>3?(unsigned)strtoul(argv[3],NULL,10):0;LabComputeBackend backend=argc>2&&!strcmp(argv[2],"cuda")?LAB_COMPUTE_CUDA:argc>2&&!strcmp(argv[2],"auto")?LAB_COMPUTE_AUTO:LAB_COMPUTE_CPU;
  unsigned representation=argc>4?(unsigned)strtoul(argv[4],NULL,10):2;
  ReducedFixture f=reduced_fixture(representation,1,.25,.04,.05,.0014,.0014,h);reduced_bc(&f,0,0,63);reduced_load(&f,0,representation==1&&type==3?-1000:0,0,representation==1&&type==3?0:-1000);
  LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=type;s.modes=1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
  double start=lab_monotonic_seconds();LabStructuralResult *r=NULL;LabResult status=lab_structural_solve_compute(lab_project(f.editor),f.cad,f.study,NULL,NULL,backend,&r);
  if(status.code){fprintf(stderr,"%s\n",status.message);reduced_free(&f);return 1;}
  printf("h %.6g type %u backend %s dofs %zu elements %zu total %.9g mesh %.9g assembly %.9g solve %.9g recovery %.9g iterations %u residual %.9g memory %zu device_peak %zu displacement %.9g eigen %.9g\n",h,type,lab_compute_backend_name(r->compute.backend),r->diagnostics.dofs,lab_structural_element_count(r),lab_monotonic_seconds()-start,r->diagnostics.mesh_seconds,r->diagnostics.assembly_seconds,r->diagnostics.linear_seconds,r->diagnostics.recovery_seconds,r->diagnostics.iterations,r->diagnostics.residual,r->diagnostics.memory,r->compute.peak_bytes,r->diagnostics.maximum_displacement,r->mode_count?(type==3?r->reduced->factors[0]:r->frequencies[0]):0);
  lab_structural_result_destroy(r);reduced_free(&f);return 0;
 }
 if(discovery.code||!device.available){puts("SKIP optional CUDA beam/shell equivalence: unavailable");return 0;}
 for(unsigned representation=1;representation<=2;representation++)for(unsigned type=0;type<=3;type++){
  if(type==2)continue;
  ReducedFixture f=checking?reduced_fixture(representation,0,.1,.05,.005,0,0,.05):reduced_fixture(representation,1,.25,.04,.03,.002,.002,.025);reduced_bc(&f,0,0,63);reduced_load(&f,0,-100,0,0);
  LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=type;s.modes=1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
  LabStructuralResult *cpu=reduced_solve(&f),*gpu=NULL;LabResult status=lab_structural_solve_compute(lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CUDA,&gpu);if(status.code)fprintf(stderr,"GPU %s\n",status.message);REQUIRE(!status.code&&gpu);
  LabBackendEquivalence evidence;
  if(type){double a=type==3?cpu->reduced->factors[0]:cpu->frequencies[0],b=type==3?gpu->reduced->factors[0]:gpu->frequencies[0];REQUIRE(fabs(a/b-1)<1e-6);REQUIRE(gpu->mode_residuals[0]<1e-6);}
  else{REQUIRE(!lab_compute_equivalence(cpu->displacement,gpu->displacement,cpu->diagnostics.dofs,1e-10,1e-6,&evidence).code);REQUIRE(evidence.passed);REQUIRE(gpu->diagnostics.residual<=1e-8);}
  printf("PASS representation %u type %u CPU/CUDA FP64\n",representation,type);
  lab_structural_result_destroy(cpu);lab_structural_result_destroy(gpu);reduced_free(&f);
 }
 /* Phase 19: wall-resultant loading (type 6, box selector) takes the same CPU/CUDA solve path. */
 if(!checking){
  ReducedFixture f=reduced_fixture(2,1,.25,.04,.03,.002,.002,.025);reduced_bc(&f,0,0,63);reduced_wall_resultant(&f,.002,.002,0,-1000);
  LabStructuralResult *cpu=reduced_solve(&f),*gpu=NULL;LabResult status=lab_structural_solve_compute(lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CUDA,&gpu);if(status.code)fprintf(stderr,"GPU %s\n",status.message);REQUIRE(!status.code&&gpu);
  LabBackendEquivalence evidence;REQUIRE(!lab_compute_equivalence(cpu->displacement,gpu->displacement,cpu->diagnostics.dofs,1e-10,1e-6,&evidence).code&&evidence.passed&&gpu->diagnostics.residual<=1e-8);
  double sum=0;for(size_t i=0;i<gpu->reduced->mesh.node_count;i++)sum+=gpu->force[6*i+2];REQUIRE(fabs(sum+1000)<1e-9);
  puts("PASS wall-resultant shell static CPU/CUDA FP64");lab_structural_result_destroy(cpu);lab_structural_result_destroy(gpu);reduced_free(&f);
 }
}
