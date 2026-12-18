/* UI-3: the Assistant chapter works, on the real application (headless) and on real solves. The sentence says a task and the core's own refusals come through; a task is delegated, run by the deterministic
   engine on the strip of tests/fixtures/task (a beam, a four-level ladder in 0.15 s: the real engine, real jobs, real verdicts) while the window keeps drawing, proposes, can be compared (Result opens in
   Compare on the proposed variant), accepted (one undo step) and undone; a run that is cancelled leaves the attempts it made; the journal makes the project unsaved although no revision moved, and the
   window refuses to close over it; an external agent that works through the Engineering API is shown with its identity declared, its attempts as they come and its proposal with the same card; the
   candidate of an agent's draft is said in words and stays readable after it is applied; the settings of the providers are behind the settings, with what leaves the Mac. */
#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static int checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#include "../src/app/app.h"
#include "../src/app/assistant_ui.h"
#include "../src/app/questions.h"
#include "../src/app/results.h"
#include "../src/app/readable_ui.h"
#include "ui3_fixture.h"
#include "lab/result_store.h"
#include "lab/variant.h"

static void nap(double seconds){struct timespec t={(time_t)seconds,(long)((seconds-(time_t)seconds)*1e9)};nanosleep(&t,NULL);}
static void frames(LabApp *a,unsigned n){for(unsigned i=0;i<n;i++)lab_app_frame(a,1280,800);}
static char paths[8][160];static unsigned path_count;
static void cleanup(void){for(unsigned i=0;i<path_count;i++){char cmd[600];snprintf(cmd,sizeof cmd,"rm -rf %.160s %.160s.writer.lock",paths[i],paths[i]);if(system(cmd)){}}}
static LabApp *open_copy(const char *source,const char *tag){
    char word[16]={0};unsigned long pid=(unsigned long)getpid();for(unsigned i=0;i<12&&pid;i++,pid/=26)word[i]=(char)('a'+pid%26);   /* letters, not digits: the name of a project is drawn and R5 counts digits */
    char *path=paths[path_count++];snprintf(path,160,"build/ui3_%s_%s.lab",tag,word);
    char cmd[900];snprintf(cmd,sizeof cmd,"rm -rf %.160s %.160s.writer.lock && cp -R %.200s %.160s",path,path,source,path);CHECK(system(cmd)==0);
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,path,false));a->display_scale=1;lab_theme_set(LAB_THEME_LIGHT,false);return a;
}
static void capture(LabApp *a,LabTextLog *log){*log=(LabTextLog){0};frames(a,3);lab_text_log_begin(&a->canvas,log,(LabRect){0,756,1280,44});lab_app_frame(a,1280,800);lab_text_log_end(&a->canvas);}
static bool has_exact(const LabTextLog *log,const char *text){for(unsigned i=0;i<log->count;i++){if(!strcmp(log->items[i].text,text)){return true;}}return false;}
static bool has_starting(const LabTextLog *log,const char *start){size_t n=strlen(start);for(unsigned i=0;i<log->count;i++){if(!strncmp(log->items[i].text,start,n)){return true;}}return false;}
static bool has_substring(const LabTextLog *log,const char *part){for(unsigned i=0;i<log->count;i++){if(strstr(log->items[i].text,part)){return true;}}return false;}
static bool has_prefix_of(const LabTextLog *log,const char *full,size_t min){for(unsigned i=0;i<log->count;i++){size_t n=strlen(log->items[i].text);if(n>=min&&!strncmp(log->items[i].text,full,n))return true;}return false;}
static size_t greens(LabApp *a){const LabDesign *d=lab_design();size_t n=0;LabCanvas *k=&a->canvas;for(size_t i=k->world_count;i<k->count;i++){const LabVertex *v=&k->vertices[i];
        for(unsigned c=0;c<2;c++){LabColor col=c?d->success_bg:d->success;if(fabsf(v->color[0]-col.r)<.004f&&fabsf(v->color[1]-col.g)<.004f&&fabsf(v->color[2]-col.b)<.004f&&v->color[3]>.5f)n++;}}return n;}
static bool has_control(LabApp *a,const char *label){return lab_ui_find(&a->ui,label,0,&(LabRect){0});}
static void press(LabApp *a,const char *label){if(!has_control(a,label)){fprintf(stderr,"no control '%s'\n",label);}CHECK(has_control(a,label));lab_acceptance_control(a,label,0);frames(a,2);}
#define parameter_named ui3_parameter
#define requirement_named ui3_requirement
static bool wait_state(LabApp *a,LabId task,LabTaskState want,double seconds){double started=lab_monotonic_seconds();while(lab_monotonic_seconds()-started<seconds){frames(a,1);LabTaskState s=lab_task_state(a->editor,task);if(s==want){return true;}if(lab_task_state_terminal(s)){return false;}nap(.005);}return false;}
#define say_the_task ui3_say
#define call ui3_call
#define open_session ui3_open_session

