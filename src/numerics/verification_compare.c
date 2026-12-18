#include "lab/verification.h"
#include "internal.h"
#include <string.h>
/* Conservative comparisons: unknown changes remain design/analysis changes.
   No live project writes, and no unrelated parameters are ignored. */
static void normalize(const char *table,void *a,const void *b){
 if(!strcmp(table,"verification_studys")){LabVerificationDefinition *x=a;const LabVerificationDefinition *y=b;if(x->id==y->id)*x=*y;}
 else if(!strcmp(table,"structural_studies")){LabStructuralStudy *x=a;const LabStructuralStudy *y=b;if(x->id==y->id&&x->type==y->type&&x->idealization==y->idealization&&x->version==y->version){char name[96];memcpy(name,x->name,96);*x=*y;memcpy(x->name,name,96);}}
 else if(!strcmp(table,"structural_nonlinears")){LabStructuralNonlinear *x=a;const LabStructuralNonlinear *y=b;x->iterations=y->iterations;x->increments=y->increments;x->line_search=y->line_search;x->initial_step=y->initial_step;x->minimum_step=y->minimum_step;x->maximum_step=y->maximum_step;x->force_tolerance=y->force_tolerance;x->displacement_tolerance=y->displacement_tolerance;x->arc_initial=y->arc_initial;x->arc_minimum=y->arc_minimum;x->arc_maximum=y->arc_maximum;}
 else if(!strcmp(table,"fluid_studys")){LabFluidStudy *x=a;const LabFluidStudy *y=b;x->nx=y->nx;x->ny=y->ny;x->nz=y->nz;x->iterations=y->iterations;x->dt=y->dt;x->tolerance=y->tolerance;x->advection=y->advection;}
 else if(!strcmp(table,"thermal_fem_studys")){LabThermalFemStudy *x=a;const LabThermalFemStudy *y=b;x->iterations=y->iterations;x->tolerance=y->tolerance;if(x->dt*x->steps==y->dt*y->steps){x->dt=y->dt;x->steps=y->steps;}}
 else if(!strcmp(table,"settings")){LabSimulationSettings *x=a;const LabSimulationSettings *y=b;x->dt=y->dt;x->iterations=y->iterations;x->integration=y->integration;x->substeps=y->substeps;x->maximum_rotation=y->maximum_rotation;x->slop=y->slop;x->bias=y->bias;}
 else if(!strcmp(table,"esettings")){LabElectricalSettings *x=a;const LabElectricalSettings *y=b;x->method=y->method;x->newton_limit=y->newton_limit;x->dt_min=y->dt_min;x->dt_max=y->dt_max;x->relative_tolerance=y->relative_tolerance;x->voltage_tolerance=y->voltage_tolerance;x->current_tolerance=y->current_tolerance;x->coupling_interval=y->coupling_interval;}
 else if(!strcmp(table,"thermal_settings")){LabThermalSettings *x=a;const LabThermalSettings *y=b;if(x->id==y->id)*x=*y;}
}
LabResult lab_verification_compare(const LabVerificationResult *a,const LabVerificationResult *b,bool *same_design,bool *numerical_changed){
 if(!a||!b||!a->definition||!b->definition||!same_design||!numerical_changed)return lab_result(LAB_INVALID,0,"missing comparison evidence");
 const LabProject *x=lab_project(a->definition),*y=lab_project(b->definition);bool same=true,changed=false;
#define TABLE(name,type) if(x->name##_count!=y->name##_count)same=false;else for(size_t i=0;i<x->name##_count;i++){type u=x->name[i];normalize(#name,&u,y->name+i);if(memcmp(&u,x->name+i,sizeof u))changed=true;if(memcmp(&u,y->name+i,sizeof u))same=false;}
 LAB_TABLES(TABLE)
#undef TABLE
 *same_design=same;*numerical_changed=changed;return lab_result(LAB_OK,0,"known numerical controls distinguished; unknown changes remain design/analysis changes");
}
