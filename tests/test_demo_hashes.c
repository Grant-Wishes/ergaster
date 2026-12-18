/* Phase 25A, 0.4: the hashes stored with the saved task runs of the demo project (examples/nonlinear-arc-length-demo.lab), recomputed. A run stores two numbers, written when it started (task_journal.c):
     base_hash          lab_definition_hash of the model the run started from (the whole-model identity of 24C),
     requirements_hash  lab_requirements_hash of the records of the requirements its frozen task definition names.
   The run does not embed a copy of the model, only the frozen TASK definition (TASK_RUN_DEFINITION) and these two hashes. Commit 4f20f1c re-stamped both runs after LAB 19 added a field to the
   structural study record. This test recomputes both numbers from the project as it stands and from the frozen definition of each run, asks whether the run is stale, and prints the 24D dependency of
   every study and every refinement ladder the run's requirements read (the rule results are judged by since 24D), so the report can show them side by side. */
#include "lab/core.h"
#include "lab/dependency.h"
#include "lab/requirement.h"
#include "lab/task.h"
#include "lab/task_engine.h"
#include "internal.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"demo_hashes:%d %s\n",__LINE__,#x);exit(1);}}while(0)
int main(int argc,char **argv){
 const char *path=argc>1?argv[1]:"examples/nonlinear-arc-length-demo.lab";
 LabEditor *e=lab_editor_create();LabResult r=lab_load(e,path);if(r.code){fprintf(stderr,"%s: %s\n",path,r.message);return 1;}
 const LabProject *p=lab_project(e);const uint64_t model=lab_definition_hash(p);
 printf("%s: lab_definition_hash of the model as it stands %" PRIu64 "; %zu saved runs\n",path,model,lab_task_run_count(e));
 CHECK(lab_task_run_count(e)>=2);
 unsigned mismatches=0;
 for(size_t i=0;i<lab_task_run_count(e);i++){
  const LabTaskRun *run=lab_task_run_at(e,i);const LabTask *t=&run->definition;
  LabRequirement requirements[LAB_TASK_REQUIREMENTS];bool all=true;
  for(unsigned k=0;k<t->requirement_count;k++){const LabRequirement *q=lab_requirement(p,t->requirement[k]);if(q)requirements[k]=*q;else all=false;}
  CHECK(all);
  const uint64_t requirements_hash=lab_requirements_hash(requirements,t->requirement_count);
  char reason[256]="";const bool stale=lab_task_run_stale(e,run,reason,sizeof reason);
  const bool base_ok=run->base_hash==model,requirements_ok=run->requirements_hash==requirements_hash;
  printf("run %" PRIu64 " (%s, %s): base_hash in the manifest %" PRIu64 " %s; requirements_hash in the manifest %" PRIu64 " %s; stale: %s%s%s\n",t->id,lab_task_state_name((LabTaskState)run->state),t->name,
         run->base_hash,base_ok?"= recomputed":"!= RECOMPUTED",run->requirements_hash,requirements_ok?"= recomputed":"!= RECOMPUTED",stale?"YES":"no",stale?" - ":"",stale?reason:"");
  if(!base_ok||!requirements_ok||stale)mismatches++;
  /* the 24D dependency of what the run's requirements read: known, precise, and not the whole-model number */
  LabDependencyContext *context=lab_dependency_context_create(p);CHECK(context);
  for(unsigned k=0;k<t->requirement_count;k++)for(unsigned c=0;c<requirements[k].count;c++){
   LabDependency study=lab_dependency_structural(context,requirements[k].study[c]);
   LabDependency ladder=requirements[k].evidence[c]?lab_dependency_verification(context,requirements[k].evidence[c]):(LabDependency){0};
   printf("    requirement %" PRIu64 " case %u: study %" PRIu64 " dependency %" PRIu64 " (known %d, precise %d)%s",requirements[k].id,c,requirements[k].study[c],study.hash,study.known,study.precise,requirements[k].evidence[c]?"":"\n");
   if(requirements[k].evidence[c])printf("; ladder %" PRIu64 " dependency %" PRIu64 " (known %d, precise %d)\n",requirements[k].evidence[c],ladder.hash,ladder.known,ladder.precise);
   CHECK(study.known&&study.precise&&study.hash!=model);
   if(requirements[k].evidence[c])CHECK(ladder.known&&ladder.precise&&ladder.hash!=model);
  }
  lab_dependency_context_destroy(context);
 }
 lab_editor_destroy(e);
 if(mismatches){printf("FAIL: %u of the saved runs do not match the hashes recomputed from the project\n",mismatches);return 1;}
 printf("PASS every saved run of the demo carries the base and requirements hashes recomputed from the project and is not stale\n");return 0;
}
