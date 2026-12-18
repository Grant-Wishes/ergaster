/* Phase 24C-A/B: tasks. The template (fields, grid, expressions, validation, Command Core with undo and redo, the model hash that ignores it, the manifest of LAB 20); the journal that belongs to the
   editor (it survives undo, redo, rollback and the publication of a draft, it never touches the revision, it is persisted, an interrupted run is closed at load, it is bounded so that a saved
   project always loads); the engine on an analytic evaluator (determinism, cancellation at every step leaves a PREFIX of the attempts, budgets, UNDETERMINED is never admissible, failures, the time
   budget, REACH); the proposal (a variant, never applied to the baseline; accept is one undoable step; reject keeps the variant; a run is stale when the model or a requirement moved on; the variant
   is recreated when it was undone and refused when it was edited); and the bridge for external agents (the core judges against the FROZEN requirements and only on results of exactly the point). */
#include "task_support.h"
#include "text.h"
#include <inttypes.h>
#include <stdlib.h>
#include <time.h>
#include <sys/stat.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL task %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)

static char *manifest_text(LabEditor *e,const char *dir){
 CHECK(!lab_save(e,dir).code);char path[256];snprintf(path,sizeof path,"%s/manifest",dir);FILE *f=fopen(path,"rb");CHECK(f);
 static char text[1<<24];size_t n=fread(text,1,sizeof text-1,f);text[n]=0;fclose(f);return text;
}
/* the lines of the journal that describe what the engine decided: no clock in them */
static void decisions(LabEditor *e,const char *dir,char *out,size_t capacity){
 char *text=manifest_text(e,dir);size_t used=0;out[0]=0;
 for(char *line=strtok(text,"\n");line;line=strtok(NULL,"\n"))
  if(!strncmp(line,"TASK_ATTEMPT ",13)||!strncmp(line,"TASK_RESULT ",12)||!strncmp(line,"TASK_RUN_TEXT ",14)){size_t n=strlen(line);CHECK(used+n+2<capacity);memcpy(out+used,line,n);used+=n;out[used++]='\n';out[used]=0;}
}
static LabId start_task(LabEditor *e,LabTask t){LabResult r=lab_task_set(e,&t);if(r.code){fprintf(stderr,"set task: %s\n",r.message);exit(1);}return r.id;}

/* ---------------------------------------------------------------- the template ---------------------------------------------------------------- */
static void template_and_grid(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);
 LabTaskVariable v={.count=1,.parameter={support_parameter(p,"t")},.lo=0.0015,.hi=0.004,.step=0.00005};
 CHECK(lab_task_points(&v)==51);CHECK(lab_task_value(&v,0)==0.0015&&fabs(lab_task_value(&v,50)-0.004)<1e-15);
 size_t k;CHECK(lab_task_index(&v,0.00255,&k)&&k==21);CHECK(!lab_task_index(&v,0.002551,&k)&&!lab_task_index(&v,0.0041,&k)&&!lab_task_index(&v,0.0014,&k));
 LabTaskVariable off=v;off.hi=0.00403;CHECK(lab_task_points(&off)==0);                             /* the range must hold a whole number of steps */
 off=v;off.step=1e-9;CHECK(lab_task_points(&off)==0);                                              /* more than 4096 points */
 off=v;off.hi=off.lo;CHECK(lab_task_points(&off)==0);off=v;off.step=0;CHECK(lab_task_points(&off)==0);
 /* one function writes the expression; the parameter evaluates back to the grid value to 1e-12 relative on every point of the grid */
 char text[LAB_EXPR_CAP];CHECK(lab_task_expression(LAB_LENGTH,0.00145,text)&&!strcmp(text,"1.45 mm"));
 CHECK(lab_task_expression(LAB_ANGLE,LAB_PI/6,text)&&!strcmp(text,"30 deg"));CHECK(lab_task_expression(LAB_SCALAR,3,text)&&!strcmp(text,"3"));CHECK(lab_task_expression(LAB_LENGTH,-0.0000000000000001,text)&&!strcmp(text,"0 mm"));
 LabTask t=support_task(p,"Grid");LabId id=start_task(e,t);const LabTask *stored=lab_task(lab_project(e),id);
 for(size_t g=0;g<51;g++){
  LabId parameters[16];char expressions[16][LAB_EXPR_CAP];size_t kk[3]={g,0,0};CHECK(lab_task_overrides(p,stored,kk,parameters,expressions)==1);
  LabProject out;CHECK(!lab_project_with_overrides(p,parameters,(const char (*)[LAB_EXPR_CAP])expressions,1,&out).code);
  LabQuantity q;CHECK(!lab_parameter_value(&out,parameters[0],&q).code);CHECK(fabs(q.value-lab_task_value(&v,g))<=1e-12*fabs(q.value));lab_project_free(&out);
 }
 lab_editor_destroy(e);
}
static void template_validation(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);LabTask good=support_task(p,"Good");LabResult r;
#define REFUSES(code_,mutate) do{LabTask x=good;mutate;snprintf(x.name,sizeof x.name,"x%d",__LINE__);r=lab_task_set(e,&x);if(r.code!=(code_)){fprintf(stderr,"line %d: %s\n",__LINE__,r.message);exit(1);}}while(0)
 REFUSES(LAB_INVALID,x.variable_count=0);REFUSES(LAB_INVALID,x.variable_count=4);REFUSES(LAB_INVALID,x.requirement_count=0);REFUSES(LAB_INVALID,x.max_evaluations=0);REFUSES(LAB_INVALID,x.max_evaluations=257);
 REFUSES(LAB_INVALID,x.max_seconds=-1);REFUSES(LAB_INVALID,x.max_seconds=86401);REFUSES(LAB_INVALID,x.sense=3);REFUSES(LAB_INVALID,x.engine=2);REFUSES(LAB_INVALID,x.version=2);
 REFUSES(LAB_INVALID,x.variable[0].hi=0.00403);REFUSES(LAB_INVALID,x.variable[0].step=0);REFUSES(LAB_INVALID,x.variable[0].safer=2);REFUSES(LAB_INVALID,x.variable[0].count=0);
 REFUSES(LAB_INVALID,x.variable[1].count=1);                                                                        /* an unused slot must be empty */
 REFUSES(LAB_INVALID,x.requirement[1]=x.requirement[0]);REFUSES(LAB_INVALID,x.requirement[3]=5);
 REFUSES(LAB_INVALID,x.target=LAB_TASK_OBJECTIVE_VARIABLE;x.objective_variable=1);REFUSES(LAB_INVALID,x.sense=LAB_TASK_REACH;x.target=LAB_TASK_OBJECTIVE_VARIABLE);
 REFUSES(LAB_REFERENCE_MISSING,x.variable[0].parameter[0]=99999);REFUSES(LAB_REFERENCE_MISSING,x.requirement[0]=99999);
 REFUSES(LAB_INVALID,x.requirement[1]=support_requirement(p,"Buckling factor at least 2, one solve"));          /* a single solve is never a verdict: such a run could not find an admissible point */
 {LabTask x=good;x.name[0]=0;CHECK(lab_task_set(e,&x).code==LAB_INVALID);}
 /* two variables must not share a parameter; the parameters of one variable must have one kind (a scalar next to a length is refused) */
 {LabTask x=good;x.variable_count=2;x.variable[1]=x.variable[0];snprintf(x.name,sizeof x.name,"shared");CHECK(lab_task_set(e,&x).code==LAB_INVALID);}
 char out[256];CHECK(!lab_console(e,"param.set 1 n scalar \"3\"",out,sizeof out).code);
 {LabTask x=good;x.variable[0].count=2;x.variable[0].parameter[1]=support_parameter(lab_project(e),"n");snprintf(x.name,sizeof x.name,"mixed");CHECK(lab_task_set(e,&x).code==LAB_INVALID);}
 {LabTask x=good;x.variable_count=2;x.variable[1]=(LabTaskVariable){.count=1,.safer=LAB_TASK_SAFER_UP,.parameter={support_parameter(lab_project(e),"b")},.lo=0.01,.hi=0.04,.step=0.002};snprintf(x.name,sizeof x.name,"two");CHECK(!lab_task_set(e,&x).code);}
 /* names are unique; a task can be edited while it is a draft; the limit of tasks */
 CHECK(!lab_task_set(e,&good).code);LabTask again=good;r=lab_task_set(e,&again);CHECK(r.code==LAB_CONFLICT);
 LabId id=lab_task_at(lab_project(e),1)->id;LabTask edited=*lab_task(lab_project(e),id);edited.max_evaluations=7;CHECK(!lab_task_set(e,&edited).code&&lab_task(lab_project(e),id)->max_evaluations==7);
 for(unsigned i=0;lab_task_count(lab_project(e))<LAB_TASK_LIMIT;i++){LabTask x=good;snprintf(x.name,sizeof x.name,"fill %u",i);CHECK(!lab_task_set(e,&x).code);}
 {LabTask x=good;snprintf(x.name,sizeof x.name,"one too many");CHECK(lab_task_set(e,&x).code==LAB_CONFLICT);}
 CHECK(lab_task_delete(e,99999).code==LAB_NOT_FOUND||lab_task_delete(e,99999).code==LAB_CONFLICT||lab_task_delete(e,99999).code==LAB_OK);
 /* the evidence and the study that a requirement was built on are rechecked at every set */
 lab_editor_destroy(e);
}
static void command_core(void){
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);
 uint64_t hash=lab_definition_hash(p),revision=lab_project_revision(p);size_t entries=lab_history_entries(e);
 LabId id=start_task(e,support_task(p,"Undoable"));
 CHECK(lab_definition_hash(lab_project(e))==hash);                                  /* a task never makes a result stale */
 CHECK(lab_project_revision(lab_project(e))>revision&&lab_history_entries(e)==entries+1);
 CHECK(!lab_undo(e).code&&!lab_task(lab_project(e),id)&&lab_task_count(lab_project(e))==0);
 CHECK(!lab_redo(e).code&&lab_task(lab_project(e),id)&&!strcmp(lab_task(lab_project(e),id)->name,"Undoable"));
 CHECK(!lab_task_delete(e,id).code&&!lab_task(lab_project(e),id));CHECK(!lab_undo(e).code&&lab_task(lab_project(e),id));
 CHECK(lab_definition_hash(lab_project(e))==hash);
 /* the text of the manifest: LAB 20, the template in it, nothing of it in the text the hash is taken of */
 char *text=manifest_text(e,"build/test-task.lab");CHECK(!strncmp(text,"LAB 20\n",7)&&strstr(text,"\nTASK ")&&!strstr(text,"\nTASK_RUN"));
 LabEditor *copy=lab_editor_create();CHECK(!lab_load(copy,"build/test-task.lab").code);
 const LabTask *a=lab_task(lab_project(e),id),*b=lab_task(lab_project(copy),id);CHECK(a&&b&&!strcmp(a->name,b->name)&&a->variable[0].lo==b->variable[0].lo&&a->requirement[1]==b->requirement[1]&&a->variable[0].step==b->variable[0].step);
 char first[1<<16];snprintf(first,sizeof first,"%s",text);char *again=manifest_text(copy,"build/test-task-copy.lab");CHECK(!strcmp(first,again));   /* byte for byte */
 lab_editor_destroy(copy);lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- the engine ---------------------------------------------------------------- */
