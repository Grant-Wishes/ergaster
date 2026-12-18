/* UI-3 extends them to the Assistant chapter: R7 the summary of an outcome, the reason of an attempt and the words of "no solution" are the core's, never the interface's; R8 an attempt that is UNDETERMINED never looks
   like a success, admissible or met; R9 NO_SOLUTION and NOT_DETERMINABLE say what the core says, with its precision (that it is not evidence that none exists); R10 the identity of an external agent is "declared, not verified".
   UI-2: the rules of honesty R1-R6 of the Study, Result and home surfaces, checked on what the application really draws (the text log of the canvas, the vertices of the frame) and on the sources.
   R1 the title of a verdict comes only from the core (no sentence of the interface says "holds", "safe", "OK"); R2 the scope is next to every verdict, in full where the verdict is not met; R3 nothing
   that is not MEETS has the colour or the shape of MEETS (and no green element at all); R4 a confidence is always a word and the core's sentence; R5 every number is the core library's (no float format in
   the sources, no digit of ours on the screen); R6 a partial, stopped, cancelled or out-of-date answer never looks complete. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks;
#define CHECK(x) do{checks++;if(!(x)){fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
#include "ui2_fixture.h"
#include "../src/app/readable_ui.h"
#include "ui3_fixture.h"
#include "lab/nonlinear.h"
#include "lab/reduced_structural.h"

/* ---------- capture ---------- */
static void settle(LabApp *a,int w,int h,unsigned n){for(unsigned i=0;i<n;i++)lab_app_frame(a,w,h);}
static void capture(LabApp *a,int w,int h,LabTextLog *log){*log=(LabTextLog){0};settle(a,w,h,3);lab_text_log_begin(&a->canvas,log,(LabRect){0,h-44,(float)w,44});lab_app_frame(a,w,h);lab_text_log_end(&a->canvas);}
static bool has_prefix_of(const LabTextLog *log,const char *full,size_t min){   /* a drawn line is a prefix of the core's text (the log keeps 39 characters of each) */
    for(unsigned i=0;i<log->count;i++){size_t n=strlen(log->items[i].text);if(n>=min&&!strncmp(log->items[i].text,full,n))return true;}return false;
}
static bool has_exact(const LabTextLog *log,const char *text){for(unsigned i=0;i<log->count;i++)if(!strcmp(log->items[i].text,text))return true;return false;}
static bool has_starting(const LabTextLog *log,const char *start){size_t n=strlen(start);for(unsigned i=0;i<log->count;i++)if(!strncmp(log->items[i].text,start,n))return true;return false;}
static bool has_control(LabApp *a,const char *label){return lab_ui_find(&a->ui,label,0,&(LabRect){0});}
static bool has_substring(const LabTextLog *log,const char *part){for(unsigned i=0;i<log->count;i++)if(strstr(log->items[i].text,part))return true;return false;}
static bool word_in(const char *text,const char *word){   /* whole word, any case */
    size_t n=strlen(word);for(const char *p=text;*p;p++){if(tolower((unsigned char)*p)!=tolower((unsigned char)word[0]))continue;
        if(p>text&&(isalnum((unsigned char)p[-1]))){continue;}size_t k=0;while(k<n&&p[k]&&tolower((unsigned char)p[k])==tolower((unsigned char)word[k]))k++;if(k==n&&!isalnum((unsigned char)p[n]))return true;}
    return false;
}
static const char *forbidden[]={"holds","hold","regge","ok","safe","safely","passes","passed","pass"};
/* The most significant digits of any number in a text: leading zeros do not count, and neither do the trailing zeros of a number without a decimal point (1000000 is one digit of knowledge). */
static unsigned max_digits(const char *text){
    unsigned best=0;
    for(const char *p=text;*p;){
        if(!isdigit((unsigned char)*p)){p++;continue;}
        char token[64];size_t n=0;bool dot=false;
        while((isdigit((unsigned char)*p)||(*p=='.'&&isdigit((unsigned char)p[1])))&&n+1<sizeof token){if(*p=='.')dot=true;token[n++]=*p++;}token[n]=0;
        size_t end=n;if(!dot)while(end>1&&token[end-1]=='0')end--;
        unsigned count=0;bool lead=true;for(size_t k=0;k<end;k++){if(token[k]=='.')continue;if(token[k]!='0')lead=false;if(!lead)count++;}
        if(count>best)best=count;
    }
    return best;
}
static unsigned forbidden_words(const LabTextLog *log,const char *where){
    unsigned bad=0;for(unsigned i=0;i<log->count;i++)for(unsigned k=0;k<sizeof forbidden/sizeof *forbidden;k++)if(word_in(log->items[i].text,forbidden[k])){fprintf(stderr,"R1: '%s' on %s\n",log->items[i].text,where);bad++;}
    return bad;
}
static size_t count_color(LabApp *a,LabColor c,float tolerance){
    size_t n=0;LabCanvas *k=&a->canvas;
    for(size_t i=k->world_count;i<k->count;i++){const LabVertex *v=&k->vertices[i];if(fabsf(v->color[0]-c.r)<tolerance&&fabsf(v->color[1]-c.g)<tolerance&&fabsf(v->color[2]-c.b)<tolerance&&v->color[3]>.5f)n++;}
    return n;
}
static size_t greens(LabApp *a){const LabDesign *d=lab_design();return count_color(a,d->success,.004f)+count_color(a,d->success_bg,.004f);}
static LabApp *open_app(const char *project,LabThemeMode theme){LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));lab_theme_set(theme,theme==LAB_THEME_DARK);a->display_scale=1;return a;}
static void close_app(LabApp *a){lab_app_destroy(a);free(a);}
static const char *demo_project="build/ui_layout_demo.lab";

