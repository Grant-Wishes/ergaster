#include "agent_internal.h"
#include "lab/result_store.h"
#include "lab/variant.h"
#include "internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24D. Engineering API v2: the results of the project (docs/RESULT_STORE.md).
     result.list / result.inspect / result.usage   what the project keeps, whether each is current (for the baseline and for which variants), superseded, loaded, on disk; the space it takes
     result.delete / result.restore                the only way a result leaves the project: explicit, restorable until the project is saved
     result.keep                                   a result of THIS session becomes the project's when it is current for the baseline or a variant (draft.commit does it for all of them)
     project.unsaved                               one contract for "something changed since the last save": the model, the task journal, the results
   The store belongs to the live editor, like the task journal: nothing here touches a draft, and none of it moves the revision. requirement.evaluate and variant.compare look in the session first
   and then in the store. */
static LabResult res(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}
static bool id_arg(const LabJson *j,unsigned a,const char *key,LabId *out){return lab_json_id(j,lab_json_get(j,a,key),out);}
static const char *text_arg(const LabJson *j,unsigned a,const char *key){return lab_json_string(j,lab_json_get(j,a,key));}

static const char *study_name(const LabProject *p,const LabResultInfo *r){
 if(r->kind==LAB_RESULT_THERMAL_FEM){const LabThermalFemStudy *s=lab_thermal_fem_study(p,r->target);return s?s->name:"";}
 const LabStructuralStudy *s=lab_structural_study(p,r->target);return s?s->name:"";
}
static void definition_json(LabJsonWriter *w,const LabProject *p,LabId variant){
 const LabVariant *v=variant?lab_variant(p,variant):NULL;
 lab_json_write(w,"{\"variant\":\"%" PRIu64 "\",\"name\":",variant);lab_json_quote(w,variant?(v?v->name:"(deleted variant)"):"Baseline");lab_json_write(w,"}");
}
static void entry_json(LabJsonWriter *w,const LabProject *p,const LabResultInfo *r,const LabResultValidity *v){
 lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"kind\":\"%s\",\"study\":{\"id\":\"%" PRIu64 "\",\"name\":",r->id,lab_result_kind_name(r->kind),r->target);lab_json_quote(w,study_name(p,r));lab_json_write(w,"}");
 if(r->evidence){const LabVerificationDefinition *e=lab_verification_study(p,r->evidence);lab_json_write(w,",\"evidence\":{\"id\":\"%" PRIu64 "\",\"name\":",r->evidence);lab_json_quote(w,e?e->name:"(deleted)");lab_json_write(w,"}");}
 lab_json_write(w,",\"solved_for_variant\":\"%" PRIu64 "\",\"dependency\":{\"hash\":\"%" PRIu64 "\",\"precise\":%s}",r->variant,r->dependency,r->precise?"true":"false");
 lab_json_write(w,",\"validity\":{\"current\":%s,\"producer_current\":%s,\"superseded\":%s,\"current_for\":[",v->current?"true":"false",v->producer_current?"true":"false",v->superseded?"true":"false");
 for(size_t i=0;i<v->current_for_count;i++){if(i)lab_json_write(w,",");definition_json(w,p,v->current_for[i]);}
 lab_json_write(w,"],\"reason\":");lab_json_quote(w,v->current?"":v->reason);lab_json_write(w,"}");
 lab_json_write(w,",\"producer\":{\"mesher\":%u,\"solver\":%u,\"model\":%u},\"bytes\":%" PRIu64 ",\"created\":%.0f,\"state\":{\"loaded\":%s,\"saved\":%s,\"deleted\":%s,\"unreadable\":%s",r->mesher_version,r->solver_version,r->model_version,r->bytes,r->created,r->loaded?"true":"false",r->saved?"true":"false",r->deleted?"true":"false",r->unreadable?"true":"false");
 if(r->unreadable){lab_json_write(w,",\"problem\":");lab_json_quote(w,r->problem);}
 lab_json_write(w,"}}");
}
void lab_agent_unsaved_json(LabJsonWriter *w,const LabEditor *live){
 LabUnsaved value=lab_editor_unsaved(live);const LabUnsaved *u=&value;
 lab_json_write(w,"{\"unsaved\":%s,\"project\":%s,\"journal\":%s,\"results\":%s,\"content_serial\":\"%" PRIu64 "\",\"saved_serial\":\"%" PRIu64 "\",\"saved_known\":%s}",u->unsaved?"true":"false",u->project?"true":"false",u->journal?"true":"false",u->results?"true":"false",u->serial,u->saved_serial,u->saved_known?"true":"false");
}
static bool kind_arg(const LabJson *j,unsigned a,LabResultKind *kind,bool *present){
 const char *k=text_arg(j,a,"kind");*present=k!=NULL;if(!k)return true;
 for(unsigned i=0;i<LAB_RESULT_KINDS;i++)if(!strcmp(k,lab_result_kind_name((LabResultKind)i))){*kind=(LabResultKind)i;return true;}
 return false;
}
static LabResult list_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 double offset=0,limit=16;unsigned n=lab_json_get(j,a,"offset");if(n&&(!lab_json_number(j,n,&offset)||offset<0))return res(LAB_INVALID,0,"invalid offset");
 n=lab_json_get(j,a,"limit");if(n&&(!lab_json_number(j,n,&limit)||limit<1||limit>32))return res(LAB_INVALID,0,"limit 1..32");
 LabResultKind kind=LAB_RESULT_STRUCTURAL;bool filter_kind=false;if(!kind_arg(j,a,&kind,&filter_kind))return res(LAB_INVALID,0,"kind: structural, verification or thermal_fem");
 LabId study=0;bool filter_study=lab_json_get(j,a,"study")!=0;if(filter_study&&!id_arg(j,a,"study",&study))return res(LAB_INVALID,0,"study must be an ID string");
 bool only_current=false;n=lab_json_get(j,a,"only_current");if(n&&j->nodes[n].type==LJ_BOOL)only_current=!strcmp(j->nodes[n].text,"true");
 size_t count=lab_results_count(h->live);LabResultValidity *v=count?calloc(count,sizeof *v):NULL;
 if(count&&!v)return res(LAB_OOM,0,"validity");
 LabResult st=lab_results_validity(h->live,v,count);
 if(st.code){free(v);return st;}
 lab_json_write(w,"{\"items\":[");size_t emitted=0,seen=0,matching=0;
 for(size_t i=0;i<count;i++){
  LabResultInfo r;if(!lab_results_at(h->live,i,&r))continue;
  if((filter_kind&&r.kind!=kind)||(filter_study&&r.target!=study&&r.evidence!=study)||(only_current&&!v[i].current)||(only_current&&r.deleted))continue;
  matching++;if(seen++<(size_t)offset||emitted>=(size_t)limit)continue;
  if(emitted)lab_json_write(w,",");
  entry_json(w,p,&r,v+i);emitted++;
 }
 lab_json_write(w,"],\"total\":%zu,\"next_offset\":%zu,\"results_serial\":\"%" PRIu64 "\"}",matching,(size_t)offset+emitted<matching?(size_t)offset+emitted:0,lab_results_serial(h->live));
 free(v);return res(LAB_OK,0,"results");
}
static LabResult inspect_tool(LabAgentHost *h,const LabProject *p,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"result ID required");
 LabResultInfo r;if(!lab_results_find(h->live,id,&r))return res(LAB_NOT_FOUND,id,"no such result");
 size_t count=lab_results_count(h->live);LabResultValidity *v=calloc(count?count:1,sizeof *v);if(!v)return res(LAB_OOM,0,"validity");
 LabResult st=lab_results_validity(h->live,v,count);if(st.code){free(v);return st;}
 size_t at=0;for(size_t i=0;i<count;i++){LabResultInfo x;if(lab_results_at(h->live,i,&x)&&x.id==id){at=i;break;}}
 entry_json(w,p,&r,v+at);free(v);return res(LAB_OK,id,"result");
}
static LabResult usage_tool(LabAgentHost *h,LabJsonWriter *w){
 LabResultUsage u;LabResult st=lab_results_usage(h->live,&u);if(st.code)return st;
 lab_json_write(w,"{\"entries\":%zu,\"limit\":%zu,\"current\":%zu,\"not_current\":%zu,\"superseded\":%zu,\"deleted_pending\":%zu,\"unreadable\":%zu,\"unsaved\":%zu,",u.entries,u.limit,u.current,u.not_current,u.superseded,u.deleted,u.unreadable,u.unsaved);
 lab_json_write(w,"\"bytes\":{\"total\":%" PRIu64 ",\"structural\":%" PRIu64 ",\"verification\":%" PRIu64 ",\"thermal_fem\":%" PRIu64 ",\"not_current\":%" PRIu64 ",\"pending_deletion\":%" PRIu64 ",\"in_memory_unsaved\":%" PRIu64 "},",
  u.bytes_total,u.bytes[LAB_RESULT_STRUCTURAL],u.bytes[LAB_RESULT_VERIFICATION],u.bytes[LAB_RESULT_THERMAL_FEM],u.bytes_not_current,u.bytes_pending_deletion,u.bytes_in_memory);
 if(u.disk_known)lab_json_write(w,"\"disk_free_bytes\":%" PRIu64 ",",u.disk_free_bytes);else lab_json_write(w,"\"disk_free_bytes\":null,");
 lab_json_write(w,"\"policy\":\"Nothing is removed automatically. The newest result of a quantity is kept; older ones are marked superseded and stay until result.delete. A deleted result can be restored until the project is saved.\"}");
 return res(LAB_OK,0,"results usage");
}
static LabResult delete_tool(LabAgentHost *h,const LabJson *j,unsigned a,LabJsonWriter *w,bool restore){
 LabId id;if(!id_arg(j,a,"id",&id))return res(LAB_INVALID,0,"result ID required");
 LabResult r=restore?lab_results_restore(h->live,id):lab_results_delete(h->live,id);if(r.code)return r;
 lab_json_write(w,"{\"id\":\"%" PRIu64 "\",\"%s\":true,\"results_serial\":\"%" PRIu64 "\",\"note\":",id,restore?"restored":"deleted",lab_results_serial(h->live));
 lab_json_quote(w,restore?"the result is back in the project":"hidden from every lookup; its files are removed when the project is saved; result.restore undoes it until then");
 lab_json_write(w,"}");return r;
}
static LabResult keep_tool(LabAgentHost *h,AgentSession *s,const LabJson *j,unsigned a,LabJsonWriter *w){
 LabResultKind kind;bool present;if(!kind_arg(j,a,&kind,&present)||!present)return res(LAB_INVALID,0,"kind: structural, verification or thermal_fem");
 LabId id;if(!id_arg(j,a,"id",&id)||!id)return res(LAB_INVALID,0,"the session result ID is required");
 uint64_t kept=0;LabResult r;
 if(kind==LAB_RESULT_STRUCTURAL){if(id>s->structural_count||!s->structural_runs[id-1])return res(LAB_NOT_FOUND,id,"no such structural result in this session");r=lab_results_keep_structural(h->live,s->structural_runs[id-1],&kept);}
 else if(kind==LAB_RESULT_VERIFICATION){if(id>s->verification_count||!s->verification_runs[id-1])return res(LAB_NOT_FOUND,id,"no such verification result in this session");r=lab_results_keep_verification(h->live,s->verification_runs[id-1],&kept);}
 else{if(id>s->thermal_fem_count||!s->thermal_fem_runs[id-1])return res(LAB_NOT_FOUND,id,"no such heat result in this session");r=lab_results_keep_thermal_fem(h->live,s->thermal_fem_runs[id-1],&kept);}
 if(r.code)return r;
 lab_json_write(w,"{\"kept\":\"%" PRIu64 "\",\"results_serial\":\"%" PRIu64 "\",\"note\":\"a copy is in the project (saved with project.save); the session keeps its own\"}",kept,lab_results_serial(h->live));
 return r;
}