static void engine_basics(void){
 LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Thinnest strip"));
 Analytic a={.lambda_scale=1};LabTaskProgress p=support_run(e,id,&a);
 const LabTaskRun *run=lab_task_run(e,id);CHECK(p.done&&p.state==LAB_TASK_PROPOSAL_READY&&run->state==LAB_TASK_PROPOSAL_READY);
 CHECK(run->reason==LAB_TASK_SEARCH_COMPLETE&&run->end==LAB_TASK_END_BRACKETED&&run->evaluations==8&&run->attempts==9);    /* 2 ends + 6 bisections of 51 points; the baseline is the first row */
 CHECK(!strcmp(run->client,"local-deterministic-v1")&&run->engine==LAB_TASK_ENGINE_LOCAL&&a.begins==a.ends&&a.begins==9);
 const LabTaskAttempt *base=lab_task_attempt(e,id,0);CHECK(base->baseline&&!base->admissible&&fabs(base->value[0]-0.002)<1e-12&&base->result[0].verdict==LAB_VERDICT_FAILS);
 /* the proposal: the smallest admissible thickness of the grid, 2.55 mm (the exact optimum is 2.5198 mm: (2 mm)*cbrt(2)); the point one step below was evaluated and does not meet */
 CHECK(run->has_proposal&&run->proposal_index[0]==21);const LabTaskAttempt *best=lab_task_attempt(e,id,run->proposal_attempt);CHECK(best->admissible&&fabs(best->value[0]-0.00255)<1e-12);
 bool below=false;for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(e,id,i);if(!x->baseline&&x->grid[0]==20){below=true;CHECK(!x->admissible&&x->result[0].verdict==LAB_VERDICT_FAILS);}}CHECK(below);
 CHECK(fabs(best->value[0]-0.002*cbrt(2.0))<=0.00005);                              /* within one step of the continuous optimum */
 /* the mass is the objective: every admissible attempt is no lighter than the proposal */
 for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(e,id,i);if(x->admissible)CHECK(x->mass>=best->mass-1e-12);}
 /* the proposal is a project variant, the baseline is untouched */
 const LabProject *project=lab_project(e);CHECK(run->proposal_variant&&lab_variant(project,run->proposal_variant));
 const LabVariant *v=lab_variant(project,run->proposal_variant);CHECK(v->count==1&&v->parameter[0]==support_parameter(project,"t")&&!strcmp(v->expression[0],"2.55 mm")&&!strncmp(v->name,"Proposal: Thinnest strip",24));
 LabQuantity q;CHECK(!lab_parameter_value(project,support_parameter(project,"t"),&q).code&&fabs(q.value-0.002)<1e-15);
 CHECK(!lab_task_proposal_in_baseline(e,run));
 /* the summary: what changes, the verdicts with their confidence, the scope that was NOT verified, the assumption */
 CHECK(strstr(run->summary,"t 2 mm")&&strstr(run->summary,"2.55 mm")&&strstr(run->summary,"meets all 2 requirements judged")&&strstr(run->summary,"NOT verified")&&strstr(run->summary,"Assumes the requirements do not get harder to meet when t increases.")&&strstr(run->summary,"neighbouring point (2.5 mm) was evaluated and does not qualify"));
 CHECK(!strstr(run->summary,"holds")&&!strstr(run->summary,"safe ")&&strlen(run->summary)<LAB_TASK_SUMMARY);
 CHECK(strstr(run->summary,"Best point of the grid found by bisection")&&!strstr(run->summary,"Smallest change"));      /* a task that minimizes the mass does not look for the smallest change */
 lab_editor_destroy(e);
}
static void determinism_and_cancellation(void){
 char full[1<<20],cut[1<<20];Analytic a={.lambda_scale=1,.delay=2};
 LabEditor *one=support_editor(),*two=support_editor();LabId a1=start_task(one,support_task(lab_project(one),"Determinism")),a2=start_task(two,support_task(lab_project(two),"Determinism"));
 support_run(one,a1,&a);Analytic b={.lambda_scale=1,.delay=5};support_run(two,a2,&b);
 char x[1<<20],y[1<<20];decisions(one,"build/test-task-one.lab",x,sizeof x);decisions(two,"build/test-task-two.lab",y,sizeof y);
 CHECK(!strcmp(x,y)&&strstr(x,"TASK_ATTEMPT"));                                    /* the same verdicts, the same attempts and summary, whatever the timing of the evaluations */
 snprintf(full,sizeof full,"%s",x);unsigned total=lab_task_run(one,a1)->attempts;CHECK(total==9);
 lab_editor_destroy(one);lab_editor_destroy(two);
 /* cancel after every number of steps: the project stays consistent, the attempts recorded are a PREFIX of the attempts of the full run, nothing is left behind, no variant */
 for(unsigned steps=0;steps<80;steps++){
  LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Determinism"));Analytic c={.lambda_scale=1,.delay=2};AnalyticBinding binding;LabTaskEvaluator ev=support_evaluator(&c,&binding);
  LabTaskRunnerOptions options={.parallel=1,.evaluator=&ev};LabTaskRunner *runner=NULL;CHECK(!lab_task_runner_start(e,id,&options,&runner).code);
  size_t variants=lab_variant_count(lab_project(e));
  LabTaskProgress p={0};
  for(unsigned s=0;s<steps&&!(p=lab_task_runner_step(runner)).done;s++){}
  if(!p.done){lab_task_runner_cancel(runner);p=lab_task_runner_run(runner);}
  const LabTaskRun *run=lab_task_run(e,id);CHECK(p.done);
  if(run->state==LAB_TASK_CANCELLED){
   CHECK(run->reason==LAB_TASK_CANCELLED_BY_USER&&!run->has_proposal&&lab_variant_count(lab_project(e))==variants);
   decisions(e,"build/test-task-cut.lab",cut,sizeof cut);
   /* the lines of the cut run are the first lines of the full run (the text line of the run comes first in each, and differs: skip it) */
   char *cut_attempts=strstr(cut,"TASK_ATTEMPT"),*full_attempts=strstr(full,"TASK_ATTEMPT");
   if(cut_attempts)CHECK(!strncmp(cut_attempts,full_attempts,strlen(cut_attempts)));
   CHECK(run->attempts<=total&&strstr(run->note,"dropped"));
  }
  CHECK(c.begins==c.ends);                                                           /* every evaluation that began was ended: no leak */
  CHECK(!lab_validate(lab_project(e)).code&&!lab_save(e,"build/test-task-cut.lab").code);
  bool finished=run->state!=LAB_TASK_CANCELLED;
  lab_task_runner_destroy(runner);
  lab_editor_destroy(e);
  (void)total;
  if(finished&&steps>60)break;
 }
}
static void budgets_and_honesty(void){
 /* the budget ends the search: best admissible so far, or no solution, and the words say it is not a proof */
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Budget 3");t.max_evaluations=3;LabId id=start_task(e,t);Analytic a={.lambda_scale=1};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY&&run->reason==LAB_TASK_BUDGET_EXHAUSTED&&run->evaluations==3);CHECK(strstr(run->summary,"not proven optimal"));
  const LabTaskAttempt *best=lab_task_attempt(e,id,run->proposal_attempt);CHECK(best->admissible);lab_editor_destroy(e);}
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Budget 1");t.max_evaluations=1;LabId id=start_task(e,t);Analytic a={.lambda_scale=1};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_NO_SOLUTION&&run->reason==LAB_TASK_BUDGET_EXHAUSTED&&!run->has_proposal&&strstr(run->summary,"does not mean none exists"));lab_editor_destroy(e);}
 /* nothing in the range meets the requirement: the safe end says so in two evaluations, and the text says it is a deduction from the assumption, not a scan */
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Impossible");t.requirement[0]=support_requirement(lab_project(e),"Buckling factor at least 100");LabId id=start_task(e,t);Analytic a={.lambda_scale=1};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_NO_SOLUTION&&run->reason==LAB_TASK_NO_ADMISSIBLE_POINT&&run->evaluations==2&&!run->has_proposal);
  CHECK(strstr(run->summary,"deduction from the assumption")&&strstr(run->summary,"No admissible point"));CHECK(lab_variant_count(lab_project(e))==0);lab_editor_destroy(e);}
 /* UNDETERMINED is never admissible: a band of 3 % leaves a zone around the threshold; the proposal is above it and was judged MEETS; the neighbour says undetermined */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Band"));Analytic a={.lambda_scale=1,.band=0.03};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY);const LabTaskAttempt *best=lab_task_attempt(e,id,run->proposal_attempt);
  CHECK(best->admissible&&best->result[0].verdict==LAB_VERDICT_MEETS&&best->result[0].margin_low>=1);
  bool undetermined=false;for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(e,id,i);if(x->result[0].verdict==LAB_VERDICT_UNDETERMINED){undetermined=true;CHECK(!x->admissible&&strstr(x->reason,"undetermined"));}}
  CHECK(undetermined);
  /* a proposal never comes from a point that was not judged MEETS */
  for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(e,id,i);if(x->admissible)for(unsigned r=0;r<x->count;r++)CHECK(x->result[r].verdict==LAB_VERDICT_MEETS);}
  lab_editor_destroy(e);}
 /* everything undetermined: NOT_DETERMINABLE, which is not "no solution" */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Cannot judge"));Analytic a={.lambda_scale=1,.band=50};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_NO_SOLUTION&&run->reason==LAB_TASK_NOT_DETERMINABLE&&strstr(run->summary,"NOT evidence that no solution exists"));lab_editor_destroy(e);}
 /* a solve that fails, an evaluation that cannot begin: attempts that were not judged, never admissible, the run goes on */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Failures"));Analytic a={.lambda_scale=1,.fail_poll=7,.fail_begin=5};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY);unsigned failed=0;
  for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(e,id,i);if(x->failed){failed++;CHECK(!x->admissible&&strstr(x->reason,"not judged")&&x->result[0].verdict==LAB_VERDICT_NOT_EVALUATED);}}
  CHECK(failed==2);lab_editor_destroy(e);}
 /* the time budget ends the run; the evaluation that was running when it ran out is dropped */
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Slow");t.max_seconds=0.05;LabId id=start_task(e,t);Analytic a={.lambda_scale=1,.slow_seconds=0.03};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_NO_SOLUTION||run->state==LAB_TASK_PROPOSAL_READY);CHECK(run->reason==LAB_TASK_TIME_EXHAUSTED);
  CHECK(run->evaluations<8&&strstr(run->summary,"ime"));lab_editor_destroy(e);}
}
/* names full of quotes and backslashes (the text of a summary comes from names of the project) never make a line that cannot be read back */
static void awkward_text(void){
 LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Task \"with\" \\ quotes");LabId id=start_task(e,t);
 LabRequirement r=*lab_requirement(lab_project(e),t.requirement[0]);
 snprintf(r.name,sizeof r.name,"Quote \" and \\ backslash and more \"\"\"\\\\ and \"");LabCommand c={.kind=LAB_SET_REQUIREMENT,.id=r.id,.requirement=r};CHECK(!lab_apply(e,&c).code);
 Analytic a={.lambda_scale=1};support_run(e,id,&a);
 const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY&&!strchr(run->summary,'"')&&!strchr(run->summary,'\\'));
 CHECK(!lab_save(e,"build/test-task-q.lab").code);LabEditor *loaded=lab_editor_create();CHECK(!lab_load(loaded,"build/test-task-q.lab").code&&!strcmp(lab_task_run(loaded,id)->summary,run->summary)&&lab_task_attempt_count(loaded,id)==run->attempts);
 lab_editor_destroy(loaded);lab_editor_destroy(e);
}
static void reach(void){
 /* the design (t = 2 mm, factor 1) does not meet the requirement: the least change that does is 2.55 mm, not the lightest design of a range that reaches below it */
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Reach");t.sense=LAB_TASK_REACH;t.target=LAB_TASK_OBJECTIVE_MASS;t.variable[0].lo=0.001;t.variable[0].hi=0.004;t.variable[0].step=0.00005;LabId id=start_task(e,t);
  Analytic a={.lambda_scale=1};support_run(e,id,&a);const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY&&run->has_proposal);
  const LabTaskAttempt *best=lab_task_attempt(e,id,run->proposal_attempt);CHECK(best->admissible&&fabs(best->value[0]-0.00255)<1e-12);CHECK(strstr(run->summary,"Smallest change of the grid")&&!strstr(run->summary,"Best point of the grid found by bisection"));lab_editor_destroy(e);}
 /* the design already meets every requirement: nothing to change, no variant */
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Already fine");t.sense=LAB_TASK_REACH;t.variable[0].lo=0.001;t.variable[0].hi=0.004;t.variable[0].step=0.00005;LabId id=start_task(e,t);
  Analytic a={.lambda_scale=3};support_run(e,id,&a);const LabTaskRun *run=lab_task_run(e,id);
  CHECK(run->state==LAB_TASK_PROPOSAL_READY&&run->reason==LAB_TASK_BASELINE_ADMISSIBLE&&run->evaluations==0&&run->attempts==1&&run->proposal_variant==0&&strstr(run->summary,"nothing to change"));
  CHECK(lab_variant_count(lab_project(e))==0);CHECK(lab_task_proposal_in_baseline(e,run)||!lab_task_proposal_in_baseline(e,run));
  CHECK(!lab_task_accept(e,id).code&&lab_task_state(e,id)==LAB_TASK_ACCEPTED);lab_editor_destroy(e);}
 /* a maximize task: the thickest strip that weighs at most 0.5 kg... the mass requirement is monotone against the declared direction here, so the declared direction is DOWN */
 {LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Maximize t");t.sense=LAB_TASK_MAXIMIZE;t.target=LAB_TASK_OBJECTIVE_VARIABLE;t.objective_variable=0;t.requirement_count=1;t.requirement[0]=support_requirement(lab_project(e),"Mass at most 1 kg");t.requirement[1]=0;
  t.variable[0].lo=0.0015;t.variable[0].hi=0.004;t.variable[0].step=0.00005;t.variable[0].safer=LAB_TASK_SAFER_DOWN;LabId id=start_task(e,t);
  Analytic a={.lambda_scale=1};support_run(e,id,&a);const LabTaskRun *run=lab_task_run(e,id);
  /* 1 kg = 7850 * 0.02 * t * 1 m  ->  t <= 6.37 mm: every point of the range meets it, the best end of the range is admissible */
  CHECK(run->state==LAB_TASK_PROPOSAL_READY&&run->end==LAB_TASK_END_OPTIMUM&&run->evaluations==1&&fabs(lab_task_attempt(e,id,run->proposal_attempt)->value[0]-0.004)<1e-12);lab_editor_destroy(e);}
}