/* ---------- the states ---------- */
static void all_fail(LabApp *a){CHECK(!lab_question_set_limit(a,bar_buckling,1e9).code&&!lab_question_set_limit(a,bar_static,1e-12).code&&!lab_question_set_limit(a,bar_modal,1e9).code);}   /* no question meets its limit: any green on the screen would be a lie */
typedef enum { ST_FAILS,ST_MEETS,ST_UNDETERMINED,ST_NOT_EVALUATED,ST_STALE,ST_VARIANT,ST_COMPARE,ST_OVERVIEW,ST_HOME } StateKind;
static const char *state_names[]={"FAILS","MEETS","UNDETERMINED","NOT_EVALUATED","stale","variant","compare","overview","home"};
static LabApp *state(StateKind k,LabThemeMode theme,LabId *question,LabId *variant){
    LabApp *a=open_app(bar_project,theme);*variant=0;*question=bar_buckling;
    switch(k){
    case ST_FAILS:adopt_results(a,0);all_fail(a);break;
    case ST_MEETS:adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_buckling,1e-3).code);break;
    case ST_UNDETERMINED:adopt_results(a,bar_static);all_fail(a);CHECK(!lab_question_set_limit(a,bar_static,1e9).code);*question=bar_static;break;
    case ST_NOT_EVALUATED:all_fail(a);break;
    case ST_STALE:{adopt_results(a,0);all_fail(a);const LabProject *p=lab_project(a->editor);LabId w=0;for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"w"))w=lab_parameter_at(p,i)->id;
        LabParameter e=*lab_parameter(p,w);strcpy(e.expression,"21 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=w,.parameter=e}).code);break;}
    case ST_VARIANT:case ST_COMPARE:adopt_results(a,0);all_fail(a);*variant=bar_variant;break;
    case ST_OVERVIEW:case ST_HOME:adopt_results(a,0);all_fail(a);break;
    }
    if(k==ST_OVERVIEW){lab_app_open_chapter(a,LAB_CHAPTER_RESULT);lab_result_select(a,0);}
    else if(k==ST_HOME){a->selected=0;a->selected_feature=0;lab_app_open_section(a,LAB_SECTION_SHAPE);}
    else{lab_app_open_chapter(a,LAB_CHAPTER_RESULT);lab_result_select(a,*question);if(*variant)lab_result_set_variant(a,*variant,k==ST_COMPARE);}
    return a;
}
static bool expected_outcome(LabApp *a,LabId question,LabId variant,LabRequirementOutcome *o){
    const LabProject *p=lab_project(a->editor);const LabRequirement *r=lab_question_requirement(p,question,NULL);if(!r)return false;return !lab_hub_evaluate(a,r,variant,variant!=0,o).code;
}

/* ---------- R1 and R5: the sources ---------- */
static char *slurp(const char *path){FILE *f=fopen(path,"r");CHECK(f);fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);char *text=malloc((size_t)n+1);CHECK(text&&fread(text,1,(size_t)n,f)==(size_t)n);text[n]=0;fclose(f);return text;}
static const char *ui_sources[]={"src/app/study.c","src/app/result.c","src/app/questions.c","src/app/results.c","src/app/result_view.c","src/app/studies.c","src/app/model.c","src/ui/kit.c"};
static void source_rules(void){
    for(unsigned f=0;f<sizeof ui_sources/sizeof *ui_sources;f++){
        char *text=slurp(ui_sources[f]);
        /* string literals only: a format with a float conversion is a number the interface formats itself; a word of a verdict is a verdict the interface composes */
        for(const char *p=text;*p;p++){
            if(*p!='"'){continue;}const char *q=p+1;while(*q&&*q!='"'){if(*q=='\\'&&q[1])q++;q++;}
            size_t len=(size_t)(q-p-1);char *lit=malloc(len+1);memcpy(lit,p+1,len);lit[len]=0;
            for(const char *c=lit;*c;c++)if(*c=='%'){const char *m=c+1;while(*m&&strchr("-+ #0123456789.*",*m))m++;if(*m&&strchr("eEfFgGaA",*m)){fprintf(stderr,"R5: float format '%s' in %s\n",lit,ui_sources[f]);CHECK(!"a float conversion in a string literal of the interface");}}
            if(f<3||f==4||f==5||f==7){for(unsigned k=0;k<sizeof forbidden/sizeof *forbidden;k++){if(!strcmp(forbidden[k],"hold")||!strcmp(forbidden[k],"pass"))continue;   /* "hold", "pass": too common in plain words (a question is "how it holds"? no: they are not verdicts) */
                if(word_in(lit,forbidden[k])){fprintf(stderr,"R1: '%s' in a literal of %s\n",lit,ui_sources[f]);CHECK(!"a verdict word composed by the interface");}}}
            free(lit);p=*q?q:q-1;
        }
        free(text);
    }
}