/* ---------- the sentence ---------- */
static void sentence(LabApp *a){
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,3);
    LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"WHAT YOU ASK")&&has_exact(&log,"Make")&&has_exact(&log,"so that"));free(log.items);   /* a project with no task opens on the sentence */
    LabResult r=lab_assistant_compose_check(a,NULL);CHECK(r.code&&!strcmp(r.message,"Choose what changes."));
    say_the_task(a,false,LAB_TASK_ENGINE_LOCAL);r=lab_assistant_compose_check(a,NULL);CHECK(r.code&&strstr(r.message,"Say which direction is safer"));   /* safer is the person's statement: never filled in */
    CHECK(AS(a)->compose.safer==0);
    say_the_task(a,true,LAB_TASK_ENGINE_LOCAL);LabTask task;r=lab_assistant_compose_check(a,&task);CHECK(!r.code);
    CHECK(task.sense==LAB_TASK_MINIMIZE&&task.target==LAB_TASK_OBJECTIVE_MASS&&task.variable[0].safer==LAB_TASK_SAFER_UP&&task.variable_count==1&&task.requirement_count==2);
    /* the suggested range holds the current value on its grid, with a step of about a hundredth and a half of it */
    LabQuantity q;CHECK(!lab_parameter_value(lab_project(a->editor),AS(a)->compose.param[0],&q).code);size_t k;CHECK(lab_task_index(&task.variable[0],q.value,&k)&&k==20);CHECK(lab_task_points(&task.variable[0])==51);
    /* the core's own refusal comes through in its own words: a step that does not divide the range */
    AS(a)->compose.step=7e-4;AS(a)->compose.range_set=true;r=lab_assistant_compose_check(a,&task);CHECK(r.code);char why[400];CHECK(!lab_task_fields_valid(&task,why,sizeof why)&&!strcmp(why,r.message));
    AS(a)->compose.step=2e-5;CHECK(!lab_assistant_compose_check(a,NULL).code);
    LabTextLog filled;capture(a,&filled);CHECK(has_exact(&filled,"t")&&has_exact(&filled,"as light as possible")&&has_exact(&filled,"larger")&&has_exact(&filled,"Delegate"));free(filled.items);
    press(a,"Details");LabTextLog details;capture(a,&details);CHECK(has_exact(&details,"Name")&&has_exact(&details,"Workers of one point"));free(details.items);
    press(a,"Details");
}

