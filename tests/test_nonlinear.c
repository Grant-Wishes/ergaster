#include "lab/nonlinear.h"
#include "lab/thermal_fem.h"
#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"nonlinear:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s: %s\n",lab_code_name(r.code),r.message);CHECK(!r.code);return r.id;}
static void command(LabEditor *e,const char *line){char out[4096];LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static LabEditor *bar(LabId *study,LabId *region,LabId *material,unsigned order){
    LabEditor *e=lab_editor_create();CHECK(e);command(e,"part.create Bar");command(e,"sketch.create 1 XY Profile");command(e,"sketch.rect 2 0 0 \"40 mm\" \"10 mm\"");command(e,"feature.extrude 2 \"10 mm\" Solid");
    LabId base=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Synthetic validation"}});
    *material=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.material=base,.version=1,.young=200e9,.poisson=.3,.reference_temperature=293.15,.expansion=1e-5,.provenance="Synthetic analytic reference"}});
    LabStructuralStudy def=lab_structural_defaults();def.type=2;def.element_order=order;def.size=.02;
    *study=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=def});
    *region=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=*study,.part=1,.material=*material,.temperature=293.15}});
    for(unsigned axis=0;axis<3;axis++)apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=*study,.region=*region,.selector=1,.axis=axis,.mask=1u<<axis,.tolerance=1e-9}});
    return e;
}
static LabStructuralResult *solve(LabEditor *e,LabId study){LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;LabResult status=lab_structural_solve(lab_project(e),cad,study,NULL,&r);if(status.code)fprintf(stderr,"%s: %s\n",lab_code_name(status.code),status.message);CHECK(!status.code&&r&&r->nonlinear&&r->nonlinear->complete);lab_cad_cache_destroy(cad);return r;}
static void loading(unsigned order){
    LabId study,region,material;LabEditor *e=bar(&study,&region,&material,order);
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=material,.yield=250e6,.hardening=20e9,.plastic_limit=.1,.heat_fraction=.9}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.type=1,.x=300e6}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=0,.load=1,.thermal=1}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=1,.load=0,.thermal=1}});
    LabStructuralResult *r=solve(e,study);double error=0;
    for(size_t i=0;i<r->mesh.node_count;i++)error=fmax(error,fabs(r->displacement[3*i]-.0025*r->mesh.nodes[i].x));
    CHECK(error<1e-9);CHECK(fabs(r->nonlinear->maximum_plastic_strain-.0025)<1e-7);CHECK(r->diagnostics.maximum_stress<100);
    printf("T%u J2 bar load/unload: permanent displacement max error %.9g m; %u accepted / %u rejected; residual %.9g\n",order==2?10:4,error,r->nonlinear->accepted,r->nonlinear->rejected,r->diagnostics.residual);
    LabId base=lab_structural_material(lab_project(e),material)->material;
    apply(e,(LabCommand){.kind=LAB_SET_THERMAL_MATERIAL,.thermal_material={.version=1,.material=base,.conductivity=20,.specific_heat=500,.minimum_temperature=200,.maximum_temperature=1000,.provenance="Synthetic heat validation"}});
    LabId heat_study=apply(e,(LabCommand){.kind=LAB_SET_THERMAL_FEM_STUDY,.thermal_fem_study={.version=1,.mesh_study=study,.type=1,.steps=10,.iterations=20000,.dt=.1,.initial_temperature=293.15,.tolerance=1e-11,.name="Plastic heat pulse"}});
    LabCadCache *cache=lab_cad_cache_create();LabThermalFemResult *heat=NULL;
    LabResult transfer=lab_thermal_fem_solve_plastic_heat(lab_project(e),cache,heat_study,r,1,LAB_COMPUTE_CPU,NULL,NULL,&heat);
    if(transfer.code)fprintf(stderr,"heat: %s\n",transfer.message);
    CHECK(!transfer.code&&heat);
    double expected=293.15+.9*250e6*.0025/(7800*500),heat_error=0;
    for(size_t i=0;i<heat->mesh.node_count;i++)heat_error=fmax(heat_error,fabs(heat->temperature[i]-expected));
    CHECK(heat_error<1e-7&&fabs(heat->energy-r->nonlinear->plastic_heat)<1e-7);
    printf("T%u plastic heat pulse: %.9g J, temperature error %.9g K, balance %.9g J\n",order==2?10:4,heat->energy,heat_error,heat->energy-heat->heat_input);
    LabStructuralMaterial elastic=*lab_structural_material(lab_project(e),material);elastic.expansion=0;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=material,.structural_material=elastic});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=1,.temperature=293.15,.value=250e6}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=1,.temperature=294.15,.value=100e6}});
    LabFemTemperatureField field={heat->mesh.hash,heat->mesh.node_count,heat->temperature};LabStructuralResult *hot=NULL;
    transfer=lab_structural_solve_field(lab_project(e),cache,study,&field,&hot);if(transfer.code)fprintf(stderr,"hot mapping: %s\n",transfer.message);
    CHECK(!transfer.code&&hot&&hot->temperature_field&&hot->nonlinear->maximum_plastic_strain>r->nonlinear->maximum_plastic_strain);
    double expected_plastic=(300e6-(250e6-150e6*(expected-293.15)))/20e9;
    CHECK(fabs(hot->nonlinear->maximum_plastic_strain-expected_plastic)<1e-8);
    printf("T%u spatial thermal J2: cold %.9g / hot %.9g / analytic hot %.9g\n",order==2?10:4,r->nonlinear->maximum_plastic_strain,hot->nonlinear->maximum_plastic_strain,expected_plastic);
    lab_structural_result_destroy(hot);lab_thermal_fem_destroy(heat);lab_cad_cache_destroy(cache);
    CHECK(r->nonlinear->increment_count>=6);char directory[]="build/nonlinear-store-XXXXXX",path[256];CHECK(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);CHECK(!lab_structural_store(r,path).code);LabStructuralResult *copy=NULL;LabResult loaded=lab_structural_load_result(path,&copy);if(loaded.code)fprintf(stderr,"store: %s\n",loaded.message);CHECK(!loaded.code&&copy->nonlinear&&copy->nonlinear->point_count==r->nonlinear->point_count);CHECK(!memcmp(copy->nonlinear->state,r->nonlinear->state,r->nonlinear->point_count*sizeof *r->nonlinear->state));lab_structural_result_destroy(copy);lab_structural_result_destroy(r);lab_editor_destroy(e);
}
static void perfect_displacement(void){
 for(unsigned order=1;order<=2;order++){
  LabId study,region,material;LabEditor *e=bar(&study,&region,&material,order);
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=material,.yield=250e6,.plastic_limit=.1}});
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.mask=1,.x=.0002}});
  LabStructuralResult *r=solve(e,study);double reaction=r->nonlinear->increments[r->nonlinear->increment_count-1].reaction;
  printf("T%u perfect plastic displacement control: reaction %.9g N; relative analytic error %.9g\n",order==2?10:4,reaction,fabs(reaction/25000-1));
  CHECK(fabs(reaction/25000-1)<1e-6&&r->nonlinear->maximum_plastic_strain>0);
  lab_structural_result_destroy(r);lab_editor_destroy(e);
 }
}
static void geometric(void){
    LabId study,region,material;LabEditor *e=bar(&study,&region,&material,2);
    LabStructuralMaterial m=*lab_structural_material(lab_project(e),material);m.poisson=0;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=material,.structural_material=m});
    LabStructuralNonlinear settings=lab_structural_nonlinear_defaults(study);settings.geometric=1;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=settings});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.type=1,.x=20e9}});
    LabStructuralResult *r=solve(e,study);double stretch=1;for(unsigned i=0;i<20;i++)stretch-=(.5*m.young*stretch*(stretch*stretch-1)-20e9)/(.5*m.young*(3*stretch*stretch-1));
    double error=0;for(size_t i=0;i<r->mesh.node_count;i++)error=fmax(error,fabs(r->displacement[3*i]-(stretch-1)*r->mesh.nodes[i].x));
    CHECK(error<1e-9);printf("T10 total Lagrangian axial analytic error %.9g m, stretch %.9g\n",error,stretch);
    lab_structural_result_destroy(r);
    LabStructuralLoad load=*lab_structural_load_at(lab_project(e),0);load.x=1e5;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=load.id,.structural_load=load});r=solve(e,study);
    double linear=.04*1e5/m.young,delta=fabs(r->diagnostics.maximum_displacement/linear-1);
    printf("geometric small-load linear limit: relative displacement difference %.9g\n",delta);CHECK(delta<2e-6);
    lab_structural_result_destroy(r);lab_editor_destroy(e);
}
static void contact_test(void){
    LabId study,region,material;LabEditor *e=bar(&study,&region,&material,2);
    LabStructuralMaterial m=*lab_structural_material(lab_project(e),material);m.poisson=0;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=material,.structural_material=m});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_CONTACT,.structural_contact={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.nx=-1,.offset=-.04001,.penalty=2e14}});
    LabId load=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.type=1,.x=300e6}});
    LabStructuralResult *r=solve(e,study);double pressure=0,gap=0;size_t count=0;
    for(size_t i=0;i<r->mesh.node_count;i++)if(fabs(r->mesh.nodes[i].x-.04)<1e-9){pressure+=r->nonlinear->contact_pressure[i];gap+=r->nonlinear->contact_gap[i];count++;}
    pressure/=count;gap/=count;CHECK(pressure>0&&gap<0);CHECK(r->diagnostics.equilibrium<1e-7);
    printf("T10 plane contact: mean pressure %.9g Pa / gap %.9g m / residual %.9g\n",pressure,gap,r->diagnostics.equilibrium);
    double global=0;for(size_t i=0;i<r->mesh.node_count;i++)global+=r->reaction[3*i]+r->force[3*i];
    global-=r->nonlinear->increments[r->nonlinear->increment_count-1].contact_force;
    printf("contact global force residual %.9g N; contact update %.9g s; assembly %.9g s\n",global,r->nonlinear->contact_seconds,r->nonlinear->assembly_seconds);CHECK(fabs(global)<1e-4);
    lab_structural_result_destroy(r);(void)load;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=0,.load=1,.displacement=1,.thermal=1}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=1,.load=-1./300,.displacement=1,.thermal=1}});
    r=solve(e,study);for(size_t i=0;i<r->mesh.node_count;i++)CHECK(r->nonlinear->contact_pressure[i]==0);
    double peak=0;for(size_t i=0;i<r->nonlinear->increment_count;i++)peak=fmax(peak,r->nonlinear->increments[i].contact_force);
    CHECK(peak>0&&r->nonlinear->increments[r->nonlinear->increment_count-1].contact_force==0);
    lab_structural_result_destroy(r);lab_editor_destroy(e);
}
static void property_records(void){
    LabId study,region,material;LabEditor *e=bar(&study,&region,&material,1);
    LabStructuralMaterial elastic=*lab_structural_material(lab_project(e),material);elastic.expansion=0;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=material,.structural_material=elastic});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=0,.temperature=293.15,.value=200e9}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=0,.temperature=493.15,.value=100e9}});
    LabResult invalid=lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=0,.temperature=293.15,.value=1e9}});CHECK(invalid.code);
    CHECK(!lab_save(e,"build/nonlinear-project.lab").code);LabEditor *copy=lab_editor_create();CHECK(!lab_load(copy,"build/nonlinear-project.lab").code);CHECK(lab_structural_property_count(lab_project(copy))==2);lab_editor_destroy(copy);
    LabId applied=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.type=1,.x=1e6}});
    LabStructuralResult *cold=solve(e,study);LabStructuralRegion hot=*lab_structural_region(lab_project(e),region);hot.temperature=493.15;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.id=region,.structural_region=hot});LabStructuralResult *warm=solve(e,study);
    double ratio=warm->diagnostics.maximum_displacement/cold->diagnostics.maximum_displacement;CHECK(fabs(ratio-2)<1e-8);
    printf("E(T) axial displacement ratio %.12g / expected 2\n",ratio);
    lab_structural_result_destroy(cold);lab_structural_result_destroy(warm);
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=2,.temperature=293.15,.value=1e-5}});
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=material,.property=2,.temperature=493.15,.value=3e-5}});
    warm=solve(e,study);double error=0;
    for(size_t i=0;i<warm->mesh.node_count;i++){LabVec3 x=warm->mesh.nodes[i];double expected[3]={.00401*x.x,(.004-.3e-5)*x.y,(.004-.3e-5)*x.z};for(unsigned j=0;j<3;j++)error=fmax(error,fabs(warm->displacement[3*i+j]-expected[j]));}
    printf("integrated alpha(T) plus E(T): nodal displacement error %.9g m\n",error);CHECK(error<1e-10);
    lab_structural_result_destroy(warm);
    LabStructuralLoad unloaded=*lab_structural_load(lab_project(e),applied);unloaded.x=0;
    apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=applied,.structural_load=unloaded});
    warm=solve(e,study);error=0;
    for(size_t i=0;i<warm->mesh.node_count;i++){LabVec3 x=warm->mesh.nodes[i];double expected[3]={.004*x.x,.004*x.y,.004*x.z};for(unsigned j=0;j<3;j++)error=fmax(error,fabs(warm->displacement[3*i+j]-expected[j]));}
    printf("pure table-driven thermal expansion: error %.9g m, residual %.9g\n",error,warm->diagnostics.residual);CHECK(error<1e-10);
    lab_structural_result_destroy(warm);lab_editor_destroy(e);
}
/* Independent inextensible planar Euler elastica reference, nondimensional
   arc length [0,1]: theta'' = -P L^2/(E I) cos(theta), theta(0)=0,
   theta'(1)=0. Shooting + RK4, not a FEM displacement used as its own oracle. */
