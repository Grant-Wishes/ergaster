#include "text.h"
#include "lab/reduced_structural.h"
#include <ctype.h>
#include <string.h>
LabResult lab_structural_console(LabEditor *e,const LabTokens *t,char *out,size_t cap){
    if(!strcmp(t->token[0],"structural.help")){
        snprintf(out,cap,"structural.material/study/region/bc/load RECORD_FIELDS (current schema; explicit element order/preconditioner/local sphere, id 0 creates); structural.delete ID; structural.solve STUDY_ID. SI Pa, m, N, K. All persistent edits use Command Core.");
        return lab_result(LAB_OK,0,"structural help");
    }
    if(!strcmp(t->token[0],"structural.solve")){
        LabId id;if(t->count!=2||!lab_parse_id(t->token[1],&id))return lab_result(LAB_INVALID,0,"structural.solve STUDY_ID");
        LabCadCache *cad=lab_cad_cache_create();if(!cad)return lab_result(LAB_OOM,id,"CAD cache");
        LabStructuralResult *result=NULL;LabResult status=lab_structural_solve(lab_project(e),cad,id,NULL,&result);
        if(result)snprintf(out,cap,"study %llu: %zu nodes %zu T%u, displacement %.9g m, von Mises %.9g Pa, mass %.9g kg, residual %.9g, warnings %u",(unsigned long long)id,lab_structural_node_count(result),lab_structural_element_count(result),result->reduced?0:lab_fem_nodes(&result->mesh),result->diagnostics.maximum_displacement,result->diagnostics.maximum_stress,result->diagnostics.mass,result->diagnostics.residual,result->diagnostics.warnings);
        lab_structural_result_destroy(result);lab_cad_cache_destroy(cad);return status;
    }
    if(!strcmp(t->token[0],"structural.delete")){
        LabCommand c={.kind=LAB_DELETE_STRUCTURAL};if(t->count!=2||!lab_parse_id(t->token[1],&c.id))return lab_result(LAB_INVALID,0,"structural.delete ID");return lab_apply(e,&c);
    }
    const char *kind=t->token[0]+11;char tag[64]="STRUCTURAL_";size_t n=strlen(kind);
    if(n>=sizeof tag-11)return lab_result(LAB_INVALID,0,"unknown structural command");
    for(size_t i=0;i<=n;i++)tag[11+i]=(char)toupper((unsigned char)kind[i]);
    LabTokens record=*t;record.token[0]=tag;LabProject p={0};
    LabResult r=lab_structural_read(&p,&record);LabCommand c={0};bool found=false;
    if(!r.code){
#include "console_records.inc"
    }
    lab_project_free(&p);if(r.code)return r;
    if(!found)return lab_result(LAB_INVALID,0,"unknown structural record");
    r=lab_apply(e,&c);if(!r.code)snprintf(out,cap,"structural %s %llu",kind,(unsigned long long)r.id);return r;
}
