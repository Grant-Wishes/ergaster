#include "reduced_fixture.h"
#include "lab/nonlinear.h"
#include "lab/platform.h"
#include "lab/boundary.h"
static void configure(ReducedFixture *f,double initial){
 LabStructuralStudy s=*lab_structural_study(lab_project(f->editor),f->study);s.type=2;s.tolerance=1e-10;s.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=s});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f->study);n.geometric=1;n.initial_step=initial;n.maximum_step=.1;n.force_tolerance=1e-7;n.displacement_tolerance=1e-8;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
}
static void report(const char *name,const LabStructuralResult *r,double seconds){unsigned iterations=0;for(size_t i=0;i<r->nonlinear->increment_count;i++)iterations+=r->nonlinear->increments[i].iterations;printf("%s dof %zu accepted %u rejected %u Newton %u assembly %.6g solve %.6g total %.6g energy %.9g work %.9g residual %.9g\n",name,r->diagnostics.dofs,r->nonlinear->accepted,r->nonlinear->rejected,iterations,r->nonlinear->assembly_seconds,r->nonlinear->linear_seconds,seconds,r->diagnostics.strain_energy,r->nonlinear->external_work,r->nonlinear->energy_residual);printf("energy parts membrane %.9g bending %.9g shear %.9g drilling %.9g normalized work error %.9g\n",r->nonlinear->membrane_energy,r->nonlinear->bending_energy,r->nonlinear->shear_energy,r->nonlinear->drilling_energy,fabs(r->nonlinear->energy_residual)/fmax(1e-30,r->diagnostics.strain_energy));REQUIRE(fabs(r->nonlinear->energy_residual)/fmax(1e-30,r->diagnostics.strain_energy)<.005);}
static void progress(void *unused,const LabNonlinearIncrement *v){(void)unused;fprintf(stderr,"increment %.6g load %.6g accepted %u iterations %u residual %.9g correction %.9g\n",v->increment,v->load,v->accepted,v->iterations,v->residual,v->correction);if(!v->accepted)fprintf(stderr,"linear iterations %u residual %.9g\n",v->linear_iterations,v->linear_residual);}
static LabStructuralResult *observed(ReducedFixture *f){LabStructuralResult *r=NULL;LabResult s=lab_structural_solve_observed(lab_project(f->editor),f->cad,f->study,NULL,NULL,NULL,NULL,progress,NULL,&r);if(s.code)fprintf(stderr,"solve: %s\n",s.message);REQUIRE(!s.code&&r);return r;}
static void strip(unsigned divisions,double force,bool nonlinear){
 ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,10.0/divisions);LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabId support=reduced_bc(&f,0,0,63),load=reduced_load(&f,6,0,0,force);
 LabId boundary=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});if(nonlinear)configure(&f,.002);
 double start=lab_monotonic_seconds();LabStructuralResult *r=observed(&f);double u=0,w=0;unsigned count=0;for(size_t i=0;i<lab_structural_node_count(r);i++)if(fabs(r->reduced->mesh.nodes[i].x-10)<1e-9){u+=r->displacement[6*i];w+=r->displacement[6*i+2];count++;}u/=count;w/=count;
 printf("strip n %u load %.9g nonlinear %u shortening %.9g w %.9g\n",divisions,force,nonlinear,-u,w);if(nonlinear){LabBoundaryEvidence evidence;REQUIRE(!lab_boundary_inspect(r,boundary,&evidence).code);printf("current force/moment equilibrium %.9g %.9g\n",evidence.equilibrium_force,evidence.equilibrium_moment);REQUIRE(evidence.equilibrium_force<1e-7&&evidence.equilibrium_moment<1e-7);report("strip",r,lab_monotonic_seconds()-start);REQUIRE(r->diagnostics.equilibrium<1e-6);if(force==4){printf("Sze Liu Lo 2004 table 2 reference U 3.286 W 6.698; errors %.9g %.9g\n",fabs(-u/3.286-1),fabs(w/6.698-1));REQUIRE(fabs(-u/3.286-1)<.03&&fabs(w/6.698-1)<.02);}else if(force<.01){double analytic=force*(1000./300+10./(6e5*5./6*.1));REQUIRE(fabs(w/analytic-1)<.01);}
  char dir[]="tmp/nonlinear-shell-XXXXXX",path[256];REQUIRE(mkdtemp(dir));snprintf(path,sizeof path,"%s/result",dir);LabResult st=lab_structural_store(r,path);if(st.code)fprintf(stderr,"store %s\n",st.message);REQUIRE(!st.code);LabStructuralResult *copy=NULL;st=lab_structural_load_result(path,&copy);if(st.code)fprintf(stderr,"load %s\n",st.message);REQUIRE(!st.code&&copy->nonlinear->formulation==1&&copy->nonlinear->membrane_energy==r->nonlinear->membrane_energy);lab_structural_result_destroy(copy);
 }
 lab_structural_result_destroy(r);reduced_free(&f);
}
/* Phase 23D: repeated runs on identical input are bitwise identical (no threads, no hidden state, no uninitialised reads). */
static void determinism(void){
 ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,10.0/8);LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabId support=reduced_bc(&f,0,0,63),load=reduced_load(&f,6,0,0,1);
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});configure(&f,.01);
 LabStructuralResult *a=observed(&f),*b=observed(&f);size_t n=a->diagnostics.dofs;
 REQUIRE(a->nonlinear->increment_count==b->nonlinear->increment_count&&a->nonlinear->accepted==b->nonlinear->accepted);
 REQUIRE(!memcmp(a->displacement,b->displacement,n*sizeof(double))&&!memcmp(a->reaction,b->reaction,n*sizeof(double)));
 for(size_t i=0;i<a->nonlinear->increment_count;i++){const LabNonlinearIncrement *x=a->nonlinear->increments+i,*y=b->nonlinear->increments+i;REQUIRE(x->iterations==y->iterations&&x->linear_iterations==y->linear_iterations&&x->residual==y->residual&&x->correction==y->correction&&x->elastic_energy==y->elastic_energy);}
 REQUIRE(a->diagnostics.strain_energy==b->diagnostics.strain_energy&&a->nonlinear->external_work==b->nonlinear->external_work);
 printf("determinism: %zu DOF, %zu increments, displacement/reaction/residual/energy bitwise identical across runs: PASS\n",n,a->nonlinear->increment_count);
 lab_structural_result_destroy(a);lab_structural_result_destroy(b);reduced_free(&f);
}
static void membrane(void){
 ReducedFixture f=reduced_fixture(2,0,1,1,.01,0,0,.5);LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});reduced_bc(&f,0,0,63);LabId bc=reduced_bc(&f,0,1,1);LabStructuralBC b=*lab_structural_bc(lab_project(f.editor),bc);b.x=.001;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=bc,.structural_bc=b});configure(&f,.1);LabStructuralResult *r=reduced_solve(&f);double force=0;for(size_t i=0;i<lab_structural_node_count(r);i++)if(fabs(r->reduced->mesh.nodes[i].x-1)<1e-9)force+=r->reaction[6*i];printf("prescribed membrane reaction %.9g expected 2000000\n",force);REQUIRE(fabs(force/2e6-1)<1e-8);lab_structural_result_destroy(r);reduced_free(&f);
}
static void plate(unsigned divisions,double load_ratio){
 ReducedFixture f=reduced_fixture(2,0,1,1,.01,0,0,1.0/divisions);
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=2e8;mat.poisson=.316;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 reduced_bc(&f,0,0,1|4|8|16);reduced_bc(&f,0,1,1|4|8|16);reduced_bc(&f,1,-.5,2|4|8|16);reduced_bc(&f,1,.5,2|4|8|16);
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=2,.tolerance=1e-9,.type=1,.z=load_ratio*2}});configure(&f,.1);
 double start=lab_monotonic_seconds();LabStructuralResult *r=observed(&f);double center=0;for(size_t i=0;i<lab_structural_node_count(r);i++)if(fabs(r->reduced->mesh.nodes[i].x-.5)<1e-9&&fabs(r->reduced->mesh.nodes[i].y)<1e-9)center=r->displacement[6*i+2];
 printf("Levy NACA740 table5 plate n %u p*a^4/(E*h^4) %.9g w/h %.9g reference 1.121 error %.9g\n",divisions,load_ratio,center/.01,fabs(center/.01121-1));report("plate",r,lab_monotonic_seconds()-start);REQUIRE(fabs(center/.01121-1)<(divisions>=16?.02:divisions>=8?.03:.15));REQUIRE(r->nonlinear->membrane_energy>0);lab_structural_result_destroy(r);reduced_free(&f);
}
static void linear_limit(void){
 for(unsigned kind=0;kind<3;kind++)for(unsigned level=0;level<3;level++){
  double factor=pow(.1,(double)level),results[2];
  for(unsigned nl=0;nl<2;nl++){
   bool square=kind==1;ReducedFixture f=reduced_fixture(2,0,1,square?1:.1,square?.02:.01,0,0,.25);
   LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=2e8;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
   reduced_bc(&f,0,0,63);
   if(square){reduced_bc(&f,0,1,63);reduced_bc(&f,1,-.5,63);reduced_bc(&f,1,.5,63);reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f.study,.region=f.region,.selector=2,.type=1,.z=100*factor,.tolerance=1e-9}});}
   else reduced_load(&f,6,kind==2?.01*factor:0,0,.1*factor);
   if(nl)configure(&f,.1);
   LabStructuralResult *r=reduced_solve(&f);results[nl]=r->diagnostics.maximum_displacement;lab_structural_result_destroy(r);reduced_free(&f);
  }
  double error=fabs(results[1]/results[0]-1);printf("linear limit case %u factor %.3g linear %.12g nonlinear %.12g relative %.12g\n",kind,factor,results[0],results[1],error);REQUIRE(error<(level==0?.02:level==1?.002:.0002));
 }
}
int main(int argc,char **argv){if(argc>1&&!strcmp(argv[1],"determinism")){determinism();return 0;}if(argc>1&&!strcmp(argv[1],"limit")){linear_limit();return 0;}if(argc>1&&!strcmp(argv[1],"plate16")){plate(16,134.9);return 0;}if(argc>1&&!strcmp(argv[1],"strip16")){strip(16,4,true);return 0;}if(argc>1&&!strcmp(argv[1],"plate")){plate(4,134.9);plate(8,134.9);return 0;}membrane();strip(8,.001,true);if(argc>1){strip(8,4,true);strip(16,4,true);}puts("nonlinear shell integrated Newton/load/displacement/storage: PASS");return 0;}
