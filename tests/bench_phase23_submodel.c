/* Matched native CAD / material / remote end resultant / fixed-end studies.
   This executable measures evidence; it does not turn a completed solve into certification. */
#include "reduced_fixture.h"
#include "lab/submodel.h"
#include "lab/structural_metrics.h"
#include "lab/platform.h"
#include "compute_test.h"
#include <string.h>
static bool pad_fixture=false;
static double norm(LabVec3 p){return sqrt(lab_dot(p,p));}
static void support(ReducedFixture *f,LabId study,LabId region,unsigned mask){
 LabId id=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=pad_fixture?4:1,.axis=0,.coordinate=0,.px=.003,.hx=.003,.hy=f->width/2,.hz=f->height/2,.mask=mask,.tolerance=1e-9}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=id,.kind=3,.zone=.006,.provenance="Phase 23 matched fixed end"}});
}
static void load(ReducedFixture *f,LabId study,LabId region,double force,double moment){
 LabId id=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=pad_fixture?4:1,.axis=0,.coordinate=f->length,.px=f->length-.003,.hx=.003,.hy=f->width/2,.hz=f->height/2,.tolerance=1e-9,.z=force}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=id,.kind=1,.surface=pad_fixture&&lab_structural_study(lab_project(f->editor),study)->idealization==2?1:0,.ox=f->length,.my=moment,.zone=.006,.provenance="Phase 23 matched remote force and moment"}});
}
static LabStructuralResult *solve(ReducedFixture *f){LabStructuralResult *r=NULL;LabResult st=lab_structural_solve_compute(lab_project(f->editor),f->cad,f->study,NULL,NULL,test_compute_backend(),&r);if(st.code)fprintf(stderr,"reference/global: %s\n",st.message);return r;}
static LabVec3 sample_u(const LabStructuralResult *r,LabVec3 point){
 for(size_t i=0;i<r->mesh.element_count;i++){
  const LabFemTet *t=r->mesh.elements+i;LabVec3 p[4];for(unsigned j=0;j<4;j++)p[j]=r->mesh.nodes[t->node[j]];
  LabVec3 a=lab_sub(p[1],p[0]),b=lab_sub(p[2],p[0]),c=lab_sub(p[3],p[0]),v=lab_sub(point,p[0]);double det=lab_dot(a,lab_cross(b,c)),l[4];
  l[1]=lab_dot(v,lab_cross(b,c))/det;l[2]=lab_dot(a,lab_cross(v,c))/det;l[3]=lab_dot(a,lab_cross(b,v))/det;l[0]=1-l[1]-l[2]-l[3];bool inside=true;for(unsigned j=0;j<4;j++)inside=inside&&l[j]>=-1e-9&&l[j]<=1+1e-9;if(!inside)continue;
  double n[10],g[10][3],volume;REQUIRE(!lab_fem_shape(p,2,l,n,g,&volume).code);LabVec3 u={0};for(unsigned j=0;j<10;j++){const double *d=r->displacement+3*t->node[j];u=lab_add(u,lab_mul((LabVec3){d[0],d[1],d[2]},n[j]));}return u;
 }REQUIRE(false);return (LabVec3){0};
}
static void metric(const char *kind,unsigned family,unsigned case_id,unsigned role,unsigned cut,unsigned parent,double h,double seconds,const LabStructuralResult *r,const LabStructuralResult *ref){
 double x=role?.012:.048;/* fixed physical paths, independent of cuts and meshes */
 LabVec3 a={x,family?.002:0,family?.006:-.002},b={x,family?.002:0,family?.008:.002};
 LabStressLinearization path,reference;LabResult st=lab_structural_linearize(r,a,b,64,&path);REQUIRE(!st.code);
 LabVec3 point=lab_mul(lab_add(a,b),.5),u=sample_u(r,point);double se=0,ue=0;if(ref){REQUIRE(!lab_structural_linearize(ref,a,b,64,&reference).code);LabVec3 ur=sample_u(ref,point);se=fabs(path.linearized_vm/reference.linearized_vm-1);ue=norm(lab_sub(u,ur))/fmax(norm(ur),1e-30);}
 double jump=r->submodel?r->submodel->maximum_mapping_disagreement:0;size_t junctions=r->submodel?r->submodel->junction_nodes:0;bool discrete=r->submodel&&r->submodel->discrete_interface[role?1:0];double ef=0,em=0;if(r->submodel)for(unsigned i=0;i<2;i++)if(r->submodel->interface_measured[i]){ef=fmax(ef,r->submodel->force_discrepancy[i]);em=fmax(em,r->submodel->moment_discrepancy[i]);}
 if(r->submodel&&!role){REQUIRE(discrete);REQUIRE(ef<1e-6&&em<1e-6);}
 printf("{\"kind\":\"%s\",\"family\":%u,\"case\":%u,\"role\":%u,\"cut\":%u,\"parent\":%u,\"h\":%.9g,\"dofs\":%zu,\"elements\":%zu,\"stress\":%.12g,\"raw_peak\":%.12g,\"u\":[%.12g,%.12g,%.12g],\"energy\":%.12g,\"force_error\":%.12g,\"moment_error\":%.12g,\"stress_reference_error\":%.12g,\"u_reference_error\":%.12g,\"seconds\":%.9g,\"mapping_jump_m\":%.12g,\"junction_nodes\":%zu,\"discrete_interface\":%s,\"projected_nodes\":%zu,\"projection_residual\":%.12g,\"projection_correction_m\":%.12g,\"mapping_seconds\":%.12g,\"cut_policy\":%u,\"released_dofs\":%zu,\"interface_half_work_J\":%.12g}\n",kind,family,case_id,role,cut,parent,h,r->diagnostics.dofs,r->mesh.element_count,path.linearized_vm,path.global_raw_peak,u.x,u.y,u.z,r->diagnostics.strain_energy,ef,em,se,ue,seconds,jump,junctions,discrete?"true":"false",r->submodel?r->submodel->projected_nodes:0,r->submodel?r->submodel->maximum_projection_residual:0,r->submodel?r->submodel->maximum_projection_correction:0,r->submodel?r->submodel->mapping_seconds:0,r->submodel?r->submodel->cut_policy:0,r->submodel?r->submodel->released_dofs:0,r->submodel?r->submodel->interface_work[role?1:0]:0);
}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);unsigned family=argc>1?(unsigned)strtoul(argv[1],NULL,10):0,case_id=argc>2?(unsigned)strtoul(argv[2],NULL,10):0;REQUIRE(family<4&&case_id<3);pad_fixture=case_id==2;
 double width=family?.012:.01,height=family?.016:.004,wall=family?.002:0,force=case_id?-10:0,moment=case_id?.2:1;
 ReducedFixture full=reduced_fixture(0,family,.06,width,height,wall,wall,.006);support(&full,full.study,full.region,7);load(&full,full.study,full.region,force,moment);
 LabStructuralResult *reference=NULL;for(unsigned k=0;k<3;k++){
  LabStructuralStudy s=*lab_structural_study(lab_project(full.editor),full.study);s.size=family?(k==0?.006:k==1?.004:.003):.01/pow(2,k);s.element_order=2;s.tolerance=1e-9;reduced_apply(full.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=full.study,.structural_study=s});double start=lab_monotonic_seconds();LabStructuralResult *r=solve(&full);if(!r)return 2;for(unsigned role=0;role<2;role++)metric("full",family,case_id,role,0,0,s.size,lab_monotonic_seconds()-start,r,NULL);lab_structural_result_destroy(reference);reference=r;
 }
 for(unsigned role=0;role<2;role++){
  if(argc>4&&role!=(unsigned)strtoul(argv[4],NULL,10))continue;
  ReducedFixture f=reduced_fixture(2,family,.06,width,height,wall,wall,.006);support(&f,f.study,f.region,63);load(&f,f.study,f.region,force,moment);
  LabStructuralStudy settings=lab_structural_defaults();settings.element_order=2;settings.tolerance=1e-9;LabId local=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=settings});LabId region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=local,.part=1,.material=f.material,.temperature=293.15}});
  if(role)support(&f,local,region,7);else load(&f,local,region,force,moment);
  LabStructuralSubmodel definition={.study=local,.region=region,.global_study=f.study,.global_region=f.region,.begin=role?0:.6,.end=role?.4:1,.mapping_tolerance=1e-8,.name="Phase 23 cut study",.cut_policy=argc>3?((unsigned)strtoul(argv[3],NULL,10)==2&&!role?1:(unsigned)strtoul(argv[3],NULL,10)):0};LabId sub=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel=definition});
  for(unsigned parent=0;parent<2;parent++){
   LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.size=parent?.003:.006;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});LabStructuralResult *g=solve(&f);REQUIRE(g);
   for(unsigned cut=0;cut<3;cut++){
    double span=.3+.2*cut;definition.begin=role?0:1-span;definition.end=role?span:1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.id=sub,.structural_submodel=definition});LabStructuralResult *series[3]={0};unsigned completed=0;
    for(unsigned k=0;k<3;k++){
     settings.size=family?(k==0?.006:k==1?.004:.003):.01/pow(2,k);reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=local,.structural_study=settings});double start=lab_monotonic_seconds();LabResult st=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,series+k);if(st.code){fprintf(stderr,"local: %s\n",st.message);break;}completed++;metric("local",family,case_id,role,cut,parent,settings.size,lab_monotonic_seconds()-start,series[k],reference);
    }
    if(completed==3){double x=role?.012:.048,lo[3]={x,family?.002:0,family?.006:-.002},hi[3]={x,family?.002:0,family?.008:.002};LabVerificationStudy v;LabNumericalEvidence e;LabResult st=lab_submodel_verify((const LabStructuralResult *const *)series,3,3,lo,hi,.03,&v,&e);printf("{\"kind\":\"evidence\",\"family\":%u,\"case\":%u,\"role\":%u,\"cut\":%u,\"parent\":%u,\"ok\":%s,\"verified\":%s,\"confidence\":\"%s\",\"trend\":\"%s\",\"stress_status\":\"%s\",\"warnings\":%u,\"changes\":[%.12g,%.12g]}\n",family,case_id,role,cut,parent,st.code?"false":"true",!st.code&&lab_evidence_verified(&v,&e)?"true":"false",st.code?"INVALID":lab_numerical_confidence_name(e.confidence),st.code?"INVALID":lab_convergence_trend_name(e.trend),st.code?"INVALID":lab_stress_status_name(e.stress_status),st.code?0:e.warnings,st.code?0:e.relative_change[1],st.code?0:e.relative_change[2]);}
    for(unsigned k=0;k<3;k++)lab_structural_result_destroy(series[k]);
   }lab_structural_result_destroy(g);
  }reduced_free(&f);
 }lab_structural_result_destroy(reference);reduced_free(&full);return 0;
}