/* draft.commit: the session's results that are current for the live definitions after the commit become the project's. A result that is not (it was computed for the draft before another edit,
   it depends on a thermal field...) simply stays with the session. Returns how many were kept. */
size_t lab_agent_keep_session_results(LabAgentHost *h,AgentSession *s){
 size_t kept=0;if(!h||!s)return 0;
 for(size_t k=0;k<s->structural_count;k++)if(s->structural_runs[k]&&!lab_results_keep_structural(h->live,s->structural_runs[k],NULL).code)kept++;
 for(size_t k=0;k<s->verification_count;k++)if(s->verification_runs[k]&&!lab_results_keep_verification(h->live,s->verification_runs[k],NULL).code)kept++;
 for(size_t k=0;k<s->thermal_fem_count;k++)if(s->thermal_fem_runs[k]&&!lab_results_keep_thermal_fem(h->live,s->thermal_fem_runs[k],NULL).code)kept++;
 return kept;
}
LabResult lab_agent_results(LabAgentHost *h,AgentSession *s,const LabProject *p,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 (void)p;const LabProject *live=lab_project(h->live);
 if(!strcmp(name,"result.unload"))return lab_agent_resources(h,s,name,j,a,w);
 if(!strcmp(name,"result.list"))return list_tool(h,live,j,a,w);
 if(!strcmp(name,"result.inspect"))return inspect_tool(h,live,j,a,w);
 if(!strcmp(name,"result.usage"))return usage_tool(h,w);
 if(!strcmp(name,"result.delete"))return delete_tool(h,j,a,w,false);
 if(!strcmp(name,"result.restore"))return delete_tool(h,j,a,w,true);
 if(!strcmp(name,"result.keep"))return keep_tool(h,s,j,a,w);
 if(!strcmp(name,"project.unsaved")){lab_agent_unsaved_json(w,h->live);return res(LAB_OK,0,"unsaved changes");}
 return res(LAB_NOT_FOUND,0,"unknown result tool");
}
