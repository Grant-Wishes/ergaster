#include "app.h"
#include "questions.h"
#include "lab/thermal_fem.h"
#include "lab/fluid.h"
#include "lab/cfd.h"
#include <stdio.h>
#include <string.h>

/* The studies of the project with the state they are in now: not solved, solved, solved with warnings, solved on an older version of the model. No verdict is invented here: the requirements and
   verdicts of phase 24B plug into `detail` and `phase` later. */
static void fill(LabStudyInfo *s,LabStudyKind kind,LabId id,const char *name,bool solved,bool stale,unsigned warnings){
    *s=(LabStudyInfo){.kind=kind,.id=id,.warnings=warnings};snprintf(s->name,sizeof s->name,"%s",name&&*name?name:"Study");
    if(!solved){s->phase=LAB_STATE_READY;snprintf(s->word,sizeof s->word,"Not solved");snprintf(s->detail,sizeof s->detail,"Ready to run");s->attention=false;return;}
    if(stale){s->phase=LAB_STATE_WARNING;snprintf(s->word,sizeof s->word,"Solved earlier");snprintf(s->detail,sizeof s->detail,"The model changed since the last solve");s->attention=true;return;}
    if(warnings){s->phase=LAB_STATE_WARNING;snprintf(s->word,sizeof s->word,"%u warning%s",warnings,warnings==1?"":"s");snprintf(s->detail,sizeof s->detail,"Solved, with warnings");s->attention=true;return;}
    s->phase=LAB_STATE_DONE;snprintf(s->word,sizeof s->word,"Solved");snprintf(s->detail,sizeof s->detail,"Solved");s->attention=false;
}
static LabVerdictLook look_of(LabVerdict v){return v==LAB_VERDICT_MEETS?LAB_LOOK_MEETS:v==LAB_VERDICT_FAILS?LAB_LOOK_FAILS:v==LAB_VERDICT_UNDETERMINED?LAB_LOOK_UNDETERMINED:LAB_LOOK_NOT_EVALUATED;}
/* A structural study is a question: its word is the core's verdict when there is one (and its confidence beside it), else where the work stands. Nothing is invented here. */
static void fill_question(LabStudyInfo *s,const LabQuestion *q){
    *s=(LabStudyInfo){.kind=LAB_STUDY_STRUCTURAL,.id=q->study,.look=LAB_LOOK_NONE};snprintf(s->name,sizeof s->name,"%s",q->name);
    if(q->active){s->phase=LAB_STATE_RUNNING;snprintf(s->word,sizeof s->word,"Running");snprintf(s->detail,sizeof s->detail,"Solving in the background");return;}
    if(q->judged&&q->has_result){s->look=look_of(q->verdict);snprintf(s->word,sizeof s->word,"%s",lab_verdict_name(q->verdict));snprintf(s->confidence,sizeof s->confidence,"%s",lab_confidence_name(q->confidence));
        s->phase=q->verdict==LAB_VERDICT_MEETS?LAB_STATE_DONE:LAB_STATE_WARNING;snprintf(s->detail,sizeof s->detail,"%s",q->verdict==LAB_VERDICT_MEETS?"Judged against its limit":"Judged against its limit: look at it");s->attention=q->attention;return;}
    if(q->stale){s->phase=LAB_STATE_WARNING;snprintf(s->word,sizeof s->word,"Out of date");snprintf(s->detail,sizeof s->detail,"The model changed since the last solve");s->attention=true;return;}
    if(q->has_result){s->phase=LAB_STATE_READY;snprintf(s->word,sizeof s->word,"Solved, no limit set");snprintf(s->detail,sizeof s->detail,"Numbers only: set a limit to get a verdict");return;}
    s->phase=q->step==LAB_STEP_RUN?LAB_STATE_READY:LAB_STATE_NOT_SET;
    snprintf(s->word,sizeof s->word,"%s",q->step==LAB_STEP_RUN?"Not solved":q->step==LAB_STEP_MATERIAL?"Material missing":q->step==LAB_STEP_SUPPORT?"Support missing":"Load missing");snprintf(s->detail,sizeof s->detail,"%s",q->step==LAB_STEP_RUN?"Ready to run":"Setup is not complete");
}
size_t lab_app_studies(LabApp *a,LabStudyInfo *out,size_t cap){
    const LabProject *p=lab_project(a->editor);size_t n=0;
    LabQuestion questions[64];size_t count=lab_questions(a,questions,64);
    for(size_t i=0;i<count&&n<cap;i++)fill_question(&out[n++],&questions[i]);
    for(size_t i=0;i<lab_fluid_study_count(p)&&n<cap;i++){
        const LabFluidStudy *study=lab_fluid_study_at(p,i);bool solved=false;
        for(size_t k=0;k<lab_fluid_ui_result_count(a);k++){const struct LabCfd *r=lab_fluid_ui_result(a,k);if(r&&lab_cfd_study_id(r)==study->id)solved=true;}
        fill(&out[n++],LAB_STUDY_FLUID,study->id,study->name,solved,false,0);
    }
    for(size_t i=0;i<lab_thermal_fem_study_count(p)&&n<cap;i++){const LabThermalFemStudy *study=lab_thermal_fem_study_at(p,i);fill(&out[n++],LAB_STUDY_THERMAL,study->id,study->name,false,false,0);}
    return n;
}
void lab_study_info_status(LabTree *t,const char *id,unsigned idx,const LabStudyInfo *s){
    if(s->look!=LAB_LOOK_NONE)lab_kit_verdict(t,id,idx,s->look,s->word);
    else lab_kit_status(t,id,idx,s->phase==LAB_STATE_DONE?LAB_STATE_READY:s->phase,s->word);   /* "solved" without a verdict is not a green check */
}
void lab_app_open_study(LabApp *a,const LabStudyInfo *s,bool result){
    a->mechanics_domain=false;
    if(s->kind==LAB_STUDY_FLUID){a->fluid_panel=true;a->structural_panel=false;a->thermal_panel=false;a->hosted_heat=false;lab_fluid_ui_select_study(a,s->id);}
    else if(s->kind==LAB_STUDY_THERMAL){a->structural_panel=true;a->hosted_heat=true;a->fluid_panel=false;a->thermal_panel=false;}   /* the spatial heat studies keep the old panel */
    else{a->structural_panel=true;a->hosted_heat=false;a->fluid_panel=false;a->thermal_panel=false;lab_study_select(a,s->id);lab_result_select(a,s->id);}
    lab_app_open_chapter(a,result?LAB_CHAPTER_RESULT:LAB_CHAPTER_STUDY);
}
