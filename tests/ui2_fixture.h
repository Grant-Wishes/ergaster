#ifndef LAB_UI2_FIXTURE_H
#define LAB_UI2_FIXTURE_H
/* The small project with REAL results that the UI-2 tests share (test_ui_layout, test_ui_rules, test_ui_background): a bar, four questions (buckling, static, modal, and the nonlinear path that follows the
   buckling one), a variant, every question solved on the final definition, the variant's buckling solved too. The scratch application that did the solves owns the results; an application that loads the saved
   project borrows them (a result is filed under the hash of its definition, which the saved project has too). */
#include "../src/app/app.h"
#include "../src/app/questions.h"
#include "../src/app/results.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
/* ---------- UI-2: Study, Result and the home, on the demo (no result yet) and on a small project whose results are real ---------- */
static LabApp *scratch;                               /* owns the results of the small project: the audited apps borrow them (the same definition, the same hash) */
static char bar_project[96];   /* one per process: the targets of `make -jN` run at the same time and a project has one writer */
static inline void remove_bar(void){char cmd[320];snprintf(cmd,sizeof cmd,"rm -rf %s %s.writer.lock",bar_project,bar_project);if(system(cmd)){}}
static LabId bar_buckling,bar_static,bar_modal,bar_path,bar_variant;
static inline void run_line(LabEditor *e,const char *line){char out[1024];LabResult r=lab_console(e,line,out,sizeof out);if(r.code){fprintf(stderr,"%s -> %s\n",line,r.message);exit(1);}}
static inline void wait_idle(LabApp *a){double started=lab_monotonic_seconds();while(lab_hub_active(a,0)&&lab_monotonic_seconds()-started<300){lab_app_frame(a,1280,800);struct timespec t={0,10000000};nanosleep(&t,NULL);}CHECK(!lab_hub_active(a,0));}
static inline void build_bar(void){
    {char word[16]={0};unsigned long pid=(unsigned long)getpid();for(unsigned i=0;i<12&&pid;i++,pid/=26)word[i]=(char)('a'+pid%26);   /* letters, not digits: the name is drawn as the title of the project and R5 counts digits */
        snprintf(bar_project,sizeof bar_project,"build/bar_%s.lab",word);}atexit(remove_bar);
    scratch=calloc(1,sizeof *scratch);CHECK(scratch&&lab_app_init(scratch,NULL,false));LabEditor *e=scratch->editor;
    run_line(e,"begin");run_line(e,"part.create \"Bar\"");run_line(e,"param.set 1 L length \"250 mm\"");run_line(e,"param.set 1 w length \"20 mm\"");run_line(e,"param.set 1 t length \"2 mm\"");
    run_line(e,"sketch.create 1 YZ \"Section\"");run_line(e,"sketch.rect 5 \"-w/2\" \"-t/2\" \"w\" \"t\"");run_line(e,"feature.extrude 5 L \"Bar\"");run_line(e,"commit");
    CHECK(!lab_cad_update(scratch->cad,lab_project(e)).code);scratch->selected=1;
    CHECK(!lab_question_create(scratch,LAB_Q_BUCKLING,1,&bar_buckling).code&&!lab_question_create(scratch,LAB_Q_STATIC,1,&bar_static).code&&!lab_question_create(scratch,LAB_Q_MODAL,1,&bar_modal).code);
    CHECK(!lab_question_set_limit(scratch,bar_modal,50).code);
    /* a nonlinear path follows a solved buckling question; adding it changes the definition, so everything is solved on the final one */
    CHECK(!lab_hub_solve_question(scratch,bar_buckling,0).code);wait_idle(scratch);CHECK(!lab_question_follow_buckling(scratch,bar_buckling,&bar_path).code);
    const LabProject *p=lab_project(e);LabId L=0;for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"L"))L=lab_parameter_at(p,i)->id;
    LabCommand vc={.kind=LAB_SET_VARIANT,.variant={.version=LAB_VARIANT_VERSION,.count=1}};vc.variant.parameter[0]=L;strcpy(vc.variant.expression[0],"300 mm");strcpy(vc.variant.name,"Longer bar");
    LabResult v=lab_apply(e,&vc);CHECK(!v.code);bar_variant=v.id;
    LabId all[4]={bar_buckling,bar_static,bar_modal,bar_path};
    for(unsigned i=0;i<4;i++){CHECK(!lab_hub_solve_question(scratch,all[i],0).code);wait_idle(scratch);}
    CHECK(!lab_hub_solve_question(scratch,bar_buckling,bar_variant).code);wait_idle(scratch);
    /* since C2 the scratch app's solves are the project's and a save would write them: the audited apps borrow them instead, so the saved bar holds the definition only (a fork has no results) */
    LabEditor *definition=lab_editor_fork(e);CHECK(definition&&!lab_save(definition,bar_project).code);lab_editor_destroy(definition);
}
/* The audited app borrows every result of the scratch app (a result is filed under its definition's hash: the app that loaded the saved project has the same one). `skip_evidence_of`: that study keeps only its single solve. */
static inline void adopt_results(LabApp *a,LabId skip_evidence_of){
    for(size_t i=0;i<lab_hub_result_count(scratch);i++){LabArchiveEntry e;CHECK(lab_hub_result_at(scratch,i,&e));
        if(e.kind==LAB_ARCHIVE_STRUCTURAL)CHECK(!lab_hub_adopt_borrowed_structural(a,e.structural,e.variant).code);
        else if(e.target!=skip_evidence_of)CHECK(!lab_hub_adopt_borrowed_verification(a,e.verification,e.variant).code);}
}
static inline LabId question_named(LabApp *a,LabQuestionKind kind,const char *part){LabQuestion q[32];size_t n=lab_questions(a,q,32);for(size_t i=0;i<n;i++)if(q[i].kind==kind&&strstr(q[i].part_name,part))return q[i].study;return 0;}
static inline void open_study(LabApp *a,LabId q){CHECK(q);lab_study_select(a,q);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
static inline void open_result(LabApp *a,LabId q){lab_result_select(a,q);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}
#endif
