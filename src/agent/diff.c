#include "agent_internal.h"
#include <inttypes.h>
#include <string.h>
static const void *find(const AgentRecord *r,const LabProject *p,LabId id){for(size_t k=0;k<r->count(p);k++){const void *v=r->at(p,k);if(*(const LabId*)v==id)return v;}return NULL;}
static bool equal(const AgentRecord *r,const void *a,const void *b){for(size_t k=0;k<r->field_count;k++){const AgentField *f=r->fields+k;for(size_t i=0;i<f->count;i++){const char *x=(const char*)a+f->offset+i*f->width,*y=(const char*)b+f->offset+i*f->width;if(f->type==AF_STRING){if(strcmp(x,y))return false;}else if(memcmp(x,y,f->width))return false;}}return true;}
void lab_agent_diff_page(LabJsonWriter *w,const AgentSession *s,unsigned offset,unsigned limit){
    const LabProject *a=lab_project(s->base),*b=lab_project(s->draft);size_t count=0,total=0;lab_json_write(w,"{\"base_revision\":\"%" PRIu64 "\",\"changes\":[",s->base_revision);
    for(size_t k=0;k<lab_agent_record_count();k++){const AgentRecord *r=lab_agent_record_at(k);for(unsigned pass=0;pass<2;pass++){const LabProject *p=pass?a:b;for(size_t i=0;i<r->count(p);i++){const void *v=r->at(p,i);LabId id=*(const LabId*)v;const void *old=find(r,a,id),*now=find(r,b,id);if(pass&&now)continue;if(old&&now&&equal(r,old,now))continue;total++;if(total<=offset||count>=limit)continue;if(count++)lab_json_write(w,",");lab_json_write(w,"{\"operation\":\"%s\",\"record\":",!old?"CREATE":!now?"DELETE":"UPDATE");lab_json_quote(w,r->name);lab_json_write(w,",\"id\":\"%" PRIu64 "\",\"old\":",id);if(old)lab_agent_record_write(w,r,old);else lab_json_write(w,"null");lab_json_write(w,",\"new\":");if(now)lab_agent_record_write(w,r,now);else lab_json_write(w,"null");lab_json_write(w,"}");}}}
    /* Phase 24C: tasks are a table of the project but not a catalog record (their tools are their own), so they are walked here, in the same shape as every other record. */
    for(unsigned pass=0;pass<2;pass++){
        const LabProject *p=pass?a:b;
        for(size_t i=0;i<lab_task_count(p);i++){
            const LabTask *v=lab_task_at(p,i),*old=lab_task(a,v->id),*now=lab_task(b,v->id);
            if(pass&&now)continue;
            if(old&&now&&lab_task_equal(old,now))continue;
            total++;if(total<=offset||count>=limit)continue;
            if(count++)lab_json_write(w,",");
            lab_json_write(w,"{\"operation\":\"%s\",\"record\":\"task\",\"id\":\"%" PRIu64 "\",\"old\":",!old?"CREATE":!now?"DELETE":"UPDATE",v->id);
            if(old)lab_agent_task_write(w,a,old);else lab_json_write(w,"null");
            lab_json_write(w,",\"new\":");if(now)lab_agent_task_write(w,b,now);else lab_json_write(w,"null");
            lab_json_write(w,"}");
        }
    }
    /* Transform components are separate from entity records. */
    for(size_t k=0;k<lab_entity_count(b);k++){LabId id=lab_entity_at(b,k)->id;const LabComponent *x=lab_component(a,id,LAB_TRANSFORM),*y=lab_component(b,id,LAB_TRANSFORM);if(!y||(x&&!memcmp(&x->value.transform,&y->value.transform,sizeof(LabTransform))))continue;LabComponent initial={.value.transform=lab_transform_identity()};if(!x)x=&initial;total++;if(total<=offset||count>=limit)continue;if(count++)lab_json_write(w,",");lab_json_write(w,"{\"operation\":\"SET_TRANSFORM\",\"id\":\"%" PRIu64 "\",\"old\":[",id);for(unsigned i=0;i<9;i++){const double *v=i<3?x->value.transform.position:i<6?x->value.transform.rotation:x->value.transform.scale;lab_json_write(w,"%s%.17g",i?",":"",v[i%3]);}lab_json_write(w,"],\"new\":[");for(unsigned i=0;i<9;i++){const double *v=i<3?y->value.transform.position:i<6?y->value.transform.rotation:y->value.transform.scale;lab_json_write(w,"%s%.17g",i?",":"",v[i%3]);}lab_json_write(w,"]}");}
    lab_json_write(w,"],\"total\":%zu,\"next_offset\":%zu,\"truncated\":%s,\"experiments\":%zu}",total,offset+count,total>offset+count?"true":"false",s->run_count+s->structural_count);
}

void lab_agent_diff(LabJsonWriter *w,const AgentSession *s){lab_agent_diff_page(w,s,0,64);}
