/* Phase 25A: the layered J2 element of the corotational shell. Modes: element | strip (added below). The element mode checks, on one rectangular CR-MITC4 element at large rotations,
     E1 yield stress -> infinity gives the elastic element (force, tangent, local coordinates, energies) to rounding;
     E2 the tangent is the exact derivative of the force in plastic states (central differences, the committed history held);
     E3 the incremental potential (elastic energy + the work increment) has the force as its gradient: the variational structure the line search relies on;
     E4 the committed history is read, never written; failures leave the trial array alone; the unloading path is elastic. */
#include "reduced_fixture.h"
#include "lab/nonlinear_shell.h"
#include "lab/collapse.h"
#include "lab/platform.h"
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"shell_plastic_element:%d %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct {LabReducedMesh mesh;LabNonlinearShellTable *table;unsigned layers;} One;
static One make(double a,double b,double t,double young,double poisson,double yield,double hardening,unsigned layers){
 One o={.layers=layers};o.mesh.nodes=calloc(4,sizeof *o.mesh.nodes);o.mesh.elements=calloc(1,sizeof *o.mesh.elements);o.mesh.node_count=4;o.mesh.element_count=1;
 o.mesh.nodes[0]=(LabVec3){0,0,0};o.mesh.nodes[1]=(LabVec3){a,0,0};o.mesh.nodes[2]=(LabVec3){a,b,0};o.mesh.nodes[3]=(LabVec3){0,b,0};
 for(unsigned i=0;i<4;i++)o.mesh.elements[0].node[i]=i;
 o.mesh.elements[0].count=4;o.mesh.elements[0].thickness=t;o.mesh.hash=12345;
 CHECK(!lab_nonlinear_shell_table_create(&o.mesh,&young,&poisson,&o.table).code);
 if(yield>0){
  CHECK(!lab_nonlinear_shell_table_set_layers(o.table,layers).code);
  LabConstitutiveProperties m={.young=young,.poisson=poisson,.yield=yield,.hardening=hardening,.plastic=true,.plastic_limit=.2};
  CHECK(!lab_nonlinear_shell_table_set_plastic(o.table,0,&m).code);
 }
 return o;
}
static void release(One *o){lab_nonlinear_shell_table_destroy(o->table);free(o->mesh.nodes);free(o->mesh.elements);}
static unsigned seed=20251024;
static double rnd(void){seed=seed*1664525u+1013904223u;return (double)(seed>>8)/8388608.0-1;}
/* a smooth deformation: stretch, bend, shear and rotate */
static void field(const One *o,double amount,double u[24]){
 (void)o;static const double x[4][2]={{0,0},{1,0},{1,1},{0,1}};
 for(unsigned n=0;n<4;n++){
  const double X=x[n][0],Y=x[n][1];
  u[6*n]=amount*(.012*X+.004*Y-.002*X*Y);u[6*n+1]=amount*(-.004*X+.006*Y+.001*X*Y);u[6*n+2]=amount*(.02*X*X-.015*Y+.01*X*Y);
  u[6*n+3]=amount*(.35*Y-.20*X+.05*X*Y);u[6*n+4]=amount*(.30*X-.25*Y+.03*X*Y);u[6*n+5]=amount*(.02*X-.03*Y);
 }
}
static double relative(const double *a,const double *b,size_t n,double floor){double m=0,d=0;for(size_t i=0;i<n;i++){m=fmax(m,fabs(a[i]));d=fmax(d,fabs(a[i]-b[i]));}return d/fmax(m,floor);}
static void elastic_equivalence(void){
 const double a=.02,b=.01,t=.0014,E=69e9,nu=.33;double worst_f=0,worst_k=0,worst_q=0,worst_e=0;
 for(unsigned layers=3;layers<=21;layers+=6){
  One e=make(a,b,t,E,nu,0,0,3),p=make(a,b,t,E,nu,1e15,0,layers);
  for(unsigned k=0;k<6;k++){
   double u[24];field(&e,.2*(k+1),u);for(unsigned i=0;i<24;i++)u[i]+=1e-4*rnd();
   LabNonlinearShellElement ee,pe;LabShellLayerState committed[4*LAB_SHELL_LAYER_LIMIT],trial[4*LAB_SHELL_LAYER_LIMIT];memset(committed,0,sizeof committed);
   CHECK(!lab_nonlinear_shell_evaluate(lab_nonlinear_shell_table_element(e.table,0),u,&ee).code);
   CHECK(lab_nonlinear_shell_evaluate(lab_nonlinear_shell_table_element(p.table,0),u,&pe).code);   /* a plastic reference refuses the elastic entry */
   CHECK(!lab_nonlinear_shell_evaluate_plastic(lab_nonlinear_shell_table_element(p.table,0),u,committed,trial,&pe).code);
   worst_f=fmax(worst_f,relative(ee.force,pe.force,24,1e-30));worst_k=fmax(worst_k,relative(ee.tangent,pe.tangent,576,1e-30));worst_q=fmax(worst_q,relative(ee.local,pe.local,24,1e-30));
   double en=0;for(unsigned i=0;i<4;i++)en=fmax(en,fabs(ee.energy[i]-pe.energy[i])/fmax(fabs(ee.energy[i]),1e-30));worst_e=fmax(worst_e,en);
   CHECK(pe.dissipation==0&&pe.layers_yielded==0&&pe.maximum_kappa==0);
   for(unsigned i=0;i<4*layers;i++)CHECK(trial[i].kappa==0&&trial[i].work==0);
  }
  release(&e);release(&p);
 }
 printf("E1 yield -> 1e15 Pa, layers 3, 9, 15, 21: force %.2e, tangent %.2e, local coordinates %.2e, energies %.2e (relative to the largest entry)\n",worst_f,worst_k,worst_q,worst_e);
 CHECK(worst_f<1e-11&&worst_k<1e-11&&worst_q<1e-14&&worst_e<1e-11);
}
/* the history of a previous accepted state for the plastic element: evaluate there from zero, keep its trial as the committed one */
static void advance(const One *o,const double u[24],const LabShellLayerState *from,LabShellLayerState *to,LabNonlinearShellElement *out){
 CHECK(!lab_nonlinear_shell_evaluate_plastic(lab_nonlinear_shell_table_element(o->table,0),u,from,to,out).code);
}
static void tangent_and_potential(void){
 const double a=.02,b=.01,t=.0014,E=69e9,nu=.33;double worst_k=0,worst_g=0,worst_scale=0;unsigned yielded_cases=0;
 for(unsigned layers=5;layers<=15;layers+=5)for(unsigned hard=0;hard<2;hard++){
  One o=make(a,b,t,E,nu,276e6,hard?2e9:0,layers);const LabNonlinearShellReference *ref=lab_nonlinear_shell_table_element(o.table,0);
  for(unsigned k=0;k<6;k++){
   LabShellLayerState zero[4*LAB_SHELL_LAYER_LIMIT],c1[4*LAB_SHELL_LAYER_LIMIT],c2[4*LAB_SHELL_LAYER_LIMIT],trial[4*LAB_SHELL_LAYER_LIMIT];memset(zero,0,sizeof zero);
   LabNonlinearShellElement r;double u0[24],u[24];
   field(&o,.15+.05*k,u0);advance(&o,u0,zero,c1,&r);              /* history: one plastic step */
   field(&o,.30+.10*k,u);for(unsigned i=0;i<24;i++)u[i]+=2e-4*rnd();
   advance(&o,u,c1,trial,&r);if(r.layers_yielded)yielded_cases++;
   LabNonlinearShellElement base=r;
   /* committed work at u0 with its own history: the potential's reference */
   LabNonlinearShellElement at0;advance(&o,u0,c1,c2,&at0);const double work0=at0.plastic_work;
   /* E2: tangent = d force / d u */
   double h=1e-7,worst=0,scale=0;
   for(unsigned j=0;j<24;j++){
    double up[24],um[24];memcpy(up,u,sizeof up);memcpy(um,u,sizeof um);const double step=h*(j%6<3?1:1);up[j]+=step;um[j]-=step;
    LabNonlinearShellElement rp,rm;LabShellLayerState t1[4*LAB_SHELL_LAYER_LIMIT],t2[4*LAB_SHELL_LAYER_LIMIT];
    CHECK(!lab_nonlinear_shell_evaluate_plastic(ref,up,c1,t1,&rp).code&&!lab_nonlinear_shell_evaluate_plastic(ref,um,c1,t2,&rm).code);
    for(unsigned i=0;i<24;i++){
     const double fd=(rp.force[i]-rm.force[i])/(2*step),kt=base.tangent[24*i+j];
     worst=fmax(worst,fabs(fd-kt));scale=fmax(scale,fabs(kt));
    }
    /* E3: gradient of the incremental potential */
    const double pp=rp.energy[0]+rp.energy[1]+rp.energy[2]+rp.energy[3]+(rp.plastic_work-work0),pm=rm.energy[0]+rm.energy[1]+rm.energy[2]+rm.energy[3]+(rm.plastic_work-work0);
    const double gradient=(pp-pm)/(2*step);
    worst_g=fmax(worst_g,fabs(gradient-base.force[j])/fmax(fabs(base.force[j]),1e-3*scale*1e-6));
    (void)worst_scale;
   }
   worst_k=fmax(worst_k,worst/scale);
   /* symmetry of the tangent */
   for(unsigned i=0;i<24;i++)for(unsigned j=0;j<i;j++)CHECK(base.tangent[24*i+j]==base.tangent[24*j+i]);
  }
  release(&o);
 }
 printf("E2 tangent against central differences of the force in plastic states (%u of 36 evaluations yield): worst error %.3e of the largest tangent entry\n",yielded_cases,worst_k);
 printf("E3 gradient of the incremental potential (elastic energy + work increment) against the force: worst relative error %.3e\n",worst_g);
 CHECK(yielded_cases>=24&&worst_k<1e-6);
 CHECK(worst_g<1e-4);
}
static void history_rules(void){
 const double a=.02,b=.01,t=.0014,E=69e9,nu=.33;One o=make(a,b,t,E,nu,276e6,2e9,9);const LabNonlinearShellReference *ref=lab_nonlinear_shell_table_element(o.table,0);
 LabShellLayerState zero[36],c1[36],trial[36],copy[36];memset(zero,0,sizeof zero);LabNonlinearShellElement r;double u[24],u0[24];
 field(&o,.5,u0);advance(&o,u0,zero,c1,&r);CHECK(r.layers_yielded>0&&r.maximum_kappa>0&&r.dissipation>0&&r.plastic_work>=r.dissipation);
 memcpy(copy,c1,sizeof c1);field(&o,.9,u);advance(&o,u,c1,trial,&r);CHECK(!memcmp(copy,c1,sizeof c1));   /* committed untouched */
 /* a failing evaluation leaves the trial array as it was */
 LabShellLayerState keep[36];memset(trial,0x5a,sizeof trial);memcpy(keep,trial,sizeof trial);double bad[24];memcpy(bad,u,sizeof bad);bad[3]=NAN;
 CHECK(lab_nonlinear_shell_evaluate_plastic(ref,bad,c1,trial,&r).code&&!memcmp(keep,trial,sizeof trial));
 /* unloading to the committed displacement: no plastic increment, the stress is the committed one, the tangent is symmetric positive on the elastic/continuum part */
 LabNonlinearShellElement again;LabShellLayerState c2[36];advance(&o,u0,c1,c2,&again);
 double change=0;for(unsigned i=0;i<36;i++)change=fmax(change,fabs(c2[i].kappa-c1[i].kappa));
 CHECK(change<1e-12);printf("E4 re-evaluating a committed state adds no plastic strain (max change in kappa %.2e); committed history untouched by a later evaluation; a failed evaluation leaves the trial array alone\n",change);
 /* a small unloading (5 % of the displacement, far from reverse yielding) is elastic everywhere: no kappa grows, the work and the dissipation do not change */
 for(unsigned i=0;i<24;i++)u[i]=.95*u0[i];
 LabNonlinearShellElement released;LabShellLayerState c3[36];advance(&o,u,c1,c3,&released);
 double dk=0,dw=0;for(unsigned i=0;i<36;i++){dk=fmax(dk,fabs(c3[i].kappa-c1[i].kappa));dw=fmax(dw,fabs(c3[i].work-c1[i].work));}
 CHECK(dk<1e-12&&dw<1e-9&&released.layers_yielded==0);printf("E4 a 5%% unloading is elastic: no layer yields, kappa and plastic work unchanged\n");
 release(&o);
}
/* ====================================================== the cantilever strip (B2) ====================================================== */
static double STRIP_LENGTH=.2;   /* m: B3 uses a shorter strip so that the solid mesh stays small */
typedef struct {ReducedFixture f;double L,b,t,E,nu,yield,hardening,reference;unsigned divisions,layers;LabId load,bc_tip;} Strip;
/* L = 0.2, b = 0.02, t = 0.01 m: L / t = 20, so shear deformation is 0.2 % and the rotations stay small up to the plateau; the material is chosen for the test (E = 70 GPa, yield strain 2e-4) so that
   the plastic range is reached at a tip deflection of a few percent of L: this is a validation material, not a design one. The reference tip load is the beam first-yield load M_y / L. */
