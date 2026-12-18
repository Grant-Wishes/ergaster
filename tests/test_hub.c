/* UI-2: the results archive, the solves in the background and the questions, on real (small) solves. What it proves: a question made from a part is complete and solves; the verdicts come from the
   core and follow the definition (an edit makes the result stale, editing it back makes it valid again); a variant has its own cells and "missing" until solved; cancelling publishes nothing; a
   result is filed under the hash of its definition; the archive hands the right results to lab_requirement_evaluate; the window keeps drawing frames while a job runs. */
#include "../src/app/app.h"
#include "../src/app/questions.h"
#include "lab/nonlinear.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static void run(LabEditor *e,const char *line){char out[1024];LabResult r=lab_console(e,line,out,sizeof out);if(r.code){fprintf(stderr,"%s -> %s\n",line,r.message);exit(1);}}
static void nap(double seconds){struct timespec t={(time_t)seconds,(long)((seconds-(time_t)seconds)*1e9)};nanosleep(&t,NULL);}
/* Draws frames (as the window does) until the question has no unfinished job; returns the longest frame in ms. */
static double wait_for(LabApp *a,LabId question,double limit_seconds){
    double started=lab_monotonic_seconds();a->frame_ms_max=0;
    while(lab_hub_active(a,question)&&lab_monotonic_seconds()-started<limit_seconds){lab_app_frame(a,1280,800);nap(.016);}
    CHECK(!lab_hub_active(a,question));return a->frame_ms_max;
}
static const LabRequirementOutcome *outcome_of(LabApp *a,LabId requirement){
    const LabVerdicts *v=lab_hub_verdicts(a);const LabProject *p=lab_project(a->editor);
    for(size_t i=0;i<lab_requirement_count(p);i++)if(lab_requirement_at(p,i)->id==requirement&&i<v->count)return &v->outcomes[i];
    return NULL;
}
#include "ui_state.h"
int main(void){
    lab_test_ui_state();
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));
    LabEditor *e=a->editor;
    run(e,"begin");run(e,"part.create \"Bar\"");run(e,"param.set 1 L length \"250 mm\"");run(e,"param.set 1 w length \"20 mm\"");run(e,"param.set 1 t length \"2 mm\"");
    run(e,"sketch.create 1 YZ \"Section\"");run(e,"sketch.rect 5 \"-w/2\" \"-t/2\" \"w\" \"t\"");run(e,"feature.extrude 5 L \"Bar\"");run(e,"commit");
    CHECK(!lab_cad_update(a->cad,lab_project(e)).code);a->selected=1;
    const LabProject *p=lab_project(e);

    /* a question made from the part: material, support and load are in place, the limit and the evidence too */
    LabId buckling=0,statics=0,modal=0;
    CHECK(!lab_question_create(a,LAB_Q_BUCKLING,lab_question_default_part(a),&buckling).code&&buckling);
    LabQuestion q;CHECK(lab_question(a,buckling,&q));
    CHECK(q.kind==LAB_Q_BUCKLING&&q.step==LAB_STEP_RUN&&q.supports==1&&q.loads==1&&q.requirement&&q.evidence&&q.idealized);
    CHECK(!lab_question_create(a,LAB_Q_STATIC,1,&statics).code&&!lab_question_create(a,LAB_Q_MODAL,1,&modal).code);
    CHECK(lab_question(a,modal,&q)&&q.step==LAB_STEP_RUN&&!q.requirement&&q.loads==0);   /* a vibration has no load, and no limit until the person gives one */
    CHECK(lab_question_create(a,LAB_Q_NONLINEAR,1,NULL).code);                         /* a nonlinear path follows a buckling question */
    CHECK(lab_structural_study_count(lab_project(e))==3);const size_t base_studies=3;(void)base_studies;
    /* one undo takes back a whole question (the transaction) */
    CHECK(!lab_undo(e).code&&lab_structural_study_count(lab_project(e))==2);CHECK(!lab_redo(e).code&&lab_structural_study_count(lab_project(e))==3);
    CHECK(!lab_question_set_limit(a,modal,100).code&&lab_question(a,modal,&q)&&q.requirement);
    double v[3];CHECK(lab_question_force(lab_project(e),buckling,v)==1000&&v[0]==-1000);
    CHECK(!lab_question_set_force(a,buckling,2500).code&&lab_question_force(lab_project(e),buckling,v)==2500);

    /* before anything is solved: NOT_EVALUATED, and the question says what is missing */
    LabQuestion before;CHECK(lab_question(a,buckling,&before));
    const LabRequirementOutcome *o=outcome_of(a,before.requirement);CHECK(o&&o->verdict==LAB_VERDICT_NOT_EVALUATED);CHECK(!before.has_result&&!before.stale);

    /* the solve in the background: the window keeps drawing; the result is filed under the definition it was computed on */
    CHECK(!lab_hub_solve_question(a,buckling,0).code);CHECK(lab_hub_active(a,buckling)>=1);
    CHECK(lab_hub_solve_question(a,buckling,0).code==LAB_CONFLICT);   /* already running */
    double worst=wait_for(a,buckling,240);
    printf("longest frame while the buckling question ran: %.1f ms\n",worst);
    CHECK(worst<250);
    LabId finished=lab_hub_take_finished(a);CHECK(finished==buckling&&lab_hub_take_finished(a)==0);
    uint64_t hash=lab_hub_live_hash(a);
    CHECK(lab_hub_structural(a,buckling,hash)&&lab_hub_evidence(a,before.evidence,hash)&&lab_hub_result_count(a)==2);
    o=outcome_of(a,before.requirement);CHECK(o&&o->verdict!=LAB_VERDICT_NOT_EVALUATED);
    printf("verdict after the ladder: %s, %s\n",lab_verdict_name(o->verdict),lab_confidence_name(o->confidence));
    CHECK(o->cases[0].title[0]&&o->cases[0].confidence_text[0]&&o->cases[0].scope.not_verified_count>0);
    CHECK(lab_question(a,buckling,&q)&&q.has_result&&q.step==LAB_STEP_DONE&&q.judged);

    /* an edit that changes the definition makes the result stale at the moment it is judged; the edit undone makes it valid again */
    LabId L=0;for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"L"))L=lab_parameter_at(p,i)->id;
    CHECK(L);LabParameter edited=*lab_parameter(p,L);strcpy(edited.expression,"260 mm");
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=L,.parameter=edited}).code);
    o=outcome_of(a,before.requirement);CHECK(o&&o->verdict==LAB_VERDICT_NOT_EVALUATED&&o->cases[0].stale);
    CHECK(lab_question(a,buckling,&q)&&q.stale&&!q.has_result);
    CHECK(!lab_undo(e).code);o=outcome_of(a,before.requirement);CHECK(o&&o->verdict!=LAB_VERDICT_NOT_EVALUATED&&!o->cases[0].stale);
    CHECK(lab_hub_live_hash(a)==hash);

    /* a limit edit never stales a result */
    CHECK(!lab_question_set_limit(a,buckling,1e-3).code);o=outcome_of(a,before.requirement);CHECK(o&&o->verdict==LAB_VERDICT_MEETS&&!o->cases[0].stale);
    CHECK(!lab_question_set_limit(a,buckling,1e9).code);o=outcome_of(a,before.requirement);CHECK(o&&o->verdict==LAB_VERDICT_FAILS);

    /* a variant: its own cells, "missing" until it is solved; solved in the background for ITS definition */
    LabCommand vc={.kind=LAB_SET_VARIANT,.variant={.version=LAB_VARIANT_VERSION,.count=1}};vc.variant.parameter[0]=L;strcpy(vc.variant.expression[0],"300 mm");strcpy(vc.variant.name,"Longer bar");
    LabResult made=lab_apply(e,&vc);CHECK(!made.code&&made.id);LabId variant=made.id;
    const LabRequirement *rq=lab_requirement(lab_project(e),before.requirement);LabRequirementOutcome ov;
    CHECK(!lab_hub_evaluate(a,rq,variant,true,&ov).code&&ov.verdict==LAB_VERDICT_NOT_EVALUATED&&ov.cases[0].why==LAB_WHY_NO_RESULT);
    CHECK(!lab_hub_solve_question(a,buckling,variant).code);wait_for(a,buckling,240);CHECK(lab_hub_take_finished(a)==buckling);
    const LabProject *vp;uint64_t vhash;CHECK(!lab_hub_variant_view(a,variant,&vp,&vhash).code&&vhash!=hash);
    CHECK(lab_hub_structural(a,buckling,vhash)&&lab_hub_structural(a,buckling,hash)&&lab_hub_result_count(a)==4);
    CHECK(!lab_hub_evaluate(a,rq,variant,true,&ov).code&&ov.verdict!=LAB_VERDICT_NOT_EVALUATED);
    CHECK(!lab_hub_evaluate(a,rq,0,true,&ov).code&&ov.verdict!=LAB_VERDICT_NOT_EVALUATED);   /* the baseline's own results are still there */
    /* promoting the variant makes the baseline the variant's definition: the variant's results are the baseline's results, no solve needed */
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=variant,.other=1}).code);
    CHECK(lab_hub_live_hash(a)==vhash);o=outcome_of(a,before.requirement);CHECK(o&&o->verdict!=LAB_VERDICT_NOT_EVALUATED&&!o->cases[0].stale);
    CHECK(!lab_undo(e).code);CHECK(lab_hub_live_hash(a)==hash);

    /* adding a study changes the definition (the hash covers every structural record): the answers computed before are out of date until they run again, and the test says so */
    /* a nonlinear path follows the buckling question: same part, support and load as a shell, aimed at 1.5 times the factor */
    {LabId path=0;uint64_t before_hash=lab_hub_live_hash(a);LabResult r=lab_question_follow_buckling(a,buckling,&path);if(r.code)fprintf(stderr,"follow: %s\n",r.message);CHECK(!r.code&&path);CHECK(lab_hub_live_hash(a)!=before_hash);{const LabRequirementOutcome *stale=outcome_of(a,before.requirement);CHECK(stale&&stale->verdict==LAB_VERDICT_NOT_EVALUATED&&stale->cases[0].stale);}LabQuestion pq;CHECK(lab_question(a,path,&pq)&&pq.kind==LAB_Q_NONLINEAR&&pq.step==LAB_STEP_RUN&&pq.loads==1&&pq.supports==1&&!pq.requirement);
        const LabStructuralNonlinear *nl=NULL;for(size_t i=0;i<lab_structural_nonlinear_count(lab_project(e));i++)if(lab_structural_nonlinear_at(lab_project(e),i)->study==path)nl=lab_structural_nonlinear_at(lab_project(e),i);
        CHECK(nl&&nl->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH&&nl->arc_lambda_target>0);
        double started=lab_monotonic_seconds();CHECK(!lab_hub_solve_question(a,path,0).code);wait_for(a,path,300);
        const LabStructuralResult *pr=lab_hub_structural(a,path,lab_hub_live_hash(a));printf("nonlinear path of the bar: %s in %.1f s, %s\n",pr&&pr->nonlinear?lab_nonlinear_termination_name(pr->nonlinear->termination):"no result",lab_monotonic_seconds()-started,pr&&pr->nonlinear&&pr->nonlinear->complete?"complete":"not complete");
        CHECK(pr&&pr->nonlinear&&pr->nonlinear->increment_count>0);
        CHECK(lab_hub_take_finished(a)==path);}
    /* cancelling publishes nothing and leaves the archive as it was */
    size_t count=lab_hub_result_count(a);uint64_t generation=lab_hub_generation(a);
    CHECK(!lab_hub_solve_question(a,statics,0).code);lab_hub_cancel_question(a,statics);
    double start=lab_monotonic_seconds();while(lab_hub_active(a,statics)&&lab_monotonic_seconds()-start<30){lab_app_frame(a,1280,800);nap(.01);}
    CHECK(!lab_hub_active(a,statics));
    LabSolveInfo failure;CHECK(lab_hub_last_failure(a,statics,&failure)&&failure.state==LAB_JOB_CANCELLED);
    CHECK(lab_hub_take_finished(a)==0);   /* a cancelled question never opens the result */
    CHECK(lab_hub_result_count(a)==count&&lab_hub_generation(a)==generation);

    /* the archive is bounded, and replacing a result of the same definition does not grow it */
    CHECK(lab_hub_result_count(a)<=LAB_ARCHIVE_CAPACITY);
    lab_hub_reset(a);CHECK(lab_hub_result_count(a)==0);o=outcome_of(a,before.requirement);CHECK(o&&o->verdict==LAB_VERDICT_NOT_EVALUATED);
    lab_app_destroy(a);free(a);
    printf("PASS: hub, %d checks\n",checks);return 0;
}
