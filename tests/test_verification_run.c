#include "lab/verification.h"
#include "lab/thermal_fem.h"
#include "lab/cfd.h"
#include "lab/simulation.h"
#include "lab/readable.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#define CHECK(v) do{if(!(v)){fprintf(stderr,"verification run %d %s\n",__LINE__,#v);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static bool cancel(void *p){(void)p;return true;}
static LabId define(LabEditor *e,unsigned domain,unsigned kind,LabId target,LabId source,unsigned metric,double initial,double duration){return apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification={.version=1,.target=target,.source=source,.domain=domain,.kind=kind,.levels=3,.metric=metric,.initial=initial,.ratio=2,.duration=duration,.absolute_tolerance=1e-10,.relative_tolerance=.02,.name="Numerical refinement"}});}
static LabVerificationResult *run(LabEditor *e,LabId id){size_t history=lab_history_entries(e);uint64_t revision=lab_project_revision(lab_project(e));LabVerificationResult *r=NULL;LabResult status=lab_verification_execute(lab_project(e),id,NULL,NULL,&r);if(status.code)fprintf(stderr,"%s\n",status.message);CHECK(!status.code&&r&&r->study.count==3&&r->definition_hash);CHECK(history==lab_history_entries(e)&&revision==lab_project_revision(lab_project(e)));printf("verification domain result: %s / %s / order %.6g / %.9g -> %.9g -> %.9g\n",lab_numerical_confidence_name(r->evidence.confidence),lab_convergence_trend_name(r->evidence.trend),r->evidence.observed_order,r->study.levels[0].value,r->study.levels[1].value,r->study.levels[2].value);return r;}
static void mechanics(void){LabEditor *e=lab_editor_create();LabSimulationSettings ms=lab_simulation_preset(0);apply(e,(LabCommand){.kind=LAB_CONFIGURE_SIMULATION,.simulation=ms});LabId entity=apply(e,(LabCommand){.kind=LAB_CREATE,.name="Falling body",.entity_type=LAB_PART,.box={{1,1,1}}});LabId body=apply(e,(LabCommand){.kind=LAB_SET_RIGID_BODY,.body={.entity=entity,.version=1,.motion=LAB_DYNAMIC,.mass_policy=LAB_MASS_MANUAL,.mass=1,.inertia={1,1,1}}});LabId id=define(e,3,1,0,body,12,.02,1);LabVerificationResult *r=run(e,id);CHECK(r->study.levels[0].solver_version==2);CHECK(r->evidence.extrapolation_available&&fabs(r->evidence.observed_order-1)<1e-8&&fabs(r->evidence.extrapolated_value+9.80665/2)<1e-10);char path[160];snprintf(path,sizeof path,"build/verification-evidence-%ld",(long)getpid());CHECK(!lab_verification_store(r,path).code);LabVerificationResult *stored=NULL;CHECK(!lab_verification_load(path,&stored).code);CHECK(stored->study.levels[2].value==r->study.levels[2].value&&stored->evidence.observed_order==r->evidence.observed_order);lab_verification_destroy(stored);char binary[200];snprintf(binary,sizeof binary,"%s/evidence.bin",path);FILE *f=fopen(binary,"rb");CHECK(f);unsigned char original[16384];size_t length=fread(original,1,sizeof original,f);CHECK(!ferror(f)&&length>200);fclose(f);for(unsigned mutation=0;mutation<128;mutation++){unsigned char bytes[16384];memcpy(bytes,original,length);bytes[(mutation*37)%length]^=(unsigned char)(1u<<(mutation%8));f=fopen(binary,"wb");CHECK(f);CHECK(fwrite(bytes,1,length,f)==length&&!fclose(f));CHECK(lab_verification_load(path,&stored).code&&!stored);}f=fopen(binary,"wb");CHECK(f);CHECK(fwrite(original,1,length-1,f)==length-1&&!fclose(f));CHECK(lab_verification_load(path,&stored).code&&!stored);lab_verification_destroy(r);r=NULL;CHECK(lab_verification_execute(lab_project(e),id,cancel,NULL,&r).code==LAB_CONFLICT&&!r);CHECK(lab_verification_execute_limit(lab_project(e),id,NULL,NULL,1,&r).code==LAB_CONFLICT&&!r);CHECK(!lab_save(e,"build/verification-roundtrip.lab").code);LabEditor *copy=lab_editor_create();CHECK(!lab_load(copy,"build/verification-roundtrip.lab").code);CHECK(lab_verification_study(lab_project(copy),id)->source==body);lab_editor_destroy(copy);lab_editor_destroy(e);}
static void cfd(void){LabEditor *e=lab_editor_create();LabId medium=apply(e,(LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.1,.specific_heat=1,.conductivity=.1,.temperature=300,.name="Synthetic",.provenance="Verification"}});LabFluidStudy s=lab_fluid_defaults();s.medium=medium;s.nx=s.ny=4;s.ax=.1;s.dt=.02;s.temperature=300;LabId study=apply(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=s});for(unsigned f=0;f<2;f++)apply(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=study,.face=f,.type=4,.temperature=300}});LabId id=define(e,2,0,study,0,0,.25,3);LabVerificationResult *r=run(e,id);CHECK(r->study.levels[2].resolution==.0625&&r->study.levels[0].solver_version==LAB_CFD_SOLVER_VERSION);lab_verification_destroy(r);lab_editor_destroy(e);}
static void coupling(void){LabEditor *e=lab_editor_create();FILE *f=fopen("examples/fluid-motor.labscript","r");CHECK(e&&f);char line[4096],out[4096];while(fgets(line,sizeof line,f))if(line[0]!='#'&&strncmp(line,"save ",5))CHECK(!lab_console(e,line,out,sizeof out).code);fclose(f);LabId id=define(e,3,3,0,48,210,.004,.016);for(unsigned mode=0;mode<2;mode++){LabThermalSettings s=*lab_thermal_settings_at(lab_project(e),0);s.coupling_mode=mode;s.coupling_iterations=64;s.coupling_tolerance=1e-8;s.relaxation=.5;s.aitken=1;apply(e,(LabCommand){.kind=LAB_CONFIGURE_THERMAL,.id=s.id,.thermal_settings=s});LabVerificationResult *r=run(e,id);CHECK(r->study.levels[0].resolution==.004&&r->study.levels[2].resolution==.001&&r->study.levels[2].balance_measured);lab_verification_destroy(r);}LabThermalSettings loose=*lab_thermal_settings_at(lab_project(e),0);loose.coupling_mode=0;apply(e,(LabCommand){.kind=LAB_CONFIGURE_THERMAL,.id=loose.id,.thermal_settings=loose});LabVerificationDefinition duplicate=*lab_verification_study(lab_project(e),id);duplicate.initial=.0001;apply(e,(LabCommand){.kind=LAB_SET_VERIFICATION,.id=id,.verification=duplicate});LabVerificationResult *invalid=NULL;CHECK(lab_verification_execute(lab_project(e),id,NULL,NULL,&invalid).code==LAB_CONFLICT&&!invalid);lab_editor_destroy(e);puts("PASS loose/strong coupling interval verification uses actual scheduling intervals");}