/* ---------- delegate, watch it work, decide ---------- */
static LabId delegate_and_wait(LabApp *a){
    LabResult r=lab_assistant_delegate(a);CHECK(!r.code);LabId id=r.id;CHECK(id&&lab_task_state(a->editor,id)==LAB_TASK_RUNNING);
    CHECK(lab_app_task_running(a,NULL)==id);CHECK(lab_assistant_view(a)==LAB_ASSISTANT_TASK&&lab_assistant_task(a)==id);
    /* the window works while the engine does: it draws, shows what is being tried and offers to cancel */
    unsigned shown=0;LabTextLog log;
    for(unsigned i=0;i<6000&&lab_task_state(a->editor,id)==LAB_TASK_RUNNING;i++){frames(a,1);nap(.002);if(i==3||i==120){capture(a,&log);if(has_exact(&log,"Working on this Mac")&&has_starting(&log,"Now ")&&has_exact(&log,"Cancel")){shown++;}free(log.items);}}
    CHECK(lab_task_state(a->editor,id)==LAB_TASK_PROPOSAL_READY);CHECK(shown>=1);
    CHECK(lab_app_unsaved(a));return id;
}
static void proposal_card(LabApp *a,LabId id,bool variant){
    const LabTaskRun *run=lab_task_run(a->editor,id);CHECK(run&&run->has_proposal&&run->attempts>=2&&(run->proposal_variant!=0)==variant);
    LabTextLog log;capture(a,&log);
    CHECK(has_exact(&log,"PROPOSAL"));
    char line[320];as_change_line(a,run,line,sizeof line);CHECK(strstr(line,"→")&&has_exact(&log,line));   /* R7: what is changed is read from the journal; its numbers are the core's */
    CHECK(has_prefix_of(&log,run->summary,18));                                                             /* the core's summary, as it came */
    CHECK(has_control(a,"Accept")&&has_control(a,"Reject")&&has_control(a,"Compare"));
    CHECK(has_exact(&log,"MEETS")&&greens(a)>0);                                                            /* the verdicts of the requirements, the core's */
    CHECK(has_starting(&log,"Verified")&&has_starting(&log,"Not verified"));                               /* R2: the scope is next to them */
    const LabTaskAttempt *prop=lab_task_attempt(a->editor,id,run->proposal_attempt);CHECK(prop&&prop->admissible);
    for(unsigned i=0;i<prop->count;i++)CHECK(has_exact(&log,lab_confidence_name((LabConfidence)prop->result[i].confidence))&&has_prefix_of(&log,prop->result[i].why_text,18));   /* R4: the word and the sentence together */
    CHECK(has_starting(&log,"Mass "));
    free(log.items);
}
static void decide(LabApp *a,LabId id){
    const LabTaskRun *run=lab_task_run(a->editor,id);LabId variant=run->proposal_variant;
    /* a run is about the model it began on: edit it and the proposal is out of date, said by the core, and cannot be accepted */
    LabId b=parameter_named(a,"b");LabParameter edited=*lab_parameter(lab_project(a->editor),b);strcpy(edited.expression,"21 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=b,.parameter=edited}).code);
    frames(a,3);LabAssistantRow rows[AS_ROWS];size_t n=lab_assistant_rows(a,rows,AS_ROWS);CHECK(n==1&&rows[0].stale&&!strcmp(rows[0].word,"Out of date")&&!rows[0].attention);
    LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"Out of date")&&has_exact(&log,"This run is out of date")&&!has_exact(&log,"Proposal ready"));free(log.items);
    LabResult refused=lab_assistant_accept(a,id);CHECK(refused.code);CHECK(lab_task_state(a->editor,id)==LAB_TASK_PROPOSAL_READY);
    CHECK(!lab_undo(a->editor).code);frames(a,3);n=lab_assistant_rows(a,rows,AS_ROWS);CHECK(!rows[0].stale&&rows[0].attention);   /* edited back, valid again */
    /* Compare: the Result chapter, in Compare, on the variant that was proposed */
    press(a,"Compare");CHECK(a->workspace==LAB_WORKSPACE_ANALYZE&&lab_result_variant(a)==variant&&lab_result_compare(a));
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,3);lab_assistant_select_task(a,id);frames(a,3);
    /* Accept: one undoable step; the baseline holds the proposal; the former baseline is a variant */
    uint64_t before=lab_project_revision(lab_project(a->editor));size_t variants=lab_variant_count(lab_project(a->editor));
    press(a,"Accept");CHECK(lab_task_state(a->editor,id)==LAB_TASK_ACCEPTED);CHECK(lab_task_proposal_in_baseline(a->editor,lab_task_run(a->editor,id)));CHECK(lab_project_revision(lab_project(a->editor))>before);CHECK(lab_variant_count(lab_project(a->editor))>=variants);
    capture(a,&log);CHECK(has_exact(&log,"APPLIED"));CHECK(has_prefix_of(&log,"Applied to the model. The former baseline is kept as a variant. Undo returns to the way it was.",20));CHECK(has_exact(&log,"In the model now"));CHECK(has_exact(&log,"Yes"));free(log.items);
    LabAssistantEvent ev[AS_EVENTS];size_t events=lab_assistant_events(a,ev,AS_EVENTS);CHECK(events==1&&ev[0].kind==LAB_EVENT_TASK_ACCEPTED&&ev[0].task==id&&ev[0].when>0&&strstr(ev[0].engine,"deterministic engine, no AI")&&strstr(ev[0].what,"→"));   /* A7: what, when, by which engine */
    capture(a,&log);CHECK(has_exact(&log,"HISTORY")&&has_starting(&log,"Applied · "));free(log.items);
    press(a,"Undo");   /* the toolbar's: the promotion was one step */
    CHECK(!lab_task_proposal_in_baseline(a->editor,lab_task_run(a->editor,id)));CHECK(lab_task_state(a->editor,id)==LAB_TASK_ACCEPTED);   /* the task records what happened */
    capture(a,&log);CHECK(has_exact(&log,"Applied, later undone")&&has_starting(&log,"No: the change was undone"));free(log.items);   /* ...and says it is not in the model */
    press(a,"Redo");CHECK(lab_task_proposal_in_baseline(a->editor,lab_task_run(a->editor,id)));
    capture(a,&log);CHECK(has_exact(&log,"Applied")&&has_exact(&log,"In the model now"));free(log.items);   /* A7: what was applied stays readable after the decision */
}
static void unsaved_and_closing(LabApp *a){
    CHECK(lab_app_unsaved(a));
    LabResult r=lab_app_open_project(a,"build/does-not-exist.lab");CHECK(r.code==LAB_CONFLICT&&strstr(r.message,"Save your changes"));
    CHECK(!lab_app_request_close(a));frames(a,3);LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"This project has unsaved changes")&&has_prefix_of(&log,"Edits of the model, and the runs and attempts of the Assistant, would be lost: they are kept in the project only when it is saved.",20));free(log.items);
    CHECK(has_control(a,"Save and close")&&has_control(a,"Close without saving")&&has_control(a,"Keep working"));
    press(a,"Keep working");CHECK(!a->quit&&lab_app_unsaved(a));
    a->save_requested=true;frames(a,2);CHECK(!lab_app_unsaved(a));CHECK(lab_app_request_close(a));   /* saved: nothing to ask */
}

