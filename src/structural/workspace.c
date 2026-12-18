#include "workspace.h"
#include <stdlib.h>
#include <string.h>
LabStructuralWorkspace *lab_structural_workspace_create(void){return calloc(1,sizeof(LabStructuralWorkspace));}
void lab_structural_workspace_reset(LabStructuralWorkspace *w){
 if(!w)return;
 lab_sparse_execution_free(&w->execution);lab_sparse_free(&w->stiffness);
 free(w->mass);free(w->thermal_force);free(w->temperature);free(w->fixed);memset(w,0,sizeof *w);
}
void lab_structural_workspace_destroy(LabStructuralWorkspace *w){lab_structural_workspace_reset(w);free(w);}
