/* Phase 23G-B/C: traction components on a conforming plane from nodal forces (src/structural/plane.c) on real T10 solves of a slab on the thin-wall sweep mesh, and the quality
   of the elements near the lines. The slab (x length L, y width b, z thickness t) is clamped at x = 0 and loaded at x = L; the mesh has planes at k t from both
   (lab thin-wall stations), so the lines at x = 3 t, L - 3 t... are on mesh planes.
     1. uniform tension: the nodal traction components are exact to round-off (patch test), no bending, the shears vanish, on a plane that is NOT at a symmetric position;
     2. cantilever with a tip shear in z: membrane t1n = -V/(b t) for every strip (the average of the parabolic shear), bending 6 M / (b t^2) on the centre strip within the
        beam theory error;
     3. the identity: traction resultant of the plane from the + side == sum of (reaction + force) beyond the plane, force and moment, to round-off, at the default tolerance
        of the solver; and the traction force is the applied load within the tolerance of the solver;
     4. a plane the mesh does not have: conforming = false;
     5. quality: lab_structural_quality_near against lab_fem_mesh_quality (same minimum), a line far from everything, a radius that covers everything. */
#include "lab/structural.h"
#include "lab/structural_metrics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"plane nodal:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void command(LabEditor *e,const char *line){char out[4096];LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",line,r.message);CHECK(!r.code);}
typedef struct {double L,b,t,nu,pressure_x,shear;unsigned layers;bool clamped;} Slab;
static LabStructuralResult *solve(const Slab *s,LabEditor **keep){
 LabEditor *e=lab_editor_create();command(e,"part.create Slab");command(e,"sketch.create 1 YZ Profile");char text[256];
 snprintf(text,sizeof text,"sketch.rect 2 0 0 \"%.12g mm\" \"%.12g mm\"",s->b*1e3,s->t*1e3);command(e,text);snprintf(text,sizeof text,"feature.extrude 2 \"%.12g mm\" Slab",s->L*1e3);command(e,text);
 LabId mat=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Synthetic steel"}});
 LabId elastic=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=mat,.young=2e11,.poisson=s->nu,.expansion=1.2e-5,.reference_temperature=293.15,.provenance="Synthetic"}});
 LabStructuralStudy def=lab_structural_defaults();def.size=.003;def.thin_layers=s->layers;def.element_order=2;def.tolerance=1e-10;def.iterations=60000;LabId study=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=def});
 LabId region=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=1,.material=elastic,.temperature=293.15}});
 if(s->clamped){apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=0,.coordinate=0,.mask=7,.tolerance=1e-9}});}
 else{for(unsigned a=0;a<3;a++)apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=a,.coordinate=0,.mask=1u<<a,.tolerance=1e-9}});}   /* symmetry planes: uniform stress is the exact solution */
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=s->L,.type=1,.tolerance=1e-9,.x=s->pressure_x,.y=0,.z=-s->shear/(s->b*s->t)}});
 LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;LabResult st=lab_structural_solve(lab_project(e),cad,study,NULL,&r);if(st.code){fprintf(stderr,"solve: %s\n",st.message);exit(1);}
 lab_cad_cache_destroy(cad);
 if(keep){*keep=e;}
 return r;
}
static const double AX[3]={1,0,0};
static LabSclNodal nodal(const LabStructuralResult *r,double x,double y,double t,double w,bool *ok){double a[3]={x,y,0},b[3]={x,y,t};LabSclNodal v;LabResult st=lab_structural_scl_nodal(r,a,b,AX,w,&v);CHECK(!st.code);*ok=v.conforming;return v;}
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);
 const double L=.024,b=.008,t=.002;
 /* ---- 1. uniform tension ---- */
 for(unsigned layers=2;layers<=4;layers++){
  Slab s={.L=L,.b=b,.t=t,.nu=.3,.layers=layers,.pressure_x=100e6,.shear=0,.clamped=false};LabEditor *e;LabStructuralResult *r=solve(&s,&e);
  double worst_m=0,worst_b=0,worst_other=0;unsigned lines=0;
  for(double x=3*t;x<L-2*t;x+=t){          /* planes at k t from the ends are stations: 6, 8, ... mm */
   for(double y=.0023;y<.0058;y+=.0013){bool ok;LabSclNodal v=nodal(r,x,y,t,.5*t,&ok);if(!ok)continue;lines++;
    worst_m=fmax(worst_m,fabs(v.traction_m[0]-100e6)/100e6);worst_b=fmax(worst_b,fabs(v.traction_b[0])/100e6);worst_other=fmax(worst_other,(fabs(v.traction_m[1])+fabs(v.traction_m[2])+fabs(v.traction_b[1]))/100e6);}}
  printf("1. uniform tension, %u layers: %zu tets, %u lines on mesh planes: membrane error %.2e, |bending| %.2e, |shears| %.2e (of 100 MPa)\n",layers,r->mesh.element_count,lines,worst_m,worst_b,worst_other);
  CHECK(lines>=3&&worst_m<2e-6&&worst_b<2e-6&&worst_other<2e-6);
  lab_structural_result_destroy(r);lab_editor_destroy(e);}
 /* ---- 2 and 3. cantilever with a tip shear ---- */
 {const double F=26.667,V=F;
  for(unsigned layers=3;layers<=4;layers++){
   Slab s={.L=L,.b=b,.t=t,.nu=0,.layers=layers,.pressure_x=0,.shear=F,.clamped=true};LabEditor *e;LabStructuralResult *r=solve(&s,&e);
   unsigned lines=0;double worst_shear=0,worst_bend=0;if(getenv("PLANE_DEBUG"))puts("planes:");
   for(double x=3*t;x<L-2*t;x+=t){
    bool ok;LabSclNodal c=nodal(r,x,b/2,t,.5*t,&ok);if(getenv("PLANE_DEBUG"))printf("  x=%.4f mm conforming %d\n",x*1e3,ok);if(!ok)continue;lines++;
    double theory=6*F*(L-x)/(b*t*t);
    /* the tip load is in -z; the line runs from z = 0 to t: n = +z, t1 = +x: sigma_t1n membrane = sigma_xz = +V/(b t) (the downward load on the part beyond the plane is carried by the plane
       in +z on the part before it) -> |membrane| = V/(b t) */
    worst_shear=fmax(worst_shear,fabs(fabs(c.traction_m[2])/(V/(b*t))-1));worst_bend=fmax(worst_bend,fabs(fabs(c.traction_b[0])/theory-1));
    LabPlaneResultant pr;double origin[3]={x,0,0};CHECK(!lab_structural_plane_resultant(r,0,x,origin,&pr).code&&pr.conforming);
    CHECK(pr.identity_force<1e-9&&pr.identity_moment<1e-9);
    double f_tip=fabs(pr.traction_force[2]);CHECK(fabs(f_tip-F)<1e-6*F);                      /* the traction force on the plane is the applied tip load, to the tolerance of the solver */
    double m_arm=fabs(pr.traction_moment[1]);CHECK(fabs(m_arm-F*(L-x))<1e-5*F*L);}
   printf("2. cantilever F = %.3f N, %u layers: %u planes, shear error %.3f %%, centre-strip bending error %.3f %% (beam theory, off the clamp), identity ok\n",F,layers,lines,100*worst_shear,100*worst_bend);
   CHECK(lines>=2&&worst_shear<.02&&worst_bend<.08);          /* the planes 3 t from the clamp and from the load */
   /* 4. a plane the mesh does not have */
   bool ok;LabSclNodal v=nodal(r,3.37e-3,b/2,t,.5*t,&ok);CHECK(!ok&&!v.conforming);
   lab_structural_result_destroy(r);lab_editor_destroy(e);}
 }
 /* ---- 5. quality near the lines ---- */
 {Slab s={.L=L,.b=b,.t=t,.nu=.3,.layers=3,.pressure_x=100e6,.shear=0,.clamped=false};LabEditor *e;LabStructuralResult *r=solve(&s,&e);
  LabFemQuality q;CHECK(!lab_fem_mesh_quality(&r->mesh,&q).code);
  double line[6]={.012,.004,0,.012,.004,t};LabQualityNear n;
  CHECK(!lab_structural_quality_near(&r->mesh,line,1,2*t,1.0,0.0,&n).code);
  printf("5. quality: global minimum %.4f (lab_fem_mesh_quality %.4f), near the line (2 t) %zu of %zu elements, minimum %.4f\n",n.minimum,q.minimum_jacobian,n.near_elements,n.elements,n.minimum_near);
  CHECK(fabs(n.minimum-q.minimum_jacobian)<1e-12&&n.near_elements>0&&n.near_elements<n.elements&&n.minimum_near>=n.minimum&&n.below_near==n.near_elements);
  double far[6]={5,5,5,5,5,6};CHECK(!lab_structural_quality_near(&r->mesh,far,1,2*t,1.0,0.0,&n).code&&n.near_elements==0);
  CHECK(!lab_structural_quality_near(&r->mesh,line,1,1.0,0.5,0.0,&n).code&&n.near_elements==n.elements);
  CHECK(!lab_structural_quality_near(&r->mesh,NULL,0,2*t,0.5,0.0,&n).code&&n.near_elements==0&&n.below_far==0);
  lab_structural_result_destroy(r);lab_editor_destroy(e);}
 puts("PASS: nodal-force traction on conforming planes, equilibrium identity, quality near the lines");
 return 0;
}