/* ---------- cancel, and the journal is unsaved content that no revision counts ---------- */
static Analytic slow;static AnalyticBinding binding;static LabTaskEvaluator slow_evaluator;
static void cancelling(LabApp *a){
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,2);say_the_task(a,true,LAB_TASK_ENGINE_LOCAL);
    slow=(Analytic){.band=.005,.delay=60,.lambda_scale=1};slow_evaluator=support_evaluator(&slow,&binding);lab_assistant_use_evaluator(a,&slow_evaluator);
    /* the task exists and is saved: from here on only the journal moves */
    LabTask task;CHECK(!lab_assistant_compose_check(a,&task).code);LabResult created=lab_task_set(a->editor,&task);CHECK(!created.code);LabId id=created.id;
    a->save_requested=true;frames(a,2);CHECK(!lab_app_unsaved(a));uint64_t revision=lab_project_revision(lab_project(a->editor)),serial=lab_editor_content_serial(a->editor);
    CHECK(!lab_assistant_run(a,id).code);
    for(unsigned i=0;i<4000;i++){frames(a,1);const LabTaskRun *run=lab_task_run(a->editor,id);if(run&&run->attempts>=3)break;}
    const LabTaskRun *run=lab_task_run(a->editor,id);if(!run||run->attempts<3||lab_task_state(a->editor,id)!=LAB_TASK_RUNNING)fprintf(stderr,"run=%p attempts=%u state=%s note=%s\n",(void*)run,run?run->attempts:0,run?lab_task_state_name((LabTaskState)run->state):"-",run?run->note:"");
    CHECK(run&&run->attempts>=3&&lab_task_state(a->editor,id)==LAB_TASK_RUNNING);
    CHECK(lab_project_revision(lab_project(a->editor))==revision);                     /* no revision moved: the model is as it was... */
    CHECK(lab_editor_content_serial(a->editor)>serial&&lab_app_unsaved(a));            /* ...and the project is unsaved, because of what the engine recorded */
    LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"Unsaved"));free(log.items);
    press(a,"Cancel");CHECK(wait_state(a,id,LAB_TASK_CANCELLED,10)||lab_task_state(a->editor,id)==LAB_TASK_CANCELLED);
    run=lab_task_run(a->editor,id);CHECK(run->state==LAB_TASK_CANCELLED&&run->reason==LAB_TASK_CANCELLED_BY_USER&&run->attempts>=3&&!run->has_proposal);
    CHECK(lab_project_revision(lab_project(a->editor))==revision);                     /* a run that ends without a proposal creates no variant: still no revision */
    capture(a,&log);CHECK(has_exact(&log,"CANCELLED")&&has_exact(&log,"Cancelled")&&has_prefix_of(&log,run->note,10)&&has_exact(&log,"Run again as a copy"));free(log.items);   /* the core's words for it, the attempts kept */
    LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);CHECK(n==1&&ev[0].kind==LAB_EVENT_TASK_CANCELLED);
    CHECK(lab_app_unsaved(a));
    lab_assistant_use_evaluator(a,NULL);
}

