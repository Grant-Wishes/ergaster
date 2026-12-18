#include "agent_internal.h"
#include "internal.h"
#include <string.h>
#include <inttypes.h>
LabResult lab_agent_compute_backend(const AgentSession *s,const LabJson *j,unsigned args,LabComputeBackend *out){
 *out=s->compute_backend;unsigned n=lab_json_get(j,args,"compute");if(!n)return lab_result(LAB_OK,0,"session compute preference");const char *value=lab_json_string(j,n);if(!value)return lab_result(LAB_INVALID,0,"compute must be cpu, cuda or auto");if(!strcmp(value,"cpu"))*out=LAB_COMPUTE_CPU;else if(!strcmp(value,"cuda"))*out=LAB_COMPUTE_CUDA;else if(!strcmp(value,"auto"))*out=LAB_COMPUTE_AUTO;else return lab_result(LAB_INVALID,0,"unknown compute backend");return lab_result(LAB_OK,0,"execution preference");
}
void lab_agent_compute_metadata(LabJsonWriter *w,const LabComputeStats *s){
 lab_json_write(w,"{\"version\":%u,\"backend\":",s->version);lab_json_quote(w,lab_compute_backend_name(s->backend));lab_json_write(w,",\"precision_bits\":%u,\"preconditioner\":",s->precision_bits);lab_json_quote(w,"see solver evidence");lab_json_write(w,",\"peak_device_bytes\":%zu,\"uploaded_bytes\":%" PRIu64 ",\"downloaded_bytes\":%" PRIu64 ",\"device_interval_s\":%.17g,\"gpu\":",s->peak_bytes,s->uploaded_bytes,s->downloaded_bytes,s->device_seconds);lab_json_quote(w,s->device.name);lab_json_write(w,",\"runtime_version\":%d,\"driver_version\":%d,\"toolkit_version\":%d}",s->device.runtime_version,s->device.driver_version,s->device.toolkit_version);
}
LabResult lab_agent_compute(AgentSession *s,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w){
 if(!strcmp(name,"compute.backend.set")){if(!lab_json_get(j,args,"compute"))return lab_result(LAB_INVALID,0,"compute preference required");LabComputeBackend backend;LabResult r=lab_agent_compute_backend(s,j,args,&backend);if(r.code)return r;if(backend==LAB_COMPUTE_CUDA){LabComputeDevice device;LabComputeStatus status=lab_compute_device(&device);if(status.code)return lab_result(LAB_COMPUTE_BACKEND_UNAVAILABLE,0,status.message);}s->compute_backend=backend;lab_json_write(w,"{\"requested\":");lab_json_quote(w,lab_compute_backend_name(backend));lab_json_write(w,",\"scope\":\"session execution; project unchanged\"}");return lab_result(LAB_OK,0,"compute preference set");}
 LabComputeDevice device;LabComputeStatus status=lab_compute_device(&device);LabSolveBudget budget;(void)lab_structural_memory_budget(&budget);lab_json_write(w,"{\"version\":1,\"cpu_available\":true,\"cuda_available\":%s,\"precision_bits\":64,\"requested\":",status.code?"false":"true");lab_json_quote(w,lab_compute_backend_name(s->compute_backend));lab_json_write(w,",\"gpu\":");lab_json_quote(w,device.name);lab_json_write(w,",\"compute_capability\":[%u,%u],\"total_bytes\":%" PRIu64 ",\"free_bytes\":%" PRIu64 ",\"integrated\":%s,\"runtime_version\":%d,\"driver_version\":%d,\"toolkit_version\":%d,\"operations\":[\"FP64 vectors\",\"CSR SpMV\",\"scalar/block/hybrid PCG\",\"resident 3D MAC\"],\"cpu_retained\":[\"electronics\",\"rigid body\",\"fluid network\",\"lumped thermal\"],\"verification\":\"same backend across levels; CPU equivalence requires measured evidence\",\"host_memory\":{\"available_bytes\":%.0f,\"solve_budget_bytes\":%.0f,\"solve_budget_source\":\"%s\"}}",device.major,device.minor,device.total_bytes,device.free_bytes,device.integrated?"true":"false",device.runtime_version,device.driver_version,device.toolkit_version,budget.available_bytes,budget.budget_bytes,budget.source);return lab_result(LAB_OK,0,"compute capabilities inspected");
}

bool lab_agent_compute_cancel(void *user){AgentSession *s=user;double now=lab_agent_now();return s->cancelled||agent_expired(s,now)||(s->call_deadline>0&&now>s->call_deadline);}
LabResult lab_agent_call_deadline(const LabJson *j,unsigned args,AgentSession *s,bool *armed){
 *armed=false;unsigned n=lab_json_get(j,args,"timeout_s");if(!n)return lab_result(LAB_OK,0,"no per-call deadline");
 double seconds;if(!lab_json_number(j,n,&seconds)||!(seconds>=1)||seconds>86400)return lab_result(LAB_INVALID,0,"timeout_s must be 1..86400");
 s->call_deadline=lab_agent_now()+seconds;*armed=true;return lab_result(LAB_OK,0,"per-call deadline armed");
}