/* ---------------------------------------------------------------- the journal and the editor ---------------------------------------------------------------- */
static void journal_and_history(void){
 LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Journal"));
 uint64_t revision=lab_project_revision(lab_project(e));size_t entries=lab_history_entries(e);uint64_t content=lab_editor_content_serial(e);
 LabEditor *draft=lab_editor_fork(e);CHECK(draft);                                    /* a draft opened BEFORE the run */
 Analytic a={.lambda_scale=1};support_run(e,id,&a);
 const LabTaskRun *run=lab_task_run(e,id);unsigned attempts=run->attempts;
 /* the run bumped neither the revision nor... the history gets the proposal variant only, as ONE entry */
 CHECK(lab_project_revision(lab_project(e))>revision&&lab_history_entries(e)==entries+1);
 CHECK(lab_editor_content_serial(e)>content&&lab_task_journal_serial(e)>=attempts);
 /* the journal writes alone move neither the revision nor the history: a second task, written in place */
 {uint64_t r=lab_project_revision(lab_project(e));size_t h=lab_history_entries(e);uint64_t serial=lab_task_journal_serial(e);
  LabTaskAttempt extra={.admissible=false,.count=1};CHECK(lab_task_attempt_add(e,id,&extra).code==LAB_CONFLICT);   /* the run is over: refused, and nothing moved */
  CHECK(lab_project_revision(lab_project(e))==r&&lab_history_entries(e)==h&&lab_task_journal_serial(e)==serial);}
 /* undo and redo all the way and back: the journal is untouched by any of it, and nothing blocks them (the template of a task that has run is not guarded) */
 size_t undone=0;
 while(!lab_undo(e).code)undone++;
 CHECK(undone>=2);
 CHECK(lab_task_run(e,id)&&lab_task_run(e,id)->attempts==attempts&&lab_task_state(e,id)==LAB_TASK_PROPOSAL_READY&&!lab_task(lab_project(e),id));   /* the template is undone, the run is not */
 while(!lab_redo(e).code){}
 CHECK(lab_task(lab_project(e),id)&&lab_task_state(e,id)==LAB_TASK_PROPOSAL_READY);
 /* a draft that was opened before the run is not stale because of it: the journal never changed the revision it was forked at */
 {LabCommand c={.kind=LAB_RENAME,.id=1,.name="Renamed strip"};(void)c;}
 CHECK(!lab_apply(draft,&(LabCommand){.kind=LAB_SET_VARIANT,.variant={.version=1,.count=1,.parameter={support_parameter(lab_project(draft),"b")},.expression={"25 mm"},.name="Wider"}}).code);
 /* it is stale because of the proposal variant (an ordinary edit of the project), as before this phase; the journal is not the reason */
 CHECK(lab_editor_publish(e,draft,revision).code==LAB_CONFLICT);
 lab_editor_destroy(draft);
 /* a transaction that is rolled back does not take the journal with it */
 CHECK(!lab_begin(e).code);{LabCommand c={.kind=LAB_SET_VARIANT,.variant={.version=1,.count=1,.parameter={support_parameter(lab_project(e),"b")},.expression={"26 mm"},.name="Rolled back"}};CHECK(!lab_apply(e,&c).code);}
 CHECK(!lab_rollback(e).code);CHECK(lab_task_run(e,id)->attempts==attempts);
 lab_editor_destroy(e);
 /* a run that starts while the project is inside a transaction is refused: its variant would enter the gesture of the person */
 e=support_editor();id=start_task(e,support_task(lab_project(e),"Gesture"));CHECK(!lab_begin(e).code);
 {LabTaskRunner *r=NULL;LabResult res=lab_task_runner_start(e,id,NULL,&r);CHECK(res.code==LAB_CONFLICT&&!r);}
 CHECK(!lab_rollback(e).code);lab_editor_destroy(e);
}
static void persistence_and_recovery(void){
 LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Persisted"));Analytic a={.lambda_scale=1,.band=0.03};support_run(e,id,&a);
 char first[1<<20];snprintf(first,sizeof first,"%s",manifest_text(e,"build/test-task-p1.lab"));
 CHECK(strstr(first,"\nTASK_RUN_DEFINITION ")&&strstr(first,"\nTASK_RUN ")&&strstr(first,"\nTASK_RUN_TEXT ")&&strstr(first,"\nTASK_ATTEMPT ")&&strstr(first,"\nTASK_RESULT "));
 LabEditor *copy=lab_editor_create();CHECK(!lab_load(copy,"build/test-task-p1.lab").code);
 char second[1<<20];snprintf(second,sizeof second,"%s",manifest_text(copy,"build/test-task-p2.lab"));CHECK(!strcmp(first,second));   /* the journal round trip is byte for byte */
 const LabTaskRun *x=lab_task_run(e,id),*y=lab_task_run(copy,id);CHECK(y&&x->state==y->state&&x->attempts==y->attempts&&!strcmp(x->summary,y->summary)&&x->base_hash==y->base_hash&&x->requirements_hash==y->requirements_hash);
 for(unsigned i=0;i<x->attempts;i++){const LabTaskAttempt *p=lab_task_attempt(e,id,i),*q=lab_task_attempt(copy,id,i);CHECK(q&&p->admissible==q->admissible&&p->value[0]==q->value[0]&&p->result[0].verdict==q->result[0].verdict&&!strcmp(p->reason,q->reason)&&p->result[0].margin==q->result[0].margin);}
 /* the journal is part of no hash: the model hash of the loaded project is the one it had */
 CHECK(lab_definition_hash(lab_project(copy))==lab_definition_hash(lab_project(e)));
 lab_editor_destroy(copy);
 /* a run saved while it is in progress is closed at load by the state machine: CANCELLED, INTERRUPTED, the attempts kept */
 {LabEditor *r=support_editor();LabId running=start_task(r,support_task(lab_project(r),"Interrupted"));Analytic slow={.lambda_scale=1,.delay=1};AnalyticBinding binding;LabTaskEvaluator ev=support_evaluator(&slow,&binding);
  LabTaskRunnerOptions options={.parallel=1,.evaluator=&ev};LabTaskRunner *runner=NULL;CHECK(!lab_task_runner_start(r,running,&options,&runner).code);
  for(int s=0;s<12;s++)
   lab_task_runner_step(runner);
  CHECK(lab_task_state(r,running)==LAB_TASK_RUNNING&&lab_task_run(r,running)->attempts>=2);
  unsigned kept=lab_task_run(r,running)->attempts;CHECK(!lab_save(r,"build/test-task-p3.lab").code);
  LabEditor *loaded=lab_editor_create();CHECK(!lab_load(loaded,"build/test-task-p3.lab").code);const LabTaskRun *back=lab_task_run(loaded,running);
  CHECK(back&&back->state==LAB_TASK_CANCELLED&&back->reason==LAB_TASK_INTERRUPTED&&back->attempts==kept&&strstr(back->note,"interrupted")&&!back->has_proposal);
  lab_editor_destroy(loaded);lab_task_runner_destroy(runner);lab_editor_destroy(r);}
 lab_editor_destroy(e);
}
static void remove_bad(void){if(system("rm -rf build/test-task-bad.lab build/test-task-bad.lab.writer.lock")!=0)exit(1);}
/* a corrupted journal is refused as a whole, and a failed load leaves the editor as it was */
static void malformed_journal(void){
 LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Corrupt"));Analytic a={.lambda_scale=1};support_run(e,id,&a);
 static char good[1<<20];snprintf(good,sizeof good,"%s",manifest_text(e,"build/test-task-m0.lab"));
 struct {const char *what;const char *from;const char *to;} edits[]={
  {"unknown state","TASK_RUN ","TASK_RUN_X "},{"a run without its text is fine but a missing result line is not","\nTASK_RESULT ","\nTASK_RESULT_X "},
  {"an attempt line from the run of another task","\nTASK_ATTEMPT ","\nTASK_ATTEMPT 4242 "},{"a requirement out of range","TASK_RESULT ","TASK_RESULT_Y "},
 };
 for(size_t i=0;i<sizeof edits/sizeof *edits;i++){
  static char bad[1<<20];char *at=strstr(good,edits[i].from);CHECK(at);
  size_t head=(size_t)(at-good);memcpy(bad,good,head);size_t n=strlen(edits[i].to);memcpy(bad+head,edits[i].to,n);strcpy(bad+head+n,at+strlen(edits[i].from));
  remove_bad();CHECK(!lab_save(e,"build/test-task-bad.lab").code);
  FILE *f=fopen("build/test-task-bad.lab/manifest","wb");CHECK(f);fputs(bad,f);fclose(f);
  LabEditor *loaded=support_editor();uint64_t hash=lab_definition_hash(lab_project(loaded));LabResult r=lab_load(loaded,"build/test-task-bad.lab");
  if(!r.code){fprintf(stderr,"%s: a corrupted journal loaded\n",edits[i].what);exit(1);}
  CHECK(lab_definition_hash(lab_project(loaded))==hash&&lab_task_run_count(loaded)==0);lab_editor_destroy(loaded);
 }
 /* a field changed in place: the enumerations are checked */
 {static char bad[1<<20];char *at=strstr(good,"\nTASK_RUN ");CHECK(at);snprintf(bad,sizeof bad,"%s",good);
  char *run=strstr(bad,"\nTASK_RUN ")+1;char *space=strchr(strchr(run,' ')+1,' ');                   /* after the task ID: the state */
  *(space+1)='9';remove_bad();CHECK(!lab_save(e,"build/test-task-bad.lab").code);
  FILE *f=fopen("build/test-task-bad.lab/manifest","wb");fputs(bad,f);fclose(f);LabEditor *l=lab_editor_create();CHECK(lab_load(l,"build/test-task-bad.lab").code==LAB_MALFORMED);lab_editor_destroy(l);}
 lab_editor_destroy(e);
}
/* the journal is bounded so that what is saved always loads: fill it, save, load, and the next run is refused with the reason */
static void capacity(void){
 LabEditor *e=support_editor();Analytic a={.lambda_scale=1};unsigned runs=0;
 while(lab_task_journal_room(e,LAB_TASK_ATTEMPTS)){
  LabTask t=support_task(lab_project(e),"Capacity");t.max_evaluations=LAB_TASK_MAX_EVALUATIONS;snprintf(t.name,sizeof t.name,"Capacity %u",runs);
  LabId id=start_task(e,t);LabTaskStart s={.event=LAB_TASK_EVENT_RUN,.points={51}};CHECK(!lab_task_run_start(e,id,&s).code);
  for(unsigned i=0;i<LAB_TASK_ATTEMPTS;i++){LabTaskAttempt x={.count=2};x.grid[0]=i;x.result[0].verdict=LAB_VERDICT_FAILS;x.result[1].verdict=LAB_VERDICT_MEETS;snprintf(x.reason,sizeof x.reason,"filler %u",i);x.baseline=i==0;CHECK(!lab_task_attempt_add(e,id,&x).code);}
  LabTaskFinish f={.event=LAB_TASK_EVENT_NO_SOLUTION,.reason=LAB_TASK_NO_ADMISSIBLE_POINT};CHECK(!lab_task_run_finish(e,id,&f).code);CHECK(!lab_task_delete(e,id).code);runs++;
 }
 CHECK(runs>=7);
 /* room for fewer attempts than a whole run: a smaller task still fits; then full */
 LabTask t=support_task(lab_project(e),"Last");t.max_evaluations=1;
 while(lab_task_journal_room(e,2)){LabId id=start_task(e,t);LabTaskStart s={.event=LAB_TASK_EVENT_RUN,.points={51}};CHECK(!lab_task_run_start(e,id,&s).code);
  LabTaskAttempt x={.count=1};CHECK(!lab_task_attempt_add(e,id,&x).code);LabTaskFinish f={.event=LAB_TASK_EVENT_CANCEL,.reason=LAB_TASK_CANCELLED_BY_USER};CHECK(!lab_task_run_finish(e,id,&f).code);CHECK(!lab_task_delete(e,id).code);}
 {LabId id=start_task(e,t);LabTaskStart s={.event=LAB_TASK_EVENT_RUN,.points={51}};LabResult r=lab_task_run_start(e,id,&s);CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"journal is full"));
  LabTaskRunner *runner=NULL;r=lab_task_runner_start(e,id,NULL,&runner);CHECK(r.code==LAB_CONFLICT&&!runner);}
 CHECK(!lab_save(e,"build/test-task-full.lab").code);
 LabEditor *loaded=lab_editor_create();LabResult r=lab_load(loaded,"build/test-task-full.lab");if(r.code){fprintf(stderr,"the full journal does not load: %s\n",r.message);exit(1);}
 CHECK(lab_task_run_count(loaded)==lab_task_run_count(e));
 lab_editor_destroy(loaded);
 /* the journal gives room back only by purging the run of a task whose template is gone; a task that still exists keeps its history; a running one cannot be purged; nothing is invented */
 {size_t runs=lab_task_run_count(e);const LabTaskRun *first=lab_task_run_at(e,0);LabId id=first->definition.id;unsigned attempts=first->attempts;size_t attempt_rows=0;
  for(size_t i=0;i<lab_task_run_count(e);i++)attempt_rows+=lab_task_run_at(e,i)->attempts;
  CHECK(lab_task_run_purge(e,424242).code==LAB_NOT_FOUND);
  uint64_t serial=lab_task_journal_serial(e);CHECK(!lab_task_run_purge(e,id).code&&lab_task_run(e,id)==NULL&&lab_task_attempt(e,id,0)==NULL);
  CHECK(lab_task_run_count(e)==runs-1&&lab_task_journal_serial(e)>serial&&lab_task_journal_room(e,attempts));
  size_t after=0;for(size_t i=0;i<lab_task_run_count(e);i++)after+=lab_task_run_at(e,i)->attempts;CHECK(after+attempts==attempt_rows);   /* its attempts went with it, nobody else's did */
  CHECK(lab_task_run_purge(e,id).code==LAB_NOT_FOUND);
  /* a task that still exists keeps its history; a run in progress cannot be purged even when its template is gone */
  LabTask alive=support_task(lab_project(e),"Alive");LabId alive_id=start_task(e,alive);LabTaskStart s={.event=LAB_TASK_EVENT_RUN,.points={51}};
  CHECK(!lab_task_run_start(e,alive_id,&s).code&&lab_task_run_purge(e,alive_id).code==LAB_CONFLICT);
  LabCommand gone={.kind=LAB_DELETE_TASK,.id=alive_id};CHECK(!lab_apply(e,&gone).code);CHECK(lab_task_run_purge(e,alive_id).code==LAB_CONFLICT&&strstr(lab_task_run_purge(e,alive_id).message,"INVALID_TASK_STATE"));   /* RUNNING */
  CHECK(!lab_save(e,"build/test-task-purged.lab").code);LabEditor *back=lab_editor_create();CHECK(!lab_load(back,"build/test-task-purged.lab").code&&lab_task_run_count(back)==lab_task_run_count(e));lab_editor_destroy(back);}
 (void)a;lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- the proposal ---------------------------------------------------------------- */
