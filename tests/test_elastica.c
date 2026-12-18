/* Phase 23D-B5d: nonlinear cantilever strip against the exact Euler elastica (dead axial load P at the free end).
   Exact solution with p = sin(alpha/2), alpha the tip rotation:
     P/Pcr_Euler = (2K(p)/pi)^2,  tip lateral deflection w/L = 2p/K(p),  axial shortening u/L = 2(1 - E(p)/K(p)).
   K, E (complete, AGM) and the incomplete F(phi,p), E(phi,p) (Carlson R_F/R_D) are computed here and tested
   against tabulated values, the Legendre relation and quadrature. The strip L=10, b=1, t=0.1, E=1.2e6, nu=0
   (EI=100, Pcr_Euler=pi^2 EI/(4L^2)) carries a small lateral tip force as imperfection. */
#include "reduced_fixture.h"
#include "lab/nonlinear.h"
#include <math.h>
#include "elastica_exact.h"

#define CHECK(x) do{if(!(x)){fprintf(stderr,"elastica:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static double gauss(double (*f)(double,double),double a,double b,double p){
 static const double x[5]={0,-.5384693101056831,.5384693101056831,-.9061798459386640,.9061798459386640},w[5]={.5688888888888889,.4786286704993665,.4786286704993665,.2369268850561891,.2369268850561891};
 double s=0;int panels=400;for(int k=0;k<panels;k++){double lo=a+(b-a)*k/panels,hi=a+(b-a)*(k+1)/panels;for(int i=0;i<5;i++)s+=w[i]*.5*(hi-lo)*f(.5*(lo+hi)+.5*(hi-lo)*x[i],p);}return s;
}
static double integrand_f(double t,double p){return 1/sqrt(1-p*p*sin(t)*sin(t));}
static double integrand_e(double t,double p){return sqrt(1-p*p*sin(t)*sin(t));}
static void test_elliptic(void){
 CHECK(fabs(el_K(0)-EL_PI/2)<1e-15&&fabs(el_E(0)-EL_PI/2)<1e-15);
 CHECK(fabs(el_K(sqrt(.5))-1.8540746773013719)<1e-14&&fabs(el_E(sqrt(.5))-1.3506438810476755)<1e-14);
 CHECK(fabs(el_K(.5)-1.6857503548125961)<1e-14&&fabs(el_E(.5)-1.4674622093394272)<1e-14);
 double worst=0;
 for(double p=.037;p<=.99;p+=.037){
  double k=el_K(p),e=el_E(p),kc=el_K(sqrt(1-p*p)),ec=el_E(sqrt(1-p*p));
  double legendre=fabs(e*kc+ec*k-k*kc-EL_PI/2);worst=fmax(worst,legendre);CHECK(legendre<1e-12);
  CHECK(fabs(el_F(EL_PI/2,p)-k)<1e-13*k&&fabs(el_Einc(EL_PI/2,p)-e)<1e-13);
  double phi=.7+p;if(phi>1.5)phi=1.5;
  double f=gauss(integrand_f,0,phi,p),ei=gauss(integrand_e,0,phi,p);
  CHECK(fabs(el_F(phi,p)-f)<1e-12*f&&fabs(el_Einc(phi,p)-ei)<1e-12*ei);
  if(p<.99)CHECK(fabs(k-gauss(integrand_f,0,EL_PI/2,p))<1e-9*k);
 }
 printf("elliptic integrals K, E, F, E(phi,p): tables, Legendre relation (worst %.2e), Carlson vs quadrature: PASS\n",worst);
}
typedef struct {double alpha,deflection,shortening;unsigned increments,unstable;bool complete;} Measured;
static Measured run(unsigned divisions,double load,double imperfection){
 ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,10.0/divisions);
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabId support=reduced_bc(&f,0,0,63),end=reduced_load(&f,6,-load,0,imperfection);
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=end,.kind=1,.ox=10,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});
 LabStructuralStudy s=*lab_structural_study(lab_project(f.editor),f.study);s.type=2;s.tolerance=1e-10;s.iterations=30000;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=s});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(f.study);n.geometric=1;n.initial_step=.01;n.maximum_step=.01;n.force_tolerance=1e-8;n.displacement_tolerance=1e-9;n.increments=5000;
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
 LabStructuralResult *r=NULL;LabResult st=lab_structural_solve_observed(lab_project(f.editor),f.cad,f.study,NULL,NULL,NULL,NULL,NULL,NULL,&r);
 if(st.code)fprintf(stderr,"solve: %s\n",st.message);
 REQUIRE(!st.code&&r);
 double u=0,w=0,t=0;unsigned c=0;for(size_t i=0;i<lab_structural_node_count(r);i++)if(fabs(r->reduced->mesh.nodes[i].x-10)<1e-9){u+=r->displacement[6*i];w+=r->displacement[6*i+2];t+=r->displacement[6*i+4];c++;}
 Measured m={.alpha=fabs(t/c),.deflection=w/c/10,.shortening=-u/c/10,.increments=r->nonlinear->accepted,.unstable=r->nonlinear->unstable_increments,.complete=r->nonlinear->complete};
 REQUIRE(r->nonlinear->solver==LAB_NONLINEAR_SOLVER_DIRECT);
 lab_structural_result_destroy(r);reduced_free(&f);return m;
}
int main(int argc,char **argv){
 test_elliptic();
 bool full=argc>1&&!strcmp(argv[1],"full");
 const double euler=EL_PI*EL_PI*100/400,linear=2.47119707,ratios[3]={1.1,1.3,1.6};const unsigned meshes[3]={16,32,64};
 const double imperfections[2]={1e-3,1e-4};
 double error[2][3][3],alpha[2][3][3];
 printf("Euler Pcr %.8g, discrete linear Pcr %.8g (ratio %.6f)\n",euler,linear,linear/euler);
 for(unsigned im=0;im<(full?2u:1u);im++){
  printf("\nimperfection Fz = %g\n",imperfections[im]);
  for(unsigned level=0;level<3;level++){
   Exact x=elastica(ratios[level]);double load=ratios[level]*euler;
   printf("P/Pcr_Euler %.2f (P/Pcr_linear %.4f, exact p=%.6f): exact alpha %.6f rad (%.3f deg) w/L %.6f u/L %.6f\n",ratios[level],load/linear,x.p,x.alpha,x.alpha*180/EL_PI,x.deflection,x.shortening);
   for(unsigned m=0;m<3;m++){
    Measured v=run(meshes[m],load,imperfections[im]);
    error[im][level][m]=v.alpha/x.alpha-1;alpha[im][level][m]=v.alpha;
    printf("   %2u elements: alpha %.6f (%+.3f%%) w/L %.6f (%+.3f%%) u/L %.6f (%+.3f%%)  increments %u unstable %u\n",meshes[m],v.alpha,100*(v.alpha/x.alpha-1),v.deflection,100*(v.deflection/x.deflection-1),v.shortening,100*(v.shortening/x.shortening-1),v.increments,v.unstable);
    CHECK(v.complete&&!v.unstable);
    CHECK(fabs(v.deflection/x.deflection-1)<.02&&fabs(v.shortening/x.shortening-1)<.05);
   }
   /* Mesh convergence of the discretisation itself: the successive changes of the tip rotation shrink. */
   double d1=fabs(alpha[im][level][1]-alpha[im][level][0]),d2=fabs(alpha[im][level][2]-alpha[im][level][1]);
   printf("   successive changes of alpha 16->32 %.3e, 32->64 %.3e (ratio %.2f)\n",d1,d2,d2/d1);
   CHECK(d2<d1);
   CHECK(fabs(error[im][level][2])<=.01);
  }
 }
 if(full){
  /* Fz = 1e-3 biases the converged tip rotation upward; with Fz = 1e-4 the bias is ~10x smaller and the error to the exact
     elastica decreases with refinement. The difference between the two imperfections is the imperfection effect. */
  for(unsigned level=0;level<3;level++){
   double bias=alpha[0][level][2]-alpha[1][level][2];
   printf("P/Pcr_Euler %.2f: finest-mesh alpha(Fz 1e-3) - alpha(Fz 1e-4) = %+.3e rad (%+.3f%% of exact)\n",ratios[level],bias,100*bias/elastica(ratios[level]).alpha);
   CHECK(fabs(error[1][level][2])<=fabs(error[1][level][0])+1e-12);
   CHECK(fabs(error[1][level][2])<=.003);
  }
 }
 puts("nonlinear cantilever strip vs exact elastica (tip rotation <= 1% on the finest mesh, successive mesh changes shrink): PASS");return 0;
}
