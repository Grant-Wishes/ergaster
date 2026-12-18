#include "reduced_fixture.h"
#include <string.h>
static void beam(void){
 for(unsigned test=0;test<6;test++){
  double length=test==2?.1:1,width=.02,height=.04;
  ReducedFixture f=reduced_fixture(1,0,length,width,height,0,0,length/12);reduced_bc(&f,0,0,63);
  LabSectionProperties section;REQUIRE(!lab_section_properties(0,width,height,0,0,&section).code);
  double theory=0,E=2e11,G=E/2.6;unsigned component=0;
  if(test==0){reduced_load(&f,0,100,0,0);theory=100*length/(E*section.area);}
  if(test==1||test==2||test==5){reduced_load(&f,0,0,0,100);theory=100*(pow(length,3)/(3*E*section.iy)+length/(G*section.az));component=2;}
  if(test==3){reduced_load(&f,4,100,0,0);theory=100*length/(G*section.j);component=3;}
  if(test==4){reduced_load(&f,5,0,0,100);theory=100*(pow(length,4)/(8*E*section.iy)+length*length/(2*G*section.az));component=2;}
  if(test==5){LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=1;s.modes=3;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});}
  LabStructuralResult *r=reduced_solve(&f);double error;
  if(test==5){theory=pow(1.875104068711961,2)/(2*3.141592653589793*length*length)*sqrt(E*section.iz/(7800*section.area));error=fabs(r->frequencies[0]/theory-1);REQUIRE(error<.004);printf("beam modal %.10g Hz analytic %.10g error %.6g residual %.3g\n",r->frequencies[0],theory,error,r->mode_residuals[0]);}
  else {double value=r->displacement[6*(lab_structural_node_count(r)-1)+component];error=fabs(value/theory-1);printf("beam test %u value %.10g analytic %.10g error %.6g residual %.3g\n",test,value,theory,error,r->diagnostics.residual);REQUIRE(error<1e-7);REQUIRE(r->diagnostics.equilibrium<1e-8);REQUIRE(fabs(2*r->diagnostics.strain_energy/r->diagnostics.external_work-1)<1e-8);}
  lab_structural_result_destroy(r);reduced_free(&f);
 }
}
static void shell_strip(void){
 for(unsigned level=0;level<3;level++){
  ReducedFixture f=reduced_fixture(2,0,1,.1,.01,0,0,.1/pow(2,level));
  LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
  reduced_bc(&f,0,0,63);reduced_load(&f,0,0,0,1);LabStructuralResult *r=reduced_solve(&f);
  double displacement=0;size_t count=0;for(size_t i=0;i<r->reduced->mesh.node_count;i++)if(fabs(r->reduced->mesh.nodes[i].x-1)<1e-9){displacement+=r->displacement[6*i+2];count++;}displacement/=count;
  double theory=1/(3*2e11*(.1*pow(.01,3)/12))+1/(1e11*5./6*.001),error=fabs(displacement/theory-1);
  printf("shell strip level %u nodes %zu value %.10g reference %.10g error %.6g\n",level,r->reduced->mesh.node_count,displacement,theory,error);REQUIRE(error<.004);lab_structural_result_destroy(r);reduced_free(&f);
 }
}
static void buckling(void){
 for(unsigned boundary=0;boundary<2;boundary++)for(unsigned level=0;level<3;level++){
  ReducedFixture f=reduced_fixture(1,0,1,.01,.02,0,0,.125/pow(2,level));
  if(boundary==0){reduced_bc(&f,0,0,15);reduced_bc(&f,0,1,6);}else reduced_bc(&f,0,0,63);
  reduced_load(&f,0,-1,0,0);
  LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=3;s.modes=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
  LabStructuralResult *r=reduced_solve(&f);double theory=3.141592653589793*3.141592653589793*2e11*.02*pow(.01,3)/12/(boundary?4:1),error=fabs(r->reduced->factors[0]/theory-1);
  printf("beam buckling boundary %u level %u factor %.10g reference %.10g error %.6g residual %.3g orth %.3g\n",boundary,level,r->reduced->factors[0],theory,error,r->mode_residuals[0],r->mode_orthogonality);REQUIRE(error<.001);REQUIRE(r->mode_residuals[0]<1e-6);
  lab_structural_result_destroy(r);reduced_free(&f);
 }
}
static void plate(void){
 for(unsigned mode=0;mode<3;mode++)for(unsigned level=0;level<3;level++){
  unsigned divisions=4u<<level;double t=.01,E=2e11,nu=.3,D=E*t*t*t/(12*(1-nu*nu));
  ReducedFixture f=reduced_fixture(2,0,1,1,t,0,0,1.0/divisions);
  reduced_bc(&f,0,0,4|8);reduced_bc(&f,0,1,4|8);reduced_bc(&f,1,-.5,4|16);reduced_bc(&f,1,.5,4|16);
  reduced_bc(&f,0,0,1);reduced_bc(&f,1,-.5,2);
  LabStructuralLoad load={.study=f.study,.region=f.region,.selector=mode==2?1:2,.axis=0,.coordinate=1,.tolerance=1e-9,.type=mode==2?5:1,.x=mode==2?-1:0,.z=mode==2?0:1};reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load=load});
  LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.type=mode==2?3:mode;study.modes=1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});
  LabStructuralResult *r=reduced_solve(&f);double reference,value;
  if(mode==0){reference=.004062352660675*1/D;value=r->diagnostics.maximum_displacement;}
  else if(mode==1){reference=3.141592653589793*sqrt(D/(7800*t));value=r->frequencies[0];}
  else{reference=4*pow(3.141592653589793,2)*D;value=r->reduced->factors[0];}
  double error=fabs(value/reference-1);printf("shell plate mode %u grid %u value %.10g reference %.10g error %.6g residual %.3g\n",mode,divisions,value,reference,error,r->diagnostics.residual);REQUIRE(error<(level==2?.015:.15));
  lab_structural_result_destroy(r);reduced_free(&f);
 }
}
static void orientation_and_thin_limit(void){
 ReducedFixture f=reduced_fixture(1,0,1,.02,.04,0,0,.1);
 LabStructuralIdealization d=*lab_structural_idealization(lab_project(f.editor),f.idealization);d.ax=1;d.ay=2;d.az=2;d.yx=-2;d.yy=1;d.yz=0;
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_IDEALIZATION,.id=f.idealization,.structural_idealization=d});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f.study,.region=f.region,.selector=0,.role=0,.mask=63,.tolerance=1e-9}});
 reduced_load(&f,0,100./3,200./3,200./3);LabStructuralResult *r=reduced_solve(&f);double u=100/(2e11*.02*.04);size_t n=lab_structural_node_count(r)-1;
 REQUIRE(fabs(r->displacement[6*n]/(u/3)-1)<1e-7);REQUIRE(fabs(r->displacement[6*n+1]/(2*u/3)-1)<1e-7);REQUIRE(fabs(r->displacement[6*n+2]/(2*u/3)-1)<1e-7);lab_structural_result_destroy(r);reduced_free(&f);
 for(unsigned i=0;i<3;i++){
  double t=.1/pow(10,i);f=reduced_fixture(2,0,1,.1,t,0,0,.05);
  LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});reduced_bc(&f,0,0,63);double load=pow(t/.1,3);reduced_load(&f,0,0,0,load);r=reduced_solve(&f);
  double v=0;size_t count=0;for(size_t j=0;j<lab_structural_node_count(r);j++)if(fabs(r->reduced->mesh.nodes[j].x-1)<1e-9){v+=r->displacement[6*j+2];count++;}v/=count;
  double exact=load*(1/(3*2e11*.1*pow(t,3)/12)+1/(1e11*5./6*.1*t));double error=fabs(v/exact-1);printf("shell thin/deep t %.5g error %.6g\n",t,error);REQUIRE(error<.003);lab_structural_result_destroy(r);reduced_free(&f);
 }
}
static void storage_and_rejection(void){
 for(unsigned representation=1;representation<=2;representation++){
  ReducedFixture f=reduced_fixture(representation,1,.25,.04,.03,.002,.003,.025);reduced_bc(&f,0,0,63);reduced_load(&f,0,0,0,-1);
  LabStructuralResult *r=reduced_solve(&f);char directory[]="tmp/phase18/reduced-result-XXXXXX",path[256];REQUIRE(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);
  LabResult status=lab_structural_store(r,path);if(status.code)fprintf(stderr,"store %s\n",status.message);REQUIRE(!status.code);
  LabStructuralResult *copy=NULL;status=lab_structural_load_result(path,&copy);if(status.code)fprintf(stderr,"load %s\n",status.message);REQUIRE(!status.code&&copy&&copy->reduced);
  REQUIRE(copy->reduced->mesh.hash==r->reduced->mesh.hash);REQUIRE(copy->diagnostics.maximum_displacement==r->diagnostics.maximum_displacement);REQUIRE(!memcmp(copy->displacement,r->displacement,r->diagnostics.dofs*sizeof(double)));
  lab_structural_result_destroy(copy);lab_structural_result_destroy(r);reduced_free(&f);
 }
 puts("PASS current beam/shell result and embedded project roundtrip");
}
/* Same rectangular CAD strip, material and end resultant. Compare away from
   clamp/load introduction; do not compare a shell surface with a solid centroid. */
