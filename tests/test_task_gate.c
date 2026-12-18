/* Phase 24C-B3: the HARD GATE of the deterministic engine, on real solves. The beam strip of tests/fixtures/task: the buckling factor of a fixed-free column is (b t^3) / (20 mm (2 mm)^3) to the
   accuracy of the beam elements, a four level refinement study takes 0.15 s, so the engine runs through its real path (jobs, ladders, verdicts of lab_requirement_evaluate, journal) and an
   INDEPENDENT scan of the same grid (set the parameter in an editor, solve the study synchronously, evaluate the requirement: none of the engine's code) is affordable.
     a) the thinnest strip with a buckling factor of at least 2: the optimum known from the t^3 law, t* = t0 (X / lambda0)^(1/3), confirmed by the fine scan, and found within one step of it;
     b) two variables (b and t) with an ACTIVE constraint (the lowest of the two bending planes, a kink at b = t): the point of the engine IS the optimum of the exhaustive scan of the grid;
     c) nothing in the range meets the requirement: NO_SOLUTION with the explanation, after two evaluations, not an exhaustive search;
     d) cancellation at random instants of real solves: the project stays consistent, saves and loads, the attempts recorded are a prefix of the full run, no evaluation is left running;
     e) determinism: two runs give identical attempts, to the last bit of every value (CPU backend, no time budget);
     and the honesty case with real evidence: a requirement whose limit equals the factor at 2.5 mm makes that point UNDETERMINED (the band straddles the limit), the engine says so and goes round it. */
#include "task_support.h"
#include "lab/result_store.h"
#include "lab/dependency.h"
#include "lab/variant.h"
#include "lab/verification.h"
#include <time.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL task_gate %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static double wall(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}

typedef struct {const LabVerificationResult *result;} One;
static bool one_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 One *o=user;memset(out,0,sizeof *out);
 if(o->result&&o->result->id==evidence&&o->result->study.target==study){out->evidence=o->result;return true;}
 return false;
}
/* the independent evaluation of one point: parameters set by hand in an editor, the study solved synchronously, the requirement evaluated on exactly that result */
static LabVerdict scan_point(LabEditor *e,const char *requirement_name,double t_mm,double b_mm,double *lambda){
 const LabProject *p=lab_project(e);
 LabParameter t=*lab_parameter(p,support_parameter(p,"t")),b=*lab_parameter(p,support_parameter(p,"b"));
 snprintf(t.expression,sizeof t.expression,"%.6g mm",t_mm);snprintf(b.expression,sizeof b.expression,"%.6g mm",b_mm);
 LabCommand ct={.kind=LAB_SET_PARAMETER,.id=t.id,.parameter=t},cb={.kind=LAB_SET_PARAMETER,.id=b.id,.parameter=b};
 CHECK(!lab_apply(e,&ct).code&&!lab_apply(e,&cb).code);
 p=lab_project(e);const LabRequirement *r=lab_requirement(p,support_requirement(p,requirement_name));
 LabVerificationResult *result=NULL;CHECK(!lab_verification_execute_compute(p,r->evidence[0],NULL,NULL,1000000,LAB_COMPUTE_CPU,&result).code);
 One one={result};LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(p,r,one_lookup,&one,&o).code);
 if(lambda)*lambda=o.count&&o.cases[0].has_value?o.cases[0].value:0;
 LabVerdict verdict=o.verdict;lab_verification_destroy(result);return verdict;
}
static LabTaskRunner *start_real(LabEditor *e,LabId id,unsigned parallel){
 LabTaskRunnerOptions options={.parallel=parallel,.backend=LAB_COMPUTE_CPU};LabTaskRunner *runner=NULL;
 LabResult r=lab_task_runner_start(e,id,&options,&runner);if(r.code){fprintf(stderr,"start: %s\n",r.message);exit(1);}return runner;
}
static char *manifest_of(LabEditor *e,const char *dir){
 CHECK(!lab_save(e,dir).code);char path[256];snprintf(path,sizeof path,"%s/manifest",dir);FILE *f=fopen(path,"rb");CHECK(f);
 static char text[1<<22];size_t n=fread(text,1,sizeof text-1,f);text[n]=0;fclose(f);return text;
}
/* the decisions of a run, bit for bit: the attempt and result lines of the manifest */
static void decisions_of(LabEditor *e,const char *dir,char *out,size_t capacity){
 char *text=manifest_of(e,dir);size_t used=0;out[0]=0;
 for(char *line=strtok(text,"\n");line;line=strtok(NULL,"\n"))
  if(!strncmp(line,"TASK_ATTEMPT ",13)||!strncmp(line,"TASK_RESULT ",12)){size_t n=strlen(line);CHECK(used+n+2<capacity);memcpy(out+used,line,n);used+=n;out[used++]='\n';out[used]=0;}
}