static Strip strip(unsigned divisions,unsigned layers,double hardening,double nu,bool displacement_control){
 Strip s={.L=STRIP_LENGTH,.b=.02,.t=.01,.E=70e9,.nu=nu,.yield=14e6,.hardening=hardening,.divisions=divisions,.layers=layers};
 s.f=reduced_fixture(2,0,s.L,s.b,s.t,0,0,s.L/divisions);ReducedFixture *f=&s.f;
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f->editor),f->material);mat.young=s.E;mat.poisson=nu;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f->material,.structural_material=mat});
 LabStructuralStudy st=*lab_structural_study(lab_project(f->editor),f->study);st.type=2;st.tolerance=1e-10;st.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=st});   /* before the plastic record: J2 needs a nonlinear study */
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=f->material,.yield=s.yield,.hardening=hardening,.plastic_limit=1}});
 s.reference=s.yield*s.b*s.t*s.t/6/s.L;
 LabId support=0;
 if(getenv("FREE_ROOT")){   /* exploration: root slope fixed on all nodes, the translations and symmetry rotations of the centre node only (the cross-section is free) */
  support=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=1,.axis=0,.coordinate=0,.mask=16,.tolerance=1e-9}});
  reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=3,.px=0,.py=0,.pz=0,.mask=47,.tolerance=1e-9}});
 }else support=reduced_bc(f,0,0,63);
 s.load=reduced_load(f,6,0,0,displacement_control?0:-s.reference);
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=s.load,.kind=1,.ox=s.L,.zone=.001,.provenance="Dead remote end force"}});
 if(!getenv("FREE_ROOT"))reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.001,.provenance="Fixed strip root"}});
 if(displacement_control)s.bc_tip=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=1,.axis=0,.coordinate=s.L,.mask=4,.tolerance=1e-9,.z=-1}});
 return s;
}
static void strip_settings(Strip *s,double initial,double maximum,double target,bool displacement_control,bool arc){
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(s->f.study);n.geometric=1;n.initial_step=initial;n.maximum_step=maximum;n.minimum_step=1e-7;n.force_tolerance=1e-9;n.displacement_tolerance=1e-10;n.shell_layers=s->layers;n.increments=4000;
 if(arc){n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.arc_lambda_target=target;n.initial_step=0;n.maximum_step=.25;}
 reduced_apply(s->f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
 if(!arc)reduced_apply(s->f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=s->f.study,.sequence=0,.load=displacement_control?0:target,.displacement=displacement_control?target:1,.thermal=0}});
}
static LabStructuralResult *run_strip(Strip *s,LabResult *status){LabStructuralResult *r=NULL;*status=lab_structural_solve_observed(lab_project(s->f.editor),s->f.cad,s->f.study,NULL,NULL,NULL,NULL,NULL,NULL,&r);return r;}
/* The exact elastic-perfectly plastic cantilever of rectangular section, small displacements: p = P / P_y in [1, 1.5), tip deflection in units of kappa_y L^2. */
static double exact_deflection(double p){
 if(p<=1)return p/3;
 const double xi=1/p,u1=3-2*p,tail=(1./(4*p*p))*((6-2./3)-(6*sqrt(u1)-(2./3)*u1*sqrt(u1)));return p*xi*xi*xi/3+tail;
}
static Strip pure_bending(unsigned divisions,unsigned layers,double hardening,double nu){
 Strip s={.L=STRIP_LENGTH,.b=.02,.t=.01,.E=70e9,.nu=nu,.yield=14e6,.hardening=hardening,.divisions=divisions,.layers=layers};
 s.f=reduced_fixture(2,0,s.L,s.b,s.t,0,0,s.L/divisions);ReducedFixture *f=&s.f;
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f->editor),f->material);mat.young=s.E;mat.poisson=nu;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f->material,.structural_material=mat});
 LabStructuralStudy st=*lab_structural_study(lab_project(f->editor),f->study);st.type=2;st.tolerance=1e-10;st.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=st});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=f->material,.yield=s.yield,.hardening=hardening,.plastic_limit=1}});
 s.reference=s.yield*s.b*s.t*s.t/6;   /* the first-yield moment M_y */
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=1,.axis=0,.coordinate=0,.mask=16,.tolerance=1e-9}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=3,.px=0,.py=0,.pz=0,.mask=47,.tolerance=1e-9}});   /* x, y, z, rx, rz of the centre node: symmetry, no rigid mode, nothing on the cross-section */
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=1,.axis=0,.coordinate=s.L,.mask=16,.tolerance=1e-9,.ry=1}});
 return s;
}
static void pure_exploration(unsigned divisions,unsigned layers,double hardening,double nu,double ratio){
 Strip s=pure_bending(divisions,layers,hardening,nu);const double ky=2*s.yield/(s.E*s.t),theta=ratio*ky*s.L;
 strip_settings(&s,.01,.03,theta,true,false);LabResult st;LabStructuralResult *r=run_strip(&s,&st);
 printf("solve: code %d \"%s\"\n",st.code,st.message);
 if(r){const LabNonlinearResult *h=r->nonlinear;printf("increments %zu accepted %u rejected %u max kappa %.4g energy residual %.3e\n",h->increment_count,h->accepted,h->rejected,h->maximum_plastic_strain,h->energy_residual);
  const double Mp=s.yield*s.b*s.t*s.t/4;
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;
   printf("  %3zu theta/(ky L) %.4f  M/My %.6f  M/Mp %.6f  ratio %.4f kappa %.3e  beam theory M/My %.6f\n",i,v->displacement/(ky*s.L),v->reaction/s.reference,v->reaction/Mp,v->yield_ratio,v->maximum_plastic_strain,
          v->displacement/(ky*s.L)<=1?v->displacement/(ky*s.L):1.5-.5/pow(v->displacement/(ky*s.L),2));}
  lab_structural_result_destroy(r);}
 reduced_free(&s.f);
}
/* ====================================== B4: a column whose limit point is made by the plasticity ====================================== */
/* The 23D strip (L = 10, b = 1, t = 0.1, E = 1.2e6, nu = 0): clamped at the root, a compressive end load of reference 1 (dead, along x) and a small lateral end load. The Euler load of the elastic strip
   is 2.467; a yield stress of 18 gives a squash load of 1.8, so the plastic beam-column interaction ends the stable path BEFORE any elastic critical point: the load goes through a maximum and then falls
   while the deflection grows (the unloading branch, which only the arc length can follow). */