static void cross_solid_strip(void){
  double h=.02,L=.2,w=.04,t=.005,I=w*t*t*t/12;
  ReducedFixture f=reduced_fixture(2,0,L,w,t,0,0,h);
  LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
  LabId bc=reduced_bc(&f,0,0,63);reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=1,.axis=0,.coordinate=L,.tolerance=1e-9,.z=1}});
  LabStructuralResult *shell=reduced_solve(&f);double shell_stress=0;unsigned ns=0;
  for(size_t i=0;i<shell->reduced->mesh.element_count;i++){
   const LabReducedElement *e=shell->reduced->mesh.elements+i;double x=0;for(unsigned j=0;j<4;j++)x+=shell->reduced->mesh.nodes[e->node[j]].x/4;
   if(x>L*.25&&x<L*.75){shell_stress+=fabs(fabs(shell->reduced->elements[i].top[0])/((L-x)*t/(2*I))-1);ns++;}
  }
  LabStructuralBC b=*lab_structural_bc(lab_project(f.editor),bc);b.mask=7;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=bc,.structural_bc=b});
  LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.idealization=0;s.element_order=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
  LabStructuralResult *solid=reduced_solve(&f);double solid_stress=0;unsigned nt=0;
  for(size_t i=0;i<solid->mesh.element_count;i++){
   const LabFemTet *e=solid->mesh.elements+i;double x=0,z=0;for(unsigned j=0;j<4;j++){x+=solid->mesh.nodes[e->node[j]].x/4;z+=solid->mesh.nodes[e->node[j]].z/4;}
   if(x>L*.25&&x<L*.75&&fabs(z)>t*.1){solid_stress+=fabs(fabs(solid->elements[i].stress[0])/((L-x)*fabs(z)/I)-1);nt++;}
  }
  REQUIRE(ns&&nt);shell_stress/=ns;solid_stress/=nt;
  double delta=fabs(shell->diagnostics.maximum_displacement/solid->diagnostics.maximum_displacement-1),mass=fabs(shell->diagnostics.mass/solid->diagnostics.mass-1);
  printf("cross-model strip shell/T10 displacement delta %.6g mass delta %.6g interior stress mean relative errors shell %.6g solid %.6g DOFs %zu/%zu\n",delta,mass,shell_stress,solid_stress,shell->diagnostics.dofs,solid->diagnostics.dofs);
  REQUIRE(delta<.05&&mass<1e-10&&shell_stress<.05&&solid_stress<.05);
  lab_structural_result_destroy(shell);lab_structural_result_destroy(solid);reduced_free(&f);
}

