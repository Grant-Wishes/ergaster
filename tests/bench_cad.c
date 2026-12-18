#include "lab/evaluate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"benchmark failed: %s\n",r.message);exit(1);}return r.id;}
int main(void){
    enum {PARTS=250};LabEditor *e=lab_editor_create();LabCadCache *cache=lab_cad_cache_create();if(!e||!cache)return 1;lab_history_limits(e,4,16*1024*1024);double setup=now();LabId first_width=0,first_part=0;
    for(unsigned i=0;i<PARTS;i++){
        LabId p=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Plate"});LabId param=apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.parameter={.part=p,.name="width",.kind=LAB_LENGTH,.expression="80 mm"}});if(!i){first_width=param;first_part=p;}
        LabId s=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_SKETCH,.version=1,.name="Profile"}});
        apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","width","50 mm"}}});
        for(unsigned j=0;j<4;j++){LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"","25 mm","2.5 mm"}}};snprintf(c.element.expression[0],LAB_EXPR_CAP,"%u mm",10+j*20);apply(e,c);}
        apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.input=s,.type=LAB_FEATURE_EXTRUDE,.version=1,.name="Extrude",.expression={"8 mm"}}});
    }
    setup=now()-setup;double t=now();if(lab_save(e,"build/scale.lab").code)return 1;double save=now()-t;
    LabEditor *loaded=lab_editor_create();if(!loaded)return 1;t=now();if(lab_load(loaded,"build/scale.lab").code)return 1;double load=now()-t;
    t=now();volatile LabId checksum=0;const LabProject *p=lab_project(loaded);for(unsigned k=0;k<1000;k++)for(size_t i=0;i<lab_entity_count(p);i++){LabId id=lab_entity_at(p,i)->id;checksum+=lab_entity(p,id)->id;checksum+=lab_feature(p,id+2)->id;checksum+=lab_element(p,id+3)->id;}double lookup=now()-t;
    t=now();if(lab_cad_update(cache,p).code)return 1;double evaluate=now()-t;size_t before=lab_cad_evaluation_count(cache);
    t=now();size_t triangles=0;for(size_t i=0;i<lab_cad_cache_count(cache);i++){const LabEvaluatedFeature *f=lab_cad_cache_at(cache,i);if(!f->body_count)continue;const LabCadMesh *mesh;if(lab_cad_mesh(cache,f->id,0,&mesh).code)return 1;triangles+=mesh->count;}double mesh=now()-t;
    apply(loaded,(LabCommand){.kind=LAB_SET_PARAMETER,.id=first_width,.parameter={.part=first_part,.name="width",.kind=LAB_LENGTH,.expression="100 mm"}});t=now();if(lab_cad_update(cache,lab_project(loaded)).code)return 1;double reeval=now()-t;size_t rebuilt=lab_cad_evaluation_count(cache)-before;
    t=now();for(unsigned i=0;i<100000;i++)if(lab_cad_update(cache,lab_project(loaded)).code)return 1;double unchanged=now()-t;
    struct rusage usage;getrusage(RUSAGE_SELF,&usage);
    printf("CAD scale: %u Parts, %zu features, %zu elements, %zu triangles\n",PARTS,lab_feature_count(p),lab_element_count(p),triangles);
    printf("setup_commands=%.6fs save=%.6fs load=%.6fs lookup_750000=%.6fs checksum=%llu\n",setup,save,load,lookup,(unsigned long long)checksum);
    printf("evaluate=%.6fs mesh_prepare=%.6fs upstream_reevaluate=%.6fs rebuilt=%zu unchanged_updates_100000=%.6fs\n",evaluate,mesh,reeval,rebuilt,unchanged);
    printf("peak_rss_host_units=%ld (Linux KiB; macOS bytes) retained_history_bytes=%zu history_entries=%zu\n",usage.ru_maxrss,lab_history_bytes(e),lab_history_entries(e));
    lab_cad_cache_destroy(cache);lab_editor_destroy(e);lab_editor_destroy(loaded);return rebuilt==2?0:1;
}