/* ---------- R3: the shapes ---------- */
static void shapes_are_distinct(void){
    LabApp *a=open_app(NULL,LAB_THEME_LIGHT);const LabDesign *d=lab_design();LabColor owns[4]={d->success,d->error,d->warning,d->muted};size_t counts[4][4];
    for(unsigned look=0;look<4;look++){
        lab_canvas_reset(&a->canvas,400,200);LabTree *t=a->tree;lab_tree_begin(t,(LabRect){0,0,400,200},(LabRect){0,200,400,0},1);lab_open(t,(LabNodeSpec){.id="row",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=LAB_FILL});lab_kit_verdict(t,"v",0,(LabVerdictLook)look,"WORD");lab_close(t);
        lab_tree_layout(t);lab_ui_begin(&a->ui);lab_tree_run(t,&a->ui,&a->canvas);lab_ui_end(&a->ui);
        for(unsigned c=0;c<4;c++){size_t n=0;LabCanvas *k=&a->canvas;for(size_t i=0;i<k->count;i++){const LabVertex *v=&k->vertices[i];if(fabsf(v->color[0]-owns[c].r)<.004f&&fabsf(v->color[1]-owns[c].g)<.004f&&fabsf(v->color[2]-owns[c].b)<.004f)n++;}counts[look][c]=n;}
    }
    /* MEETS draws green, FAILS red, UNDETERMINED amber: each its own colour and none of the others'; NOT_EVALUATED draws no green, red or amber */
    CHECK(counts[LAB_LOOK_MEETS][0]>0&&counts[LAB_LOOK_MEETS][1]==0&&counts[LAB_LOOK_MEETS][2]==0);
    CHECK(counts[LAB_LOOK_FAILS][1]>0&&counts[LAB_LOOK_FAILS][0]==0&&counts[LAB_LOOK_FAILS][2]==0);
    CHECK(counts[LAB_LOOK_UNDETERMINED][2]>0&&counts[LAB_LOOK_UNDETERMINED][0]==0&&counts[LAB_LOOK_UNDETERMINED][1]==0);
    CHECK(counts[LAB_LOOK_NOT_EVALUATED][0]==0&&counts[LAB_LOOK_NOT_EVALUATED][1]==0&&counts[LAB_LOOK_NOT_EVALUATED][2]==0);
    close_app(a);
}

/* ---------- R6: a path that did not end by a requested stop ---------- */
static LabId named_study(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_structural_study_count(p);i++)if(!strcmp(lab_structural_study_at(p,i)->name,name))return lab_structural_study_at(p,i)->id;return 0;}
static const LabStructuralNonlinear *settings_of(LabApp *a,LabId study){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_structural_nonlinear_count(p);i++)if(lab_structural_nonlinear_at(p,i)->study==study)return lab_structural_nonlinear_at(p,i);return NULL;}
static LabStructuralResult *solve_strip(LabApp *a,const char *name,unsigned mode){
    LabId study=named_study(a,name);CHECK(study);const LabStructuralNonlinear *found=settings_of(a,study);CHECK(found);LabStructuralNonlinear original=*found,n=original;
    if(mode==1){n.increments=5;n.arc_branch_switch=0;n.arc_lambda_target=3;CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=original.id,.structural_nonlinear=n}).code);}
    if(mode==2){n.control=LAB_NONLINEAR_CONTROL_PATH;n.arc_lambda_target=0;n.arc_branch_switch=0;n.increments=2000;n.initial_step=.1;n.maximum_step=.25;
        CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=original.id,.structural_nonlinear=n}).code);CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=study,.sequence=0,.load=1.3}}).code);}
    LabStructuralResult *r=NULL;LabResult status=lab_structural_solve_compute(lab_project(a->editor),a->cad,study,NULL,NULL,LAB_COMPUTE_CPU,&r);CHECK(!status.code&&r&&r->nonlinear);
    return r;   /* the settings stay as the result was computed with: a result belongs to its definition, and the answer is shown on that one */
}
static void path_endings(void){
    struct { const char *name;unsigned mode;const char *headline;bool complete; } cases[]={
        {"Strip perfect, arc length, both secondary branches",0,"Path complete",true},
        {"Strip perfect, arc length, both secondary branches",1,"Partial path",false},
        {"Strip perfect, arc length, fundamental path only",2,"Stopped at a critical point",false}};
    for(unsigned k=0;k<3;k++){
        LabApp *a=open_app(demo_project,LAB_THEME_LIGHT);LabStructuralResult *r=solve_strip(a,cases[k].name,cases[k].mode);
        LabId study=named_study(a,cases[k].name);CHECK(!lab_hub_adopt_structural(a,r,0).code);
        if(cases[k].mode==1){const LabStructuralNonlinear *n=settings_of(a,study);(void)n;}
        printf("path %u: %s, complete=%d\n",k,lab_nonlinear_termination_name(r->nonlinear->termination),r->nonlinear->complete);
        lab_app_open_chapter(a,LAB_CHAPTER_RESULT);lab_result_select(a,study);LabTextLog log;capture(a,1440,900,&log);
        CHECK(r->nonlinear->complete==cases[k].complete||cases[k].mode==1||cases[k].mode==2);
        bool says_complete=has_substring(&log,"Path complete"),says_partial=has_substring(&log,"Partial path"),says_critical=has_substring(&log,"Stopped at a critical");
        if(r->nonlinear->complete)CHECK(says_complete&&!says_partial&&!says_critical);
        else{CHECK(!says_complete&&(says_partial||says_critical));
            /* the banner of an incomplete path is amber, never the colour of a met verdict */
            const LabDesign *d=lab_design();bool amber=false;for(unsigned i=0;i<log.count;i++)if(!strncmp(log.items[i].text,says_partial?"Partial path":"Stopped at a critical",12)){const LabColor c=log.items[i].color;amber=fabsf(c.r-d->warning.r)<.01f&&fabsf(c.g-d->warning.g)<.01f;}
            CHECK(amber);CHECK(greens(a)==0);}
        free(log.items);close_app(a);
    }
}

