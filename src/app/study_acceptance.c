#include "app.h"
#include "questions.h"
#include "results.h"
#include "nonlinear_curves_view.h"
#include "lab/nonlinear.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Native acceptance of the Study and Result chapters on the real window (UI-2). It replaces the acceptance of the old structural panel and drives the new surfaces as a person would:
   PART 1, the scenario of the brief, end to end: demo Box -> the question of lateral buckling -> run in the background (the window keeps drawing; the longest wait between two frames is measured) ->
   the answer with its verdict from the core -> the variant of 1.6 mm walls, solved in the background -> side by side -> promotion -> undo.
   PART 2, the equilibrium-path chart of the nonlinear results, with the honesty of its endings (the checks of the Mac cycle, now inside the Result chapter).
   The ladders of the demo are the real ones (seven minutes for each definition on this Mac); the scenario uses the same ladders at three coarser levels (9, 4.5 and 2.25 mm): the same physics and
   the same verdicts, about a hundred seconds each. */
static void check(LabApp *a,bool ok,const char *message){a->acceptance_checks++;printf("%s study acceptance: %s\n",ok?"PASS":"FAIL",message);if(!ok)a->failed=true;}
static bool find(LabApp *a,const char *label){return lab_ui_find(&a->ui,label,0,&(LabRect){0});}
static bool find_suffix(LabApp *a,const char *suffix,char *out,size_t cap){
    size_t n=strlen(suffix);for(unsigned i=0;i<a->ui.control_count;i++){const char *l=a->ui.controls[i].label;size_t m=strlen(l);if(m>=n&&!strcmp(l+m-n,suffix)&&a->ui.controls[i].visible){snprintf(out,cap,"%s",l);return true;}}return false;
}
/* A click changes the surface: its new controls are in the registry one frame later, so the script waits one frame after every click (the registry is the one the previous frame drew). */
static unsigned pause;
static void press(LabApp *a,const char *label,unsigned field){lab_acceptance_control(a,label,field);pause=1;}
static LabId study_named(LabApp *a,const char *part){LabQuestion q[64];size_t n=lab_questions(a,q,64);for(size_t i=0;i<n;i++)if(strstr(q[i].name,part))return q[i].study;return 0;}
static const LabRequirement *requirement_of(LabApp *a,LabId study){return lab_question_requirement(lab_project(a->editor),study,NULL);}
static bool outcome(LabApp *a,LabId study,LabId variant,LabRequirementOutcome *o){const LabRequirement *r=requirement_of(a,study);return r&&!lab_hub_evaluate(a,r,variant,variant!=0,o).code;}
static void edit_field(LabApp *a,const char *text){
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='A',.ctrl=true});for(const char *p=text;*p;p++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*p});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});
}
static LabId strip_study(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_structural_study_count(p);i++)if(!strcmp(lab_structural_study_at(p,i)->name,name))return lab_structural_study_at(p,i)->id;return 0;}
/* A result of the demo strips, solved here on the CPU (not through the window) and filed like a result of the background; mode 1 a partial path (a capacity of attempted increments), mode 2 the same strip
   under load control through the critical load. The settings stay as the result was computed with: a result belongs to its definition. */
