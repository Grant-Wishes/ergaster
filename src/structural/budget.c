#include "lab/structural.h"
#include "internal.h"
#include "lab/platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <unistd.h>
/* Phase 23F-A4. The Phase 20-23E solid path refused every mesh above 150,000 nodes / 600,000 tetrahedra / 24 million scalar nonzeros: static
   constants that were an allocation bound, not a resource model. The sanity caps of mesh.c, quadratic.c, refine.c, sparse.c and storage.c only keep
   index and size arithmetic safe (LAB_FEM_SANITY_*, structural.h); what decides whether a solve may run is this estimate against a memory budget,
   computed before the matrix is allocated and refused explicitly (LAB_OOM, "MEMORY_BUDGET_EXCEEDED: ...").
   Model (host bytes of one linear solve of the process, measured on the Box 139 g local T10 solves, CPU and CUDA, see the Phase 23F report):
   bytes = FIXED + NNZ * nnz + DOF * dofs + ELEMENT * elements. */
#define EST_FIXED_BYTES (64.0*1048576.0)
#define EST_NNZ_BYTES 64.0
#define EST_DOF_BYTES 200.0
#define EST_ELEMENT_BYTES 1500.0
/* Phase 24B-E. The override is written by the authoritative thread (an API request) and read by every solve, so it is atomic; a job worker never reads it: the authoritative thread freezes the
   budget in force when the job starts and the worker solves under that number (lab_structural_set_thread_budget), exactly as a result freezes memory_budget_bytes (Phase 24A). */
static _Atomic double budget_override_mb;
static _Thread_local double thread_budget_bytes;
void lab_structural_set_memory_budget_mb(double megabytes){atomic_store(&budget_override_mb,megabytes>0&&megabytes<1e12?megabytes:0);}
void lab_structural_set_thread_budget(double bytes){thread_budget_bytes=bytes>0&&bytes<1e18?bytes:0;}
/* Memory the system can give to a new allocation without swapping: MemAvailable on Linux, bounded by the headroom of the process's cgroups (a container's
   MemAvailable is the host's: 430 GiB on a pod limited to 46.6 GiB, 3 Dec 2026), a conservative half of the physical memory elsewhere. */
double lab_available_memory_bytes(void){
#ifdef __linux__
 FILE *f=fopen("/proc/meminfo","r");
 if(f){char line[160];while(fgets(line,sizeof line,f)){unsigned long long kb;if(sscanf(line,"MemAvailable: %llu kB",&kb)==1){fclose(f);double available=(double)kb*1024.0,room;if(lab_cgroup_memory_headroom(&room)&&room<available)available=room;return available;}}fclose(f);}
#endif
 long pages=sysconf(_SC_PHYS_PAGES),size=sysconf(_SC_PAGE_SIZE);
 return pages>0&&size>0?0.5*(double)pages*(double)size:0;
}
double lab_structural_memory_budget(LabSolveBudget *info){
 double available=lab_available_memory_bytes(),budget=0;const char *source="fraction";
 double override=atomic_load(&budget_override_mb);
 const char *env=thread_budget_bytes>0?NULL:getenv("LAB_SOLVE_MEMORY_MB");   /* no environment read on a worker: a number was frozen for it */
 if(thread_budget_bytes>0){budget=thread_budget_bytes;source="job";}
 else if(override>0){budget=override*1048576.0;source="api";}
 else if(env&&*env){char *end;double mb=strtod(env,&end);if(*end==0&&mb>0&&mb<1e12){budget=mb*1048576.0;source="environment";}}
 if(budget<=0){
  double fraction=0.5;const char *f=getenv("LAB_SOLVE_MEMORY_FRACTION");
  if(f&&*f){char *end;double v=strtod(f,&end);if(*end==0&&v>0&&v<=1)fraction=v;}
  budget=fraction*available;
 }
 if(info){memset(info,0,sizeof *info);info->budget_bytes=budget;info->available_bytes=available;snprintf(info->source,sizeof info->source,"%s",source);}
 return budget;
}
double lab_structural_estimate_bytes(size_t nodes,size_t elements,size_t nnz,unsigned components){
 return EST_FIXED_BYTES+EST_NNZ_BYTES*(double)nnz+EST_DOF_BYTES*(double)nodes*(double)components+EST_ELEMENT_BYTES*(double)elements;
}
/* The factor is built with a column index, a value, a link and a row index per entry (24 bytes); once built it keeps 12.
   The solve's own estimate (matrix, vectors, recovery) is taken first, so the factor never competes with it. */
double lab_structural_solver_bytes(size_t dofs,size_t nnz){
 double left=lab_structural_memory_budget(NULL)-(EST_FIXED_BYTES+EST_NNZ_BYTES*(double)nnz+EST_DOF_BYTES*(double)dofs);
 return left>0?left:0;
}
size_t lab_structural_factor_limit(size_t dofs,size_t nnz){
 double entries=lab_structural_solver_bytes(dofs,nnz)/24.0;
 return entries>(double)LAB_FEM_SANITY_NNZ?LAB_FEM_SANITY_NNZ:entries>0?(size_t)entries:0;
}
LabResult lab_structural_check_budget(size_t nodes,size_t elements,size_t nnz,unsigned components,LabSolveBudget *out){
 LabSolveBudget local;LabSolveBudget *b=out?out:&local;
 double budget=lab_structural_memory_budget(b);
 b->nodes=nodes;b->elements=elements;b->dofs=nodes*components;b->nnz=nnz;b->estimate_bytes=lab_structural_estimate_bytes(nodes,elements,nnz,components);
 if(nodes>LAB_FEM_SANITY_NODES||elements>LAB_FEM_SANITY_TETS||nnz>LAB_FEM_SANITY_NNZ)return lab_result(LAB_OOM,0,"FEM size beyond the sanity caps of the index types");
 if(b->estimate_bytes>budget){
  char message[192];
  snprintf(message,sizeof message,"MEMORY_BUDGET_EXCEEDED: %.2f GiB estimated for %zu nodes, %zu elements, nnz %zu; budget %.2f GiB (%s; available %.1f GiB; LAB_SOLVE_MEMORY_MB sets it)",
           b->estimate_bytes/1073741824.0,nodes,elements,nnz,budget/1073741824.0,b->source,b->available_bytes/1073741824.0);
  return lab_result(LAB_OOM,0,message);
 }
 return lab_result(LAB_OK,0,"solve within the memory budget");
}