/* ---------- an external agent, and the review of a draft ---------- */
static void external_agent(LabApp *a,bool automatic){
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,2);say_the_task(a,true,LAB_TASK_ENGINE_EXTERNAL);
    LabResult r=lab_assistant_delegate(a);CHECK(!r.code);LabId id=r.id;CHECK(lab_task_state(a->editor,id)==LAB_TASK_DRAFT);CHECK(lab_task(lab_project(a->editor),id)->engine==LAB_TASK_ENGINE_EXTERNAL);
    LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"Waiting for an agent to take it over")&&has_exact(&log,"Copy the API path")&&has_exact(&log,"Waiting for an agent")&&has_substring(&log,".sock"));free(log.items);
    CHECK(!lab_readable_set_auto_apply(a,automatic,false).code);
    uint64_t revision=lab_project_revision(lab_project(a->editor)),journal=lab_task_journal_serial(a->editor);
    size_t variants=lab_variant_count(lab_project(a->editor));
    char token[33];open_session(a,token,"scripted bisection agent (no language model)");
    char args[600];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"scripted-bisection-agent\",\"version\":\"1.0\"}",id);CHECK(!strstr(call(a,token,"task.claim",args),"\"error\""));
    CHECK(lab_task_state(a->editor,id)==LAB_TASK_RUNNING&&lab_task_run(a->editor,id)->engine==LAB_TASK_ENGINE_EXTERNAL);
    char identity[LAB_TASK_CLIENT];snprintf(identity,sizeof identity,"%s",lab_task_run(a->editor,id)->client);char declared[LAB_TASK_CLIENT+64];snprintf(declared,sizeof declared,"%s — declared by the client, not verified",identity);   /* what the client said, as it said it */
    capture(a,&log);CHECK(has_exact(&log,"An external agent is working")&&has_exact(&log,"An agent is working")&&has_prefix_of(&log,declared,24)&&has_exact(&log,"Stop it"));   /* R10 */
    CHECK(has_exact(&log,"Session 1 · External agent")&&has_exact(&log,"identity declared, not verified"));free(log.items);
    const LabRequirement *rq=lab_requirement(lab_project(a->editor),requirement_named(a,"Buckling factor at least 2"));LabId ladder=rq->evidence[0];
    CHECK(!strstr(call(a,token,"draft.create","{}"),"\"error\""));
    /* the agent tries two points of the grid; the window shows the attempts as they are recorded */
    unsigned points[2]={50,46};   /* a session admits two four-level studies: one point each */
    for(unsigned n=0;n<2;n++){
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"index\":[%u]}",id,points[n]);const char *point=call(a,token,"task.point",args);CHECK(!strstr(point,"\"error\""));
        const char *at=strstr(point,"\"parameter\":\"");CHECK(at);char parameter[32];sscanf(at+13,"%31[^\"]",parameter);at=strstr(point,"\"expression\":\"");CHECK(at);char expression[64];sscanf(at+14,"%63[^\"]",expression);
        snprintf(args,sizeof args,"{\"id\":\"%s\",\"expression\":\"%s\"}",parameter,expression);CHECK(!strstr(call(a,token,"parameter.set",args),"\"error\""));
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"compute\":\"cpu\"}",ladder);CHECK(!strstr(call(a,token,"verification.study.run",args),"\"error\""));
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"%s\",\"index\":[%u]}",id,identity,points[n]);CHECK(!strstr(call(a,token,"task.attempt.record",args),"\"error\""));
        frames(a,3);CHECK(lab_task_run(a->editor,id)->attempts==n+1);
        capture(a,&log);char count[24];snprintf(count,sizeof count,"WHAT IT TRIED · %u",n+1);CHECK(has_exact(&log,count));free(log.items);
    }
    /* what it changed, in words, from its own draft */
    lab_assistant_select_session(a,0);capture(a,&log);CHECK(has_exact(&log,"WHAT IT WOULD CHANGE")&&has_starting(&log,"Parameter t: 2 mm → 2.52 mm"));CHECK(has_exact(&log,"Reject")&&has_exact(&log,"Apply"));
    CHECK(has_prefix_of(&log,"External agent — declared by the client, not verified",20));free(log.items);
    /* it proposes the point it found: the core makes the variant and writes the summary */
    const LabTaskRun *run=lab_task_run(a->editor,id);unsigned best=run->attempts;for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(a->editor,id,i);if(x->admissible&&(best==run->attempts||x->value[0]<lab_task_attempt(a->editor,id,best)->value[0]))best=i;}
    CHECK(best<run->attempts);snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"%s\",\"attempt\":%u}",id,identity,best);CHECK(!strstr(call(a,token,"task.propose",args),"\"error\""));
    CHECK(lab_task_state(a->editor,id)==LAB_TASK_PROPOSAL_READY);lab_assistant_select_task(a,id);frames(a,2);proposal_card(a,id,automatic);
    CHECK(lab_task_journal_serial(a->editor)>journal&&!lab_task_proposal_in_baseline(a->editor,run));
    snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\"}",id);
    if(!automatic){
        CHECK(strstr(call(a,token,"task.proposal",args),"\"can_accept\":true"));
        CHECK(strstr(call(a,token,"task.accept",args),"PERMISSION_DENIED"));
        CHECK(strstr(call(a,token,"task.reject",args),"PERMISSION_DENIED"));
        CHECK(strstr(call(a,token,"draft.commit","{}"),"PERMISSION_DENIED"));
        CHECK(strstr(call(a,token,"project.save","{}"),"PERMISSION_DENIED"));
        frames(a,4);
        CHECK(lab_task_state(a->editor,id)==LAB_TASK_PROPOSAL_READY);
        CHECK(lab_project_revision(lab_project(a->editor))==revision&&lab_variant_count(lab_project(a->editor))==variants);
    }else{
        CHECK(lab_variant_count(lab_project(a->editor))==variants+1);
        CHECK(!strstr(call(a,token,"task.accept",args),"\"error\""));
        CHECK(lab_task_state(a->editor,id)==LAB_TASK_ACCEPTED&&lab_task_proposal_in_baseline(a->editor,run));
        return;
    }
    capture(a,&log);CHECK(has_prefix_of(&log,declared,24));free(log.items);
    /* the draft of the agent is the person's to review too: Reject leaves the live project alone and the words stay */
    lab_assistant_select_session(a,0);frames(a,3);LabQuantity before;CHECK(!lab_parameter_value(lab_project(a->editor),parameter_named(a,"t"),&before).code&&fabs(before.value-.002)<1e-9);
    press(a,"Reject");CHECK(!lab_parameter_value(lab_project(a->editor),parameter_named(a,"t"),&before).code&&fabs(before.value-.002)<1e-9);
    LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);CHECK(n>=1&&ev[0].kind==LAB_EVENT_SESSION_REJECTED&&strstr(ev[0].what,"Parameter t"));
    capture(a,&log);CHECK(has_exact(&log,"Rejected")&&has_exact(&log,"WHAT WAS REJECTED")&&has_starting(&log,"Parameter t: 2 mm → 2.52 mm"));free(log.items);
    /* A local save before review preserves the evidence without creating a variant. */
    CHECK(!lab_save(a->editor,a->path).code);
    LabEditor *copy=lab_editor_create();CHECK(copy&&!lab_load(copy,a->path).code);
    CHECK(lab_task_state(copy,id)==LAB_TASK_PROPOSAL_READY&&!lab_task_run(copy,id)->proposal_variant);
    CHECK(!lab_task_accept(copy,id).code&&lab_task_proposal_in_baseline(copy,lab_task_run(copy,id)));
    CHECK(!lab_undo(copy).code&&!lab_task_proposal_in_baseline(copy,lab_task_run(copy,id)));
    CHECK(lab_variant_count(lab_project(copy))==variants);lab_editor_destroy(copy);
    /* The two-pane Assistant makes the local decision, independently of the session. */
    lab_app_open_simple(a);lab_readable_set_tab(a,2);frames(a,2);
    lab_assistant_select_task(a,id);lab_assistant_pane_open(a,true);frames(a,3);
    CHECK(lab_readable_assistant_tab(a)&&lab_assistant_pane_detail(a)&&!lab_readable_auto_apply(a));
    press(a,"Accept");CHECK(lab_task_state(a->editor,id)==LAB_TASK_ACCEPTED);
    CHECK(lab_task_proposal_in_baseline(a->editor,run)&&lab_project_revision(lab_project(a->editor))>revision);
    n=lab_assistant_events(a,ev,AS_EVENTS);bool found=false;for(size_t i=0;i<n;i++){if(ev[i].kind==LAB_EVENT_TASK_ACCEPTED&&strstr(ev[i].engine,declared)){found=true;}}CHECK(found);
}
static void external_run(LabApp *a){
    /* An external task.run may evaluate a local task in Ask, but not install
       its results or variant. A local rejection leaves the model alone. */
    CHECK(!lab_readable_set_auto_apply(a,false,false).code);
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,2);
    say_the_task(a,true,LAB_TASK_ENGINE_LOCAL);
    LabTask task;CHECK(!lab_assistant_compose_check(a,&task).code);
    LabResult made=lab_task_set(a->editor,&task);CHECK(!made.code);
    char token[33],args[80];open_session(a,token,"evaluate only");
    uint64_t revision=lab_project_revision(lab_project(a->editor)),results=lab_results_serial(a->editor);
    snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\"}",made.id);
    CHECK(!strstr(call(a,token,"task.run",args),"\"error\""));
    CHECK(strstr(call(a,token,"task.cancel",args),"PERMISSION_DENIED"));
    CHECK(wait_state(a,made.id,LAB_TASK_PROPOSAL_READY,30));
    CHECK(!lab_task_run(a->editor,made.id)->proposal_variant);
    CHECK(lab_results_serial(a->editor)==results);
    lab_assistant_select_task(a,made.id);frames(a,3);press(a,"Reject");
    CHECK(lab_task_state(a->editor,made.id)==LAB_TASK_REJECTED);
    CHECK(lab_project_revision(lab_project(a->editor))==revision);
    /* Saving a candidate as a variant changes only the working draft. */
    size_t variants=lab_variant_count(lab_project(a->editor));
    CHECK(!strstr(call(a,token,"draft.create","{}"),"\"error\""));
    snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"expression\":\"2.5 mm\"}",parameter_named(a,"t"));
    CHECK(!strstr(call(a,token,"parameter.set",args),"\"error\""));
    const char *reply=call(a,token,"draft.save_as_variant","{\"name\":\"Review this point\"}");
    CHECK(!strstr(reply,"\"error\"")&&strstr(reply,"Ask")&&strstr(reply,"draft.diff"));
    CHECK(strstr(call(a,token,"draft.diff","{}"),"\"record\":\"variant\""));
    CHECK(strstr(call(a,token,"draft.commit","{}"),"Do not retry"));
    CHECK(lab_project_revision(lab_project(a->editor))==revision&&lab_variant_count(lab_project(a->editor))==variants);
}
static void agent_applies(LabApp *a){
    char token[33];open_session(a,token,"an agent that adds a part");size_t session=lab_agent_session_count(lab_app_agent_host(a))-1;
    CHECK(!strstr(call(a,token,"draft.create","{}"),"\"error\""));CHECK(!strstr(call(a,token,"part.create","{\"name\":\"Bracket made by an agent\"}"),"\"error\""));
    size_t entities=lab_entity_count(lab_project(a->editor));lab_assistant_select_session(a,session);frames(a,4);
    LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"WHAT IT WOULD CHANGE")&&has_substring(&log,"Bracket made by an agent")&&has_exact(&log,"Draft ready"));free(log.items);
    press(a,"Apply");CHECK(lab_entity_count(lab_project(a->editor))==entities+1);   /* one undoable change */
    frames(a,3);capture(a,&log);CHECK(has_exact(&log,"Applied")&&has_exact(&log,"WHAT WAS APPLIED")&&has_substring(&log,"Bracket made by an agent"));free(log.items);   /* A7: after Apply the changes do not disappear */
    LabAssistantEvent ev[AS_EVENTS];size_t n=lab_assistant_events(a,ev,AS_EVENTS);CHECK(n>=1&&ev[0].kind==LAB_EVENT_SESSION_APPLIED&&ev[0].session==session&&strstr(ev[0].what,"Bracket made by an agent"));
    press(a,"Undo");CHECK(lab_entity_count(lab_project(a->editor))==entities);
}

