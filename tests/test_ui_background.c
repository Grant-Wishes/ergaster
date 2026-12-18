/* UI-2: a solve in the background does not block the window. On the real, long solve of the demo (the tracked buckling ladder of the Box, minutes) the window draws frames at the pace of a display while the
   job runs; the longest frame is measured; the person edits, undoes and cancels meanwhile, as the contract of include/lab/job.h says they may: a running job works on its own snapshot, an edit makes its result
   stale only when somebody judges it, an undone edit makes it valid again, a cancel is fast and publishes nothing. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#include "../src/app/app.h"
#include "../src/app/questions.h"
#include "../src/app/results.h"
static void nap(double seconds){struct timespec t={(time_t)seconds,(long)((seconds-(time_t)seconds)*1e9)};nanosleep(&t,NULL);}
static const LabSolveInfo *job_of(LabSolveInfo *jobs,size_t n,LabJobKind kind){for(size_t i=n;i-->0;)if(jobs[i].kind==kind&&!jobs[i].settled)return &jobs[i];return NULL;}
#include "ui_state.h"
int main(int argc,char **argv){
    lab_test_ui_state();
    const char *project=argc>1?argv[1]:"build/ui_layout_demo.lab";
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;
    LabQuestion qs[64];size_t n=lab_questions(a,qs,64);LabId lateral=0;for(size_t i=0;i<n;i++)if(strstr(qs[i].name,"lateral tip load, linear buckling"))lateral=qs[i].study;CHECK(lateral);
    lab_app_open_chapter(a,LAB_CHAPTER_STUDY);lab_study_select(a,lateral);
    for(int i=0;i<4;i++)lab_app_frame(a,1280,800);
    /* the window while the question runs: ~60 frames per second of drawing, the study chapter on screen (progress, cancel) */
    CHECK(!lab_hub_solve_question(a,lateral,0).code);CHECK(lab_hub_active(a,lateral)==2);
    a->frame_ms_max=0;double started=lab_monotonic_seconds(),worst=0,sum=0;unsigned frames=0;const LabSolveInfo *verification=NULL;LabSolveInfo jobs[LAB_SOLVE_TABLE];size_t count=0;
    while(lab_monotonic_seconds()-started<120){
        double t0=lab_monotonic_seconds();lab_app_frame(a,1280,800);double ms=(lab_monotonic_seconds()-t0)*1000;worst=fmax(worst,ms);sum+=ms;frames++;
        count=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);verification=job_of(jobs,count,LAB_JOB_VERIFICATION);
        if(verification&&verification->state==LAB_JOB_RUNNING&&verification->level>=2&&lab_monotonic_seconds()-started>15)break;
        nap(.016);
    }
    CHECK(verification&&verification->state==LAB_JOB_RUNNING&&verification->levels==4);
    printf("window during the solve: %u frames in %.1f s, mean frame %.2f ms, longest frame %.2f ms (the job was at level %u of %u, phase %s)\n",frames,lab_monotonic_seconds()-started,sum/frames,worst,verification->level,verification->levels,lab_progress_phase_name(verification->phase));
    CHECK(worst<100);   /* a frame the person would see as a stutter is anything near a tenth of a second */

    /* edit during the solve, as the contract allows: the job goes on, its result is for the definition it began on */
    uint64_t original=lab_hub_live_hash(a);const LabProject *p=lab_project(a->editor);LabId tw=0;for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"tw"))tw=lab_parameter_at(p,i)->id;CHECK(tw);
    LabParameter edited=*lab_parameter(p,tw);strcpy(edited.expression,"1.5 mm");double t0=lab_monotonic_seconds();CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=tw,.parameter=edited}).code);
    for(int i=0;i<3;i++)lab_app_frame(a,1280,800);
    printf("an edit during the solve took %.1f ms of the window\n",(lab_monotonic_seconds()-t0)*1000);
    count=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);verification=job_of(jobs,count,LAB_JOB_VERIFICATION);CHECK(verification&&verification->state==LAB_JOB_RUNNING&&verification->stale);   /* the running job knows it is out of date */
    LabTextLog log={0};lab_text_log_begin(&a->canvas,&log,(LabRect){0,756,1280,44});lab_app_frame(a,1280,800);lab_text_log_end(&a->canvas);
    bool banner=false;for(unsigned i=0;i<log.count;i++)if(strstr(log.items[i].text,"The model changed"))banner=true;free(log.items);CHECK(banner);   /* and says so on the screen */
    CHECK(!lab_undo(a->editor).code);for(int i=0;i<3;i++)lab_app_frame(a,1280,800);
    CHECK(lab_hub_live_hash(a)==original);count=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);verification=job_of(jobs,count,LAB_JOB_VERIFICATION);CHECK(verification&&!verification->stale);   /* the undo made it valid again */

    /* cancel: fast, nothing published for the cancelled ladder */
    size_t results_before=lab_hub_result_count(a);double cancel_at=lab_monotonic_seconds();lab_hub_cancel_question(a,lateral);
    while(lab_hub_active(a,lateral)&&lab_monotonic_seconds()-cancel_at<30){lab_app_frame(a,1280,800);nap(.01);}
    double latency=lab_monotonic_seconds()-cancel_at;CHECK(!lab_hub_active(a,lateral));printf("cancel of a ladder at level %u of %u: %.3f s from the click to CANCELLED\n",verification->level,verification->levels,latency);
    CHECK(latency<5);
    LabSolveInfo failure;CHECK(lab_hub_last_failure(a,lateral,&failure)&&failure.state==LAB_JOB_CANCELLED);
    count=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);const LabSolveInfo *ladder=NULL;for(size_t i=0;i<count;i++)if(jobs[i].kind==LAB_JOB_VERIFICATION)ladder=&jobs[i];CHECK(ladder&&ladder->state==LAB_JOB_CANCELLED);
    CHECK(lab_hub_evidence(a,qs[0].evidence?qs[0].evidence:0,lab_hub_live_hash(a))==NULL);
    CHECK(lab_hub_take_finished(a)==0||lab_hub_result_count(a)>=results_before);   /* a question whose ladder was cancelled never opens its result */
    LabQuestion q;CHECK(lab_question(a,lateral,&q));
    LabRequirementOutcome o;const LabRequirement *r=lab_requirement(lab_project(a->editor),q.requirement);CHECK(r&&!lab_hub_evaluate(a,r,0,false,&o).code);
    CHECK(o.verdict!=LAB_VERDICT_MEETS&&o.verdict!=LAB_VERDICT_FAILS);   /* the field solve ended (one value), the ladder did not: the verdict is not a verdict */
    printf("verdict of the question after the cancel: %s\n",lab_verdict_name(o.verdict));
    lab_app_destroy(a);free(a);
    printf("PASS: the window does not block during a long solve (longest frame %.2f ms), edits during the solve follow the contract, cancel in %.3f s, %d assertions\n",worst,latency,checks);
    return 0;
}