/* Phase 19 candidate-B-like thin box. Equal-share nodal loading of the end nodes pushes half the
   force through the thin flanges as out-of-plane point loads: the maximum displacement is local
   flange bowing. The statically equivalent wall resultant removes the distortion and Beam and
   Shell then agree on the section displacement. */
static double section_mean(const LabStructuralResult *r,double x,unsigned component){double sum=0;unsigned n=0;for(size_t i=0;i<r->reduced->mesh.node_count;i++)if(fabs(r->reduced->mesh.nodes[i].x-x)<1e-9){sum+=fabs(r->displacement[6*i+component]);n++;}REQUIRE(n);return sum/n;}
static void box_load_introduction(void){
 const double L=.25,W=.0518963,H=.0597784,tw=.00141402,tf=.0016367;
 ReducedFixture b=reduced_fixture(1,1,L,W,H,tw,tf,.025);reduced_bc(&b,0,0,63);reduced_wall_resultant(&b,tw,tf,0,-1000);
 LabStructuralResult *beam=reduced_solve(&b);double reference=fabs(beam->displacement[6*(lab_structural_node_count(beam)-1)+2]);lab_structural_result_destroy(beam);reduced_free(&b);
 double previous=0;
 for(unsigned level=0;level<2;level++){
  ReducedFixture f=reduced_fixture(2,1,L,W,H,tw,tf,.01/(1<<level));reduced_bc(&f,0,0,63);reduced_wall_resultant(&f,tw,tf,0,-1000);
  LabStructuralResult *r=reduced_solve(&f);double sum=0;for(size_t i=0;i<r->reduced->mesh.node_count;i++)sum+=r->force[6*i+2];REQUIRE(fabs(sum+1000)<1e-9);
  double mean=section_mean(r,L,2),maximum=0;for(size_t i=0;i<r->reduced->mesh.node_count;i++)if(fabs(r->reduced->mesh.nodes[i].x-L)<1e-9)maximum=fmax(maximum,fabs(r->displacement[6*i+2]));
  printf("box wall resultant level %u: shell section mean %.6g mm max %.6g mm beam %.6g mm difference %.3f%% distortion %.3g%%\n",level,mean*1e3,maximum*1e3,reference*1e3,100*(mean/reference-1),100*(maximum/mean-1));
  REQUIRE(fabs(mean/reference-1)<.03&&maximum/mean-1<.01);if(level)REQUIRE(fabs(mean/previous-1)<.01);previous=mean;
  lab_structural_result_destroy(r);reduced_free(&f);
 }
 ReducedFixture d=reduced_fixture(2,1,L,W,H,tw,tf,.01);reduced_bc(&d,0,0,63);reduced_load(&d,0,0,0,-1000);
 LabStructuralResult *direct=reduced_solve(&d);double mean=section_mean(direct,L,2),maximum=direct->diagnostics.maximum_displacement;
 printf("box direct equal-share end nodes: max %.6g mm, section mean %.6g mm, local bowing %.2fx beam\n",maximum*1e3,mean*1e3,maximum/reference);
 REQUIRE(maximum/reference>1.8&&maximum/mean>1.4);lab_structural_result_destroy(direct);reduced_free(&d);
}
int main(void){box_load_introduction();cross_solid_strip();beam();orientation_and_thin_limit();shell_strip();buckling();plate();storage_and_rejection();puts("PASS assembled beam/shell static, modal and buckling refinement");}