/* ---------- the settings ---------- */
static void settings(LabApp *a){
    unsetenv("OPENAI_API_KEY");lab_app_open_chapter(a,LAB_CHAPTER_MODEL);frames(a,2);
    lab_ui_overlay_open(&a->ui,lab_id("settings"),LAB_LAYER_POPOVER,false);frames(a,3);LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"ASSISTANT")&&has_exact(&log,"Assistant settings (advanced)"));free(log.items);
    press(a,"Assistant settings (advanced)");CHECK(lab_assistant_settings_is_open(a));
    /* ui6 (the owner's review): short labelled rows; what leaves this Mac is the row "Sends" in a few words and in full in its tooltip */
    capture(a,&log);CHECK(has_exact(&log,"Assistant settings")&&has_exact(&log,"AGENT")&&has_exact(&log,"None")&&has_exact(&log,"API")&&has_exact(&log,"Sends")&&has_exact(&log,"Copy"));free(log.items);
    press(a,"OpenAI");capture(a,&log);CHECK(has_exact(&log,"To OpenAI (https)")&&has_exact(&log,"Model")&&has_exact(&log,"Not configured"));free(log.items);
    {LabRect r;CHECK(lab_node_rect_named(a->overlay_tree,"leaves",0,&r));lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=r.x+r.w-8,.y=r.y+r.h*.5f});frames(a,2);a->ui.hover_since-=5;capture(a,&log);
     CHECK(has_prefix_of(&log,"Experimental. The goal, a compact summary of the project and the result of every call leave this Mac for OpenAI (https). It needs a model name and OPENAI_API_KEY in the environment: the key is never stored in the project or on a command line. Not tested against the live service.",24));free(log.items);
     lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=1,.y=1});frames(a,2);}
    size_t sessions=lab_agent_session_count(lab_app_agent_host(a));press(a,"Run");   /* no model and no key: nothing is started, and it is said */
    CHECK(lab_agent_session_count(lab_app_agent_host(a))==sessions);capture(a,&log);CHECK(has_starting(&log,"Credentials are not configured"));free(log.items);
    press(a,"External");capture(a,&log);CHECK(has_exact(&log,"Nothing"));free(log.items);
    press(a,"Close");CHECK(!lab_assistant_settings_is_open(a));
}
/* a run whose points could not be judged, from the persisted journal of the demo: no solve, the core's words and nothing green */
static void persisted(const char *demo){
    LabApp *a=open_copy(demo,"demo");lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,3);
    LabAssistantRow rows[AS_ROWS];size_t n=lab_assistant_rows(a,rows,AS_ROWS);CHECK(n==2);CHECK(rows[0].phase==LAB_TASK_PROPOSAL_READY&&rows[1].phase==LAB_TASK_NO_SOLUTION&&rows[1].reason==LAB_TASK_NOT_DETERMINABLE);
    CHECK(!lab_app_unsaved(a));   /* a reopened project is as it was saved: the recovery of the journal is not a change */
    LabTextLog log;capture(a,&log);CHECK(has_exact(&log,"Proposal ready")&&has_exact(&log,"Not determinable"));
    const LabTaskRun *good=lab_task_run(a->editor,rows[0].id);CHECK(has_prefix_of(&log,good->summary,18));free(log.items);
    lab_assistant_select_task(a,rows[1].id);capture(a,&log);const LabTaskRun *none=lab_task_run(a->editor,rows[1].id);
    CHECK(has_exact(&log,"NOT_DETERMINABLE")&&has_prefix_of(&log,none->summary,30));CHECK(strstr(none->summary,"NOT evidence that no solution exists"));   /* R9: the core's text, with its precision */
    CHECK(greens(a)==0);free(log.items);                                                                                                          /* R3: nothing here is a verdict that is met */
    for(unsigned i=0;i<none->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(a->editor,none->definition.id,i);CHECK((as_attempt_look(x)==LAB_LOOK_MEETS)==x->admissible);}   /* R8 */
    lab_app_destroy(a);free(a);
}
static void rules_of_looks(void){
    LabTaskAttempt x={.count=2};x.result[0].verdict=LAB_VERDICT_MEETS;x.result[1].verdict=LAB_VERDICT_UNDETERMINED;CHECK(as_attempt_look(&x)==LAB_LOOK_UNDETERMINED);   /* R8: undetermined is never a success, whatever the other requirement says */
    x.admissible=true;CHECK(as_attempt_look(&x)==LAB_LOOK_MEETS);x.admissible=false;x.result[1].verdict=LAB_VERDICT_FAILS;CHECK(as_attempt_look(&x)==LAB_LOOK_FAILS);
    x.failed=true;CHECK(as_attempt_look(&x)==LAB_LOOK_NOT_EVALUATED);   /* a solve that failed is not judged: never "failed", never "met" */
}
#include "ui_state.h"
int main(int argc,char **argv){
    lab_test_ui_state();
    const char *demo=argc>1?argv[1]:"build/ui_layout_demo.lab";atexit(cleanup);
    rules_of_looks();persisted(demo);
    LabApp *a=open_copy("tests/fixtures/task/strip.lab","strip");
    sentence(a);LabId id=delegate_and_wait(a);proposal_card(a,id,true);decide(a,id);unsaved_and_closing(a);
    lab_app_destroy(a);free(a);
    a=open_copy("tests/fixtures/task/strip.lab","slow");cancelling(a);lab_app_destroy(a);free(a);
    a=open_copy("tests/fixtures/task/strip.lab","agent");{char socket[64];snprintf(socket,sizeof socket,"tmp/labui3-%d.sock",(int)getpid());ui3_listen(a,socket);}external_agent(a,false);
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);frames(a,2);agent_applies(a);settings(a);
    lab_app_destroy(a);free(a);
    a=open_copy("tests/fixtures/task/strip.lab","automatic");{char socket[64];snprintf(socket,sizeof socket,"tmp/labui3auto-%d.sock",(int)getpid());ui3_listen(a,socket);}external_agent(a,true);
    lab_app_destroy(a);free(a);
    a=open_copy("tests/fixtures/task/strip.lab","evaluate");external_run(a);
    lab_app_destroy(a);free(a);
    printf("PASS: the Assistant chapter on real solves: sentence, run in the background, proposal, compare, accept and undo, cancel, unsaved journal, external agent, review of a draft, settings, %d assertions\n",checks);
    return 0;
}
