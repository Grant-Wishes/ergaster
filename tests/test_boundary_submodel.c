#include "reduced_fixture.h"
#include "lab/submodel.h"
#include "lab/structural_metrics.h"
#include "lab/platform.h"
#include "compute_test.h"
#include <string.h>
static double vnorm(LabVec3 v){return sqrt(lab_dot(v,v));}
static LabId boundary(ReducedFixture *f,LabId source,unsigned kind,double ox,double oy,double oz,double mx,double my,double mz){return reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=source,.kind=kind,.ox=ox,.oy=oy,.oz=oz,.mx=mx,.my=my,.mz=mz,.zone=.02,.provenance="Phase 22 explicit validation fixture"}});}
static void resultants(void){
 for(unsigned rep=0;rep<3;rep++)for(unsigned test=0;test<4;test++){
  ReducedFixture f=reduced_fixture(rep,rep==2?1:0,.12,.02,.03,.002,.002,.015);
  if(rep==0){LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.element_order=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});}
  LabId support=reduced_bc(&f,0,0,rep?63:7);boundary(&f,support,3,0,0,0,0,0,0);
  LabId lid=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=1,.axis=0,.coordinate=.12,.tolerance=1e-9,.x=test==1?0:10,.y=test==1?0:20,.z=test==1?0:-30}});
  LabId bid=boundary(&f,lid,test==3?0:1,.13,.004,-.002,test==0||test==3?0:.4,test==0||test==3?0:.7,test==0||test==3?0:-.6);
  LabStructuralResult *r=reduced_solve(&f);LabBoundaryEvidence e;REQUIRE(!lab_boundary_inspect(r,bid,&e).code);REQUIRE(e.force_error<1e-12&&e.moment_error<1e-12);
  LabResultant F=lab_resultant(lab_structural_nodes(r),lab_structural_node_count(r),lab_structural_components(r),r->force,NULL,(LabVec3){0});
  unsigned char *sel=calloc(lab_structural_node_count(r),1);REQUIRE(sel&&!lab_boundary_select(r,support,sel).code);LabResultant R=lab_resultant(lab_structural_nodes(r),lab_structural_node_count(r),lab_structural_components(r),r->reaction,sel,(LabVec3){0});free(sel);
  double ef=vnorm(lab_add(F.force,R.force))/fmax(1,vnorm(F.force)),em=vnorm(lab_add(F.moment,R.moment))/fmax(1,vnorm(F.moment));printf("resultant rep=%u case=%u force=%.3g moment=%.3g reaction=%.3g/%.3g\n",rep,test,e.force_error,e.moment_error,ef,em);REQUIRE(ef<1e-5&&em<1e-5);
  REQUIRE(lab_boundary_classify(r,f.region,(LabVec3){.115,0,0},NULL)==LAB_HOTSPOT_LOAD);REQUIRE(lab_boundary_classify(r,f.region,(LabVec3){.005,0,0},NULL)==LAB_HOTSPOT_SUPPORT);REQUIRE(lab_boundary_classify(r,f.region,(LabVec3){.06,0,0},NULL)==LAB_HOTSPOT_GLOBAL);
  lab_structural_result_destroy(r);reduced_free(&f);
 }
}
static void rotation_patch(void){
 ReducedFixture f=reduced_fixture(2,1,.12,.02,.03,.002,.002,.015);reduced_bc(&f,0,0,63);reduced_load(&f,6,1,0,0);LabStructuralResult *g=reduced_solve(&f);LabVec3 theta={.01,-.02,.03},translation={.0001,.0002,-.0003};
 for(size_t i=0;i<g->reduced->mesh.node_count;i++){LabVec3 v=lab_add(translation,lab_cross(theta,g->reduced->mesh.nodes[i]));double *u=g->displacement+6*i;u[0]=v.x;u[1]=v.y;u[2]=v.z;u[3]=theta.x;u[4]=theta.y;u[5]=theta.z;}
 double worst=0;for(unsigned k=0;k<3;k++){LabVec3 p={.053,.003,.014+(double)((int)k-1)*.001},u;double offset;REQUIRE(!lab_submodel_map_point(g,f.region,p,1e-8,&u,&offset).code);worst=fmax(worst,vnorm(lab_sub(u,lab_add(translation,lab_cross(theta,p)))));}
 REQUIRE(worst<1e-14);LabVec3 out;REQUIRE(lab_submodel_map_point(g,f.region,(LabVec3){.06,0,0},1e-8,&out,NULL).code);printf("Shell->T10 rigid translation/rotation error %.3g m\n",worst);lab_structural_result_destroy(g);reduced_free(&f);
}
static void submodel(unsigned representation){
 ReducedFixture f=reduced_fixture(representation,1,.12,.02,.03,.003,.003,.006);LabId root=reduced_bc(&f,0,0,63);boundary(&f,root,3,0,0,0,0,0,0);LabId load=reduced_load(&f,6,50,0,0);boundary(&f,load,1,.12,0,0,0,0,0);
 LabStructuralStudy s=lab_structural_defaults();s.element_order=2;s.size=.006;s.tolerance=1e-9;LabId local=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 LabId region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=local,.part=1,.material=f.material,.temperature=293.15}});
 LabId sub=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel={.study=local,.global_study=f.study,.region=region,.global_region=f.region,.begin=.5,.end=.75,.mapping_tolerance=.0016,.name="Axial local section"}});
 LabStructuralResult *g=reduced_solve(&f),*r=NULL;LabResult status=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,&r);if(status.code)fprintf(stderr,"submodel: %s\n",status.message);REQUIRE(!status.code&&r&&r->submodel&&r->submodel->mapped_nodes>0);
 printf("local backend %s\n",lab_compute_backend_name(r->compute.backend));
 printf("local nodes %zu elements %zu raw %.6g Pa interface errors %.4g/%.4g %.4g/%.4g\n",r->mesh.node_count,r->mesh.element_count,r->diagnostics.maximum_stress,r->submodel->force_discrepancy[0],r->submodel->moment_discrepancy[0],r->submodel->force_discrepancy[1],r->submodel->moment_discrepancy[1]);
 REQUIRE(r->submodel->force_discrepancy[0]<.12&&r->submodel->force_discrepancy[1]<.12);
 for(size_t i=0;i<r->mesh.node_count;i++)REQUIRE(r->mesh.nodes[i].x>=.06-1e-12&&r->mesh.nodes[i].x<=.09+1e-12);
 LabStructuralLoad changed=*lab_structural_load(lab_project(f.editor),load);changed.x=51;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=load,.structural_load=changed});LabStructuralResult *bad=NULL;status=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,&bad);REQUIRE(status.code==LAB_CONFLICT&&!bad&&strstr(status.message,"SUBMODEL_STALE"));
 lab_structural_result_destroy(r);lab_structural_result_destroy(g);reduced_free(&f);
}
static void saint_venant(void){
 double mean[2],peak[2],disp[2];for(unsigned k=0;k<2;k++){
  ReducedFixture f=reduced_fixture(0,0,.08,.01,.01,0,0,.005);LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.element_order=2;study.tolerance=1e-9;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});reduced_bc(&f,0,0,7);
  LabId load=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=k?1:3,.axis=0,.coordinate=.08,.px=.08,.tolerance=1e-8,.x=10}});if(k)boundary(&f,load,1,.08,0,0,0,0,0);
  LabStructuralResult *r=reduced_solve(&f);double lo[3]={.03,-.006,-.006},hi[3]={.05,.006,.006};LabStressRegion region;REQUIRE(!lab_structural_stress_region(r,0,1,95,lo,hi,&region).code);mean[k]=region.mean;peak[k]=r->diagnostics.maximum_stress;uint64_t nodes;REQUIRE(!lab_structural_region_displacement(r,0,lo,hi,disp+k,&nodes).code);lab_structural_result_destroy(r);reduced_free(&f);
 }
 printf("Saint-Venant point/distributed: mean %.9g/%.9g Pa, displacement %.9g/%.9g m, raw peak %.9g/%.9g Pa\n",mean[0],mean[1],disp[0],disp[1],peak[0],peak[1]);REQUIRE(fabs(mean[0]/mean[1]-1)<.03);REQUIRE(fabs(disp[0]/disp[1]-1)<.03);REQUIRE(peak[0]>1.5*peak[1]);
}
static void support_kinematics(void){
 LabVec3 nodes[2]={{0,0,0},{0,.02,.03}};unsigned char selected[2]={1,1},fixed[12]={0};double u[12]={0};LabStructuralBC bc={.x=.001,.ry=.02,.axis=1};LabStructuralBoundary b={.kind=6};REQUIRE(!lab_boundary_support(&b,&bc,nodes,2,6,selected,fixed,u).code);REQUIRE(fabs(u[6]-.0016)<1e-15&&u[10]==.02);for(unsigned i=0;i<12;i++)REQUIRE(fixed[i]);memset(fixed,0,sizeof fixed);b.kind=5;REQUIRE(!lab_boundary_support(&b,&bc,nodes,2,6,selected,fixed,u).code);for(unsigned i=0;i<12;i++)REQUIRE(fixed[i]==(i%6==1));memset(fixed,0,sizeof fixed);b.kind=4;REQUIRE(!lab_boundary_support(&b,&bc,nodes,2,6,selected,fixed,u).code);for(unsigned i=0;i<12;i++)REQUIRE(fixed[i]==(i%6<3));
}
static void interior_pad(void){
 for(unsigned rep=0;rep<=2;rep+=2){ReducedFixture f=reduced_fixture(rep,0,.12,.01,.004,0,0,.01);LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.element_order=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});reduced_bc(&f,0,0,rep?63:7);double z=rep?0:.002;
  LabId load=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=4,.px=.053,.pz=z,.hx=.001,.hy=.001,.hz=1e-10,.tolerance=1e-8,.z=-1}});LabId id=boundary(&f,load,1,.053,0,z,.01,0,0);LabStructuralBoundary b=*lab_structural_boundary(lab_project(f.editor),id);b.surface=rep?1:0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.id=id,.structural_boundary=b});LabStructuralResult *r=reduced_solve(&f);LabBoundaryEvidence ev;REQUIRE(!lab_boundary_inspect(r,id,&ev).code);printf("Interior pad rep %u measure %.12g error %.3g/%.3g\n",rep,ev.measure,ev.force_error,ev.moment_error);REQUIRE(fabs(ev.measure/4e-6-1)<1e-8&&ev.force_error<1e-10&&ev.moment_error<1e-10);lab_structural_result_destroy(r);b.kind=2;b.mx=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.id=id,.structural_boundary=b});r=reduced_solve(&f);lab_structural_result_destroy(r);LabStructuralLoad tensile=*lab_structural_load(lab_project(f.editor),load);tensile.z=1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=load,.structural_load=tensile});r=NULL;LabResult rejected=lab_structural_solve_compute(lab_project(f.editor),f.cad,f.study,NULL,NULL,LAB_COMPUTE_CPU,&r);REQUIRE(rejected.code&&!r&&strstr(rejected.message,"LOAD_TRANSFER_INVALID"));reduced_free(&f);
 }
}
int main(void){setvbuf(stdout,NULL,_IONBF,0);resultants();rotation_patch();submodel(1);submodel(2);saint_venant();support_kinematics();interior_pad();puts("Phase 22 boundary/submodel: PASS");}