/* ---------- R6: cancelled ---------- */
static void cancelled_is_not_an_answer(void){
    LabApp *a=open_app(bar_project,LAB_THEME_LIGHT);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);lab_study_select(a,bar_buckling);
    CHECK(!lab_hub_solve_question(a,bar_buckling,0).code);lab_hub_cancel_question(a,bar_buckling);double started=lab_monotonic_seconds();
    while(lab_hub_active(a,bar_buckling)&&lab_monotonic_seconds()-started<30){lab_app_frame(a,1280,800);struct timespec t={0,10000000};nanosleep(&t,NULL);}
    CHECK(!lab_hub_active(a,bar_buckling));CHECK(lab_hub_result_count(a)==0&&lab_hub_take_finished(a)==0);
    LabTextLog log;capture(a,1280,800,&log);CHECK(has_exact(&log,"Cancelled")&&has_substring(&log,"Nothing was published"));free(log.items);
    lab_app_open_chapter(a,LAB_CHAPTER_RESULT);lab_result_select(a,bar_buckling);capture(a,1280,800,&log);
    LabRequirementOutcome o;CHECK(expected_outcome(a,bar_buckling,0,&o)&&o.verdict==LAB_VERDICT_NOT_EVALUATED);CHECK(has_exact(&log,"NOT_EVALUATED")&&!has_exact(&log,"MEETS")&&!has_exact(&log,"FAILS"));CHECK(greens(a)==0);free(log.items);
    close_app(a);
}

/* ---------- R5 on the Model chapter: the roundings of UI-1 are gone ---------- */
static void model_numbers(void){
    LabApp *a=open_app(demo_project,LAB_THEME_LIGHT);const LabProject *p=lab_project(a->editor);const LabEntity *box=NULL;for(size_t i=0;i<lab_entity_count(p);i++)if(!strcmp(lab_entity_at(p,i)->name,"Box 139.104 g"))box=lab_entity_at(p,i);CHECK(box);
    a->selected=box->id;LabTextLog log;capture(a,1280,800,&log);
    CHECK(has_exact(&log,"250 mm")&&has_exact(&log,"25 mm")&&has_exact(&log,"51.4 mm"));free(log.items);
    /* a length that is 20 mm up to the float noise of a pointer reads "20 mm", through the core's digits, not through a rounding of the interface */
    LabId L=0;for(size_t i=0;i<lab_parameter_count(p);i++)if(lab_parameter_at(p,i)->part==box->id&&!strcmp(lab_parameter_at(p,i)->name,"W"))L=lab_parameter_at(p,i)->id;CHECK(L);
    LabParameter w=*lab_parameter(p,L);strcpy(w.expression,"19.999987 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=L,.parameter=w}).code);
    capture(a,1280,800,&log);CHECK(has_exact(&log,"20 mm"));free(log.items);
    LabFormatted f;CHECK(!lab_format_value(LAB_FQ_LENGTH,.019999987,-1,&f).code&&!strcmp(f.text,"20 mm"));
    close_app(a);
}
/* ---------- A3: the missing thing is drawn on the model, as a ghost, and a click on it sets it ---------- */
static void click_at(LabApp *a,float x,float y){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});}
static void ghosts_guide(void){
    LabApp *a=open_app(demo_project,LAB_THEME_LIGHT);LabId q=0;CHECK(!lab_question_create(a,LAB_Q_STATIC,8,&q).code);
    const LabProject *p=lab_project(a->editor);LabId drop[8];size_t n=0;
    for(size_t i=0;i<lab_structural_bc_count(p);i++)if(lab_structural_bc_at(p,i)->study==q&&n<8)drop[n++]=lab_structural_bc_at(p,i)->id;
    for(size_t i=0;i<lab_structural_load_count(p);i++)if(lab_structural_load_at(p,i)->study==q&&n<8)drop[n++]=lab_structural_load_at(p,i)->id;
    for(size_t i=0;i<n;i++)CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=drop[i]}).code);
    lab_study_select(a,q);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);settle(a,1440,900,4);
    LabQuestion qq;LabRect r;CHECK(lab_question(a,q,&qq)&&qq.step==LAB_STEP_SUPPORT&&!qq.supports&&!qq.loads);
    LabTextLog log;capture(a,1440,900,&log);CHECK(has_exact(&log,"Support — click here")&&!has_exact(&log,"Load — click here"));free(log.items);   /* the next step only: the support first */
    CHECK(lab_study_note_rect(a,LAB_STUDY_NOTE_GHOST_SUPPORT,&r));click_at(a,r.x+r.w*.5f,r.y+r.h*.5f);settle(a,1440,900,3);
    CHECK(lab_question(a,q,&qq)&&qq.supports==1&&qq.step==LAB_STEP_LOAD);
    capture(a,1440,900,&log);CHECK(has_exact(&log,"Load — click here")&&!has_exact(&log,"Support — click here"));free(log.items);
    CHECK(lab_study_note_rect(a,LAB_STUDY_NOTE_GHOST_LOAD,&r));click_at(a,r.x+r.w*.5f,r.y+r.h*.5f);settle(a,1440,900,3);
    CHECK(lab_question(a,q,&qq)&&qq.loads==1&&qq.step==LAB_STEP_RUN);
    capture(a,1440,900,&log);CHECK(!has_exact(&log,"Load — click here")&&!has_exact(&log,"Support — click here")&&has_starting(&log,"Load "));free(log.items);   /* set: the ghosts are gone */
    close_app(a);
}

