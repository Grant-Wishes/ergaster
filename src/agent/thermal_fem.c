#include "agent_internal.h"
#include "internal.h"
#include <inttypes.h>
#include <math.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
static void summary(LabJsonWriter *w,const LabThermalFemResult *r,size_t id){lab_json_write(w,"{\"id\":\"%zu\",\"study\":\"%" PRIu64 "\",\"revision\":\"%" PRIu64 "\",\"mesh_hash\":\"%" PRIu64 "\",\"solver_version\":1,\"complete\":true,\"nodes\":%zu,\"elements\":%zu,\"time_s\":%.17g,\"minimum_K\":%.17g,\"maximum_K\":%.17g,\"stored_energy_J\":%.17g,\"integrated_heat_J\":%.17g,\"linear_residual\":%.17g,\"balance\":%.17g,\"iterations\":%u,\"warnings\":%u}",id,r->study,r->revision,r->mesh.hash,r->mesh.node_count,r->mesh.element_count,r->time,r->minimum,r->maximum,r->energy,r->heat_input,r->residual,r->balance,r->iterations,r->warnings);if(w->failed||!w->size)return;w->size--;w->data[w->size]=0;lab_json_write(w,",\"plastic_heat_J\":%.17g,\"plastic_duration_s\":%.17g,\"plastic_source_study\":\"%" PRIu64 "\",\"compute\":",r->plastic_heat_j,r->plastic_duration_s,r->plastic_source);lab_agent_compute_metadata(w,&r->compute);lab_json_write(w,",\"fluid_source\":");lab_agent_fluid_source(w,&r->fluid_source);
 if(r->liquid_fraction){double lo=1,hi=0;for(size_t i=0;i<r->mesh.node_count;i++){lo=fmin(lo,r->liquid_fraction[i]);hi=fmax(hi,r->liquid_fraction[i]);}   /* Phase 25B */
  lab_json_write(w,",\"phase_change\":{\"latent_energy_J\":%.17g,\"sensible_energy_J\":%.17g,\"molten_volume_m3\":%.17g,\"liquid_fraction_min\":%.17g,\"liquid_fraction_max\":%.17g,\"newton_iterations\":%u,\"tangent_factorizations\":%u}",r->latent_energy,r->energy-r->latent_energy,r->molten_volume,lo,hi,r->phase_iterations,r->phase_factorizations);}
 lab_json_write(w,"}");}
LabResult lab_agent_thermal_fem(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned args,LabJsonWriter *w){
 if(!strcmp(name,"thermal_fem.result.list")){lab_json_write(w,"{\"items\":[");for(size_t i=0;i<s->thermal_fem_count;i++){if(i)lab_json_write(w,",");summary(w,s->thermal_fem_runs[i],i+1);}lab_json_write(w,"]}");return lab_result(LAB_OK,0,"thermal field results");}
 LabComputeBackend backend;LabResult preference=lab_agent_compute_backend(s,j,args,&backend);if(preference.code)return preference;
 LabId id;if(!lab_json_id(j,lab_json_get(j,args,"id"),&id)||!id)return lab_result(LAB_INVALID,0,"thermal FEM study/result ID required");
 if(!strcmp(name,"thermal_fem.solve")){
  const LabThermalFemStudy *study=lab_thermal_fem_study(p,id);if(!study)return lab_result(LAB_NOT_FOUND,id,"thermal FEM study not found");unsigned steps=study->type?study->steps:1;
  if(s->thermal_fem_count==LAB_AGENT_RUNS||AGENT_EXPERIMENTS(s)>=s->max_experiments||steps>s->max_steps-s->steps)return lab_result(LAB_CONFLICT,id,"thermal FEM experiment/step budget exhausted");
  {LabResult gate=lab_agent_resource_gate(h,id);if(gate.code)return gate;}
  LabCadCache *cad=lab_cad_cache_create();if(!cad)return lab_result(LAB_OOM,id,"thermal mesh evaluation");LabThermalFemResult *result=NULL;s->steps+=steps;LabResult status;LabId source=0;unsigned source_token=lab_json_get(j,args,"plastic_result");
  if(source_token){double duration;if(!lab_json_id(j,source_token,&source)||!source||source>s->structural_count||!lab_json_number(j,lab_json_get(j,args,"duration_s"),&duration)){lab_cad_cache_destroy(cad);return lab_result(LAB_INVALID,id,"plastic result ID and duration_s required");}status=lab_thermal_fem_solve_plastic_heat(p,cad,id,s->structural_runs[source-1],duration,backend,lab_agent_compute_cancel,s,&result);}else status=lab_thermal_fem_solve_controlled(p,cad,id,backend,lab_agent_compute_cancel,s,&result);lab_cad_cache_destroy(cad);if(status.code)return status;s->thermal_fem_runs[s->thermal_fem_count++]=result;summary(w,result,s->thermal_fem_count);status.id=s->thermal_fem_count;return status;
 }
 if(id>s->thermal_fem_count)return lab_result(LAB_NOT_FOUND,id,"thermal field result not found");
 const LabThermalFemResult *r=s->thermal_fem_runs[id-1];
 if(!strcmp(name,"thermal_fem.result.store")){char directory[1024];if(!h->save_directory[0]||(mkdir(h->save_directory,0700)&&errno!=EEXIST))return lab_result(LAB_IO,id,"authorized project directory unavailable");snprintf(directory,sizeof directory,"%s/heat-field-%s-%" PRIu64,h->save_directory,s->token,id);LabResult status=lab_thermal_fem_store(r,directory);if(!status.code){lab_json_write(w,"{\"path\":");lab_json_quote(w,directory);lab_json_write(w,"}");}return status;}if(!strcmp(name,"thermal_fem.result.summary")){summary(w,r,(size_t)id);return lab_result(LAB_OK,id,"thermal field summary");}
 if(!strcmp(name,"thermal_fem.result.probe")){double node;if(!lab_json_number(j,lab_json_get(j,args,"node"),&node)||node<0||floor(node)!=node||node>=r->mesh.node_count)return lab_result(LAB_INVALID,id,"invalid thermal node index");size_t i=(size_t)node;LabVec3 v=r->mesh.nodes[i];lab_json_write(w,"{\"position_m\":[%.17g,%.17g,%.17g],\"temperature_K\":%.17g,\"reaction_W\":%.17g",v.x,v.y,v.z,r->temperature[i],r->reaction[i]);if(r->liquid_fraction)lab_json_write(w,",\"liquid_fraction\":%.17g",r->liquid_fraction[i]);lab_json_write(w,"}");return lab_result(LAB_OK,id,"thermal field node");}
 return lab_result(LAB_INVALID,id,"unknown thermal field operation");
}