static double elastica(double load){
 double low=0,high=load,position=0;
 for(unsigned shooting=0;shooting<55;shooting++){
  double curvature=.5*(low+high),angle=0,y=0,ds=1./2000;
  for(unsigned i=0;i<2000;i++){
   double a=curvature,b=-load*cos(angle),c=curvature+.5*ds*b,d=-load*cos(angle+.5*ds*a),f=curvature+.5*ds*d,g=-load*cos(angle+.5*ds*c),h=curvature+ds*g,j=-load*cos(angle+ds*f);
   y+=ds*(sin(angle)+2*sin(angle+.5*ds*a)+2*sin(angle+.5*ds*c)+sin(angle+ds*f))/6;
   angle+=ds*(a+2*c+2*f+h)/6;curvature+=ds*(b+2*d+2*g+j)/6;
  }
  if(curvature>0)high=.5*(low+high);else low=.5*(low+high);position=y;
 }
 return position*.15;
}
static void progress(void *user,const LabNonlinearIncrement *increment){(void)user;printf("  bending attempt: load %.6g accepted %u Newton %u searches %u R %.3g du %.3g linear %u / %.3g\n",increment->load,increment->accepted,increment->iterations,increment->line_searches,increment->residual,increment->correction,increment->linear_iterations,increment->linear_residual);}
static void bending(void){
 double previous=INFINITY,reference=elastica(.9),refined_tip=0;
 for(unsigned level=0;level<3;level++){
  LabEditor *e=lab_editor_create();command(e,"part.create Arm");command(e,"sketch.create 1 YZ Section");command(e,"sketch.rect 2 0 0 \"15 mm\" \"10 mm\"");command(e,"feature.extrude 2 \"150 mm\" Arm");
  LabId base=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Synthetic arm"}});
  LabId material=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=base,.young=200e9,.poisson=.3,.reference_temperature=293.15,.provenance="Elastica validation"}});
  LabStructuralStudy d=lab_structural_defaults();d.type=2;d.element_order=2;d.size=level?.01:.015;d.tolerance=1e-9;
  LabId study=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=d});LabId region=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=1,.material=material,.temperature=293.15}});
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=0,.mask=7,.tolerance=1e-9}});
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.15,.tolerance=1e-9,.type=1,.z=-10000/.00015}});
  LabStructuralNonlinear cfg=lab_structural_nonlinear_defaults(study);cfg.geometric=1;cfg.initial_step=cfg.maximum_step=level==2?.05:level?.1:.2;
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=cfg});
  LabStructuralResult *r=NULL;LabCadCache *cad=lab_cad_cache_create();LabResult status=lab_structural_solve_observed(lab_project(e),cad,study,NULL,NULL,NULL,NULL,progress,NULL,&r);if(status.code)fprintf(stderr,"bending %s\n",status.message);CHECK(!status.code&&r);lab_cad_cache_destroy(cad);double tip=0;size_t count=0;for(size_t i=0;i<r->mesh.node_count;i++)if(fabs(r->mesh.nodes[i].x-.15)<1e-9){tip-=r->displacement[3*i+2];count++;}tip/=count;
  double error=fabs(tip/reference-1);printf("T10 nonlinear cantilever level %u: %zu DOF, tip %.9g m, elastica %.9g m, relative error %.9g, linear %.9g m\n",level,r->diagnostics.dofs,tip,reference,error,.045);
  CHECK(error<.08&&fabs(tip/.045-1)>.05);if(level<2){CHECK(error<previous);previous=error;refined_tip=tip;}else{printf("geometric increment refinement: relative tip change %.9g\n",fabs(tip/refined_tip-1));CHECK(fabs(tip/refined_tip-1)<1e-6);}
  lab_structural_result_destroy(r);lab_editor_destroy(e);
 }
}

