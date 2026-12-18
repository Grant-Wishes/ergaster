/* Phase 23E-B4 / 23F-A: validation of the stress classification line (SCL) linearization on real T10 solves against closed forms, on the graded thin-wall sweep
   meshes of Phase 23F (the section b x t extruded along x; layers across the thickness; every size scales with the layer thickness).
   Slab (x length L, y width b, z thickness t, E = 200 GPa) with the SCL running through z.
     A. uniform tension                      : membrane = traction, bending = 0 (patch test: exact at every mesh)
     B. cantilever, interior sections        : sigma_b = 6 F (L - x) / (b t^2), membrane t1t1 = 0 (beam theory), four meshes; the worst error over three sections that are
        NOT on a mesh plane (a section on a plane can be superconvergent by luck), compared with the Phase 23E uniform-mesh errors (0.43 % nu 0, 0.62 % nu 0.3)
     C. cantilever + axial traction          : membrane = N / (b t) (+ the same bending)
     D. rigidly clamped section (singular)   : the raw von Mises at the clamp keeps growing with the mesh; the linearized bending at the clamp converges to
        6 F L / (b t^2) (the width average of sigma_b is that value by statics for every nu: the distance from it is DISCRETIZATION, not a plate effect) and the
        convergence classification calls the raw series SINGULARITY_SUSPECTED / UNVERIFIED and the linearized ones CONVERGED. The equilibrium of the complete section
        (stress integral against F, F L: structural.stress.section) is reported at the clamp and one thickness inside it. nu = 0 and nu = 0.3.
     E. independence of the number of sampling points (Simpson against the exact piecewise integration).
   Phase 23G-B adds the NODAL-FORCE variant (src/structural/plane.c) to B and D: the traction components of the section at the planes 3 t from the clamp (B) and at the clamp face and one
   thickness inside it (D) from the nodal forces of the elements on the free side, the equilibrium identity of the whole plane (round-off) and the width average of the shear.
   Several minutes of CPU: run with `make test-scl-validation`, not part of `make test`. */