static void gate_a(void){
 /* the independent scan first: lambda(t) on the whole grid, and the continuous optimum from the t^3 law */
 LabEditor *scan=support_editor();double lambda[51];LabVerdict verdict[51];double t0_lambda=0;
 double started=wall();
 for(unsigned k=0;k<51;k++){double t_mm=1.5+0.05*k;verdict[k]=scan_point(scan,"Buckling factor at least 2",t_mm,20,lambda+k);if(k==10)t0_lambda=lambda[k];}   /* k = 10: t = 2 mm */
 double scan_seconds=wall()-started;
 double expected=2.0*cbrt(2.0/t0_lambda);                                         /* t* = t0 (X / lambda0)^(1/3) */
 double worst=0;for(unsigned k=0;k<51;k++){double law=t0_lambda*pow((1.5+0.05*k)/2.0,3);worst=fmax(worst,fabs(lambda[k]/law-1));}
 CHECK(worst<1e-3);                                                                 /* the t^3 law holds on the whole range to better than 0.1 % (the beam is exact to 3e-5) */
 /* the continuous optimum by interpolation of the fine scan: the first crossing of 2 */
 double crossing=0;for(unsigned k=0;k<50;k++)if(lambda[k]<2&&lambda[k+1]>=2){crossing=1.5+0.05*k+0.05*(2-lambda[k])/(lambda[k+1]-lambda[k]);break;}
 CHECK(fabs(crossing-expected)<2e-3);                                               /* two independent routes to t*, in mm */
 int first=-1;for(unsigned k=0;k<51;k++)if(verdict[k]==LAB_VERDICT_MEETS){first=(int)k;break;}CHECK(first>=0);for(unsigned k=(unsigned)first;k<51;k++)CHECK(verdict[k]==LAB_VERDICT_MEETS);   /* monotone on the scan */
 for(int k=0;k<first;k++)CHECK(verdict[k]!=LAB_VERDICT_MEETS);
 lab_editor_destroy(scan);
 /* the engine, through the jobs */
 LabEditor *e=support_editor();LabId id=0;
 LabTask task=support_task(lab_project(e),"Gate B3a");LabResult r=lab_task_set(e,&task);CHECK(!r.code);id=r.id;
 started=wall();LabTaskRunner *runner=start_real(e,id,1);LabTaskProgress p=lab_task_runner_run(runner);lab_task_runner_destroy(runner);double seconds=wall()-started;
 const LabTaskRun *run=lab_task_run(e,id);CHECK(p.state==LAB_TASK_PROPOSAL_READY&&run->has_proposal);
 const LabTaskAttempt *best=lab_task_attempt(e,id,run->proposal_attempt);double found=best->value[0]*1e3;
 CHECK(run->proposal_index[0]==(unsigned)first);                                    /* the optimum of the exhaustive scan of the grid */
 CHECK(fabs(found-expected)<=0.05+1e-9);                                            /* within the minimal significant step of t* */
 CHECK(run->evaluations<=2+6&&run->evaluations==8);                                 /* within the budget: 2 + ceil(log2 51) evaluations of the 51 points of the grid */
 /* Phase 25A, 0.2: the proposal is comparable without solving again. The results of the baseline and of the attempt that made the variant are in the store of the project, current for the baseline and for
    the variant (the same definition, the same settings: the variant is the baseline with the overrides of the attempt), and the requirement is judged on each from the store alone (a strict lookup). */
 {const size_t n=lab_results_count(e);LabResultValidity validity[64];CHECK(n>=2&&n<=64&&!lab_results_validity(e,validity,64).code);size_t for_baseline=0,for_variant=0;
  for(size_t i=0;i<n;i++){LabResultInfo info;CHECK(lab_results_at(e,i,&info)&&info.kind==LAB_RESULT_VERIFICATION);for(size_t k=0;k<validity[i].current_for_count;k++){for_baseline+=validity[i].current_for[k]==0;for_variant+=validity[i].current_for[k]==run->proposal_variant;}}
  CHECK(for_baseline>=1&&for_variant>=1);
  const LabRequirement *rq=lab_requirement(lab_project(e),support_requirement(lab_project(e),"Buckling factor at least 2"));LabEditor *m=NULL;CHECK(rq&&!lab_variant_materialize(lab_project(e),run->proposal_variant,&m).code);
  {const LabProject *vp=lab_project(m);LabProject view=*vp;view.requirements=lab_project(e)->requirements;view.requirements_count=lab_project(e)->requirements_count;
   LabDependencyBook *book=lab_dependency_book_create(vp);LabResultsLookup l={e,book,true};LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(&view,rq,lab_results_lookup,&l,&o).code);
   CHECK(o.verdict==LAB_VERDICT_MEETS&&!o.cases[0].stale);                              /* the verdict of the attempt, from the store */
   CHECK(fabs(o.cases[0].value/best->result[0].value-1)<1e-12);lab_dependency_book_destroy(book);}   /* to the digit: it is the same result */
  {LabDependencyBook *book=lab_dependency_book_create(lab_project(e));LabResultsLookup l={e,book,true};LabRequirementOutcome o;CHECK(!lab_requirement_evaluate(lab_project(e),rq,lab_results_lookup,&l,&o).code);
   CHECK(o.verdict==LAB_VERDICT_FAILS&&!o.cases[0].stale);lab_dependency_book_destroy(book);}   /* and the baseline's, from the store too: it fails, which is why the task was run */
  lab_editor_destroy(m);}
 CHECK(strstr(run->note,"results stored"));
 printf("GATE B3a: lambda0(2 mm) %.6f, t* expected t0 (X/lambda0)^(1/3) = %.5f mm, fine scan crossing %.5f mm (t^3 law holds to %.1e), engine found %.2f mm (step 0.05 mm) |t - t*| = %.4f mm, "
        "%u evaluations of 51 grid points in %.2f s (the scan of all 51: %.2f s)\n",t0_lambda,expected,crossing,worst,found,fabs(found-expected),run->evaluations,seconds,scan_seconds);
 lab_editor_destroy(e);
}