static Strip strut(unsigned divisions,unsigned layers,double hardening,double yield,double lateral){
 Strip s={.L=10,.b=1,.t=.1,.E=1.2e6,.nu=0,.yield=yield,.hardening=hardening,.divisions=divisions,.layers=layers};
 s.f=reduced_fixture(2,0,s.L,s.b,s.t,0,0,s.L/divisions);ReducedFixture *f=&s.f;
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f->editor),f->material);mat.young=s.E;mat.poisson=s.nu;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f->material,.structural_material=mat});
 LabStructuralStudy st=*lab_structural_study(lab_project(f->editor),f->study);st.type=2;st.tolerance=1e-10;st.iterations=30000;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=st});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=f->material,.yield=yield,.hardening=hardening,.plastic_limit=1}});
 LabId support=reduced_bc(f,0,0,63),load=reduced_load(f,6,-1,0,lateral);
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=1,.ox=s.L,.zone=.1,.provenance="Dead remote end force"}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=support,.kind=3,.zone=.1,.provenance="Fixed strip root"}});
 s.reference=1;return s;
}
static void strut_settings(Strip *s,double arc_max,unsigned steps,double displacement_limit){
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(s->f.study);n.geometric=1;n.control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;n.force_tolerance=1e-9;n.displacement_tolerance=1e-10;n.shell_layers=s->layers;n.increments=3000;
 n.arc_lambda_target=0;n.arc_max_steps=steps;n.arc_max_displacement=displacement_limit;n.arc_load_scale=2;if(arc_max>0){n.arc_maximum=arc_max;n.arc_initial=fmin(arc_max,.05);}
 reduced_apply(s->f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
}
static void strut_exploration(unsigned divisions,unsigned layers,double hardening,double yield,double lateral,double arc_max,unsigned steps,double displacement_limit,bool verbose){
 Strip s=strut(divisions,layers,hardening,yield,lateral);strut_settings(&s,arc_max,steps,displacement_limit);
 LabResult st;double started=lab_monotonic_seconds();LabStructuralResult *r=run_strip(&s,&st);
 printf("solve: code %d \"%s\" (%.2f s)\n",st.code,st.message,lab_monotonic_seconds()-started);
 if(r){const LabNonlinearResult *h=r->nonlinear;
  printf("displacement planes %u corner overrides %u\n",h->plastic_displacement_planes,h->plastic_corner_points);
  printf("increments %zu accepted %u rejected %u termination %s complete %d critical points %u factorizations %u cutbacks %u probes %u; plastic work %.5e dissipation %.5e external work %.5e energy residual %.3e max kappa %.4g\n",
   h->increment_count,h->accepted,h->rejected,lab_nonlinear_termination_name(h->termination),h->complete,h->critical_point_count,h->arc_factorizations,h->arc_cutbacks,h->arc_probes,h->plastic_work,h->dissipation,h->external_work,h->energy_residual,h->maximum_plastic_strain);
  {LabCollapse c;LabResult cs=lab_collapse_of(r,&c);
   if(cs.code)printf("collapse: %s\n",cs.message);
   else printf("collapse: event %s (confirmed %d) at %.6f in [%.6f, %.6f]; first yield %.6f; collapse load %.6f%s; reached %.6f stable to %.6f unknown %d; kappa max %.4g at collapse %.4g; limit %.3g reached %d at %.6f; balance %.3e; complete %d stalled %d\n",
    lab_collapse_event_name(c.event),c.event_confirmed,c.event_load,c.event_low,c.event_high,c.yield_load,c.collapse_load,c.lower_bound?" (LOWER BOUND)":"",c.load_reached,c.load_stable,c.stability_unknown,c.maximum_kappa,c.kappa_at_collapse,c.plastic_limit,c.ductility_reached,c.ductility_load,c.energy_balance,c.path_complete,c.stalled);}
  double peak=0;for(size_t i=0;i<h->increment_count;i++)if(h->increments[i].accepted)peak=fmax(peak,h->increments[i].load);
  printf("largest load factor on the path %.6f (squash load %.4f, Euler %.4f)\n",peak,yield*s.b*s.t,3.14159265358979*3.14159265358979*s.E*s.b*s.t*s.t*s.t/12/(4*s.L*s.L));
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!verbose&&v->accepted&&i%4)continue;
   printf("  %3zu %s lambda %.6f s %.4f step %.4f it %u res %.1e n_neg %u %-7s tl %+.3f maxu %.5f kappa %.3e ratio %.3f reason %u\n",i,v->accepted?"acc":"REJ",v->load,v->arc_length,v->arc_step,v->iterations,v->residual,v->negative,lab_equilibrium_stability_name(v->stability),v->tangent_load,v->maximum_displacement,v->maximum_plastic_strain,v->yield_ratio,v->reason);}
  for(unsigned k=0;k<h->critical_point_count;k++){const LabNonlinearCriticalPoint *c=h->critical_points+k;
   printf("  critical %u: %s dn %u->%u lambda_c %.6f extremum %.6f bracket [%.6f, %.6f] width %.2e probes %u agree %d flip %d rho [%.1e %.1e] tolerance_met %d\n",k,lab_critical_kind_name(c->kind),c->negative_lo,c->negative_hi,c->lambda_critical,c->lambda_extremum,c->lambda_lo,c->lambda_hi,c->relative_width,c->probes,c->tests_agree,c->flip,c->rho_lo,c->rho_hi,c->tolerance_met);}
  lab_structural_result_destroy(r);}
 reduced_free(&s.f);
}
static void strip_exploration(unsigned divisions,unsigned layers,double target,bool displacement){
 Strip s=strip(divisions,layers,0,0,displacement);strip_settings(&s,displacement?.02:.05,displacement?.05:.05,target,displacement,false);
 LabResult st;double started=lab_monotonic_seconds();LabStructuralResult *r=run_strip(&s,&st);
 printf("solve: code %d \"%s\" (%.2f s)\n",st.code,st.message,lab_monotonic_seconds()-started);
 if(r){const LabNonlinearResult *h=r->nonlinear;
  const double ky=2*s.yield/(s.E*s.t),scale=ky*s.L*s.L;
  printf("increments %zu accepted %u rejected %u plastic work %.6e J dissipation %.6e energy residual %.3e max kappa %.4g yield ratio %.4g layers %u\n",h->increment_count,h->accepted,h->rejected,h->plastic_work,h->dissipation,h->energy_residual,h->maximum_plastic_strain,h->yield_ratio,h->shell_layers);
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;
   if(displacement)printf("  %3zu factor %.6f iters %u ls %u ratio %.4f kappa %.4e tip %.6e reaction %.6f (P/P_ref) work %.4e\n",i,v->displacement,v->iterations,v->line_searches,v->yield_ratio,v->maximum_plastic_strain,v->maximum_displacement,v->reaction/s.reference,v->plastic_work);
   else printf("  %3zu lambda %.6f iters %u ls %u ratio %.4f kappa %.4e tip %.6e exact %.6e work %.4e\n",i,v->load,v->iterations,v->line_searches,v->yield_ratio,v->maximum_plastic_strain,v->maximum_displacement,exact_deflection(v->load)*scale,v->plastic_work);}
  lab_structural_result_destroy(r);}
 reduced_free(&s.f);
}
/* ============================================ B3: the same clamped cantilever as a T10 solid with the existing J2 ============================================ */
typedef struct {double load,tip,reaction,kappa;unsigned iterations;} CurvePoint;
typedef struct {CurvePoint point[512];size_t count;double seconds;} Curve;
static LabId solid_apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void solid_command(LabEditor *e,const char *line){char out[4096];LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",line,r.message);CHECK(!r.code);}
/* L x b x t block along x, clamped at x = 0, tip traction (a shear on the end face) = lambda P_ref, J2 with hardening, geometry linear (the existing solid J2 refuses finite rotations) */
static void solid_curve(double L,double b,double t,double E,double nu,double yield,double hardening,double size,double reference_load,double target,Curve *curve){
 LabEditor *e=lab_editor_create();char line[256];
 solid_command(e,"part.create Strip");solid_command(e,"sketch.create 1 XY Profile");
 snprintf(line,sizeof line,"sketch.rect 2 0 0 \"%.17g m\" \"%.17g m\"",L,b);solid_command(e,line);snprintf(line,sizeof line,"feature.extrude 2 \"%.17g m\" Solid",t);solid_command(e,line);
 LabId base=solid_apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=2700,.name="Validation"}});
 LabId material=solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.material=base,.version=1,.young=E,.poisson=nu,.reference_temperature=293.15,.provenance="Validation"}});
 LabStructuralStudy def=lab_structural_defaults();def.type=2;def.element_order=2;def.size=size;def.tolerance=1e-10;def.iterations=40000;
 LabId study=solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=def});
 LabId region=solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=1,.material=material,.temperature=293.15}});
 solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=material,.yield=yield,.hardening=hardening,.plastic_limit=1}});
 solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=0,.coordinate=0,.mask=7,.tolerance=1e-9}});
 solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=L,.tolerance=1e-9,.type=1,.z=-reference_load/(b*t)}});
 LabStructuralNonlinear n=lab_structural_nonlinear_defaults(study);n.geometric=0;n.initial_step=.1;n.maximum_step=.1;n.minimum_step=1e-6;n.force_tolerance=1e-8;n.displacement_tolerance=1e-9;n.increments=2000;n.iterations=40;
 solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=n});
 solid_apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=0,.load=target,.displacement=1,.thermal=0}});
 LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;double started=lab_monotonic_seconds();LabResult st=lab_structural_solve(lab_project(e),cad,study,NULL,&r);curve->seconds=lab_monotonic_seconds()-started;
 if(st.code)fprintf(stderr,"solid solve: %s\n",st.message);
 CHECK(!st.code&&r&&r->nonlinear);
 curve->count=0;for(size_t i=0;i<r->nonlinear->increment_count&&curve->count<512;i++){const LabNonlinearIncrement *v=r->nonlinear->increments+i;if(!v->accepted)continue;
  curve->point[curve->count++]=(CurvePoint){.load=v->load,.tip=v->maximum_displacement,.kappa=v->maximum_plastic_strain,.iterations=v->iterations};}
 printf("solid T10 size %.4g: %zu elements, %zu nodes, %zu accepted increments, %.1f s\n",size,r->mesh.element_count,r->mesh.node_count,curve->count,curve->seconds);
 lab_structural_result_destroy(r);lab_cad_cache_destroy(cad);lab_editor_destroy(e);
}
static void shell_curve(unsigned divisions,unsigned layers,double hardening,double nu,double target,Curve *curve,const Strip *like){
 (void)like;Strip s=strip(divisions,layers,hardening,nu,false);strip_settings(&s,.05,.05,target,false,false);LabResult st;double started=lab_monotonic_seconds();LabStructuralResult *r=run_strip(&s,&st);curve->seconds=lab_monotonic_seconds()-started;
 if(st.code)fprintf(stderr,"shell solve: %s\n",st.message);
 CHECK(!st.code&&r);
 curve->count=0;for(size_t i=0;i<r->nonlinear->increment_count&&curve->count<512;i++){const LabNonlinearIncrement *v=r->nonlinear->increments+i;if(!v->accepted)continue;
  curve->point[curve->count++]=(CurvePoint){.load=v->load,.tip=v->maximum_displacement,.kappa=v->maximum_plastic_strain,.iterations=v->iterations};}
 printf("shell %u elements along, %u layers: %zu accepted increments, %.1f s\n",divisions,layers,curve->count,curve->seconds);
 lab_structural_result_destroy(r);reduced_free(&s.f);
}
static double tip_at(const Curve *c,double load){   /* piecewise-linear tip displacement at a load factor */
 for(size_t i=1;i<c->count;i++)if(c->point[i].load>=load){const CurvePoint *a=c->point+i-1,*b=c->point+i;return a->tip+(load-a->load)/(b->load-a->load)*(b->tip-a->tip);}
 return c->point[c->count-1].tip;
}
typedef struct {double elastic,to13,at14,seconds;} SolidGap;   /* worst |shell / solid - 1| at equal load: lambda <= 1, 1.1 .. 1.3, and lambda = 1.4 */
static SolidGap compare_solid(unsigned divisions,double size,double hardening,double nu,double target){
 Strip proto=strip(divisions,11,hardening,nu,false);   /* only for the geometry and the reference load */
 const double L=proto.L,b=proto.b,t=proto.t,E=proto.E,Y=proto.yield,P=proto.reference;reduced_free(&proto.f);
 Curve solid,shell;solid_curve(L,b,t,E,nu,Y,hardening,size,P,target,&solid);shell_curve(divisions,11,hardening,nu,target,&shell,NULL);
 SolidGap gap={0,0,0,solid.seconds};double worst=0,worst_plastic=0;printf("   lambda      tip(shell)     tip(solid)   ratio\n");
 for(double load=.2;load<=target+1e-9;load+=.1){const double a=tip_at(&shell,load),c=tip_at(&solid,load),d=fabs(a/c-1);printf("   %.2f   %.6e  %.6e  %.4f\n",load,a,c,a/c);worst=fmax(worst,d);if(load>1.1)worst_plastic=fmax(worst_plastic,d);
  if(load<=1.0+1e-9)gap.elastic=fmax(gap.elastic,d);else if(load<=1.3+1e-9)gap.to13=fmax(gap.to13,d);else if(load<=1.4+1e-9)gap.at14=d;}
 printf("worst difference of the tip deflection at equal load: %.2f %% (%.2f %% beyond lambda 1.1)\n",100*worst,100*worst_plastic);
 return gap;
}
/* B3: the shell against the solid T10 J2 of Phase 22, the same clamped strip (L = 0.1, b = 0.02, t = 0.01 m, E = 70 GPa, yield 14 MPa, H = 2 GPa, nu = 0.3), the tip load; the solid refined twice.
   Declared tolerances (the solid is the reference and is itself discretized: its coarse mesh is stiffer, 1.5 % in the elastic range at 0.01 m): the finer solid agrees with the shell within 0.5 % of the tip deflection in the elastic range,
   within 1 % in the plastic range up to 1.3 of the first yield, within 2 % at 1.4 (the plateau begins: a small difference of the load is a large one of the deflection), and the difference falls with the solid mesh (the solid converges
   to the shell). A slow check: the finer solid has 3000 elements and takes about 5 minutes (`make test-shell-solid`, not part of `make test`). */