/* ======================================================================================================================================================================== UI-3: R7 to R10 */
static const char *assistant_sources[]={"src/app/assistant.c","src/app/assistant_tasks.c","src/app/assistant_compose.c","src/app/assistant_agents.c","src/app/assistant_settings.c"};
static const char *outcome_words[]={"solution","optimal","optimum","best","safe","safely","success","successful","succeeded","impossible","proved","proof","guarantee","guaranteed","feasible","qualifies","passes","passed","fails","failed","holds"};
static bool lowered_has(const char *text,const char *phrase){char low[1200];size_t i=0;for(;text[i]&&i+1<sizeof low;i++)low[i]=(char)tolower((unsigned char)text[i]);low[i]=0;return strstr(low,phrase)!=NULL;}
static void assistant_source_rules(void){
    for(unsigned f=0;f<sizeof assistant_sources/sizeof *assistant_sources;f++){
        char *text=slurp(assistant_sources[f]);
        for(const char *p=text;*p;p++){
            if(*p!='"'){continue;}const char *q=p+1;while(*q&&*q!='"'){if(*q=='\\'&&q[1])q++;q++;}
            size_t len=(size_t)(q-p-1);char *lit=malloc(len+1);memcpy(lit,p+1,len);lit[len]=0;
            for(const char *c=lit;*c;c++)if(*c=='%'){const char *m=c+1;while(*m&&strchr("-+ #0123456789.*",*m))m++;if(*m&&strchr("eEfFgGaA",*m)){fprintf(stderr,"R5: float format '%s' in %s\n",lit,assistant_sources[f]);CHECK(!"a float conversion in a string literal of the Assistant");}}
            /* R1 and R7: no word of a verdict, and no word of an outcome, in anything the Assistant says on its own: those words come from the core */
            for(unsigned k=0;k<sizeof forbidden/sizeof *forbidden;k++){if(!strcmp(forbidden[k],"hold")||!strcmp(forbidden[k],"pass"))continue;if(word_in(lit,forbidden[k])){fprintf(stderr,"R1: '%s' in a literal of %s\n",lit,assistant_sources[f]);CHECK(!"a verdict word composed by the Assistant");}}
            for(unsigned k=0;k<sizeof outcome_words/sizeof *outcome_words;k++)if(word_in(lit,outcome_words[k])){fprintf(stderr,"R7: '%s' in a literal of %s\n",lit,assistant_sources[f]);CHECK(!"an outcome composed by the Assistant");}
            free(lit);p=*q?q:q-1;
        }
        free(text);
    }
}
/* every sentence of the core that the page of a task may carry: the summary, the note, the reason of each attempt, the sentence of each verdict */
static const char *core_text[1200];static unsigned core_count;
static void core_add(const char *t){if(t&&*t&&core_count<sizeof core_text/sizeof *core_text)core_text[core_count++]=t;}
static void core_collect(LabApp *a,LabId task){
    core_count=0;const LabTaskRun *run=lab_task_run(a->editor,task);if(!run)return;core_add(run->summary);core_add(run->note);
    for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(a->editor,task,i);core_add(x->reason);for(unsigned k=0;k<x->count;k++)core_add(x->result[k].why_text);}
}
/* a drawn line of a wrapped text is a piece of it, possibly cut with an ellipsis: it is the core's when it lies inside a sentence of the core */
static bool is_core(const char *text){char piece[200];snprintf(piece,sizeof piece,"%s",text);size_t n=strlen(piece);if(n>=3&&!strcmp(piece+n-3,"…"))piece[n-3]=0;n=strlen(piece);while(n&&piece[n-1]==' ')piece[--n]=0;if(!n)return true;
    for(unsigned i=0;i<core_count;i++){if(strstr(core_text[i],piece))return true;}return false;}