#include "lab/structural.h"
#include "lab/structural_metrics.h"
#include "lab/verification.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"SCL validation:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void command(LabEditor *e,const char *line){char out[4096];LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",line,r.message);CHECK(!r.code);}
static LabId bc(LabEditor *e,LabId study,LabId region,unsigned axis,double coordinate,unsigned mask){return apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=axis,.coordinate=coordinate,.mask=mask,.tolerance=1e-9}});}
static LabId traction(LabEditor *e,LabId study,LabId region,double x,double y,double z,double at){return apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=at,.type=1,.tolerance=1e-9,.x=x,.y=y,.z=z}});}
typedef struct {double L,b,t,nu,shear,axial;unsigned layers;bool clamped;} Slab;
static LabStructuralResult *solve(const Slab *s,double *seconds){
 LabEditor *e=lab_editor_create();command(e,"part.create Slab");command(e,"sketch.create 1 YZ Profile");char text[256];       /* the section b x t, extruded along x: y width, z thickness */
 snprintf(text,sizeof text,"sketch.rect 2 0 0 \"%.12g mm\" \"%.12g mm\"",s->b*1e3,s->t*1e3);command(e,text);snprintf(text,sizeof text,"feature.extrude 2 \"%.12g mm\" Slab",s->L*1e3);command(e,text);
 LabId mat=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Synthetic validation steel"}});
 LabId elastic=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=mat,.young=2e11,.poisson=s->nu,.expansion=1.2e-5,.reference_temperature=293.15,.provenance="Synthetic analytic validation"}});
 LabStructuralStudy def=lab_structural_defaults();def.size=.003;def.thin_layers=s->layers;def.element_order=2;def.tolerance=1e-8;def.iterations=60000;LabId study=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=def});
 LabId region=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=1,.material=elastic,.temperature=293.15}});
 if(s->clamped){
  bc(e,study,region,0,0,7);
 }else{
  bc(e,study,region,0,0,1);bc(e,study,region,1,0,2);bc(e,study,region,2,0,4);
 }
 traction(e,study,region,s->axial,0,-s->shear/(s->b*s->t),s->L);
 LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;clock_t c0=clock();LabResult st=lab_structural_solve(lab_project(e),cad,study,NULL,&r);
 if(st.code){fprintf(stderr,"solve: %s\n",st.message);exit(1);}
 if(seconds)*seconds=(double)(clock()-c0)/CLOCKS_PER_SEC;
 /* Phase 23G-C quality rule on every mesh of the validation: scaled Jacobian >= 0.2 within 2 t of the lines the test evaluates (across the thickness at mid-width, at the clamp, 1 t and 3 t from it
    and at the three interior sections 0.31 / 0.52 / 0.73 L) and >= 0.02 everywhere */
 {double xs[6]={0,s->t,3*s->t,.31*s->L,.52*s->L,.73*s->L},lines[6*6];for(unsigned k=0;k<6;k++){double q[6]={xs[k],s->b/2,0,xs[k],s->b/2,s->t};memcpy(lines+6*k,q,sizeof q);}
  LabQualityNear qn;CHECK(!lab_structural_quality_near(&r->mesh,lines,6,2*s->t,.2,.02,&qn).code);
  if(qn.below_near||qn.below_far)fprintf(stderr,"quality: %zu below 0.2 near the lines (min %.4f), %zu below 0.02 (min %.4f)\n",qn.below_near,qn.minimum_near,qn.below_far,qn.minimum);
  CHECK(qn.below_near==0&&qn.below_far==0);}
 return r;
}
static const double AX[3]={1,0,0};
static LabSclResult line(const LabStructuralResult *r,double x,double y,double t){double a[3]={x,y,0},b[3]={x,y,t};LabSclResult v;LabResult st=lab_structural_scl(r,a,b,AX,0,&v);if(st.code)fprintf(stderr,"scl: %s\n",st.message);CHECK(!st.code&&fabs(v.coverage-1)<1e-9);return v;}
/* Width average of the bending stress of the section x (trapezoid over y with `n` intervals): equals 6 M / (b t^2) by statics. */
static double width_average(const LabStructuralResult *r,double x,double b,double t,unsigned n){double sum=0,w=0;for(unsigned i=0;i<=n;i++){double q=(i==0||i==n)?.5:1;sum+=q*line(r,x,b*i/n,t).bending[0];w+=q;}return sum/w;}
static LabSclNodal nodal_line(const LabStructuralResult *r,double x,double y,double t,double w){double a[3]={x,y,0},b[3]={x,y,t};LabSclNodal v;LabResult st=lab_structural_scl_nodal(r,a,b,AX,w,&v);if(st.code)fprintf(stderr,"nodal: %s\n",st.message);CHECK(!st.code);return v;}
/* Width average of the through-thickness shear membrane traction |sigma_xz| of the plane x: tents of half-width b/K centred at y = k b/K (k = 0..K, K = layers / 2: a strip spans two cells) are a partition of unity on
   [0, b], so the sum of the strip forces is the force of the plane; the strips are averaged with their own area weight (the integral of the interpolated tent, int psi_h dA = gram[0]): V / (b t) by statics. */