static void gate_b(void){
 /* two variables: b and t, 9 x 9 points of 0.5 mm from 2 to 6 mm; objective the mass, constraint the buckling factor of the WEAKER plane at least 2: min(b t^3, t b^3) / 160 >= 2 */
 LabEditor *e=support_editor();LabTask task=support_task(lab_project(e),"Gate B3b");
 task.variable_count=2;task.requirement_count=1;task.requirement[1]=0;task.max_evaluations=81;
 task.variable[0]=(LabTaskVariable){.count=1,.safer=LAB_TASK_SAFER_UP,.parameter={support_parameter(lab_project(e),"b")},.lo=0.002,.hi=0.006,.step=0.0005};
 task.variable[1]=(LabTaskVariable){.count=1,.safer=LAB_TASK_SAFER_UP,.parameter={support_parameter(lab_project(e),"t")},.lo=0.002,.hi=0.006,.step=0.0005};
 LabResult r=lab_task_set(e,&task);CHECK(!r.code);LabId id=r.id;
 double started=wall();LabTaskRunner *runner=start_real(e,id,1);LabTaskProgress p=lab_task_runner_run(runner);lab_task_runner_destroy(runner);double seconds=wall()-started;
 const LabTaskRun *run=lab_task_run(e,id);CHECK(p.state==LAB_TASK_PROPOSAL_READY&&run->end==LAB_TASK_END_FRONTIER);
 const LabTaskAttempt *best=lab_task_attempt(e,id,run->proposal_attempt);
 /* the exhaustive scan of the grid, point by point, independently: the lowest mass that meets the requirement, ties to the lowest index vector */
 LabEditor *scan=support_editor();LabTaskContext *context=NULL;CHECK(!lab_task_context_create(e,id,&context).code);   /* only for the mass: the subject is the verdict */
 double best_mass=INFINITY;int bk0=-1,bk1=-1;unsigned meeting=0;started=wall();
 for(int k0=0;k0<9;k0++)for(int k1=0;k1<9;k1++){
  double b_mm=2+0.5*k0,t_mm=2+0.5*k1,lambda=0;LabVerdict v=scan_point(scan,"Buckling factor at least 2",t_mm,b_mm,&lambda);
  double law=fmin(b_mm*t_mm*t_mm*t_mm,t_mm*b_mm*b_mm*b_mm)/160.0;CHECK(fabs(lambda/law-1)<2e-3);                         /* the lowest bending plane: the law of the strip */
  if(v!=LAB_VERDICT_MEETS)continue;
  meeting++;size_t k[3]={(size_t)k0,(size_t)k1,0};double mass=0;CHECK(lab_task_context_mass(context,k,&mass));
  if(mass<best_mass){best_mass=mass;bk0=k0;bk1=k1;}
 }
 double scan_seconds=wall()-started;
 CHECK(bk0>=0&&meeting>=10);
 CHECK(best->grid[0]==(unsigned)bk0&&best->grid[1]==(unsigned)bk1);                 /* the engine's point IS the optimum of the exhaustive scan */
 CHECK(fabs(best->mass-best_mass)<=1e-15);
 CHECK(run->evaluations<81/2);                                                       /* in a fraction of the grid */
 printf("GATE B3b: two variables (b, t: 9 x 9 grid of 0.5 mm), active constraint min(b t^3, t b^3) >= 320 mm^4: exhaustive scan optimum b = %.1f mm, t = %.1f mm, mass %.2f g (%u of 81 points meet); "
        "engine b = %.1f mm, t = %.1f mm, mass %.2f g, %u evaluations in %.2f s (scan of 81: %.2f s), ended %s\n",2+0.5*bk0,2+0.5*bk1,best_mass*1e3,meeting,best->value[0]*1e3,best->value[1]*1e3,best->mass*1e3,run->evaluations,seconds,scan_seconds,lab_task_end_name((LabTaskEnd)run->end));
 lab_task_context_destroy(context);lab_editor_destroy(scan);lab_editor_destroy(e);
}