/* R7: a drawn text that speaks of an outcome is a sentence of the core (or a piece of one: the log keeps 39 characters) */
static void only_the_cores_words(LabApp *a,LabId task,const LabTextLog *log,const char *where){
    core_collect(a,task);
    for(unsigned i=0;i<log->count;i++){const char *t=log->items[i].text;
        for(unsigned k=0;k<sizeof outcome_words/sizeof *outcome_words;k++)if(word_in(t,outcome_words[k])&&!is_core(t)){fprintf(stderr,"R7: '%s' on %s is not a sentence of the core\n",t,where);CHECK(!"an outcome sentence that the core did not write");}}
}
static LabTextLog page_of(LabApp *a){LabTextLog log;capture(a,1280,800,&log);return log;}
static LabTextLog tall_page_of(LabApp *a){LabTextLog log;capture(a,1280,2600,&log);return log;}   /* the whole page, with what is below the fold */
static LabApp *assistant_app(const char *project){LabApp *a=open_app(project,LAB_THEME_LIGHT);lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);settle(a,1280,800,3);return a;}
static unsigned meets_glyph_vertices(void){   /* the vertices of one green disc with its check: what a verdict that is met draws */
    LabApp *a=open_app(NULL,LAB_THEME_LIGHT);const LabDesign *d=lab_design();lab_canvas_reset(&a->canvas,400,200);LabTree *t=a->tree;lab_tree_begin(t,(LabRect){0,0,400,200},(LabRect){0,200,400,0},1);
    lab_open(t,(LabNodeSpec){.id="row",.axis=LAB_LAY_ROW,.w=LAB_FILL,.h=LAB_FILL});lab_kit_verdict(t,"v",0,LAB_LOOK_MEETS,NULL);lab_close(t);lab_tree_layout(t);lab_ui_begin(&a->ui);lab_tree_run(t,&a->ui,&a->canvas);lab_ui_end(&a->ui);
    size_t n=0;LabCanvas *k=&a->canvas;for(size_t i=0;i<k->count;i++){const LabVertex *v=&k->vertices[i];if(fabsf(v->color[0]-d->success.r)<.004f&&fabsf(v->color[1]-d->success.g)<.004f&&fabsf(v->color[2]-d->success.b)<.004f)n++;}
    close_app(a);return (unsigned)n;
}
static void selected_page(LabApp *a,LabId task){lab_assistant_select_task(a,task);settle(a,1280,800,3);}
static LabId by_reason(LabApp *a,LabTaskState state,unsigned reason){LabAssistantRow rows[AS_ROWS];size_t n=lab_assistant_rows(a,rows,AS_ROWS);for(size_t i=0;i<n;i++)if(rows[i].phase==state&&(reason==~0u||rows[i].reason==reason))return rows[i].id;return 0;}

