#include "text.h"
#include "lab/fluid.h"
#include <ctype.h>
#include <string.h>
LabResult lab_fluid_console(LabEditor *e,const LabTokens *t,char *out,size_t cap){
    if(!strcmp(t->token[0],"fluid.help")){
        snprintf(out,cap,"fluid.medium/node/component/study/bc RECORD_FIELDS (v7 schema, id 0 creates); fluid.delete ID; fluid.solve STUDY_ID. SI Pa, m3/s, kg/m3, Pa s, K. All persistent edits use Command Core.");
        return lab_result(LAB_OK,0,"fluid help");
    }
    if(!strcmp(t->token[0],"fluid.delete")){
        LabCommand c={.kind=LAB_DELETE_FLUID};if(t->count!=2||!lab_parse_id(t->token[1],&c.id))return lab_result(LAB_INVALID,0,"fluid.delete ID");return lab_apply(e,&c);
    }
    const char *kind=t->token[0]+6;char tag[64]="FLUID_";size_t n=strlen(kind);
    if(n>=sizeof tag-6)return lab_result(LAB_INVALID,0,"unknown fluid command");
    for(size_t i=0;i<=n;i++)tag[6+i]=(char)toupper((unsigned char)kind[i]);
    LabTokens record=*t;record.token[0]=tag;LabProject p={0};
    LabResult r=lab_fluid_read(&p,&record);LabCommand c={0};bool found=false;
    if(!r.code){
#include "console_records.inc"
    }
    lab_project_free(&p);if(r.code)return r;
    if(!found)return lab_result(LAB_INVALID,0,"unknown fluid record");
    r=lab_apply(e,&c);if(!r.code)snprintf(out,cap,"fluid %s %llu",kind,(unsigned long long)r.id);return r;
}