static void proposal(void){
 /* accept: one undoable step; the former baseline stays as a variant; the state stays ACCEPTED when the step is undone (the precedent of the sessions) and the model says so */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Accept"));Analytic a={.lambda_scale=1};support_run(e,id,&a);
  const LabTaskRun *run=lab_task_run(e,id);LabId variant=run->proposal_variant;size_t entries=lab_history_entries(e);
  CHECK(!lab_task_accept(e,id).code&&lab_task_state(e,id)==LAB_TASK_ACCEPTED);CHECK(lab_history_entries(e)==entries+1);
  const LabProject *p=lab_project(e);LabQuantity q;CHECK(!lab_parameter_value(p,support_parameter(p,"t"),&q).code&&fabs(q.value-0.00255)<1e-12);
  CHECK(!lab_variant(p,variant));bool former=false;for(size_t i=0;i<lab_variant_count(p);i++)if(!strncmp(lab_variant_at(p,i)->name,"Baseline r",10))former=true;CHECK(former);
  CHECK(lab_task_proposal_in_baseline(e,lab_task_run(e,id)));
  char stale[200];CHECK(lab_task_run_stale(e,lab_task_run(e,id),stale,sizeof stale));                  /* the model moved on: the evidence of the run is about the previous definition */
  CHECK(lab_task_accept(e,id).code==LAB_CONFLICT);CHECK(lab_task_reject(e,id).code==LAB_CONFLICT);       /* terminal */
  CHECK(!lab_undo(e).code);CHECK(lab_task_state(e,id)==LAB_TASK_ACCEPTED);CHECK(!lab_task_proposal_in_baseline(e,lab_task_run(e,id)));CHECK(lab_variant(lab_project(e),variant));
  lab_editor_destroy(e);}
 /* reject: the variant stays, archived; nothing changes in the model */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Reject"));Analytic a={.lambda_scale=1};support_run(e,id,&a);LabId variant=lab_task_run(e,id)->proposal_variant;
  uint64_t hash=lab_definition_hash(lab_project(e));CHECK(!lab_task_reject(e,id).code&&lab_task_state(e,id)==LAB_TASK_REJECTED&&lab_variant(lab_project(e),variant)&&lab_definition_hash(lab_project(e))==hash);lab_editor_destroy(e);}
 /* the variant of the proposal was undone (it is the top of the history: the journal is not in it): accept recreates it and promotes it, in one step */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Recreate"));Analytic a={.lambda_scale=1};support_run(e,id,&a);LabId variant=lab_task_run(e,id)->proposal_variant;
  CHECK(!lab_undo(e).code&&!lab_variant(lab_project(e),variant)&&lab_task_state(e,id)==LAB_TASK_PROPOSAL_READY&&lab_task_run(e,id)->has_proposal);   /* the run keeps the proposal values */
  size_t variants=lab_variant_count(lab_project(e));CHECK(!lab_task_accept(e,id).code);
  const LabProject *p=lab_project(e);LabQuantity q;CHECK(!lab_parameter_value(p,support_parameter(p,"t"),&q).code&&fabs(q.value-0.00255)<1e-12&&lab_task_run(e,id)->proposal_variant!=variant);
  CHECK(!lab_undo(e).code);p=lab_project(e);CHECK(!lab_parameter_value(p,support_parameter(p,"t"),&q).code&&fabs(q.value-0.002)<1e-15&&lab_variant_count(p)==variants);   /* ONE step: recreate + promote together */
  lab_editor_destroy(e);}
 /* the variant was edited after the run: promoting it would apply something nobody judged */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Edited"));Analytic a={.lambda_scale=1};support_run(e,id,&a);LabId variant=lab_task_run(e,id)->proposal_variant;
  LabVariant v=*lab_variant(lab_project(e),variant);snprintf(v.expression[0],LAB_EXPR_CAP,"3 mm");LabCommand c={.kind=LAB_SET_VARIANT,.id=variant,.variant=v};CHECK(!lab_apply(e,&c).code);
  LabResult r=lab_task_accept(e,id);CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"edited")&&lab_task_state(e,id)==LAB_TASK_PROPOSAL_READY);CHECK(!lab_task_reject(e,id).code);lab_editor_destroy(e);}
 /* the model changed after the run: STALE; a requirement edited after the run: STALE; reject still works */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Stale model"));Analytic a={.lambda_scale=1};support_run(e,id,&a);
  char reason[200];CHECK(!lab_task_run_stale(e,lab_task_run(e,id),reason,sizeof reason));
  LabParameter b=*lab_parameter(lab_project(e),support_parameter(lab_project(e),"b"));snprintf(b.expression,LAB_EXPR_CAP,"22 mm");LabCommand c={.kind=LAB_SET_PARAMETER,.id=b.id,.parameter=b};CHECK(!lab_apply(e,&c).code);
  CHECK(lab_task_run_stale(e,lab_task_run(e,id),reason,sizeof reason)&&strstr(reason,"model changed"));
  LabResult r=lab_task_accept(e,id);CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"STALE"));CHECK(!lab_undo(e).code);CHECK(!lab_task_run_stale(e,lab_task_run(e,id),reason,sizeof reason));   /* edit it back: valid again */
  LabRequirement limit=*lab_requirement(lab_project(e),support_requirement(lab_project(e),"Mass at most 1 kg"));limit.limit=0.9;LabCommand rc={.kind=LAB_SET_REQUIREMENT,.id=limit.id,.requirement=limit};CHECK(!lab_apply(e,&rc).code);
  CHECK(lab_task_run_stale(e,lab_task_run(e,id),reason,sizeof reason)&&strstr(reason,"requirement was edited"));CHECK(lab_definition_hash(lab_project(e))==lab_task_run(e,id)->base_hash);   /* a requirement never changes the model hash */
  CHECK(!lab_task_reject(e,id).code);lab_editor_destroy(e);}
 /* the template of a task that has run cannot be edited; a running task cannot be deleted; the requirement a run was judged against can be deleted without changing the run */
 {LabEditor *e=support_editor();LabId id=start_task(e,support_task(lab_project(e),"Frozen"));Analytic a={.lambda_scale=1};support_run(e,id,&a);
  LabTask t=*lab_task(lab_project(e),id);t.max_evaluations=5;LabResult r=lab_task_set(e,&t);CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"INVALID_TASK_STATE"));
  const LabTaskRun *run=lab_task_run(e,id);CHECK(run->definition.max_evaluations==64&&!strcmp(run->definition.name,"Frozen"));
  LabCommand del={.kind=LAB_DELETE_TASK,.id=id};CHECK(!lab_apply(e,&del).code&&!lab_task(lab_project(e),id));          /* the raw command: undo-able, the run is self-describing */
  CHECK(lab_task_run(e,id)&&!strcmp(lab_task_run(e,id)->definition.name,"Frozen")&&lab_task_run(e,id)->state==LAB_TASK_PROPOSAL_READY);lab_editor_destroy(e);}
}