static void gate_b3(void){
 printf("B3 the cantilever strip, the shell (10 elements along, 11 layers) against the T10 solid with the existing J2 of Phase 22, same load, same hardening\n");
 const double sizes[2]={.01,.0067};SolidGap gap[2];
 for(unsigned i=0;i<2;i++){printf("--- solid size %.4g m\n",sizes[i]);gap[i]=compare_solid(10,sizes[i],2e9,.3,1.4);}
 printf("worst differences: size %.4g: elastic %.2f %%, plastic to 1.3 %.2f %%, at 1.4 %.2f %%; size %.4g: elastic %.2f %%, plastic to 1.3 %.2f %%, at 1.4 %.2f %%\n",sizes[0],100*gap[0].elastic,100*gap[0].to13,100*gap[0].at14,sizes[1],100*gap[1].elastic,100*gap[1].to13,100*gap[1].at14);
 CHECK(gap[1].elastic<.005);CHECK(gap[1].to13<.01);CHECK(gap[1].at14<.02);
 CHECK(gap[1].elastic<gap[0].elastic&&gap[1].to13<gap[0].to13);   /* the solid converges to the shell */
 printf("PASS B3\n");
}
/* ====================================================== B2: gates of the cantilever strip ====================================================== */
static LabStructuralResult *solved_strip(Strip *s,LabResult *status){LabStructuralResult *r=run_strip(s,status);if(status->code)fprintf(stderr,"strip solve: %s\n",status->message);CHECK(!status->code&&r);return r;}
static double beam_bilinear_moment(double kappa,double E,double yield,double H,double b,double t){   /* exact moment of a rectangular section, bilinear material (H = d yield / d plastic strain), uniaxial stress in every fibre */
 const double ky=2*yield/(E*t),Et=E*H/(E+H);if(kappa<=ky)return E*b*t*t*t/12*kappa;
 const double zy=.5*t*ky/kappa,ey=yield/E;
 return 2*b*(E*kappa*zy*zy*zy/3+yield*(t*t/8-zy*zy/2)+Et*kappa*(t*t*t/24-zy*zy*zy/3)-Et*ey*(t*t/8-zy*zy/2));
}
static double pure_bending_moment(unsigned divisions,unsigned layers,double hardening,double nu,double ratio,double step,LabNonlinearResult **keep_result,double *energy_balance,double *first_yield_ratio){
 Strip s=pure_bending(divisions,layers,hardening,nu);const double ky=2*s.yield/(s.E*s.t),theta=ratio*ky*s.L;
 strip_settings(&s,step,step,theta,true,false);LabResult st;LabStructuralResult *r=solved_strip(&s,&st);
 const LabNonlinearIncrement *last=r->nonlinear->increments+r->nonlinear->increment_count-1;const double moment=last->reaction;
 if(energy_balance){const LabNonlinearResult *h=r->nonlinear;const double scale=fmax(fabs(h->external_work),h->increments[h->increment_count-1].elastic_energy+h->plastic_work);*energy_balance=fabs(h->energy_residual)/scale;}
 if(first_yield_ratio){   /* displacement control: the abscissa is the end rotation; the yield ratio of the elastic trial is linear in it before the first yield */
  const LabNonlinearResult *h=r->nonlinear;double before_d=0,before_r=0;*first_yield_ratio=NAN;
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;
   if(v->yield_ratio>=1||v->maximum_plastic_strain>0){*first_yield_ratio=(before_d+(1-before_r)/(v->yield_ratio-before_r)*(v->displacement-before_d))/(ky*s.L);break;}
   before_d=v->displacement;before_r=v->yield_ratio;}
 }
 (void)keep_result;lab_structural_result_destroy(r);reduced_free(&s.f);return moment;
}
static void gate_b2(void){
 printf("B2a the clamped cantilever strip, tip load, elastic-perfectly plastic (L = 0.2, b = 0.02, t = 0.01 m, E = 70 GPa, yield 14 MPa), 11 layers\n");
 /* elastic stiffness and first yield against beam theory, with the discretization of the root element made explicit */
 double first[3]={0};const unsigned meshes[3]={20,40,80};
 for(unsigned m=0;m<3;m++){
  Strip s=strip(meshes[m],11,0,0,false);strip_settings(&s,.05,.05,1.2,false,false);LabResult st;LabStructuralResult *r=solved_strip(&s,&st);
  const LabNonlinearResult *h=r->nonlinear;LabCollapse c;CHECK(!lab_collapse_summary(h,0,&c).code&&c.yielded);
  /* elastic tip deflection at lambda = 0.5 against Timoshenko */
  if(m==0){   /* the elastic range is linear: interpolate the tip deflection at lambda 0.5 and compare with Timoshenko */
   const double I=s.b*s.t*s.t*s.t/12,P=.5*s.reference,bend=P*s.L*s.L*s.L/(3*s.E*I),shear=P*s.L/((5./6)*(s.E/2)*s.b*s.t),exact=bend+shear;double w=NAN;
   for(size_t i=1;i<h->increment_count;i++){const LabNonlinearIncrement *a=h->increments+i-1,*bb=h->increments+i;if(a->accepted&&bb->accepted&&a->load<=.5&&bb->load>=.5)w=a->maximum_displacement+(.5-a->load)/(bb->load-a->load)*(bb->maximum_displacement-a->maximum_displacement);}
   printf("   elastic tip deflection at lambda 0.5: %.6e m, Timoshenko %.6e m (%+.3f %%)\n",w,exact,100*(w/exact-1));CHECK(fabs(w/exact-1)<.004);}
  first[m]=c.yield_load;
  const double a_over_L=1./meshes[m],shifted=c.yield_load*(1-.5*a_over_L);
  printf("   %3u elements: first yield lambda %.6f (beam M_y/L = 1); the root element carries the average moment P (L - a/2): lambda (1 - a/2L) = %.6f (%.3f %% from 1)\n",meshes[m],c.yield_load,shifted,100*(shifted-1));
  CHECK(fabs(shifted-1)<.003);
  lab_structural_result_destroy(r);reduced_free(&s.f);
 }
 CHECK(fabs(first[2]-1)<fabs(first[1]-1)&&fabs(first[1]-1)<fabs(first[0]-1));
 printf("   the error of the first-yield load halves with the element length: %.4f %.4f %.4f\n",first[0]-1,first[1]-1,first[2]-1);
 /* pure bending: nothing restrains the cross-section */
 printf("B2b pure bending (end rotations imposed, cross-section free), moment against the exact rectangular-section moment M(kappa), kappa = theta / L\n");
 const double Mp_over_My=1.5;(void)Mp_over_My;
 double balance;double first_theta;
 const double E=70e9,Y=14e6,b=.02,t=.01,ky=2*Y/(E*t),My=Y*b*t*t/6,Mp=Y*b*t*t/4;
 /* elastic range: exact */
 {double m=pure_bending_moment(20,11,0,0,.8,.1,NULL,&balance,NULL);printf("   kappa = 0.8 kappa_y: M / M_y = %.9f (exact 0.8)\n",m/My);CHECK(fabs(m/My-.8)<1e-8);}
 /* first yield */
 pure_bending_moment(20,11,0,0,3,.025,NULL,&balance,&first_theta);printf("   first yield at kappa = %.4f kappa_y (exact 1; interpolated between two accepted points)\n",first_theta);CHECK(fabs(first_theta-1)<.01);
 /* the moment against the layers */
 const unsigned layer_list[]={5,11,21,41};double previous_error=1;
 printf("   M / M_p at kappa = 10 kappa_y (beam theory %.5f), by the number of layers:\n",beam_bilinear_moment(10*ky,E,Y,0,b,t)/Mp);
 for(unsigned c=0;c<4;c++){
  const double m=pure_bending_moment(20,layer_list[c],0,0,10,.05,NULL,&balance,NULL),beam=beam_bilinear_moment(10*ky,E,Y,0,b,t),error=fabs(m-beam)/Mp;
  printf("      %2u layers: %.5f   difference from beam theory %.3e of M_p; energy balance %.2e\n",layer_list[c],m/Mp,error,balance);
  CHECK(balance<.01);if(c)CHECK(error<previous_error);previous_error=error;
 }
 CHECK(previous_error<.006);
 /* the collapse moment: the limit of M for large curvature */
 {double m=pure_bending_moment(20,41,0,0,50,.1,NULL,&balance,NULL);printf("   41 layers, kappa = 50 kappa_y: M / M_p = %.5f (beam theory %.5f)\n",m/Mp,beam_bilinear_moment(50*ky,E,Y,0,b,t)/Mp);CHECK(m/Mp>.995&&m/Mp<1.0005);}
 /* hardening: bilinear material H = E / 50 */
 {const double H=E/50;double worst=0;
  for(double ratio=1.5;ratio<=8;ratio*=1.6){double m=pure_bending_moment(20,21,H,0,ratio,.05,NULL,&balance,NULL),beam=beam_bilinear_moment(ratio*ky,E,Y,H,b,t);worst=fmax(worst,fabs(m-beam)/Mp);
   printf("   H = E/50, kappa = %.2f kappa_y: M = %.5f M_p, bilinear beam %.5f M_p\n",ratio,m/Mp,beam/Mp);}
  CHECK(worst<.02);}
 /* step independence: the same curvature reached in steps of 0.05 and 0.0125 of the path */
 {double a=pure_bending_moment(20,21,0,0,6,.05,NULL,&balance,NULL),c=pure_bending_moment(20,21,0,0,6,.0125,NULL,&balance,NULL);printf("   step halving twice at kappa = 6 kappa_y: M %.7e / %.7e (%.2e relative)\n",a,c,fabs(a/c-1));CHECK(fabs(a/c-1)<2e-4);}
 printf("PASS B2\n");
}
/* ====================================================== B4: a limit point made by the plasticity ====================================================== */
typedef struct {double limit,yield;unsigned accepted,unstable_after,critical;int kind;double balance,tip_at_limit;bool confirmed;bool descending;} StrutOutcome;
static StrutOutcome run_strut(unsigned divisions,unsigned layers,double arc_max,unsigned steps,double lateral,double *branch_load_at_tip){
 Strip s=strut(divisions,layers,1.2e4,18,lateral);strut_settings(&s,arc_max,steps,0);LabResult st;LabStructuralResult *r=solved_strip(&s,&st);
 const LabNonlinearResult *h=r->nonlinear;LabCollapse c;CHECK(!lab_collapse_of(r,&c).code);
 StrutOutcome o={.limit=c.collapse_load,.yield=c.yield_load,.accepted=h->accepted,.critical=h->critical_point_count,.kind=h->critical_point_count?(int)h->critical_points[0].kind:-1,.balance=c.energy_balance,.confirmed=c.event_confirmed};
 double previous=INFINITY;size_t after=0;bool decreasing=true;
 for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;
  if(v->load>=c.collapse_load*.99999&&o.tip_at_limit==0)o.tip_at_limit=v->maximum_displacement;
  if(v->negative>0){after++;if(v->load>previous*(1+1e-9))decreasing=false;previous=v->load;}}
 o.unstable_after=(unsigned)after;o.descending=decreasing&&after>10;
 if(branch_load_at_tip){*branch_load_at_tip=NAN;const double target=*branch_load_at_tip;(void)target;}
 lab_structural_result_destroy(r);reduced_free(&s.f);return o;
}
static double branch_load_at(unsigned divisions,unsigned layers,double arc_max,unsigned steps,double lateral,double tip){
 Strip s=strut(divisions,layers,1.2e4,18,lateral);strut_settings(&s,arc_max,steps,0);LabResult st;LabStructuralResult *r=solved_strip(&s,&st);
 const LabNonlinearResult *h=r->nonlinear;double value=NAN;
 for(size_t i=1;i<h->increment_count;i++){const LabNonlinearIncrement *a=h->increments+i-1,*b=h->increments+i;if(!a->accepted||!b->accepted||a->negative==0)continue;
  if(a->maximum_displacement<=tip&&b->maximum_displacement>=tip){value=a->load+(tip-a->maximum_displacement)/(b->maximum_displacement-a->maximum_displacement)*(b->load-a->load);break;}}
 lab_structural_result_destroy(r);reduced_free(&s.f);return value;
}
static void gate_b4(void){
 printf("B4 the strut (L = 10, b = 1, t = 0.1, E = 1.2e6, yield 18, H = E/100), clamped, compression 1 + lateral end load 0.01: arc length, 16 elements, 11 layers\n");
 StrutOutcome base=run_strut(16,11,.1,100,.01,NULL);
 printf("   limit point: kind %s, lambda %.6f (first yield at %.6f; squash load 1.8, Euler 2.467), confirmed %d, %u unstable accepted points on the descending branch (monotone %d), energy balance %.2e\n",lab_critical_kind_name((unsigned)base.kind),base.limit,base.yield,base.confirmed,base.unstable_after,base.descending,base.balance);
 CHECK(base.kind==LAB_CRITICAL_LIMIT_POINT&&base.confirmed&&base.descending&&base.balance<.01&&base.limit>base.yield&&base.limit<1.8);
 /* inertia: n_neg 0 up to the limit, 1 after; tangent load sign flips; recorded in the critical point */
 {Strip s=strut(16,11,1.2e4,18,.01);strut_settings(&s,.1,100,0);LabResult st;LabStructuralResult *r=solved_strip(&s,&st);const LabNonlinearResult *h=r->nonlinear;const LabNonlinearCriticalPoint *cp=h->critical_points;
  CHECK(h->critical_point_count>=1&&cp->negative_lo==0&&cp->negative_hi==1&&cp->flip==1&&cp->tests_agree&&cp->tolerance_met&&cp->relative_width<1e-4);
  double highest=0;bool order_ok=true;size_t first_unstable=SIZE_MAX;
  for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;highest=fmax(highest,v->load);if(v->negative&&first_unstable==SIZE_MAX)first_unstable=i;if(first_unstable==SIZE_MAX&&v->negative)order_ok=false;if(first_unstable!=SIZE_MAX&&i>first_unstable&&v->negative!=1)order_ok=false;}
  printf("   inertia: n_neg 0 before the located load %.6f, 1 on the whole descending branch (%d), the highest accepted load %.6f is %.2e below it\n",cp->lambda_extremum,order_ok,highest,(cp->lambda_extremum-highest)/cp->lambda_extremum);CHECK(order_ok&&highest<=cp->lambda_extremum*(1+1e-9));
  /* the unloading: plastic strain never decreases, the dissipated work never decreases, and the external work still increases while the load falls */
  double kappa=0,work=0,external=0;bool monotone=true;for(size_t i=0;i<h->increment_count;i++){const LabNonlinearIncrement *v=h->increments+i;if(!v->accepted)continue;if(v->maximum_plastic_strain<kappa*(1-1e-12)||v->plastic_work<work*(1-1e-12)||v->external_work<external*(1-1e-12))monotone=false;kappa=v->maximum_plastic_strain;work=v->plastic_work;external=v->external_work;}
  CHECK(monotone);printf("   plastic strain, plastic work and external work are non-decreasing along the whole path including the unloading branch\n");
  lab_structural_result_destroy(r);reduced_free(&s.f);}
 /* step independence: halving the largest arc length */
 const double arcs[]={.1,.05,.025};double limits[3];
 for(unsigned k=0;k<3;k++){StrutOutcome o=run_strut(16,11,arcs[k],100*(unsigned)(.1/arcs[k]),.01,NULL);limits[k]=o.limit;printf("   arc_maximum %.3f: lambda_L %.7f (tip %.6f), %u accepted points\n",arcs[k],o.limit,o.tip_at_limit,o.accepted);}
 printf("   change of the limit load when the step is halved: %.2e then %.2e\n",fabs(limits[1]/limits[0]-1),fabs(limits[2]/limits[1]-1));
 CHECK(fabs(limits[1]/limits[0]-1)<1e-4&&fabs(limits[2]/limits[1]-1)<1e-4);
 /* the descending branch at a fixed deflection */
 {const double a=branch_load_at(16,11,.1,400,.01,.04),c=branch_load_at(16,11,.05,800,.01,.04);printf("   load on the descending branch at a tip deflection of 0.04: %.6f / %.6f (%.2e relative)\n",a,c,fabs(a/c-1));CHECK(fabs(a/c-1)<5e-3);}
 /* mesh convergence */
 {double l[3];const unsigned meshes[3]={16,24,32};for(unsigned k=0;k<3;k++){StrutOutcome o=run_strut(meshes[k],11,.05,250,.01,NULL);l[k]=o.limit;printf("   %2u elements: lambda_L %.6f (%s)\n",meshes[k],o.limit,lab_critical_kind_name((unsigned)o.kind));CHECK(o.kind==LAB_CRITICAL_LIMIT_POINT);}
  printf("   mesh change: %.2e then %.2e\n",fabs(l[1]/l[0]-1),fabs(l[2]/l[1]-1));CHECK(fabs(l[2]/l[1]-1)<fabs(l[1]/l[0]-1)+1e-12&&fabs(l[2]/l[1]-1)<5e-3);}
 /* layers */
 {double l[3];const unsigned layers[3]={7,11,21};for(unsigned k=0;k<3;k++){StrutOutcome o=run_strut(16,layers[k],.05,200,.01,NULL);l[k]=o.limit;printf("   %2u layers: lambda_L %.6f\n",layers[k],o.limit);}
  CHECK(fabs(l[2]/l[1]-1)<2e-2);}
 printf("PASS B4\n");
}
/* A7, the cost of the layered element: one force + tangent evaluation of a rectangular element at a large deformation, per call, for the elastic path and for the plastic path at several layer counts, in the
   elastic range of the layers (nothing yields: the cost of the section work alone) and with every layer yielded. Printed, never asserted: the number depends on the machine. */