static void contact_displacement(void){
 double previous=0;
 for(unsigned level=0;level<3;level++){
  LabId study,region,material;LabEditor *e=bar(&study,&region,&material,2);
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_CONTACT,.structural_contact={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.nx=-1,.offset=-.04001,.penalty=2e14}});
  LabId imposed=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.mask=1,.x=.00002}});
  LabStructuralNonlinear cfg=lab_structural_nonlinear_defaults(study);cfg.initial_step=cfg.maximum_step=.25/(1u<<level);
  apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.structural_nonlinear=cfg});
  LabStructuralResult *r=solve(e,study);double pressure=0;size_t count=0;
  for(size_t i=0;i<r->mesh.node_count;i++)if(fabs(r->mesh.nodes[i].x-.04)<1e-9){pressure+=r->nonlinear->contact_pressure[i];count++;}
  pressure/=count;for(size_t i=0;i<r->nonlinear->increment_count;i++){const LabNonlinearIncrement *v=r->nonlinear->increments+i;if(v->accepted&&v->displacement<.49)CHECK(v->contact_force==0);}
  CHECK(fabs(pressure/2e9-1)<1e-9);if(level)CHECK(fabs(pressure/previous-1)<1e-9);previous=pressure;
  printf("prescribed contact level %u: pressure %.9g Pa; free equilibrium %.9g\n",level,pressure,r->diagnostics.equilibrium);
  lab_structural_result_destroy(r);
  LabStructuralBC bc=*lab_structural_bc(lab_project(e),imposed);bc.x=-.00002;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=imposed,.structural_bc=bc});
  r=solve(e,study);for(size_t i=0;i<r->mesh.node_count;i++)CHECK(r->nonlinear->contact_pressure[i]==0);
  lab_structural_result_destroy(r);lab_editor_destroy(e);
 }
}
static void benchmark(double size){
 LabId study,region,material;LabEditor *e=bar(&study,&region,&material,2);
 LabStructuralStudy settings=*lab_structural_study(lab_project(e),study);settings.size=size;apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=settings});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=material,.yield=250e6,.hardening=20e9,.plastic_limit=.1}});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.type=1,.x=300e6}});
 double started=lab_monotonic_seconds();LabStructuralResult *r=solve(e,study);LabNonlinearResult *h=r->nonlinear;
 printf("NONLINEAR_BENCH size %.9g DOF %zu elements %zu assembly_s %.9g linear_s %.9g constitutive_s %.9g contact_s %.9g total_s %.9g accepted %u rejected %u memory_estimate %zu residual %.9g\n",size,r->diagnostics.dofs,r->mesh.element_count,h->assembly_seconds,h->linear_seconds,h->constitutive_seconds,h->contact_seconds,lab_monotonic_seconds()-started,h->accepted,h->rejected,r->diagnostics.memory,r->diagnostics.residual);
 lab_structural_result_destroy(r);lab_editor_destroy(e);
}

int main(int argc,char **argv){if(argc==3&&!strcmp(argv[1],"--benchmark")){benchmark(strtod(argv[2],NULL));return 0;}setvbuf(stdout,NULL,_IONBF,0);loading(1);loading(2);perfect_displacement();geometric();contact_test();contact_displacement();property_records();if(argc==1)bending();puts("nonlinear structural integration: PASS");}