static void strip_result(LabApp *a,const char *name,unsigned mode){
    LabId study=strip_study(a,name);check(a,study!=0,"demo strip exists");if(!study)return;
    const LabProject *p=lab_project(a->editor);const LabStructuralNonlinear *found=NULL;for(size_t i=0;i<lab_structural_nonlinear_count(p);i++)if(lab_structural_nonlinear_at(p,i)->study==study)found=lab_structural_nonlinear_at(p,i);
    check(a,found!=NULL,"demo nonlinear settings exist");if(!found)return;LabStructuralNonlinear n=*found;
    if(mode==1){n.increments=5;n.arc_branch_switch=0;n.arc_lambda_target=3;lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=found->id,.structural_nonlinear=n});}
    if(mode==2){n.control=LAB_NONLINEAR_CONTROL_PATH;n.arc_lambda_target=0;n.arc_branch_switch=0;n.increments=2000;n.initial_step=.1;n.maximum_step=.25;
        lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=found->id,.structural_nonlinear=n});lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=0,.load=1.3}});}
    LabStructuralResult *r=NULL;LabResult status=lab_structural_solve_compute(lab_project(a->editor),a->cad,study,NULL,NULL,LAB_COMPUTE_CPU,&r);check(a,!status.code&&r&&r->nonlinear,status.code?status.message:"strip result solved");
    if(!status.code&&r)check(a,!lab_hub_adopt_structural(a,r,0).code,"strip result filed");
    lab_result_select(a,study);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=a->width*.5f,.y=a->height-4});   /* park the pointer: no tooltip stands in a screenshot */
}
void lab_study_acceptance_tick(LabApp *a){
    static char demo_path[96];
    static unsigned stage;static LabId lateral,variant;static uint64_t baseline_hash,variant_hash;static size_t variants_before;static double last_tick,longest_gap,solve_started;static unsigned frames_in_solve;static LabThemeMode theme;static size_t questions_before;static LabId created;
    if(a->failed){a->quit=true;return;}
    if(lab_acceptance_resizing(a))return;   /* v0.1: the window manager resized the window this frame: the controls are elsewhere (acceptance.c) */
    if(pause){pause--;return;}
    double now=lab_monotonic_seconds();double gap=last_tick?now-last_tick:0;last_tick=now;
    const double long_wait=1500;   /* frames of a solve, in seconds, before the scenario gives up */
    LabRequirementOutcome o;char label[160];
    switch(stage++){
    /* ---------- PART 1 ---------- */
    case 0:{bool copied=lab_acceptance_project(demo_path,true,false);check(a,copied,"copy of the demo project");if(!copied)return;
        a->saved_serial=lab_editor_content_serial(a->editor);LabResult r=lab_app_open_project(a,demo_path);check(a,!r.code,r.message);break;}
    case 1:{unsigned n=0;const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_verification_study_count(p);i++){LabVerificationDefinition v=*lab_verification_study_at(p,i);if(v.metric!=6)continue;v.levels=3;v.initial=.009;check(a,!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_VERIFICATION,.id=v.id,.verification=v}).code,"coarser ladder of a buckling study");n++;}check(a,n==3,"the three buckling ladders of the demo");break;}
    case 2:if(getenv("LAB_STUDY_ACCEPTANCE_PART2")){stage=27;return;}   /* development: skip the scenario of part 1 */
        press(a,"Study",0);break;
    case 3:check(a,lab_study_active(a)&&a->workspace==LAB_WORKSPACE_SIMULATE,"the Study chapter shows the questions of the structure");check(a,find(a,"+ Ask a question")&&find(a,"Other analyses"),"ask a question, and the other physics, are chips under the toolbar");
        check(a,find_suffix(a," more",label,sizeof label),"nine questions do not fit in a row: the rest is behind a menu");if(find_suffix(a," more",label,sizeof label))press(a,label,0);break;
    case 4:lateral=study_named(a,"lateral tip load, linear buckling");check(a,lateral!=0,"the question of lateral buckling exists");{LabQuestion q;char name[96]="";if(lab_question(a,lateral,&q))snprintf(name,sizeof name,"%s",q.name);press(a,name,0);}break;
    case 5:check(a,lab_study_selected(a)==lateral,"the question is selected");{LabQuestion q;check(a,lab_question(a,lateral,&q)&&q.step==LAB_STEP_RUN&&q.supports==1&&q.loads>=1&&q.requirement&&q.evidence,"material, support, load, limit and evidence are in place: the next step is to run");}
        check(a,find(a,"Run"),"the path bar has one action: Run");check(a,outcome(a,lateral,0,&o)&&o.verdict==LAB_VERDICT_NOT_EVALUATED,"before anything is solved the core says NOT_EVALUATED");
        check(a,find(a,"≥ 3"),"the limit row speaks the requirement");press(a,"≥ 3",0);break;
    case 6:press(a,NULL,9301);break;
    case 7:edit_field(a,"4");break;
    case 8:{const LabRequirement *r=requirement_of(a,lateral);check(a,r&&fabs(r->limit-4)<1e-12,"the limit edited through the Command Core");press(a,"Undo",0);break;}
    case 9:{const LabRequirement *r=requirement_of(a,lateral);check(a,r&&fabs(r->limit-3)<1e-12,"undo restores the limit");press(a,"Run",0);break;}
    case 10:solve_started=now;a->frame_ms_max=0;longest_gap=0;frames_in_solve=0;
        check(a,lab_hub_active(a,lateral)==2,"Run starts two solves in the background: the field and the convergence study");break;
    case 11:check(a,find(a,"Cancel"),"the progress is in the frame and so is the way to stop it");{LabSolveInfo jobs[LAB_SOLVE_TABLE];size_t n=lab_hub_solves(a,jobs,LAB_SOLVE_TABLE);bool visible=false;for(size_t i=0;i<n;i++)if(jobs[i].question==lateral&&!jobs[i].settled)visible=true;check(a,visible,"the window knows where the solve is");}break;
    case 12:   /* the window stays usable: it keeps drawing while the ladder runs */
        if(lab_hub_active(a,lateral)){frames_in_solve++;if(gap>longest_gap)longest_gap=gap;if(now-solve_started>long_wait){check(a,false,"the question finished in time");return;}stage--;return;}
        printf("window during the background solve: %u frames in %.1f s, longest wait between two frames %.1f ms, longest frame of the interface %.2f ms\n",frames_in_solve,now-solve_started,longest_gap*1000,a->frame_ms_max);
        check(a,longest_gap<.25,"the longest wait between two frames of the window stays under a quarter of a second during the solve");check(a,frames_in_solve>200,"the window kept drawing for the whole solve");pause=2;break;   /* the end of the run opens the Result at the end of this frame; its controls are registered a frame later */
    case 13:   /* the end of the run took the person to the answer */
        check(a,a->workspace==LAB_WORKSPACE_ANALYZE&&lab_result_active(a)&&lab_result_selected(a)==lateral,"when the run ends the Result of that question opens");
        check(a,outcome(a,lateral,0,&o)&&o.verdict==LAB_VERDICT_FAILS,"the baseline does not meet the limit: the core says FAILS");check(a,o.confidence==LAB_CONFIDENCE_CONVERGED,"with a converged evidence");
        check(a,find(a,"All requirements")&&find(a,"Baseline")&&find(a,"Compare"),"the chapter offers all the requirements, the baseline, the variant and their comparison");break;
    case 14:{const LabVariant *v=lab_variant_at(lab_project(a->editor),0);check(a,v!=NULL,"the demo has its variant");if(v){variant=v->id;snprintf(label,sizeof label,"%s",v->name);press(a,label,0);}break;}
    case 15:check(a,lab_result_variant(a)==variant&&!lab_result_compare(a),"the selector shows the variant");check(a,outcome(a,lateral,variant,&o)&&o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases[0].why==LAB_WHY_NO_RESULT,"the variant has no result of its own yet: the core says so, it does not borrow the baseline's");
        check(a,find(a,"Solve this variant"),"and offers to solve it");press(a,"Solve this variant",0);break;
    case 16:solve_started=now;check(a,lab_hub_active(a,lateral)>=1,"the variant is solved in the background too");break;
    case 17:if(lab_hub_active(a,lateral)){if(now-solve_started>long_wait){check(a,false,"the variant finished in time");return;}stage--;return;}
        check(a,outcome(a,lateral,variant,&o)&&o.verdict==LAB_VERDICT_MEETS&&o.cases[0].margin_ok&&o.cases[0].margin>1,"the variant meets the limit, with a margin above 1");break;
    case 18:press(a,"Compare",0);break;
    case 19:check(a,lab_result_compare(a),"the two answers are side by side");check(a,find(a,"Keep the baseline"),"the decision bar offers to keep the baseline");snprintf(label,sizeof label,"Use variant %s",lab_variant(lab_project(a->editor),variant)->name);check(a,find(a,label),"or to use the variant");
        baseline_hash=lab_hub_live_hash(a);{const LabProject *vp;check(a,!lab_hub_variant_view(a,variant,&vp,&variant_hash).code&&variant_hash!=baseline_hash,"the variant is another definition");}variants_before=lab_variant_count(lab_project(a->editor));press(a,label,0);break;
    case 20:check(a,lab_hub_live_hash(a)==variant_hash,"promotion: the baseline now is the definition of the variant");{bool kept=false;const LabProject *pp=lab_project(a->editor);for(size_t i=0;i<lab_variant_count(pp);i++)if(!strncmp(lab_variant_at(pp,i)->name,"Baseline r",10))kept=true;check(a,kept,"and the former baseline is kept as the variant \"Baseline r...\"");}
        check(a,find(a,"Undo the promotion"),"the promotion says it can be undone");check(a,outcome(a,lateral,0,&o)&&o.verdict==LAB_VERDICT_MEETS&&!o.cases[0].stale,"the results of the variant are the results of the new baseline: no solve was needed");press(a,"Undo the promotion",0);break;
    case 21:check(a,lab_hub_live_hash(a)==baseline_hash&&lab_variant_count(lab_project(a->editor))==variants_before,"undo: the baseline is the baseline again, the variants are as they were");check(a,outcome(a,lateral,0,&o)&&o.verdict==LAB_VERDICT_FAILS,"and the baseline fails again");
        check(a,!a->canvas.overflow,"frames within the canvas budget");theme=lab_theme_mode();lab_theme_set(LAB_THEME_LIGHT,false);break;
    case 22:a->selected=0;a->selected_element=0;a->selected_feature=0;a->selected_constraint=0;press(a,"Model",0);break;   /* nothing selected: the project's own page */
    case 23:check(a,find(a,"Open the answer"),"the home of the project lists what needs attention, from the core: the lateral requirement FAILS and leads to its answer");press(a,"Open the answer",0);break;
    case 24:check(a,a->workspace==LAB_WORKSPACE_ANALYZE&&lab_result_selected(a)==lateral,"a click on it opens the Result of that question");break;
    case 25:check(a,!a->canvas.overflow&&a->canvas.count>1000,"the Result in the Light theme");lab_theme_set(LAB_THEME_DARK,true);break;
    case 26:check(a,!a->canvas.overflow&&a->canvas.count>1000,"the Result in the Dark theme");lab_theme_set(theme,true);break;
    /* ---------- PART 2: the equilibrium path ---------- */
    case 27:strip_result(a,"Strip perfect, arc length, both secondary branches",0);break;
    case 28:press(a,"Path",0);break;
    case 29:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->built&&v->model.arc_length&&v->model.branch_mask==7&&v->model.marker_count==1&&v->model.markers[0].kind==LAB_CRITICAL_SIMPLE_BIFURCATION,"perfect strip: three branches and one simple bifurcation in the chart");
        check(a,v&&v->model.end==LAB_CURVE_END_COMPLETE&&strstr(v->model.headline,"COMPLETE")&&v->model.caution,"perfect strip: COMPLETE by a requested stop, with the unstable stretch declared");
        check(a,find(a,"All")&&find(a,"Fundamental")&&find(a,"+mode")&&find(a,"−mode")&&find(a,"#1 SIMPLE_BIFURCATION")&&find(a,"y: Load factor λ"),"chart controls: branches, critical point list, axes");
        check(a,!a->canvas.overflow,"chart frame within the canvas budget");press(a,"#1 SIMPLE_BIFURCATION",0);break;}
    case 30:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->marker==0,"critical point selected from the list");press(a,"+mode",0);break;}
    case 31:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->branch==1,"secondary branch selected: the others are dimmed");press(a,"All",0);break;}
    case 32:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->branch==LAB_CURVE_BRANCH_ALL,"all branches again");float x,y;check(a,v&&lab_curve_view_marker_position(v,0,&x,&y)&&lab_contains(v->transform.rect,x,y),"the marker lies inside the plot");
        if(v&&lab_curve_view_marker_position(v,0,&x,&y)){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});}break;}
    case 33:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->marker==0,"a click on the marker selects it");press(a,"x: Largest displacement m",0);break;}
    case 34:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->x==LAB_CURVE_X_ARC_LENGTH&&v->model.xaxis==LAB_CURVE_X_ARC_LENGTH,"the abscissa switches to the arc length");press(a,"x: Arc length s",0);break;}
    case 35:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->x==LAB_CURVE_X_MAX_DISPLACEMENT,"and back to the largest displacement");strip_result(a,"Strip imperfect (lateral tip force 0.1 %)",0);break;}
    case 36:press(a,"Path",0);break;
    case 37:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->model.marker_count==0&&v->model.branch_mask==1&&v->model.end==LAB_CURVE_END_COMPLETE&&!v->model.caution,"imperfect strip: a smooth stable path, no critical point");strip_result(a,"Strip perfect, arc length, both secondary branches",1);break;}
    case 38:press(a,"Path",0);break;
    case 39:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->model.end==LAB_CURVE_END_PARTIAL&&strstr(v->model.headline,"PARTIAL")&&!strstr(v->model.headline,"COMPLETE"),"a partial path is announced as PARTIAL with its cause and never as complete");
        strip_result(a,"Strip perfect, arc length, fundamental path only",2);break;}
    case 40:press(a,"Path",0);break;
    case 41:{const LabCurveView *v=lab_result_curves(a);check(a,v&&v->model.end==LAB_CURVE_END_CRITICAL&&v->model.marker_count==1&&v->model.markers[0].kind==LAB_CURVE_MARKER_INERTIA&&strstr(v->model.headline,"NOT complete"),"load control stopped at an inertia change: STOPPED AT A CRITICAL POINT, bracket of the load factor");
        press(a,"Other views",0);break;}
    case 42:check(a,find(a,"Path")&&!find(a,"Other views"),"the other views of the result are one click away from the chart");press(a,"Path",0);break;
    case 43:{const LabCurveView *v=lab_result_curves(a);check(a,find(a,"Other views")&&v&&v->built&&v->model.marker_count==1,"one click brings the chart back with its state");theme=lab_theme_mode();lab_theme_set(LAB_THEME_LIGHT,false);break;}
    case 44:check(a,!a->canvas.overflow,"the chart in the Light theme");lab_theme_set(LAB_THEME_DARK,true);break;
    case 45:check(a,!a->canvas.overflow,"the chart in the Dark theme");lab_theme_set(theme,true);check(a,lab_hub_result_count(a)>=(getenv("LAB_STUDY_ACCEPTANCE_PART2")?4u:8u),"the archive holds the results of the scenario together");press(a,"Study",0);break;
    /* ---------- PART 3: ask a question ---------- */
    case 46:questions_before=lab_structural_study_count(lab_project(a->editor));press(a,"+ Ask a question",0);break;
    case 47:snprintf(label,sizeof label,"%s",lab_question_title(LAB_Q_MODAL));check(a,find(a,label),"asking a question offers the four kinds, in the engineer's words");press(a,label,0);break;
    case 48:{check(a,lab_structural_study_count(lab_project(a->editor))==questions_before+1,"a modal question was made");LabQuestion q[64];size_t n=lab_questions(a,q,64);created=0;for(size_t i=0;i<n;i++)if(q[i].kind==LAB_Q_MODAL&&strstr(q[i].name,"Modal"))created=q[i].study;
        check(a,created!=0&&lab_study_selected(a)==created,"it is selected");LabQuestion mine;check(a,lab_question(a,created,&mine)&&mine.step==LAB_STEP_RUN&&mine.supports==1&&!mine.needs_load,"material and support are in place: a vibration needs no load");}
        solve_started=now;press(a,"Run",0);break;
    case 49:check(a,lab_hub_active(a,created)>=1||lab_hub_structural(a,created,lab_hub_live_hash(a)),"the modal question runs in the background (a beam answers within a frame or two)");break;
    case 50:if(lab_hub_active(a,created)){if(now-solve_started>300){check(a,false,"the modal question finished in time");return;}stage--;return;}pause=2;break;
    case 51:{uint64_t hash=lab_hub_live_hash(a);const LabStructuralResult *r=lab_hub_structural(a,created,hash);check(a,r&&r->mode_count>0&&r->frequencies[0]>0,"the modal result holds frequencies");
        check(a,a->workspace==LAB_WORKSPACE_ANALYZE&&lab_result_selected(a)==created,"and the Result of the new question opened");LabQuestion mine;check(a,lab_question(a,created,&mine)&&!mine.requirement&&!mine.judged,"no limit was given, so there is no verdict: only numbers");a->quit=true;break;}
    default:a->quit=true;break;
    }
}
