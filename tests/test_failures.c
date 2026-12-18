#include "lab/core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int checks;
static long fail_after=-1;
void *__real_malloc(size_t size);
void *__real_calloc(size_t count,size_t size);
void *__real_realloc(void *pointer,size_t size);
static bool fail(void) { if(fail_after<0) return false; if(fail_after--==0) { fail_after=-1; return true; } return false; }
void *__wrap_malloc(size_t size) { return fail()?NULL:__real_malloc(size); }
void *__wrap_calloc(size_t count,size_t size) { return fail()?NULL:__real_calloc(count,size); }
void *__wrap_realloc(void *p,size_t size) { return fail()?NULL:__real_realloc(p,size); }
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
static LabEditor *fixture(void) {
    LabEditor *e=lab_editor_create();CHECK(e);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_CREATE,.name="A",.entity_type=LAB_PART,.box={{1,1,1}}}).code);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_CREATE,.name="B",.parent=1,.entity_type=LAB_PART,.box={{1,1,1}}}).code);
    return e;
}
static void allocation_failures(void) {
    int total_failures=0;
    for(int transaction=0;transaction<2;transaction++) for(int kind=0;kind<6;kind++) {
        bool succeeded=false;
        for(int nth=0;nth<40 && !succeeded;nth++) {
            LabEditor *e=fixture();
            if(transaction) { CHECK(!lab_begin(e).code); CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=1,.name="Temporary"}).code); }
            LabCommand commands[]={
                {.kind=LAB_CREATE,.entity_type=LAB_PART,.name="C",.box={{1,1,1}}},
                {.kind=LAB_DELETE,.id=1}, {.kind=LAB_RENAME,.id=1,.name="Edited"},
                {.kind=LAB_SET_TRANSFORM,.id=1,.transform={{1,2,3},{0,0,0},{1,1,1}}},
                {.kind=LAB_REPARENT,.id=2,.parent=0}, {.kind=LAB_GRAPH_CREATE,.name="Graph"}
            };
            fail_after=nth;LabResult r=lab_apply(e,&commands[kind]);fail_after=-1;
            if(r.code) {
                CHECK(r.code==LAB_OOM);total_failures++;
                CHECK(lab_entity_count(lab_project(e))==2 && !strcmp(lab_entity(lab_project(e),1)->name,"A"));
                CHECK(lab_entity(lab_project(e),2)->parent==1 && !lab_in_transaction(e));
                CHECK(lab_component(lab_project(e),1,LAB_TRANSFORM)->value.transform.position[0]==0);
            } else { succeeded=true; if(transaction) CHECK(!lab_commit(e).code); }
            CHECK(!lab_validate(lab_project(e)).code);lab_editor_destroy(e);
        }
        CHECK(succeeded);
    }
    for(int nth=0;nth<4;nth++) {
        LabEditor *e=fixture();fail_after=nth;LabResult r=lab_begin(e);fail_after=-1;
        CHECK(r.code==LAB_OOM || r.code==LAB_OK);CHECK(lab_entity_count(lab_project(e))==2);
        if(!r.code) CHECK(!lab_rollback(e).code);
        lab_editor_destroy(e);
    }
    printf("Allocation injection: %d distinct command allocation failures rolled back\n",total_failures);
}
static void limits_and_io(void) {
    (void)mkdir("build/test-limits.lab",0700);
    FILE *f=fopen("build/test-limits.lab/manifest","w");CHECK(f);
    fputs("LAB 20\nNEXT 18446744073709551615\nEND\n",f);CHECK(!fclose(f));
    LabEditor *e=lab_editor_create();CHECK(e);CHECK(!lab_load(e,"build/test-limits.lab").code);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_CREATE,.name="Exhausted",.entity_type=LAB_GENERIC}).code==LAB_CONFLICT);
    CHECK(lab_entity_count(lab_project(e))==0);
    CHECK(lab_save(e,"build/missing-parent/child.lab").code==LAB_IO);
    CHECK(lab_load(e,"build/not-there.lab").code==LAB_IO);
    char out[256];CHECK(!lab_console(e,"begin",out,sizeof out).code);
    CHECK(lab_save(e,"build/test-limits.lab").code==LAB_CONFLICT);
    CHECK(lab_load(e,"build/test-limits.lab").code==LAB_CONFLICT);
    CHECK(lab_apply(e,NULL).code==LAB_INVALID && !lab_in_transaction(e));
    lab_editor_destroy(e);
}
static void parser_mutations(void) {
    LabEditor *source=fixture(),*e=lab_editor_create();CHECK(e);
    CHECK(!lab_save(source,"build/test-mutations.lab").code);
    FILE *f=fopen("build/test-mutations.lab/manifest","rb");CHECK(f);
    unsigned char original[2048],changed[2048];size_t length=fread(original,1,sizeof original,f);CHECK(length>0 && length<sizeof original);CHECK(!fclose(f));
    unsigned rng=0x12345678;int rejected=0;
    for(int i=0;i<256;i++) {
        memcpy(changed,original,length);rng=rng*1664525u+1013904223u;size_t at=rng%length;
        rng=rng*1664525u+1013904223u;changed[at]=(unsigned char)(rng>>24);
        f=fopen("build/test-mutations.lab/manifest","wb");CHECK(f);CHECK(fwrite(changed,1,length,f)==length);CHECK(!fclose(f));
        LabResult r=lab_load(e,"build/test-mutations.lab");
        CHECK(r.code==LAB_OK || r.code==LAB_MALFORMED || r.code==LAB_VERSION);
        rejected+=r.code!=LAB_OK;CHECK(!lab_validate(lab_project(e)).code);
    }
    CHECK(rejected>200);lab_editor_destroy(source);lab_editor_destroy(e);
    printf("Parser mutation corpus: 256 inputs, %d rejected, accepted inputs validated\n",rejected);
}
int main(void) { allocation_failures();limits_and_io();parser_mutations();printf("PASS: 3 failure/boundary cases, %d assertions\n",checks);return 0; }