/* 17 Dec 2026: a mesh ladder of ratio 2 on a solid sweep refines every direction by 2. A cantilever 100 x 10 mm extruded 8 mm, 2 kN at its free end across the 8 mm (the arm of
   the L bracket of the demo), with a ladder of 20, 10, 5 mm: the extrusion used to get ceil(8 / h) = 1, 1, 2 layers, so the first refinement never refined the bending
   direction and the T10 ladder read DIVERGING (7.498, 7.598, 7.763 mm); the levels are now the first one refined k times: 1, 2, 4 layers, eight times the elements at
   every level, the measured resolution halves, and the ladder converges at order ~1.8 to the beam value P L^3 / (3 E I) = 7.8125 mm (plus a little shear). On a 4 mm plate
   the old ladder had one layer at every level and converged (MONOTONIC) to the locked one-layer answer of linear tetrahedra, about 20 times too stiff: it now refines the
   thickness and says that the T4 levels are not converging. */
static LabEditor *from_text(const char *text){
 LabEditor *e=lab_editor_create();LabReadableReport report;LabEditor *draft=lab_readable_apply(e,text,LAB_DEPTH_DETAIL,&report);
 if(!draft){for(size_t i=0;i<report.diagnostic_count&&i<LAB_READABLE_DIAGNOSTICS;i++)fprintf(stderr,"%u:%u %s\n",report.diagnostic[i].line,report.diagnostic[i].column,report.diagnostic[i].message);}
 CHECK(draft&&!lab_editor_publish(e,draft,lab_project_revision(lab_project(e))).code);lab_editor_destroy(draft);return e;
}
static LabVerificationResult *plate_ladder(const char *thickness,const char *order){
 char text[2048];snprintf(text,sizeof text,
  "part \"Arm\"\n  sketch \"S\" on XY: rectangle (0, 0) size (100 mm, 10 mm)\n  extrude \"Body\" from \"S\" by %s\n"
  "material \"steel\": density 7800 kg/m³, E 200 GPa, ν 0.3\n  expansion 0.000012 1/K\n  reference_temperature 20 °C\n  provenance \"handbook values\"\n"
  "static study \"Bend\": %s, mesh 5 mm\n  region \"Arm\" in \"steel\" at 20 °C\n  fixed left face of \"Arm\"\n    tolerance 0.001 mm\n"
  "  force 2 kN down at right face of \"Arm\"\n    tolerance 0.001 mm\n"
  "  convergence \"mesh check\": mesh 20 mm, 3 levels, ratio 2, metric 0\n    duration 1 s\n    absolute_tolerance 1e-9\n    relative_tolerance 0.03\n",thickness,order);
 LabEditor *e=from_text(text);const LabProject *p=lab_project(e);CHECK(lab_verification_study_count(p)==1);
 CHECK(lab_structural_study_at(p,0)->element_order==(!strcmp(order,"T10")?2u:1u));
 LabVerificationResult *r=NULL;LabResult status=lab_verification_execute(p,lab_verification_study_at(p,0)->id,NULL,NULL,&r);if(status.code)fprintf(stderr,"%s\n",status.message);CHECK(!status.code&&r&&r->study.count==3);
 printf("plate %s %s: %s, order %.3g, %.6g -> %.6g -> %.6g mm, %llu -> %llu -> %llu elements\n",thickness,order,lab_convergence_trend_name(r->evidence.trend),r->evidence.observed_order,
        1e3*r->study.levels[0].value,1e3*r->study.levels[1].value,1e3*r->study.levels[2].value,(unsigned long long)r->study.levels[0].elements,(unsigned long long)r->study.levels[1].elements,(unsigned long long)r->study.levels[2].elements);
 for(unsigned k=1;k<3;k++){CHECK(r->study.levels[k].elements==8*r->study.levels[k-1].elements);CHECK(fabs(r->study.levels[k-1].resolution/r->study.levels[k].resolution-2)<1e-9);}
 lab_editor_destroy(e);return r;
}
static void plate_ladders(void){
 LabVerificationResult *r=plate_ladder("8 mm","T10");
 CHECK(r->evidence.trend==LAB_TREND_MONOTONIC&&r->evidence.observed_order>1.5&&r->evidence.observed_order<2.5&&r->evidence.extrapolation_available);
 CHECK(fabs(r->evidence.extrapolated_value-7.8125e-3)<.01*7.8125e-3&&r->study.levels[2].value<r->evidence.extrapolated_value);
 lab_verification_destroy(r);
 r=plate_ladder("4 mm","T4");CHECK(r->evidence.trend==LAB_TREND_DIVERGING);lab_verification_destroy(r);
}

int main(void){plate_ladders();mechanics();cfd();coupling();puts("PASS numerical refinement orchestration, immutable revisions, budgets/cancel and current definition roundtrip");}