static void gate_c_and_honesty(void){
 /* c) nothing meets the requirement: NO_SOLUTION, the explanation, two evaluations */
 {LabEditor *e=support_editor();LabTask task=support_task(lab_project(e),"Gate B3c");task.requirement[0]=support_requirement(lab_project(e),"Buckling factor at least 100");
  LabResult r=lab_task_set(e,&task);CHECK(!r.code);LabTaskRunner *runner=start_real(e,r.id,1);LabTaskProgress p=lab_task_runner_run(runner);lab_task_runner_destroy(runner);
  const LabTaskRun *run=lab_task_run(e,r.id);CHECK(p.state==LAB_TASK_NO_SOLUTION&&run->reason==LAB_TASK_NO_ADMISSIBLE_POINT&&!run->has_proposal&&run->evaluations==2);
  CHECK(strstr(run->summary,"deduction from the assumption")&&strstr(run->summary,"Last point:")&&strstr(run->summary,"not met"));CHECK(lab_variant_count(lab_project(e))==0);
  printf("GATE B3c: no solution: %s\n",run->summary);lab_editor_destroy(e);}
 /* B2 with real evidence: at 2.5 mm the requirement is UNDETERMINED (its limit is the factor at 2.5 mm to the last digit: the band straddles it) */
 {LabEditor *e=support_editor();LabTask task=support_task(lab_project(e),"Honest band");task.requirement[0]=support_requirement(lab_project(e),"Buckling factor at least the value at 2.5 mm");task.requirement_count=1;task.requirement[1]=0;
  LabResult r=lab_task_set(e,&task);CHECK(!r.code);LabTaskRunner *runner=start_real(e,r.id,1);LabTaskProgress p=lab_task_runner_run(runner);lab_task_runner_destroy(runner);
  const LabTaskRun *run=lab_task_run(e,r.id);CHECK(p.state==LAB_TASK_PROPOSAL_READY);const LabTaskAttempt *best=lab_task_attempt(e,r.id,run->proposal_attempt);
  CHECK(best->admissible&&fabs(best->value[0]-0.00255)<1e-12);bool undetermined=false;
  for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *a=lab_task_attempt(e,r.id,i);if(!a->baseline&&a->grid[0]==20){undetermined=true;CHECK(a->result[0].verdict==LAB_VERDICT_UNDETERMINED&&!a->admissible&&strstr(a->reason,"undetermined")&&a->result[0].why==LAB_WHY_BAND_STRADDLES);}}
  CHECK(undetermined);printf("GATE B2: the point at 2.5 mm is UNDETERMINED (%s) and is not admissible; the engine proposes 2.55 mm, judged MEETS\n",lab_task_attempt(e,r.id,run->attempts-1)->grid[0]==20?"band straddles the limit":"band straddles the limit");
  lab_editor_destroy(e);}
}

