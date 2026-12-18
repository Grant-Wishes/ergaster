#include "lab/evaluate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static long fail_after=-1;static unsigned faults;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t s){return fail()?NULL:__real_calloc(n,s);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL CAD faults %d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabEditor *fixture(void){LabEditor *e=lab_editor_create();CHECK(e);char out[512];const char *lines[]={"part.create Plate","param.set 1 width length \"80 mm\"","sketch.create 1 XY Profile","sketch.rect 3 0 0 width \"50 mm\"","sketch.circle 3 \"20 mm\" \"25 mm\" \"2.5 mm\"","feature.extrude 3 \"8 mm\" Plate"};for(unsigned i=0;i<6;i++)CHECK(!lab_console(e,lines[i],out,sizeof out).code);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=3,.type=LAB_SKETCH_LINE,.construction=true,.fixed_mask=3,.expression={"0","0","10 mm","3 mm"}}}).code);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=3,.a=7,.type=LAB_HORIZONTAL}}).code);return e;}
static void commands(void){
    LabCommand commands[]={
        {.kind=LAB_CREATE_FEATURE,.feature={.part=1,.type=LAB_FEATURE_PLANE,.version=1,.name="Offset",.expression={"10 mm"}}},
        {.kind=LAB_ADD_ELEMENT,.element={.sketch=3,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"60 mm","25 mm","2 mm"}}},
        {.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=3,.a=5,.type=LAB_DIAMETER,.expression="5 mm"}},
        {.kind=LAB_SET_PARAMETER,.id=2,.parameter={.part=1,.kind=LAB_LENGTH,.name="width",.expression="90 mm"}},
        {.kind=LAB_EDIT_FEATURE,.id=6,.feature={.part=1,.input=3,.type=LAB_FEATURE_EXTRUDE,.version=1,.name="Plate",.expression={"12 mm"}}},
        {.kind=LAB_DELETE_FEATURE,.id=6}};
    for(unsigned k=0;k<sizeof commands/sizeof commands[0];k++){
        bool success=false;for(long nth=0;nth<100&&!success;nth++){LabEditor *e=fixture();CHECK(!lab_begin(e).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=1,.name="Temporary"}).code);fail_after=nth;LabResult r=lab_apply(e,&commands[k]);fail_after=-1;
            if(r.code){faults++;CHECK(r.code==LAB_OOM);CHECK(!strcmp(lab_entity(lab_project(e),1)->name,"Plate"));CHECK(lab_feature(lab_project(e),6)&&lab_element_count(lab_project(e))==3&&lab_constraint_count(lab_project(e))==1);CHECK(!lab_in_transaction(e));}
            else{success=true;CHECK(!lab_commit(e).code);}CHECK(!lab_validate(lab_project(e)).code);lab_editor_destroy(e);}
        CHECK(success);
    }
}
static void evaluator(void){
    LabEditor *e=fixture();bool success=false;
    for(long nth=0;nth<150&&!success;nth++){LabCadCache *c=lab_cad_cache_create();CHECK(c);fail_after=nth;LabResult r=lab_cad_update(c,lab_project(e));fail_after=-1;
        if(r.code){faults++;CHECK(r.code==LAB_OOM);CHECK(!lab_cad_cache_count(c)&&!lab_cad_feature(c,6));CHECK(!lab_cad_update(c,lab_project(e)).code);}else success=true;
        const LabEvaluatedFeature *f=lab_cad_feature(c,6);CHECK(f&&!f->status.code);LabMeasurements m;CHECK(!lab_cad_measure(c,1,&m).code);lab_cad_cache_destroy(c);}
    CHECK(success);success=false;
    for(long nth=0;nth<100&&!success;nth++){LabCadCache *c=lab_cad_cache_create();CHECK(c);CHECK(!lab_cad_update(c,lab_project(e)).code);const LabCadMesh *mesh;fail_after=nth;LabResult r=lab_cad_mesh(c,6,0,&mesh);fail_after=-1;if(r.code){faults++;CHECK(r.code==LAB_OOM);CHECK(!lab_cad_mesh(c,6,0,&mesh).code);}else success=true;CHECK(mesh->count>0);lab_cad_cache_destroy(c);}
    CHECK(success);lab_editor_destroy(e);
    success=false;
    for(long nth=0;nth<100&&!success;nth++){
        e=fixture();LabCadCache *c=lab_cad_cache_create();CHECK(c);CHECK(!lab_cad_update(c,lab_project(e)).code);
        CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=1,.type=LAB_FEATURE_SKETCH,.version=1,.name="Replacement"}}).code);
        CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=9,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","20 mm","30 mm"}}}).code);
        LabFeature replacement=*lab_feature(lab_project(e),6);replacement.input=9;
        CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_EDIT_FEATURE,.id=6,.feature=replacement}).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=3}).code);
        fail_after=nth;LabResult r=lab_cad_update(c,lab_project(e));fail_after=-1;
        if(r.code){faults++;CHECK(r.code==LAB_OOM);CHECK(!lab_cad_cache_count(c)&&!lab_cad_feature(c,6));const LabCadMesh *mesh;CHECK(lab_cad_mesh(c,6,0,&mesh).code);CHECK(!lab_cad_update(c,lab_project(e)).code);}else success=true;
        const LabCadMesh *mesh;CHECK(!lab_cad_mesh(c,6,0,&mesh).code);lab_cad_cache_destroy(c);lab_editor_destroy(e);
    }
    CHECK(success);
}
static void load_faults(const char *path){bool success=false;for(long nth=0;nth<150&&!success;nth++){LabEditor *e=fixture();uint64_t revision=lab_project_revision(lab_project(e));fail_after=nth;LabResult r=lab_load(e,path);fail_after=-1;if(r.code){faults++;CHECK(r.code==LAB_OOM);CHECK(lab_project_revision(lab_project(e))==revision&&lab_feature(lab_project(e),6));}else success=true;CHECK(!lab_validate(lab_project(e)).code);lab_editor_destroy(e);}CHECK(success);}
static void persistence(void){
    LabEditor *source=fixture();CHECK(!lab_save(source,"build/cad-fuzz.lab").code);load_faults("build/cad-fuzz.lab");
    FILE *f=fopen("build/cad-fuzz.lab/manifest","rb");CHECK(f);unsigned char original[16384],changed[16384];size_t n=fread(original,1,sizeof original,f);CHECK(n>0&&n<sizeof original);fclose(f);
    LabEditor *e=lab_editor_create();CHECK(e);unsigned rng=192817,rejected=0;
    for(unsigned i=0;i<512;i++){memcpy(changed,original,n);rng=rng*1664525u+1013904223u;size_t at=rng%n;rng=rng*1664525u+1013904223u;changed[at]=(unsigned char)(rng>>24);f=fopen("build/cad-fuzz.lab/manifest","wb");CHECK(f);CHECK(fwrite(changed,1,n,f)==n&&!fclose(f));uint64_t revision=lab_project_revision(lab_project(e));LabResult r=lab_load(e,"build/cad-fuzz.lab");CHECK(r.code==LAB_OK||r.code==LAB_MALFORMED||r.code==LAB_VERSION||r.code==LAB_PROJECT_FORMAT_UNSUPPORTED);if(r.code){rejected++;CHECK(lab_project_revision(lab_project(e))==revision);}else{LabCadCache *c=lab_cad_cache_create();CHECK(c);CHECK(!lab_cad_update(c,lab_project(e)).code);lab_cad_cache_destroy(c);}CHECK(!lab_validate(lab_project(e)).code);}
    CHECK(rejected>400);printf("CAD parser mutations: 512 inputs, %u rejected; accepted definitions evaluated\n",rejected);lab_editor_destroy(e);lab_editor_destroy(source);

}
int main(void){commands();evaluator();persistence();printf("PASS CAD failures: %u injected allocation failures, transaction rollback, cache retry, mesh cleanup, current loader\n",faults);}