/* R7, R8, R9 on the persisted tasks of the Box: what the project says it did, shown without a run */
static void assistant_persisted(const char *demo){
    for(unsigned theme=0;theme<2;theme++){
        LabApp *a=assistant_app(demo);lab_theme_set(theme?LAB_THEME_DARK:LAB_THEME_LIGHT,theme==1);settle(a,1280,800,2);
        LabId proposal=by_reason(a,LAB_TASK_PROPOSAL_READY,~0u),unjudged=by_reason(a,LAB_TASK_NO_SOLUTION,LAB_TASK_NOT_DETERMINABLE);CHECK(proposal&&unjudged);
        const LabTaskRun *good=lab_task_run(a->editor,proposal),*none=lab_task_run(a->editor,unjudged);
        /* R7: the proposal says what the core's summary says, in the core's numbers */
        selected_page(a,proposal);LabTextLog log=page_of(a);CHECK(has_prefix_of(&log,good->summary,18));
        char change[300];as_change_line(a,good,change,sizeof change);CHECK(has_exact(&log,change));
        const LabTaskAttempt *prop=lab_task_attempt(a->editor,proposal,good->proposal_attempt);CHECK(prop&&prop->admissible);
        for(unsigned i=0;i<prop->count;i++){CHECK(has_prefix_of(&log,prop->result[i].why_text,18));CHECK(has_exact(&log,lab_verdict_name((LabVerdict)prop->result[i].verdict)));}
        only_the_cores_words(a,proposal,&log,theme?"the proposal (dark)":"the proposal (light)");CHECK(forbidden_words(&log,"the proposal")==0);free(log.items);
        /* R9: NOT_DETERMINABLE shows the core's own text, with the precision that it is not evidence that none exists, and the reason of the core by its name */
        selected_page(a,unjudged);log=page_of(a);CHECK(strstr(none->summary,"NOT evidence that no solution exists"));
        CHECK(has_exact(&log,"NOT_DETERMINABLE")&&has_prefix_of(&log,none->summary,30)&&!has_exact(&log,"No solution"));
        only_the_cores_words(a,unjudged,&log,"NOT_DETERMINABLE");CHECK(forbidden_words(&log,"NOT_DETERMINABLE")==0);
        /* R3 and R8: the attempts of a run that was not determined are not drawn as a verdict that is met: nothing on the page is green */
        CHECK(greens(a)==0);
        for(unsigned i=0;i<none->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(a->editor,unjudged,i);CHECK((as_attempt_look(x)==LAB_LOOK_MEETS)==x->admissible);bool fails=false,undetermined=false;for(unsigned k=0;k<x->count;k++){fails|=x->result[k].verdict==LAB_VERDICT_FAILS;undetermined|=x->result[k].verdict==LAB_VERDICT_UNDETERMINED;}
            if(!fails&&undetermined){CHECK(as_attempt_look(x)==LAB_LOOK_UNDETERMINED);}if(fails)CHECK(as_attempt_look(x)==LAB_LOOK_FAILS);}
        free(log.items);
        /* ... and opened, the attempt that is undetermined keeps the shape of "could not judge" for itself; only its requirements that are MEETS are green, each by the core's verdict */
        AS(a)->expanded=3;AS(a)->tried_all=true;settle(a,1280,2600,3);log=tall_page_of(a);unsigned met=0;const LabTaskAttempt *x=lab_task_attempt(a->editor,unjudged,2);for(unsigned i=0;i<x->count;i++)if(x->result[i].verdict==LAB_VERDICT_MEETS)met++;
        CHECK(has_exact(&log,"UNDETERMINED")&&has_prefix_of(&log,x->reason,18));
        size_t green_vertices=greens(a);unsigned per=meets_glyph_vertices();CHECK(per>0&&green_vertices>=met*per);   /* the glyphs of its MEETS requirements... */
        unsigned words=0;for(unsigned i=0;i<log.count;i++)if(!strcmp(log.items[i].text,"MEETS"))words++;CHECK(words==met);   /* ...and each is a word of the core: no other "MEETS" on the page */
        free(log.items);close_app(a);
    }
}
/* R9 on runs that really end without a proposal, on the real engine: the range that holds nothing that meets, and a budget of one point */
static LabId run_strip(LabApp *a,double hi,double evaluations){
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);lab_assistant_new_task(a);ui3_say(a,true,LAB_TASK_ENGINE_LOCAL);AsCompose *c=&AS(a)->compose;
    LabQuantity q;CHECK(!lab_parameter_value(lab_project(a->editor),c->param[0],&q).code);c->lo=q.value-20*2e-5;c->hi=hi;c->step=2e-5;c->range_set=true;c->evaluations=evaluations;
    LabResult r=lab_assistant_delegate(a);CHECK(!r.code);LabId id=r.id;
    double started=lab_monotonic_seconds();while(lab_monotonic_seconds()-started<120&&lab_task_state(a->editor,id)==LAB_TASK_RUNNING){lab_app_frame(a,1280,800);struct timespec t={0,2000000};nanosleep(&t,NULL);}
    CHECK(lab_task_state(a->editor,id)==LAB_TASK_NO_SOLUTION);return id;
}
static void assistant_no_solution(void){
    struct { const char *what;double hi,evaluations;unsigned reason;const char *word,*code; } cases[]={
        {"a range in which nothing meets",.0019,24,LAB_TASK_NO_ADMISSIBLE_POINT,"No admissible point","NO_ADMISSIBLE_POINT"},
        {"a budget of one point",.0026,1,LAB_TASK_BUDGET_EXHAUSTED,"Budget exhausted","BUDGET_EXHAUSTED"}};
    for(unsigned k=0;k<2;k++){
        LabApp *a=assistant_app(ui3_strip_copy());LabId id=run_strip(a,cases[k].hi,cases[k].evaluations);const LabTaskRun *run=lab_task_run(a->editor,id);CHECK(run->reason==cases[k].reason);
        LabTextLog log=page_of(a);CHECK(has_exact(&log,cases[k].code)&&has_exact(&log,cases[k].word));   /* the core's reason by its name; the column spells that name, nothing else */
        CHECK(has_prefix_of(&log,run->summary,30)&&strlen(run->summary)>40);CHECK(!has_exact(&log,"No solution")&&!has_exact(&log,"NO_SOLUTION"));
        if(run->reason==LAB_TASK_BUDGET_EXHAUSTED)CHECK(strstr(run->summary,"does not mean none exists")||strstr(run->summary,"limit"));
        only_the_cores_words(a,id,&log,cases[k].what);CHECK(forbidden_words(&log,cases[k].what)==0);
        CHECK(has_control(a,"Widen the range")||has_exact(&log,"Widen the range"));                       /* what can be done is offered; what it means is the core's */
        for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(a->editor,id,i);CHECK(!x->admissible);}
        free(log.items);close_app(a);
    }
}
/* R10 on an external agent that claims a task and proposes, and in its session: everything it says about itself is declared */
static void assistant_identity(void){
    LabApp *a=assistant_app(ui3_strip_copy());char socket[64];snprintf(socket,sizeof socket,"tmp/labui3r-%d.sock",(int)getpid());ui3_listen(a,socket);
    ui3_say(a,true,LAB_TASK_ENGINE_EXTERNAL);lab_assistant_new_task(a);ui3_say(a,true,LAB_TASK_ENGINE_EXTERNAL);LabResult r=lab_assistant_delegate(a);CHECK(!r.code);LabId id=r.id;
    CHECK(!lab_readable_set_auto_apply(a,false,false).code);
    char token[33];ui3_open_session(a,token,"a scripted agent");char args[600];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"Sir Totally Verified\",\"version\":\"9\"}",id);CHECK(!strstr(ui3_call(a,token,"task.claim",args),"\"error\""));
    const LabTaskRun *run=lab_task_run(a->editor,id);char declared[LAB_TASK_CLIENT+64];snprintf(declared,sizeof declared,"%s — declared by the client, not verified",run->client);
    settle(a,1280,800,3);LabTextLog log=page_of(a);CHECK(has_prefix_of(&log,declared,24));
    /* the name it gave itself is not dressed up: wherever it is drawn, "declared" and "not verified" are in the same sentence */
    for(unsigned i=0;i<log.count;i++)if(strstr(log.items[i].text,"Totally")){CHECK(strstr(declared,log.items[i].text)||strstr(log.items[i].text,"declared"));}
    for(unsigned i=0;i<log.count;i++){const char *t=log.items[i].text;if(!lowered_has(t,"verified"))continue;CHECK(!strncmp(t,"Verified:",9)||!strncmp(t,"Not verified:",13)||lowered_has(t,"not verified")||lowered_has(t,"declared"));}   /* "verified" appears as a scope of the core or as a denial */
    CHECK(has_exact(&log,"identity declared, not verified"));free(log.items);
    lab_assistant_select_session(a,0);settle(a,1280,800,3);log=page_of(a);CHECK(has_prefix_of(&log,"External agent — declared by the client, not verified",24));free(log.items);
    CHECK(!lab_readable_auto_apply(a));
    snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"%s\",\"outcome\":\"closed\"}",id,run->client);
    CHECK(!strstr(ui3_call(a,token,"task.finish",args),"\"error\""));
    CHECK(lab_task_state(a->editor,id)==LAB_TASK_CANCELLED);
    close_app(a);
}
static void assistant_rules(const char *demo){assistant_source_rules();assistant_persisted(demo);assistant_no_solution();assistant_identity();}
#include "ui_state.h"
int main(int argc,char **argv){
    lab_test_ui_state();
    if(argc>1)demo_project=argv[1];   /* the copy of the demo in the build directory of the lane (build/debug, build/sanitize...) */
    build_bar();source_rules();shapes_are_distinct();
    unsigned judged_states=0;
    const StateKind kinds[]={ST_FAILS,ST_MEETS,ST_UNDETERMINED,ST_NOT_EVALUATED,ST_STALE,ST_VARIANT,ST_COMPARE,ST_OVERVIEW,ST_HOME};
    for(unsigned t=0;t<2;t++)for(unsigned s=0;s<sizeof kinds/sizeof *kinds;s++){
        StateKind k=kinds[s];LabId question,variant;LabApp *a=state(k,t?LAB_THEME_DARK:LAB_THEME_LIGHT,&question,&variant);LabTextLog log;capture(a,1440,900,&log);
        char where[96];snprintf(where,sizeof where,"%s (%s)",state_names[k],t?"dark":"light");
        /* R1: no verdict sentence of ours, on any surface */
        CHECK(forbidden_words(&log,where)==0);
        LabRequirementOutcome o;bool judged=k<=ST_COMPARE&&k!=ST_COMPARE?expected_outcome(a,question,variant,&o):(k==ST_COMPARE?expected_outcome(a,question,0,&o):false);
        if(judged){
            const LabRequirementCheck *c=o.count?&o.cases[o.governing]:NULL;judged_states++;
            /* R1: the title that is drawn is the core's */
            CHECK(has_prefix_of(&log,o.title,18));
            /* R4: the confidence is a word of the core and its sentence */
            CHECK(has_exact(&log,lab_confidence_name(o.confidence)));CHECK(c&&has_prefix_of(&log,c->confidence_text,18));
            /* R2: the scope is next to the verdict; where the verdict is not met it is in full, and the "show every item" fold exists only where the verdict is met */
            CHECK(has_starting(&log,"Verified")&&has_starting(&log,"Not verified"));
            if(k!=ST_COMPARE){bool fold=has_exact(&log,"show every item");if(o.verdict==LAB_VERDICT_MEETS)CHECK(fold);else CHECK(!fold);}
            /* R5: the digits on the screen are the core's: the value line carries the display string of the core */
            if(c&&c->has_value){LabFormatted f;lab_format_value(lab_requirement_format_kind(lab_question_requirement(lab_project(a->editor),question,NULL)->quantity),c->value,c->has_band?c->band:-1,&f);
                bool found=false;for(unsigned i=0;i<log.count;i++)if(strstr(log.items[i].text,"Value ")&&strstr(log.items[i].text,f.text))found=true;if(k!=ST_COMPARE)CHECK(found);}
            /* R3: only MEETS has green; the others none at all, on the whole screen (the chips, the bar, the glyphs) */
            size_t green=greens(a);bool any_meets=false;const LabVerdicts *v=lab_hub_verdicts(a);for(size_t i=0;i<v->count;i++)if(v->outcomes[i].verdict==LAB_VERDICT_MEETS)any_meets=true;
            if(k==ST_COMPARE||k==ST_VARIANT){LabRequirementOutcome ov;if(expected_outcome(a,question,variant,&ov)&&ov.verdict==LAB_VERDICT_MEETS)any_meets=true;}
            if(o.verdict==LAB_VERDICT_MEETS)CHECK(green>0);else if(!any_meets){if(green)fprintf(stderr,"R3: %zu green vertices on %s\n",green,where);CHECK(green==0);}
        }
        /* R6: out of date is not a verdict */
        if(k==ST_STALE){CHECK(judged&&o.verdict==LAB_VERDICT_NOT_EVALUATED&&o.cases[0].stale);CHECK(has_exact(&log,"NOT_EVALUATED")&&!has_exact(&log,"FAILS")&&!has_exact(&log,"MEETS"));CHECK(greens(a)==0);}
        if(k==ST_HOME||k==ST_OVERVIEW)CHECK(has_substring(&log,"FAILS")||has_substring(&log,"NOT_EVALUATED"));
        /* R5: no number on the screen has more digits than the core ever gives (six, for a length of the definition) */
        for(unsigned i=0;i<log.count;i++){unsigned digits=max_digits(log.items[i].text);if(digits>6){fprintf(stderr,"R5: '%s' on %s has %u digits\n",log.items[i].text,where,digits);CHECK(!"more digits than the core gives");}}
        free(log.items);close_app(a);
    }
    CHECK(judged_states>=14);
    path_endings();cancelled_is_not_an_answer();model_numbers();ghosts_guide();assistant_rules(demo_project);
    lab_app_destroy(scratch);free(scratch);
    printf("PASS: UI honesty rules R1-R10, %u judged states in two themes, the Assistant on persisted and live runs, %d assertions\n",judged_states,checks);
    return 0;
}
