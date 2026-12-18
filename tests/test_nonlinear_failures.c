#include "lab/nonlinear.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
static long fail_after=-1;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"nonlinear fault:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static void good(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static LabEditor *fixture(void){
 LabEditor *e=lab_editor_create();CHECK(e);FILE *f=fopen("examples/nonlinear-bar.labscript","r");CHECK(f);char line[2048],out[4096];while(fgets(line,sizeof line,f))if(line[0]!='#'&&strncmp(line,"save ",5))good(lab_console(e,line,out,sizeof out));fclose(f);
 LabStructuralStudy s=*lab_structural_study(lab_project(e),8);s.element_order=1;s.size=.1;good(lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=8,.structural_study=s}));return e;
}
static bool cancel(void *context){unsigned *count=context;return ++*count>3;}
int main(void){
 LabEditor *e=fixture();LabCadCache *cad=lab_cad_cache_create();CHECK(cad);good(lab_cad_update(cad,lab_project(e)));uint64_t revision=lab_project_revision(lab_project(e));unsigned failures=0;bool complete=false;
 for(long i=0;i<4000&&!complete;i++){
  LabStructuralResult *r=NULL;fail_after=i;LabResult status=lab_structural_solve(lab_project(e),cad,8,NULL,&r);fail_after=-1;
  if(status.code){if(status.code!=LAB_OOM)fprintf(stderr,"allocation %ld: %s %s\n",i,lab_code_name(status.code),status.message);CHECK(status.code==LAB_OOM&&!r);failures++;}else complete=true;
  lab_structural_result_destroy(r);CHECK(lab_project_revision(lab_project(e))==revision);good(lab_validate(lab_project(e)));
 }
 CHECK(complete);unsigned calls=0;LabStructuralResult *result=NULL;
 CHECK(lab_structural_solve_controlled(lab_project(e),cad,8,NULL,NULL,LAB_COMPUTE_CPU,cancel,&calls,&result).code==LAB_CANCELLED&&!result);
 good(lab_structural_solve(lab_project(e),cad,8,NULL,&result));double saved=result->nonlinear->maximum_plastic_strain;
 LabStructuralNonlinear settings=*lab_structural_nonlinear(lab_project(e),15);settings.iterations=2;settings.minimum_step=.01;settings.initial_step=settings.maximum_step=1;
 good(lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=15,.structural_nonlinear=settings}));LabStructuralResult *bad=NULL;
 CHECK(lab_structural_solve(lab_project(e),cad,8,NULL,&bad).code==LAB_NONLINEAR_STEP_TOO_SMALL&&!bad);CHECK(result->nonlinear->maximum_plastic_strain==saved);
 char directory[]="build/nonlinear-fault-XXXXXX",path[256],binary[300];CHECK(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);good(lab_structural_store(result,path));
 complete=false;for(long i=0;i<1000&&!complete;i++){LabStructuralResult *copy=NULL;fail_after=i;LabResult status=lab_structural_load_result(path,&copy);fail_after=-1;if(status.code){CHECK(status.code==LAB_OOM&&!copy);failures++;}else complete=true;lab_structural_result_destroy(copy);}CHECK(complete);
 snprintf(binary,sizeof binary,"%s/nonlinear.bin",path);FILE *f=fopen(binary,"rb");CHECK(f&&!fseek(f,0,SEEK_END));long bytes=ftell(f);CHECK(bytes>0&&bytes<1000000&&!fseek(f,0,SEEK_SET));unsigned char *original=malloc((size_t)bytes),*mutated=malloc((size_t)bytes);CHECK(original&&mutated&&fread(original,1,(size_t)bytes,f)==(size_t)bytes&&!fclose(f));
 unsigned rng=91;for(unsigned i=0;i<128;i++){memcpy(mutated,original,(size_t)bytes);rng=rng*1664525+1013904223;mutated[rng%(unsigned)bytes]^=(unsigned char)(1u<<(rng%8));f=fopen(binary,"wb");CHECK(f&&fwrite(mutated,1,(size_t)bytes,f)==(size_t)bytes&&!fclose(f));LabStructuralResult *copy=NULL;CHECK(lab_structural_load_result(path,&copy).code&&!copy);}
 free(original);free(mutated);lab_structural_result_destroy(result);lab_cad_cache_destroy(cad);lab_editor_destroy(e);
 printf("PASS nonlinear fault injection: %u allocations, cancellation, failed-step isolation, history reader and 128 mutations\n",failures);
}