static void bench(void){
 const double a=.02,b=.01,t=.0014,E=69e9,nu=.33;const unsigned calls=40000;
 One e=make(a,b,t,E,nu,0,0,3);double u[24];field(&e,.4,u);LabNonlinearShellElement out;
 double started=lab_monotonic_seconds();for(unsigned i=0;i<calls;i++)CHECK(!lab_nonlinear_shell_evaluate(lab_nonlinear_shell_table_element(e.table,0),u,&out).code);
 const double elastic=(lab_monotonic_seconds()-started)/calls;release(&e);
 printf("A7 elastic CR-MITC4 element, force + tangent: %.2f us per call\n",elastic*1e6);
 for(unsigned pass=0;pass<2;pass++)for(unsigned layers=5;layers<=41;layers=layers==5?11:layers==11?21:layers==21?41:99){
  One o=make(a,b,t,E,nu,pass?276e6:1e15,pass?0.72e9:0,layers);double w[24];field(&o,.4,w);
  LabShellLayerState committed[4*LAB_SHELL_LAYER_LIMIT],trial[4*LAB_SHELL_LAYER_LIMIT];memset(committed,0,sizeof committed);
  {LabResult r=lab_nonlinear_shell_evaluate_plastic(lab_nonlinear_shell_table_element(o.table,0),w,committed,trial,&out);if(r.code){fprintf(stderr,"bench: %s\n",r.message);exit(1);}}
  started=lab_monotonic_seconds();for(unsigned i=0;i<calls;i++)CHECK(!lab_nonlinear_shell_evaluate_plastic(lab_nonlinear_shell_table_element(o.table,0),w,committed,trial,&out).code);
  const double per=(lab_monotonic_seconds()-started)/calls;
  printf("A7 layered J2 element, %2u layers, %s: %.2f us per call (%.1fx the elastic element)  yielded layers %u of %u\n",layers,pass?"yielding":"elastic range",per*1e6,per/elastic,out.layers_yielded,4*layers);
  release(&o);
 }
}
int main(int argc,char **argv){
 const char *mode=argc>1?argv[1]:"element";
 if(!strcmp(mode,"bench")){bench();return 0;}
 if(!strcmp(mode,"b2")){gate_b2();return 0;}
 if(!strcmp(mode,"b4")){gate_b4();return 0;}
 if(!strcmp(mode,"b3")){STRIP_LENGTH=.1;gate_b3();return 0;}
 if(!strcmp(mode,"solid")){STRIP_LENGTH=argc>7?atof(argv[7]):.1;(void)compare_solid(argc>2?atoi(argv[2]):20,argc>3?atof(argv[3]):.002,argc>4?atof(argv[4]):2e9,argc>5?atof(argv[5]):.3,argc>6?atof(argv[6]):1.5);return 0;}
 if(!strcmp(mode,"element")){elastic_equivalence();tangent_and_potential();history_rules();printf("PASS plastic shell element\n");return 0;}
 if(!strcmp(mode,"strut")){strut_exploration(argc>2?atoi(argv[2]):16,argc>3?atoi(argv[3]):11,argc>4?atof(argv[4]):1.2e4,argc>5?atof(argv[5]):18,argc>6?atof(argv[6]):.01,argc>7?atof(argv[7]):.1,argc>8?atoi(argv[8]):60,argc>9?atof(argv[9]):0,argc>10&&atoi(argv[10]));return 0;}
 if(!strcmp(mode,"pure")){pure_exploration(argc>2?atoi(argv[2]):10,argc>3?atoi(argv[3]):11,argc>4?atof(argv[4]):0,argc>5?atof(argv[5]):0,argc>6?atof(argv[6]):10);return 0;}
 if(!strcmp(mode,"explore")){strip_exploration(argc>2?atoi(argv[2]):20,argc>3?atoi(argv[3]):11,argc>4?atof(argv[4]):1.3,argc>5&&atoi(argv[5]));return 0;}
 fprintf(stderr,"unknown mode %s\n",mode);return 2;
}
