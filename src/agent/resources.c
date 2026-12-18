#include "agent_internal.h"
#include "lab/structural.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

/* Phase 24D-E. The resources of an Engineering API host: how many sessions and experiments it admits, and what the results held by the sessions and by the project occupy in memory.
   WHY THE NUMBERS 8 AND 8 EXISTED (the analysis the phase asked for). They were the length of two arrays (LAB_AGENT_SESSIONS, LAB_AGENT_RUNS), chosen in Phase 24A when a session was the unit of audit and nothing
   was counted. They bounded three different things at once: the work an unattended agent may start (a safety budget: every experiment is minutes of CPU), the audit of a host (the history of a session
   is kept for the life of the host, so sessions cannot be recycled), and, by accident, the memory of the results that sessions keep (a structural result is a mesh and its fields: tens to hundreds of megabytes for a
   solid). Only the last is a physical resource, and it was not accounted: eight sessions of eight large results could still exhaust the machine. Now the arrays are capacities (64), the
   numbers are limits of the host that `labctl serve --max-sessions / --max-experiments / --results-memory-mb` set, the default stays 8 and 8 (the safety budget is a policy, not a bug), and the memory that
   results occupy is counted and gated. */
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
double lab_agent_retained_bytes(const AgentSession *s){
 double bytes=0;if(!s)return 0;
 for(size_t k=0;k<s->structural_count;k++)if(s->structural_runs[k])bytes+=(double)lab_structural_result_bytes(s->structural_runs[k]);
 for(size_t k=0;k<s->verification_count;k++)if(s->verification_runs[k])bytes+=(double)sizeof *s->verification_runs[k]+24576.0;   /* the levels and a copy of the definition: small */
 for(size_t k=0;k<s->thermal_fem_count;k++)if(s->thermal_fem_runs[k])bytes+=(double)sizeof *s->thermal_fem_runs[k]+(double)s->thermal_fem_runs[k]->mesh.node_count*(sizeof(LabVec3)+3*sizeof(double));
 for(size_t k=0;k<s->fluid_count;k++)if(s->fluid_runs[k]){const LabCfdGrid *g=lab_cfd_grid(s->fluid_runs[k]);if(g)bytes+=(double)g->nx*g->ny*(g->nz?g->nz:1)*10.0*sizeof(double);}   /* ~ten fields per cell */
 return bytes;
}
double lab_agent_host_retained_bytes(const LabAgentHost *h){
 double bytes=0;if(!h)return 0;
 for(size_t i=0;i<h->count;i++)bytes+=lab_agent_retained_bytes(h->sessions+i);
 return bytes+(double)lab_results_loaded_bytes(h->live);
}
LabResult lab_agent_resource_gate(const LabAgentHost *h,LabId id){
 double held=lab_agent_host_retained_bytes(h);
 if(held<h->limits.retained_bytes)return res(LAB_OK,id,"within the memory budget");
 char message[192];
 snprintf(message,sizeof message,"RESOURCE_BUDGET: results held in memory (%.2f MB) reach the budget (%.2f MB); see host.resources, result.unload, or --results-memory-mb",held/1048576.0,h->limits.retained_bytes/1048576.0);
 return res(LAB_CONFLICT,id,message);
}
LabResult lab_agent_set_limits(LabAgentHost *h,const LabAgentLimits *limits){
 if(!h||!limits)return res(LAB_INVALID,0,"invalid limits");
 LabAgentLimits next=h->limits;
 if(limits->max_sessions){if(limits->max_sessions>LAB_AGENT_SESSIONS||limits->max_sessions<h->count)return res(LAB_INVALID,0,"sessions: from the number already opened up to 64");next.max_sessions=limits->max_sessions;}
 if(limits->max_experiments){if(limits->max_experiments>LAB_AGENT_RUNS)return res(LAB_INVALID,0,"experiments per session: up to 64");next.max_experiments=limits->max_experiments;}
 if(limits->retained_bytes>0){if(!(limits->retained_bytes>=1024.0))return res(LAB_INVALID,0,"results memory: at least 1 KB (a useful budget is hundreds of MB)");next.retained_bytes=limits->retained_bytes;}
 h->limits=next;return res(LAB_OK,0,"limits set");
}
LabResult lab_agent_resources(LabAgentHost *h,AgentSession *s,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 (void)s;(void)j;(void)a;
 if(!strcmp(name,"result.unload")){
  double before=lab_agent_host_retained_bytes(h);uint64_t freed=lab_results_unload_saved(h->live);
  lab_json_write(w,"{\"freed_bytes\":%" PRIu64 ",\"retained_before\":%.0f,\"retained_after\":%.0f,\"note\":\"the results stay in the project; they are loaded again when a verdict needs them\"}",freed,before,lab_agent_host_retained_bytes(h));
  return res(LAB_OK,0,"results unloaded");
 }
 LabResultUsage u;LabResult st=lab_results_usage(h->live,&u);if(st.code)return st;
 double held=lab_agent_host_retained_bytes(h);
 lab_json_write(w,"{\"sessions\":{\"used\":%zu,\"max\":%u,\"capacity\":%d,\"default\":%d},\"experiments_per_session\":{\"max\":%u,\"default\":%d,\"capacity\":%d,\"note\":\"a refinement level counts as one\"},",h->count,h->limits.max_sessions,LAB_AGENT_SESSIONS,LAB_AGENT_SESSIONS_DEFAULT,h->limits.max_experiments,LAB_AGENT_EXPERIMENTS_DEFAULT,LAB_AGENT_RUNS);
 lab_json_write(w,"\"memory\":{\"budget_bytes\":%.0f,\"retained_bytes\":%.0f,\"available_bytes\":%.0f,\"project_results_in_memory_bytes\":%" PRIu64 ",\"sessions\":[",h->limits.retained_bytes,held,lab_available_memory_bytes(),lab_results_loaded_bytes(h->live));
 for(size_t i=0;i<h->count;i++){const AgentSession *x=h->sessions+i;lab_json_write(w,"%s{\"index\":%zu,\"status\":",i?",":"",i);lab_json_quote(w,x->status);lab_json_write(w,",\"experiments\":%zu,\"max_experiments\":%u,\"retained_bytes\":%.0f}",AGENT_EXPERIMENTS(x),x->max_experiments,lab_agent_retained_bytes(x));}
 lab_json_write(w,"]},\"disk\":{\"project_results_bytes\":%" PRIu64 ",\"pending_deletion_bytes\":%" PRIu64 ",\"not_current_bytes\":%" PRIu64 ",\"entries\":%zu,\"limit\":%zu,",u.bytes_total,u.bytes_pending_deletion,u.bytes_not_current,u.entries,u.limit);
 if(u.disk_known)lab_json_write(w,"\"free_bytes\":%" PRIu64 "},",u.disk_free_bytes);else lab_json_write(w,"\"free_bytes\":null},");
 lab_json_write(w,"\"policy\":\"Sessions and their results are kept for the life of the host so that its history says what happened; the memory they occupy is counted against the budget and an experiment that would start above it is refused (RESOURCE_BUDGET). Defaults: 8 sessions, 8 experiments per session, a quarter of the available memory; labctl serve --max-sessions N --max-experiments N --results-memory-mb N.\"}");
 return res(LAB_OK,0,"host resources");
}
