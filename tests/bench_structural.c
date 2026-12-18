#include "lab/structural.h"
#include "lab/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
static void good(LabResult r){if(r.code){fprintf(stderr,"benchmark: %s\n",r.message);exit(1);}}
int main(void){LabEditor *e=lab_editor_create();if(!e)return 1;FILE *f=fopen("examples/structural-bracket.labscript","r");if(!f)return 1;char line[2048],out[4096];while(fgets(line,sizeof line,f))if(line[0]!='#'&&strncmp(line,"save ",5))good(lab_console(e,line,out,sizeof out));fclose(f);LabCadCache *cad=lab_cad_cache_create();if(!cad)return 1;
 const double sizes[]={.009,.0045,.00225};for(unsigned i=0;i<3;i++){LabStructuralStudy s=*lab_structural_study(lab_project(e),8);s.size=sizes[i];good(lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=8,.structural_study=s}));double start=lab_monotonic_seconds();LabStructuralResult *r=NULL;good(lab_structural_solve(lab_project(e),cad,8,NULL,&r));const LabFemDiagnostics *d=&r->diagnostics;printf("%zu DOF / %zu T4: mesh+assembly %.6f s, solve/recovery %.6f s, total %.6f s, %u PCG, %zu nnz, estimated active buffers %zu bytes, residual %.6g\n",d->dofs,r->mesh.element_count,d->assembly_seconds,d->solve_seconds,lab_monotonic_seconds()-start,d->iterations,d->nonzeros,d->memory,d->residual);lab_structural_result_destroy(r);}
 struct rusage usage;if(!getrusage(RUSAGE_SELF,&usage))printf("process peak RSS %ld platform units (Linux KiB / macOS bytes)\n",usage.ru_maxrss);lab_cad_cache_destroy(cad);lab_editor_destroy(e);return 0;}
