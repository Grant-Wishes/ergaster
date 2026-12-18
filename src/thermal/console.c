#include "text.h"
#include "lab/thermal.h"
#include <ctype.h>
#include <string.h>
LabResult lab_thermal_console(LabEditor *e,const LabTokens *t,char *out,size_t cap){
    if(!strcmp(t->token[0],"thermal.help")){
        snprintf(out,cap,"thermal.node/material/connection/boundary/coupling/settings RECORD_FIELDS (v5 schema, id 0 creates); thermal.delete ID; thermal.inspect; thermal.steady. SI kelvin, J/K, W/K. All persistent edits use Command Core.");
        return lab_result(LAB_OK,0,"thermal help");
    }
    if(!strcmp(t->token[0],"thermal.inspect")||!strcmp(t->token[0],"thermal.steady")){
        LabThermalRuntime *r=NULL;LabResult status=lab_thermal_create(lab_project(e),&r);if(status.code)return status;
        if(!strcmp(t->token[0],"thermal.steady"))status=lab_thermal_steady(r,NULL,0);
        size_t used=0;
        for(size_t i=0;i<lab_thermal_node_count(lab_project(e))&&used<cap;i++){
            const LabThermalState *s=lab_thermal_state_at(r,i);int n=snprintf(out+used,cap-used,"%llu %s: %.9g K, %.9g J/K (%s), warnings %u\n",(unsigned long long)s->id,lab_thermal_node_at(lab_project(e),i)->name,s->temperature,s->capacity,s->derived?"derived":"manual",s->warnings);
            if(n<0)break;
            used+=(size_t)n;
        }
        lab_thermal_destroy(r);return status;
    }
    if(!strcmp(t->token[0],"thermal.delete")){
        LabCommand c={.kind=LAB_DELETE_THERMAL};if(t->count!=2||!lab_parse_id(t->token[1],&c.id))return lab_result(LAB_INVALID,0,"thermal.delete ID");return lab_apply(e,&c);
    }
    const char *kind=t->token[0]+8;char tag[64]="THERMAL_";size_t n=strlen(kind);
    if(n>=sizeof tag-8)return lab_result(LAB_INVALID,0,"unknown thermal command");
    for(size_t i=0;i<=n;i++)tag[8+i]=(char)toupper((unsigned char)kind[i]);
    LabTokens record=*t;record.token[0]=tag;LabProject p={0};
    LabResult r=lab_thermal_read(&p,&record);LabCommand c={0};bool found=false;
    if(!r.code){
#include "console_records.inc"
    }
    lab_project_free(&p);if(r.code)return r;
    if(!found)return lab_result(LAB_INVALID,0,"unknown thermal record");
    r=lab_apply(e,&c);if(!r.code)snprintf(out,cap,"thermal %s %llu",kind,(unsigned long long)r.id);return r;
}
