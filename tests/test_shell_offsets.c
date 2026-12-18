#include "reduced_fixture.h"
#include "../src/structural/reduced_internal.h"
#include "lab/boundary.h"
#include "lab/mode_tracking.h"
#include "compute_test.h"
static LabStructuralResult *offset_solve(ReducedFixture *f){LabStructuralResult *r=NULL;LabResult st=lab_structural_solve_compute(lab_project(f->editor),f->cad,f->study,NULL,NULL,test_compute_backend(),&r);if(st.code)fprintf(stderr,"offset solve: %s\n",st.message);REQUIRE(!st.code&&r);return r;}
static double length(LabVec3 v){return sqrt(lab_dot(v,v));}
static double quadratic(const double *k,const double *u){double v=0;for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++)v+=u[i]*k[24*i+j]*u[j];return v;}
static void section(double w,double h,double tw,double tf,bool rotated){
 ReducedFixture f=reduced_fixture(2,2,.06,w,h,tw,tf,.003);LabVec3 basis[3]={{1,0,0},{0,1,0},{0,0,1}};if(rotated){LabStructuralIdealization d=*lab_structural_idealization(lab_project(f.editor),f.idealization);d.ax=1;d.ay=2;d.az=3;d.yx=-2;d.yy=1;d.yz=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_IDEALIZATION,.id=f.idealization,.structural_idealization=d});REQUIRE(!lab_element_frame((LabVec3){1,2,3},(LabVec3){-2,1,0},basis).code);}
 LabReducedMesh mesh={0};REQUIRE(!lab_reduced_mesh(lab_project(f.editor),f.cad,f.study,&mesh).code);
 double area=0,cy=0,cz=0,iy=0,iz=0,iyz=0,mass=0;size_t offsets=0;
 for(size_t i=0;i<mesh.element_count;i++){
  LabReducedElement *e=mesh.elements+i;LabVec3 p=lab_reduced_point(&mesh,e,0),q=lab_reduced_point(&mesh,e,3),center=lab_mul(lab_add(p,q),.5),d=lab_sub(q,p),normal=e->frame[2];center=(LabVec3){lab_dot(center,basis[0]),lab_dot(center,basis[1]),lab_dot(center,basis[2])};d=(LabVec3){lab_dot(d,basis[0]),lab_dot(d,basis[1]),lab_dot(d,basis[2])};normal=(LabVec3){lab_dot(normal,basis[0]),lab_dot(normal,basis[1]),lab_dot(normal,basis[2])};double a=e->measure*e->thickness/.06;
  area+=a;cy+=a*center.y;cz+=a*center.z;iy+=a*(center.z*center.z+d.z*d.z/12+e->thickness*e->thickness*normal.z*normal.z/12);iz+=a*(center.y*center.y+d.y*d.y/12+e->thickness*e->thickness*normal.y*normal.y/12);iyz+=a*(center.y*center.z+d.y*d.z/12+e->thickness*e->thickness*normal.y*normal.z/12);
  double k[576],m[576],translation[24]={0};REQUIRE(!lab_reduced_shell_element(&mesh,e,2e11,.3,7800,k,m).code);for(unsigned n=0;n<4;n++){translation[6*n]=1;offsets+=length(e->offset[n])>0;}mass+=quadratic(m,translation);
 }
 LabSectionProperties reference;REQUIRE(!lab_section_properties(2,w,h,tw,tf,&reference).code);REQUIRE(fabs(area/reference.area-1)<1e-12&&fabs(iy/reference.iy-1)<1e-12&&fabs(iz/reference.iz-1)<1e-12&&fabs(mass/(7800*.06*reference.area)-1)<1e-12);REQUIRE(fabs(cy/area)<1e-15&&fabs(cz/area)<1e-15&&fabs(iyz)<1e-20&&offsets);
 printf("section W/H/tw/tf %.6g %.6g %.6g %.6g mm: A %.12g mm2 Iy %.12g Iz %.12g mm4 mass/length %.12g kg/m centroid %.3g %.3g m Iyz %.3g m4 PASS\n",w*1e3,h*1e3,tw*1e3,tf*1e3,area*1e6,iy*1e12,iz*1e12,mass/.06,cy/area,cz/area,iyz);
 lab_reduced_mesh_free(&mesh);reduced_free(&f);
}
static void patches(void){
 LabVec3 physical[4]={{0,0,0},{.03,0,0},{.03,.02,0},{0,.02,0}},reference[4];LabReducedElement e={.node={0,1,2,3},.count=4,.thickness=.002,.offset={{0,0,.001},{0,0,.001},{0,0,-.002},{0,0,-.002}}};
 for(unsigned n=0;n<4;n++)reference[n]=lab_sub(physical[n],e.offset[n]);
 LabReducedMesh mesh={.nodes=reference};double k[576],m[576],base[576],bm[576];LabVec3 frame[3];REQUIRE(!lab_reduced_shell_element(&mesh,&e,2e11,.3,7800,k,m).code);REQUIRE(!lab_shell_element(physical,.002,2e11,.3,7800,base,bm,frame).code);
 double worst=0,work_error=0,energy_error=0;
 for(unsigned state=0;state<6;state++){
  double u[24]={0},mapped[24],f[24]={0},fr[24]={0};
  for(unsigned n=0;n<4;n++){
   LabVec3 theta=state<3?(state?(LabVec3){.02,-.03,.01}:(LabVec3){0}):(LabVec3){.003*n,-.002*n,.001*n},move=state<3?lab_add(state==1?(LabVec3){0}:(LabVec3){.001,-.002,.003},lab_cross(theta,reference[n])):(LabVec3){.0001*n,-.0002*n,.0003*n};
   if(state>=3){LabVec3 p=physical[n],up={0};theta=(LabVec3){0};if(state==3)up=(LabVec3){1e-4*p.x,-.3e-4*p.y,0};else if(state==4){up.z=-.01*p.x*p.x/2;theta.y=.01*p.x;}else up.z=1e-4*p.x;move=lab_sub(up,lab_cross(theta,e.offset[n]));}
   u[6*n]=move.x;u[6*n+1]=move.y;u[6*n+2]=move.z;u[6*n+3]=theta.x;u[6*n+4]=theta.y;u[6*n+5]=theta.z;
   /* Pure axial force, pure couple, transverse shear, and combinations. */
   LabVec3 force=state==3?(LabVec3){10,0,0}:state==4?(LabVec3){0}:(LabVec3){1,-2,3},moment=state==4?(LabVec3){0,1,0}:(LabVec3){.1,.2,.3},shift=lab_add(moment,lab_cross(e.offset[n],force));
   f[6*n]=fr[6*n]=force.x;f[6*n+1]=fr[6*n+1]=force.y;f[6*n+2]=fr[6*n+2]=force.z;f[6*n+3]=moment.x;f[6*n+4]=moment.y;f[6*n+5]=moment.z;fr[6*n+3]=shift.x;fr[6*n+4]=shift.y;fr[6*n+5]=shift.z;
  }
  lab_shell_offset_vector(&e,u,mapped);
  if(state>=3){LabReducedElementResult stress;REQUIRE(!lab_shell_recover(physical,.002,2e11,.3,mapped,&stress,NULL).code);if(state==3){REQUIRE(fabs(stress.membrane[0]/40000-1)<1e-12&&fabs(stress.membrane[1])<1e-8);}if(state==4){REQUIRE(fabs(stress.bending[0]/(2e11/(1-.3*.3)*pow(.002,3)/12*.01)-1)<1e-12&&fabs(stress.shear[0])<1e-8);}if(state==5){REQUIRE(fabs(stress.shear[0]/(5./6*(2e11/2.6)*.002*1e-4)-1)<1e-12&&fabs(stress.bending[0])<1e-12);}}
  double wp=0,wr=0;for(unsigned n=0;n<24;n++){wp+=f[n]*mapped[n];wr+=fr[n]*u[n];}work_error=fmax(work_error,fabs(wp-wr));REQUIRE(fabs(wp-wr)<1e-14);
  LabResultant rp=lab_resultant(physical,4,6,f,NULL,(LabVec3){0}),rr=lab_resultant(reference,4,6,fr,NULL,(LabVec3){0});REQUIRE(length(lab_sub(rp.force,rr.force))<1e-14&&length(lab_sub(rp.moment,rr.moment))<1e-14);
  double ep=quadratic(base,mapped),er=quadratic(k,u);energy_error=fmax(energy_error,fabs(ep-er)/fmax(1,fabs(ep)));REQUIRE(fabs(ep-er)<1e-10*fmax(1,fabs(ep)));REQUIRE(fabs(quadratic(bm,mapped)-quadratic(m,u))<1e-15);
  if(state<3){LabVec3 theta=state?(LabVec3){.02,-.03,.01}:(LabVec3){0};for(unsigned n=0;n<4;n++){LabVec3 exact=lab_add(state==1?(LabVec3){0}:(LabVec3){.001,-.002,.003},lab_cross(theta,physical[n]));worst=fmax(worst,length(lab_sub(exact,(LabVec3){mapped[6*n],mapped[6*n+1],mapped[6*n+2]})));}LabReducedElementResult recovered;REQUIRE(!lab_shell_recover(physical,.002,2e11,.3,mapped,&recovered,NULL).code);REQUIRE(recovered.maximum_stress<1e-5);}
 }
 REQUIRE(worst<1e-17);printf("offset rigid error %.12g m; virtual-work error %.12g J; congruence relative error %.12g; axial/bending/shear/couple/resultants PASS\n",worst,work_error,energy_error);
}
static void loading_and_storage(void){
 double max_force=0,max_moment=0;
 for(unsigned surface=0;surface<2;surface++){
  ReducedFixture f=reduced_fixture(2,2,.06,.012,.016,.002,.002,.003);reduced_bc(&f,0,0,63);
  LabId load=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=surface?2:1,.axis=0,.coordinate=.06,.tolerance=1e-9,.x=10,.y=20,.z=-30}});
  LabId boundary=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.surface=surface,.ox=.07,.oy=.004,.oz=-.002,.mx=.4,.my=.7,.mz=-.6,.zone=.006,.provenance="Offset force/work patch"}});
  LabStructuralResult *r=offset_solve(&f);LabBoundaryEvidence ev;REQUIRE(!lab_boundary_inspect(r,boundary,&ev).code);REQUIRE(ev.force_error<1e-12&&ev.moment_error<1e-12&&ev.equilibrium_force<1e-6&&ev.equilibrium_moment<1e-6);REQUIRE(fabs(ev.measure/(surface?.06*.036:.036)-1)<1e-12);max_force=fmax(max_force,ev.force_error);max_moment=fmax(max_moment,ev.moment_error);
  char directory[]="tmp/phase18/offset-result-XXXXXX",path[256];REQUIRE(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);REQUIRE(!lab_structural_store(r,path).code);LabStructuralResult *copy=NULL;REQUIRE(!lab_structural_load_result(path,&copy).code&&copy&&copy->mesher_version==3);REQUIRE(copy->reduced->mesh.hash==r->reduced->mesh.hash);for(size_t i=0;i<r->reduced->mesh.element_count;i++)REQUIRE(!memcmp(copy->reduced->mesh.elements[i].offset,r->reduced->mesh.elements[i].offset,sizeof r->reduced->mesh.elements[i].offset));
  lab_structural_result_destroy(copy);lab_structural_result_destroy(r);reduced_free(&f);
 }
 printf("physical edge/surface remote force+moment conservation %.12g / %.12g; reaction equilibrium, offset persistence PASS\n",max_force,max_moment);
}
static void eigen_offsets(void){
 for(unsigned type=1;type<=3;type+=2){
  ReducedFixture f=reduced_fixture(2,2,.12,.02,.03,.002,.003,.01);reduced_bc(&f,0,0,63);LabId load=reduced_load(&f,6,-100,0,0);
  reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=.12,.zone=.006,.provenance="Offset eigen regression"}});
  LabStructuralStudy settings=*lab_structural_study(lab_project(f.editor),f.study);settings.type=type;settings.modes=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=settings});LabStructuralResult *r=offset_solve(&f);LabModeSet modes;REQUIRE(!lab_mode_sample(r,&modes).code&&modes.samples);for(unsigned j=0;j<r->mode_count;j++){REQUIRE(r->mode_residuals[j]<1e-6&&fabs(lab_mode_mac(&modes,j,&modes,j)-1)<1e-12);}
  printf("offset I %s first %.12g residual %.12g physical samples %zu PASS\n",type==1?"modal":"buckling",type==1?r->frequencies[0]:r->reduced->factors[0],r->mode_residuals[0],modes.samples);lab_mode_set_free(&modes);lab_structural_result_destroy(r);reduced_free(&f);
 }
}
int main(void){section(.012,.016,.002,.002,false);section(.018,.016,.002,.002,false);section(.014,.020,.0015,.0025,false);section(.012,.016,.002,.002,true);patches();loading_and_storage();eigen_offsets();puts("Physical section invariants and work-conjugate offsets: PASS");return 0;}