static double nodal_shear_average(const LabStructuralResult *r,double x,double b,double t,unsigned K,bool *conforming){double sum=0,w=0;*conforming=true;for(unsigned i=0;i<=K;i++){LabSclNodal v=nodal_line(r,x,b*i/K,t,b/K);if(!v.conforming){*conforming=false;return 0;}sum+=v.gram[0]*v.traction_m[2];w+=v.gram[0];}return fabs(sum/w);}   /* signed: the shear traction at the clamp face changes sign near the free edges at nu 0.3 */
static LabVerificationStudy series(unsigned quantity,const char *name,size_t count,const double *h,const double *value,const double *companion,const double *px,const double *py,const double *pz){
 LabVerificationStudy s={.version=1,.kind=LAB_REFINE_SPACE,.count=count,.quantity=(LabVerificationQuantity)quantity,.relative_tolerance=.03,.absolute_tolerance=1e-12,.unit="Pa"};snprintf(s.metric,sizeof s.metric,"%s",name);
 for(size_t i=0;i<count;i++)s.levels[i]=(LabVerificationLevel){.resolution=h[i],.value=value[i],.region_mean=companion?companion[i]:value[i],.region_elements=100,.peak_x=px?px[i]:0,.peak_y=py?py[i]:0,.peak_z=pz?pz[i]:0,.residual=1e-9,.solver_tolerance=1e-8,.converged=true,.design_hash=7,.solver_version=LAB_FEM_SOLVER_VERSION,.model_version=1};
 return s;
}
static const char *status(const LabVerificationStudy *s,double *ratio){LabNumericalEvidence e;CHECK(!lab_verification_evaluate(s,&e).code);if(ratio)*ratio=e.stress_ratio;return lab_stress_status_name(e.stress_status);}
static bool want(char part){const char *only=getenv("SCL_VALIDATION_ONLY");return !only||strchr(only,part);}   /* SCL_VALIDATION_ONLY=D runs one part (development aid; the record of the phase is the full run) */
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);
 const double E=2e11;(void)E;
 /* ---- A. uniform tension ---- */
 if(want('A')){puts("A. uniform tension (100 MPa) on a 20 x 8 x 2 mm slab, nu 0.3, graded thin-wall meshes");
  double worst_m=0,worst_b=0;
  for(unsigned layers=2;layers<=4;layers++){Slab s={.L=.02,.b=.008,.t=.002,.nu=.3,.layers=layers,.axial=100e6*.008*.002,.shear=0,.clamped=false};
   /* traction is a pressure: axial component = N / (b t) = 100 MPa */
   s.axial=100e6;double sec;LabStructuralResult *r=solve(&s,&sec);
   for(double x=.002;x<.0185;x+=.0045){LabSclResult v=line(r,x,.004,.002);worst_m=fmax(worst_m,fabs(v.membrane[0]-100e6)/100e6);worst_b=fmax(worst_b,fabs(v.bending[0])/100e6);}
   printf("   %u layers: %zu tets, membrane error %.2e, |bending|/sigma %.2e (largest over 5 sections so far)\n",layers,r->mesh.element_count,worst_m,worst_b);lab_structural_result_destroy(r);}
  CHECK(worst_m<1e-5&&worst_b<1e-5);}
 /* ---- B and C. cantilever interior sections ---- */
 for(unsigned nu_case=0;nu_case<2&&want('B');nu_case++){
  double nu=nu_case?.3:0;printf("B. cantilever 20 x 8 x 2 mm, tip shear F = 26.667 N (sigma_b at the clamp 100 MPa), nu %.1f, centre lines at x = 0.31, 0.52, 0.73 L (off the mesh planes)\n",nu);
  const double F=26.667,L=.02,b=.008,t=.002,fraction[3]={.31,.52,.73};const unsigned ladder[4]={3,4,6,8};double err[4]={0},mid_error=0;
  for(unsigned i=0;i<4;i++){Slab s={.L=L,.b=b,.t=t,.nu=nu,.layers=ladder[i],.shear=F,.axial=0,.clamped=true};double sec;LabStructuralResult *r=solve(&s,&sec);
   double worst=0,membrane=0;
   for(unsigned k=0;k<3;k++){LabSclResult v=line(r,fraction[k]*L,b/2,t);double theory=6*F*(L-fraction[k]*L)/(b*t*t);worst=fmax(worst,fabs(v.bending[0]/theory-1));membrane=fmax(membrane,fabs(v.membrane[0])/(6*F*L/(b*t*t)));}
   {double x=3*t,theory=6*F*(L-x)/(b*t*t);LabSclNodal nd=nodal_line(r,x,b/2,t,.5*t);LabSclResult in=line(r,x,b/2,t);CHECK(nd.conforming);
    LabPlaneResultant pr;double origin[3]={x,0,0};CHECK(!lab_structural_plane_resultant(r,0,x,origin,&pr).code&&pr.conforming);
    printf("   nodal forces, plane x = 3 t: sigma_b %.4f MPa (theory %.4f, error %.3f %%; stress integration %.3f %%), sigma_xz membrane %.4f MPa (V/(b t) %.4f), identity %.1e / %.1e, traction force %.6f N (F %.3f)\n",nd.traction_b[0]/1e6,theory/1e6,100*fabs(nd.traction_b[0]/theory-1),100*fabs(in.bending[0]/theory-1),fabs(nd.traction_m[2])/1e6,F/(b*t)/1e6,pr.identity_force,pr.identity_moment,fabs(pr.traction_force[2]),F);
    CHECK(pr.identity_force<1e-9&&pr.identity_moment<1e-9&&fabs(fabs(pr.traction_force[2])-F)<1e-5*F);
    CHECK(fabs(nd.traction_b[0]/theory-1)<=fmax(.0128,1.5*fabs(in.bending[0]/theory-1)));}                          /* B4(a): the tolerance of the integration at the coarsest level (1.26 %) */
   err[i]=worst;{LabSclResult m=line(r,L/2,b/2,t);mid_error=fabs(m.bending[0]/(6*F*(L-L/2)/(b*t*t))-1);}
   printf("   %u layers: %zu tets, solve %.1f s: worst sigma_b error %.3f %% (mid-span section x = L/2, the Phase 23E section: %.3f %%), largest |membrane t1t1| %.3f %% of the clamp bending (beam: 0)\n",ladder[i],r->mesh.element_count,sec,100*worst,100*mid_error,100*membrane);
   if(i==3){Slab c=s;c.axial=20e6;LabSclResult v=line(r,.52*L,b/2,t);lab_structural_result_destroy(r);r=solve(&c,&sec);LabSclResult w=line(r,.52*L,b/2,t);double theory=6*F*L/(b*t*t);
    printf("   C. + axial traction 20 MPa at %u layers: membrane t1t1 %.5f MPa (N/(b t) = 20), bending %.5f MPa (unchanged within %.2e), membrane error %.3f %% of the clamp bending\n",ladder[i],w.membrane[0]/1e6,w.bending[0]/1e6,fabs(w.bending[0]-v.bending[0])/theory,100*fabs(w.membrane[0]-v.membrane[0]-20e6)/theory);
    CHECK(fabs(w.membrane[0]-v.membrane[0]-20e6)<.01*theory&&fabs(w.bending[0]-v.bending[0])<.005*theory);}
   lab_structural_result_destroy(r);}
  double p=log(err[1]/err[3])/log(2.0);                /* sizes scale with 1/layers: 4 -> 8 layers */
  printf("   worst error %.3f %% -> %.3f %% -> %.3f %% -> %.3f %%; observed order between 4 and 8 layers %.2f (Phase 23E uniform meshes at the finest: %.2f %%)\n",100*err[0],100*err[1],100*err[2],100*err[3],p,nu_case?.62:.43);
  /* The reference is beam theory, and the 3-D elasticity solution of a clamped slab of b/t = 4 differs from it by about 0.7 % at 3 t from the clamp (end effect): the error against beam theory
     falls with the mesh to that plateau and no further (23F: 1.26 -> 0.44 %, the discretization error cancelling part of the physical one; here 0.78 -> 0.69 %, nodal and integrated variants alike).
     So the check is: monotone fall, within 1 %, and a plateau (the change over the last doubling is below 0.05 % of the clamp bending); the order is reported, not required. */
  CHECK(err[0]>err[1]&&err[1]>err[2]&&err[2]>err[3]);CHECK(fabs(err[2]-err[3])<5e-4);
  CHECK(mid_error<=(nu_case?.0062:.0043));              /* the section of Phase 23E: equal or better (0.43 % / 0.62 % on the uniform meshes) */
  CHECK(err[3]<.01);                                    /* and the worst of three sections away from the mesh planes within 1 % */
 }
 /* ---- D. clamped section ---- */
 for(unsigned nu_case=0;nu_case<2&&want('D');nu_case++){
  double nu=nu_case?.3:0;const double F=33.333,L=.006,b=.003,t=.002,statics=6*F*L/(b*t*t);
  printf("D. rigid clamp, slab 6 x 3 x 2 mm, tip shear 33.333 N (6 F L / (b t^2) = %.4f MPa), nu %.1f, graded thin-wall meshes (b/t = 1.5: a compact section, n x n layers)\n",statics/1e6,nu);
  const unsigned ladder0[5]={4,6,8,12,16},ladder3[5]={8,12,16,24,32},*ladder=nu_case?ladder3:ladder0;
  double h[5],raw[5],raw_x[5],raw_y[5],raw_z[5],avg[5],centre[5],mem[5],pk[5],moment_error[5],shear_error[5],axial_error[5],moment_error_inside[5],shear_error_inside[5],axial_error_inside[5],nodal_shear_width[2][5],nodal_identity[2][5],nodal_force_error[2][5],nodal_bending_centre[2][5],nodal_moment_error[2][5];
  for(unsigned i=0;i<5;i++){
   Slab s={.L=L,.b=b,.t=t,.nu=nu,.layers=ladder[i],.shear=F,.axial=0,.clamped=true};double sec;LabStructuralResult *r=solve(&s,&sec);h[i]=t/ladder[i];
   LabStressRegion reg;double lo[3]={-1,-1,-1},hi[3]={1,1,1};CHECK(!lab_structural_stress_region(r,3,0,95,lo,hi,&reg).code);
   raw[i]=reg.raw_peak;raw_x[i]=reg.raw_peak_position.x;raw_y[i]=reg.raw_peak_position.y;raw_z[i]=reg.raw_peak_position.z;
   avg[i]=width_average(r,0,b,t,160);LabSclResult c=line(r,0,b/2,t);centre[i]=c.bending[0];mem[i]=c.membrane_vm;pk[i]=c.peak_tensor;
   /* equilibrium of the complete section at the clamp face and one thickness inside it, against the tip load (0, 0, -F) at (L, b/2, t/2): the transverse force (shear),
      the axial force relative to the force of the bending couple M / t (the difference of two large tensions and compressions), the moment about (x, 0, 0) */
   for(unsigned where=0;where<2;where++){double x=where?t:0,origin[3]={x,0,0};LabSectionResultant sr;CHECK(!lab_structural_section_resultant(r,0,x,origin,&sr).code);
    double me[3]={-F*b/2,(L-x)*F,0},dm=0,nm=0;for(unsigned k=0;k<3;k++){dm+=pow(sr.moment[k]-me[k],2);nm+=me[k]*me[k];}
    double shear=sqrt(pow(sr.force[1],2)+pow(sr.force[2]+F,2))/F,axial=fabs(sr.force[0])/(F*(L-x)/t);
    (where?shear_error_inside:shear_error)[i]=shear;(where?axial_error_inside:axial_error)[i]=axial;(where?moment_error_inside:moment_error)[i]=sqrt(dm/nm);}
   {double F_=F;for(unsigned where=0;where<2;where++){double x=where?t:0,origin[3]={x,0,0};LabPlaneResultant pr;CHECK(!lab_structural_plane_resultant(r,0,x,origin,&pr).code&&pr.conforming);
     bool ok;double avg_shear=nodal_shear_average(r,x,b,t,ladder[i]/2,&ok);LabSclNodal centre_strip=nodal_line(r,x,b/2,t,.5*t);
     nodal_shear_width[where][i]=ok?fabs(avg_shear)/(F_/(b*t)):NAN;nodal_identity[where][i]=fmax(pr.identity_force,pr.identity_moment);nodal_force_error[where][i]=fabs(fabs(pr.traction_force[2])-F_)/F_;nodal_bending_centre[where][i]=centre_strip.traction_b[0]/(statics*(L-x)/L);
     nodal_moment_error[where][i]=fabs(pr.traction_moment[1]-(L-x)*F_)/((L-x)*F_);}}
   printf("   %2u layers: %zu tets, solve %.1f s: raw von Mises peak %.3f MPa at (%.3f, %.3f, %.3f) mm | clamp section: sigma_b width average %.4f MPa (statics ratio %.5f), centre line %.4f MPa (ratio %.4f), membrane+bending vm at the centre %.3f MPa, peak (not assessed) %.3f MPa | section equilibrium, clamp: shear %.3f %% axial/(M/t) %.3f %% moment %.3f %%, one thickness inside: shear %.3f %% axial %.3f %% moment %.3f %%, local size %.3f mm\n",
          ladder[i],r->mesh.element_count,sec,raw[i]/1e6,raw_x[i]*1e3,raw_y[i]*1e3,raw_z[i]*1e3,avg[i]/1e6,avg[i]/statics,centre[i]/1e6,centre[i]/statics,c.membrane_bending_vm/1e6,pk[i]/1e6,100*shear_error[i],100*axial_error[i],100*moment_error[i],100*shear_error_inside[i],100*axial_error_inside[i],100*moment_error_inside[i],c.local_size*1e3);
   lab_structural_result_destroy(r);}
  double slope=log(raw[4]/raw[0])/log(h[4]/h[0]);
  printf("   raw peak %.3f -> %.3f MPa over %u -> %u layers: log-log slope d ln P / d ln h = %.3f (negative: diverges with refinement)\n",raw[0]/1e6,raw[4]/1e6,ladder[0],ladder[4],slope);
  CHECK(slope<-.05);
  /* classification on the whole ladder (the sizes scale with 1/layers: unequal ratios, read through the observed order), tolerance 0.03 as the certification */
  LabVerificationStudy sr=series(LAB_QUANTITY_STRESS_PEAK,"raw von Mises peak",5,h,raw,NULL,raw_x,raw_y,raw_z),sc=series(LAB_QUANTITY_STRESS_LINEARIZED,"SCL bending, centre line",5,h,centre,mem,NULL,NULL,NULL),sa=series(LAB_QUANTITY_STRESS_LINEARIZED,"SCL bending, width average",5,h,avg,mem,NULL,NULL,NULL);
  double r1,r2,r3;const char *s_raw=status(&sr,&r1),*s_c=status(&sc,&r2),*s_a=status(&sa,&r3);
  printf("   classification (%u levels, tol 0.03): raw peak %s (equivalent increment ratio %.2f); linearized centre line %s (%.2f); linearized width average %s (%.2f)\n",5,s_raw,r1,s_c,r2,s_a,r3);
  /* Phase 23G: the stress integral over the clamp FACE at nu 0.3 is the one quantity of this test that the isotropic cells of the quality rule (scaled Jacobian >= 0.2 near every line, so no grading
     towards the plane: the first axial layer is one layer thick, as wide as the cells of the section) do not reproduce as in 23F: the width average falls short of statics by 1.25 -> 0.60 % from 8 to 32 layers,
     with irregular increments (0.08, 0.21, 0.13, 0.24 MPa: classification UNVERIFIED, ratio 7.6) where 23F had 1.007 -> 1.0015 from above and CONVERGED. It is reported, not asserted, at nu 0.3; at nu 0 it
     is still asserted CONVERGED. What replaces it is the nodal-force variant, exact on the whole plane by equilibrium (checked below: shear width average and centre-strip bending within 0.5 % / 1 % at every level).
     No verdict uses the clamp face (the lines are at 1 t and 3 t), where the stress integral converges (shear error 0.03 %, moment 0.08 % at 32 layers). */
  CHECK(nu_case||!strcmp(s_a,"CONVERGED"));
  CHECK(nu_case||!strcmp(s_c,"CONVERGED"));                                                         /* nu 0: the centre line too; at nu 0.3 it is reported (slow, non-monotone at the 0.1 % level) */
  CHECK(strcmp(s_raw,"CONVERGED"));                                                                 /* the raw peak never does (nu 0: UNVERIFIED or HOTSPOT_SENSITIVE, a weak singularity) */
  double e_fine=fabs(avg[4]/statics-1),e_coarse=fabs(avg[0]/statics-1);
  CHECK(e_fine<.01&&e_fine<e_coarse);                                                              /* within 1 % of 6FL/(bt^2) at the finest, and nearer than at the coarsest */
  if(nu_case){CHECK(!strcmp(s_raw,"SINGULARITY_SUSPECTED"));                                       /* nu 0.3: the strong singularity (slope -0.35) */
   printf("   nu 0.3: width average %.4f of statics (error %.2f %% at the finest, %.2f %% at the coarsest), centre line %.4f: both approach 1; the 1.1 %% 'plate effect' of Phase 23E was discretization\n",avg[4]/statics,100*e_fine,100*e_coarse,centre[4]/statics);}
  else{CHECK(e_fine<fabs(avg[2]/statics-1)||e_fine<.002);
   printf("   nu 0: raw peak classification %s (weak singularity, slope %.3f): reported, not gated\n",s_raw,slope);}
  /* the section equilibrium (printed above). nu 0: at the clamp face the transverse force, the axial force (relative to the force of the bending couple M / t) and the
     moment fall by more than half over the ladder and end below 2 %, 2 % and 1 %. nu 0.3: the face stress integral carries the strong corner singularity of the first
     element layer and stays at 2-3 % (bounded below 4 %, decreasing only slowly: the figures are reported, not hidden); one thickness inside the clamp it converges
     (below 1 %, below its value on the coarsest level) for both. */
  if(nu_case)CHECK(shear_error[4]<.04&&axial_error[4]<.04&&moment_error[4]<.04&&moment_error[4]<=moment_error[0]);
  else CHECK(shear_error[4]<shear_error[0]/2&&shear_error[4]<.02&&axial_error[4]<axial_error[0]/2&&axial_error[4]<.02&&moment_error[4]<.01);
  CHECK(shear_error_inside[4]<.01&&axial_error_inside[4]<.01&&moment_error_inside[4]<.01&&moment_error_inside[4]<moment_error_inside[0]);
  /* nodal forces (Phase 23G-B): the whole plane is exactly equilibrated whatever the mesh (identity at round-off, the traction force is the tip load to the tolerance of the solver); the width
     average of the through-thickness shear is V / (b t); the bending of the centre strip is statics at 1 t inside the clamp (nu 0.3: the 23F centre line is 1.0059 of statics) */
  for(unsigned where=0;where<2;where++){
   printf("   nodal forces at %s: ",where?"one thickness inside":"the clamp face");
   for(unsigned i=0;i<5;i++){printf("[%u layers: shear width average / (V/(b t)) %.5f, traction force error %.1e, identity %.1e, moment error %.1e, centre-strip bending / statics at that plane %.4f] ",ladder[i],nodal_shear_width[where][i],nodal_force_error[where][i],nodal_identity[where][i],nodal_moment_error[where][i],nodal_bending_centre[where][i]);}
   puts("");
   for(unsigned i=0;i<5;i++){
    CHECK(nodal_identity[where][i]<1e-9);CHECK(nodal_force_error[where][i]<1e-5&&nodal_moment_error[where][i]<1e-4);CHECK(fabs(nodal_shear_width[where][i]-1)<.005);}   /* B3(c): shear V/b within 0.5 % at every level */
   CHECK(fabs(nodal_bending_centre[where][4]-1)<.01+(nu_case&&!where?.02:0));}                                                                                                                                     /* bending of the centre strip within 1 % at the finest (clamp face at nu 0.3: the strong singularity, 3 %) */
 }
 /* ---- E. independence of the number of sampling points ---- */
 if(want('E')){Slab s={.L=.006,.b=.003,.t=.002,.nu=.3,.layers=8,.shear=33.333,.axial=0,.clamped=true};double sec;LabStructuralResult *r=solve(&s,&sec);
  double a[3]={.0015,.0015,0},z[3]={.0015,.0015,.002};LabSclResult exact;CHECK(!lab_structural_scl(r,a,z,AX,0,&exact).code);
  printf("E. sampling independence at x = 1.5 mm, 8 layers: exact piecewise bending %.6f MPa, membrane+bending vm %.6f MPa (%u pieces over %u elements)\n",exact.bending[0]/1e6,exact.membrane_bending_vm/1e6,exact.pieces,exact.elements_crossed);
  double previous=INFINITY;
  for(unsigned n=4;n<=1024;n*=2){LabSclResult v;CHECK(!lab_structural_scl(r,a,z,AX,n,&v).code);double d=fabs(v.bending[0]-exact.bending[0])/fabs(exact.bending[0]),dv=fabs(v.membrane_bending_vm-exact.membrane_bending_vm)/exact.membrane_bending_vm;
   printf("   Simpson %4u intervals: bending %.6f MPa (difference to exact %.2e), membrane+bending vm difference %.2e\n",n,v.bending[0]/1e6,d,dv);
   if(n>=64)CHECK(d<2e-3&&dv<2e-3);
   if(n>=32)CHECK(d<=previous*1.5+1e-12);              /* below the number of pieces (17 here) a coarse Simpson rule can be near the exact value by luck: no monotony before 32 intervals */
   previous=d;
  }
  lab_structural_result_destroy(r);}
 puts("SCL validation on T10 (uniform tension, cantilever bending and shear, combined, singular clamp, sampling independence): PASS");return 0;
}