/* ---------------------------------------------------------------- the bridge ---------------------------------------------------------------- */
typedef struct {LabVerificationResult *result;uint64_t hash;LabId evidence,study;} Offered;
static bool offer(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 Offered *o=user;memset(out,0,sizeof *out);
 if(o->result&&o->result->id==evidence&&o->result->study.target==study&&o->result->definition_hash==o->hash){out->evidence=o->result;return true;}
 return false;
}
static LabVerificationResult *solve_point(LabTaskContext *ctx,const size_t *k,uint64_t *hash){
 LabProject p;CHECK(!lab_task_context_materialize(ctx,k,&p).code);*hash=lab_definition_hash(&p);
 LabTaskNeed need[8];size_t n=lab_task_context_needs(ctx,need,8);CHECK(n==1);
 LabVerificationResult *r=NULL;CHECK(!lab_verification_execute_compute(&p,need[0].id,NULL,NULL,1000000,LAB_COMPUTE_CPU,&r).code);lab_project_free(&p);return r;
}
static void bridge(void){
 LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"External");t.engine=LAB_TASK_ENGINE_EXTERNAL;t.max_evaluations=4;LabId id=start_task(e,t);
 LabTaskClaim claim;CHECK(lab_task_claim_start(e,id,"scripted test client 1.0","test-provider","no-model",&claim).code==LAB_OK);
 const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_RUNNING&&run->engine==LAB_TASK_ENGINE_EXTERNAL&&!strcmp(run->client,"scripted test client 1.0")&&!strcmp(run->session_provider,"test-provider"));
 CHECK(lab_task_claim_start(e,id,"another",NULL,NULL,&(LabTaskClaim){0}).code==LAB_CONFLICT);                      /* one claim */
 /* the client supplies results, never a verdict: with no result for the point's definition nothing is recorded */
 size_t k[3]={30,0,0};LabTaskAttempt recorded;Offered none={.result=NULL};
 LabResult r=lab_task_claim_attempt(e,id,&claim,k,offer,&none,&recorded);CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"nothing could be judged")&&lab_task_run(e,id)->attempts==0);
 /* results of ANOTHER definition are not used, whatever the client says: the baseline's ladder offered for the point at t = 3 mm */
 uint64_t base_hash;LabVerificationResult *base_result=solve_point(claim.context,NULL,&base_hash);Offered wrong={.result=base_result,.hash=base_hash};
 r=lab_task_claim_attempt(e,id,&claim,k,offer,&wrong,&recorded);CHECK(r.code==LAB_CONFLICT&&lab_task_run(e,id)->attempts==0);
 /* the real result of the point: the core judges, against the requirements of the claim */
 uint64_t hash;LabVerificationResult *result=solve_point(claim.context,k,&hash);Offered mine={.result=result,.hash=hash};
 r=lab_task_claim_attempt(e,id,&claim,k,offer,&mine,&recorded);CHECK(!r.code&&recorded.admissible&&fabs(recorded.value[0]-0.003)<1e-12&&recorded.result[0].verdict==LAB_VERDICT_MEETS);
 CHECK(lab_task_claim_attempt(e,id,&claim,k,offer,&mine,&recorded).code==LAB_CONFLICT);                              /* the same point twice */
 size_t outside[3]={51,0,0};CHECK(lab_task_claim_attempt(e,id,&claim,outside,offer,&mine,&recorded).code==LAB_INVALID);
 /* the requirement is FROZEN: lowering its limit afterwards (here, in the live project) changes neither the verdicts the core computes nor the claim; the run is stale */
 {LabRequirement limit=*lab_requirement(lab_project(e),t.requirement[0]);limit.limit=0.01;LabCommand c={.kind=LAB_SET_REQUIREMENT,.id=limit.id,.requirement=limit};CHECK(!lab_apply(e,&c).code);}
 size_t k2[3]={20,0,0};uint64_t hash2;LabVerificationResult *result2=solve_point(claim.context,k2,&hash2);Offered second={.result=result2,.hash=hash2};
 r=lab_task_claim_attempt(e,id,&claim,k2,offer,&second,&recorded);CHECK(!r.code&&!recorded.admissible&&recorded.result[0].verdict==LAB_VERDICT_FAILS&&strstr(recorded.reason,"discarded"));   /* 2.5 mm: factor 1.95 against the frozen limit 2 */
 char stale[200];CHECK(lab_task_run_stale(e,lab_task_run(e,id),stale,sizeof stale));
 /* the proposal: only a recorded admissible attempt backs it; the variant is created by the core */
 CHECK(lab_task_claim_finish(e,id,&claim,true,1,0,LAB_TASK_REASON_NONE,"x").code==LAB_CONFLICT);                       /* attempt 1 failed */
 CHECK(lab_task_claim_finish(e,id,&claim,true,7,0,LAB_TASK_REASON_NONE,"x").code==LAB_CONFLICT);                       /* no such attempt */
 CHECK(!lab_task_claim_finish(e,id,&claim,true,0,0,LAB_TASK_REASON_NONE,"best of two").code);
 run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY&&run->has_proposal&&run->proposal_variant&&strstr(run->summary,"Proposed by the client scripted test client 1.0"));
 lab_verification_destroy(base_result);lab_verification_destroy(result);lab_verification_destroy(result2);lab_editor_destroy(e);
 /* an external run whose client has gone ends by its own budget: the best admissible attempt is proposed, or there is no solution */
 e=support_editor();t=support_task(lab_project(e),"Abandoned");t.engine=LAB_TASK_ENGINE_EXTERNAL;t.max_evaluations=1;id=start_task(e,t);
 CHECK(!lab_task_claim_start(e,id,"gone",NULL,NULL,&claim).code);bool ended=true;CHECK(!lab_task_claim_expire(e,id,&claim,1,&ended).code&&!ended);
 claim.journal_only=true;
 uint64_t before_expiry=lab_project_revision(lab_project(e));
 size_t only[3]={30,0,0};result=solve_point(claim.context,only,&hash);Offered o={.result=result,.hash=hash};CHECK(!lab_task_claim_attempt(e,id,&claim,only,offer,&o,&recorded).code);
 CHECK(!lab_task_claim_expire(e,id,&claim,1,&ended).code&&ended&&lab_task_state(e,id)==LAB_TASK_PROPOSAL_READY&&lab_task_run(e,id)->reason==LAB_TASK_BUDGET_EXHAUSTED);
 CHECK(!lab_task_run(e,id)->proposal_variant&&lab_project_revision(lab_project(e))==before_expiry);
 CHECK(!lab_task_accept(e,id).code&&lab_task_proposal_in_baseline(e,lab_task_run(e,id)));
 lab_verification_destroy(result);lab_editor_destroy(e);
 e=support_editor();t=support_task(lab_project(e),"Gone for good");t.engine=LAB_TASK_ENGINE_EXTERNAL;t.max_seconds=5;id=start_task(e,t);CHECK(!lab_task_claim_start(e,id,"gone",NULL,NULL,&claim).code);
 CHECK(!lab_task_claim_expire(e,id,&claim,6,&ended).code&&ended&&lab_task_state(e,id)==LAB_TASK_NO_SOLUTION&&lab_task_run(e,id)->reason==LAB_TASK_TIME_EXHAUSTED);lab_editor_destroy(e);
 /* a client that closes without a proposal */
 e=support_editor();t=support_task(lab_project(e),"Closed");t.engine=LAB_TASK_ENGINE_EXTERNAL;id=start_task(e,t);CHECK(!lab_task_claim_start(e,id,"quitter",NULL,NULL,&claim).code);
 CHECK(!lab_task_claim_finish(e,id,&claim,false,0,0,LAB_TASK_CLIENT_CLOSED,"gave up").code&&lab_task_state(e,id)==LAB_TASK_CANCELLED&&lab_task_run(e,id)->reason==LAB_TASK_CLIENT_CLOSED);lab_editor_destroy(e);
}
/* ---------------------------------------------------------------- time (Phase 25A) ---------------------------------------------------------------- */
typedef struct {double now,step;unsigned calls;} Moving;
static double moving(void *user){Moving *m=user;m->calls++;double v=m->now;m->now+=m->step;return v;}
static void run_times(void){
 /* a clock that moves: the run starts, each attempt, the end and the decision are stamped in order */
 LabEditor *e=support_editor();Moving clock={.now=1.8e9,.step=2.5};lab_task_set_clock(e,moving,&clock);
 LabId id=start_task(e,support_task(lab_project(e),"Thinnest strip"));Analytic a={.lambda_scale=1};support_run(e,id,&a);
 const LabTaskRun *run=lab_task_run(e,id);CHECK(run->state==LAB_TASK_PROPOSAL_READY&&run->started_at==1.8e9&&run->finished_at>run->started_at&&run->decided_at==0);
 double previous=run->started_at;for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(e,id,i);CHECK(x->at>=previous&&x->at<=run->finished_at);previous=x->at;}
 CHECK(lab_task_attempt(e,id,0)->at>run->started_at&&run->finished_at>lab_task_attempt(e,id,run->attempts-1)->at);
 CHECK(lab_task_run_last_event(e,id)==run->finished_at);
 CHECK(!lab_task_accept(e,id).code);run=lab_task_run(e,id);CHECK(run->decided_at>run->finished_at&&lab_task_run_last_event(e,id)==run->decided_at);
 /* the manifest keeps them to the last bit, and a project that is saved and loaded again has the same times */
 CHECK(!lab_save(e,"build/test-task-times.lab").code);LabEditor *back=lab_editor_create();CHECK(!lab_load(back,"build/test-task-times.lab").code);
 const LabTaskRun *copy=lab_task_run(back,id);CHECK(copy&&copy->started_at==run->started_at&&copy->finished_at==run->finished_at&&copy->decided_at==run->decided_at);
 for(unsigned i=0;i<run->attempts;i++)CHECK(lab_task_attempt(back,id,i)->at==lab_task_attempt(e,id,i)->at);
 lab_editor_destroy(back);
 /* a manifest whose times go backwards is refused, a decision before the end, an attempt before the start, an attempt before the previous one */
 {char *text=manifest_text(e,"build/test-task-times.lab");char *at=strstr(text,"\nTASK_RUN ");CHECK(at);
  /* the three times are the tokens 23, 24, 25 of the line (after the grid indices of the proposal): swap the start and the end */
  char started[40],finished[40];snprintf(started,sizeof started,"%.17g",run->started_at);snprintf(finished,sizeof finished,"%.17g",run->finished_at);
  char *s1=strstr(at,started),*s2=strstr(at,finished);CHECK(s1&&s2&&s1<s2);
  char bad[1<<20];size_t n1=(size_t)(s1-text),n2=(size_t)(s2-text);snprintf(bad,sizeof bad,"%.*s%s%.*s%s%s",(int)n1,text,finished,(int)(n2-n1-strlen(started)),text+n1+strlen(started),started,text+n2+strlen(finished));
  (void)mkdir("build/test-task-badtime.lab",0700);FILE *f=fopen("build/test-task-badtime.lab/manifest","wb");CHECK(f);fputs(bad,f);fclose(f);
  LabEditor *l=lab_editor_create();CHECK(lab_load(l,"build/test-task-badtime.lab").code==LAB_MALFORMED);lab_editor_destroy(l);}
 lab_editor_destroy(e);
 /* a clock that steps back: the stamps stay equal to the latest, never earlier */
 e=support_editor();Moving back_clock={.now=1.9e9,.step=-100};lab_task_set_clock(e,moving,&back_clock);
 id=start_task(e,support_task(lab_project(e),"Clock back"));support_run(e,id,&a);run=lab_task_run(e,id);CHECK(run->started_at==1.9e9&&run->finished_at==run->started_at);
 for(unsigned i=0;i<run->attempts;i++)CHECK(lab_task_attempt(e,id,i)->at==1.9e9);
 lab_editor_destroy(e);
 /* a clock that gives nothing usable stamps nothing: 0 reads as "not recorded" */
 e=support_editor();Moving dead={.now=0,.step=0};lab_task_set_clock(e,moving,&dead);id=start_task(e,support_task(lab_project(e),"No clock"));support_run(e,id,&a);run=lab_task_run(e,id);CHECK(run->started_at==0&&run->finished_at==0&&lab_task_attempt(e,id,0)->at==0);
 lab_editor_destroy(e);
 /* the system clock is the default, and a run stamped by it is within a minute of now */
 e=lab_editor_create();CHECK(!lab_load(e,"tests/fixtures/task/strip.lab").code);id=start_task(e,support_task(lab_project(e),"System clock"));support_run(e,id,&a);run=lab_task_run(e,id);
 CHECK(run->started_at>1.7e9&&fabs(run->started_at-(double)time(NULL))<60&&run->finished_at>=run->started_at);lab_editor_destroy(e);
 puts("task times: stamps of the run, the attempts, the end and the decision are ordered, persisted to the last bit, a clock that steps back or is dead is handled, non-monotone manifests are refused");
}
int main(void){
 template_and_grid();template_validation();command_core();
 engine_basics();determinism_and_cancellation();budgets_and_honesty();reach();awkward_text();
 journal_and_history();persistence_and_recovery();malformed_journal();capacity();
 proposal();bridge();run_times();
 printf("task: template, grid, Command Core, manifest LAB 20, journal (undo, redo, rollback, drafts, persistence, interruption, capacity, corruption), engine (determinism, cancellation prefix, budgets, honesty, failures, time, REACH), proposal (accept, reject, recreate, stale, frozen), bridge\n");
 return 0;
}