static void gate_d_cancellation(unsigned trials){
 /* the full run: the reference sequence */
 LabEditor *full=support_editor();LabTask task=support_task(lab_project(full),"Cancelled at random");LabResult r=lab_task_set(full,&task);CHECK(!r.code);
 double began=wall();LabTaskRunner *runner=start_real(full,r.id,1);lab_task_runner_run(runner);lab_task_runner_destroy(runner);double full_seconds=wall()-began;   /* the instants are drawn over the length of a run on THIS machine and build (a sanitizer slows it ten times) */
 static char reference[1<<20],cut[1<<20];decisions_of(full,"build/test-gate-full.lab",reference,sizeof reference);unsigned total=lab_task_run(full,r.id)->attempts;CHECK(total==9);
 unsigned long long state=0x9E3779B97F4A7C15ull;unsigned cancelled=0,after_start=0;
 for(unsigned trial=0;trial<trials;trial++){
  state^=state<<13;state^=state>>7;state^=state<<17;
  LabEditor *e=support_editor();LabTask t=support_task(lab_project(e),"Cancelled at random");LabResult s=lab_task_set(e,&t);CHECK(!s.code);
  size_t variants=lab_variant_count(lab_project(e));LabTaskRunner *run=start_real(e,s.id,1);
  double delay=(double)(state%1100)*1e-3*full_seconds;double until=wall()+delay;LabTaskProgress p={0};
  while(wall()<until&&!(p=lab_task_runner_step(run)).done){struct timespec nap={0,500000};nanosleep(&nap,NULL);}   /* a random instant of a real run */
  if(!p.done){lab_task_runner_cancel(run);p=lab_task_runner_run(run);}
  const LabTaskRun *rr=lab_task_run(e,s.id);CHECK(p.done);
  if(rr->state==LAB_TASK_CANCELLED){
   cancelled++;CHECK(rr->reason==LAB_TASK_CANCELLED_BY_USER&&!rr->has_proposal&&lab_variant_count(lab_project(e))==variants);
   decisions_of(e,"build/test-gate-cut.lab",cut,sizeof cut);
   if(rr->attempts>0){char *c=strstr(cut,"TASK_ATTEMPT");CHECK(c&&!strncmp(c,reference,strlen(c)));after_start++;}   /* the attempts recorded are a prefix of the full run */
  }
  CHECK(!lab_validate(lab_project(e)).code);CHECK(!lab_save(e,"build/test-gate-cut.lab").code);
  LabEditor *loaded=lab_editor_create();CHECK(!lab_load(loaded,"build/test-gate-cut.lab").code&&lab_task_attempt_count(loaded,s.id)==rr->attempts);lab_editor_destroy(loaded);   /* the saved project loads: the journal is coherent */
  lab_task_runner_destroy(run);lab_editor_destroy(e);
 }
 CHECK(cancelled>=trials/2&&after_start>=1);
 printf("GATE B3d: %u of %u runs of the real engine cancelled at random instants (%u of them after the first attempt): each project consistent, saved and loaded, attempts a prefix of the %u of the full run, no variant\n",cancelled,trials,after_start,total);
 lab_editor_destroy(full);
}

static void gate_e_determinism(void){
 static char first[1<<20],second[1<<20];
 for(int run=0;run<2;run++){
  LabEditor *e=support_editor();LabTask task=support_task(lab_project(e),"Determinism");LabResult r=lab_task_set(e,&task);CHECK(!r.code);
  LabTaskRunner *runner=start_real(e,r.id,run==0?1:2);lab_task_runner_run(runner);lab_task_runner_destroy(runner);
  decisions_of(e,run==0?"build/test-gate-d1.lab":"build/test-gate-d2.lab",run==0?first:second,sizeof first);lab_editor_destroy(e);
 }
 CHECK(!strcmp(first,second)&&strlen(first)>1000);
 printf("GATE B3e: two runs (1 and 2 workers) give identical attempts to the last bit: %zu bytes of attempt and result lines\n",strlen(first));
}
int main(int argc,char **argv){
 /* --quick: what the ThreadSanitizer gate runs (the threads are the subject: workers of one point side by side, cancellation at random instants), not the scans */
 if(argc>1&&!strcmp(argv[1],"--quick")){gate_d_cancellation(4);gate_e_determinism();printf("task_gate --quick: cancellation at random instants and determinism with two workers PASS\n");return 0;}
 gate_a();gate_b();gate_c_and_honesty();gate_d_cancellation(12);gate_e_determinism();
 printf("task_gate: B3 a b c d e and the honest band PASS\n");
 return 0;
}
