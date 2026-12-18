/* UI-1 hard gate (A3): every surface declared as migrated is built by the real application, headless, at five window sizes, in the three appearances, at scale 1 and 2, and audited:
   no overlap between siblings, no element outside the window, no text cut without an ellipsis (checked from the draw log of the canvas, not from layout flags), nothing under the status bar or the console,
   nothing below its minimum size, every edge on the device pixel grid, one primary action per surface. A mutation fixture proves that the gate can fail. */
#include "../src/app/readable_ui.h"
#include "../src/app/questions.h"
#include "../src/app/results.h"
#include "lab/result_store.h"
#include "lab/textpane.h"
#include "../src/app/sketch_tools.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
typedef struct { const char *name;void (*setup)(LabApp *);bool console;bool long_text;bool arm,details,bar,strip,simple; } Surface;   /* simple: on the two-pane screen of UI-4 (the others on the chapters) */   /* arm: on the project of the controlled arm (devices, nets, a controller, pins, sensors) */
static const float sizes[][2]={{1024,640},{1280,800},{1440,900},{1920,1080},{2560,1440}};
static unsigned surfaces_audited,states_audited;
static unsigned total_nodes,total_texts,failed_states;

static const LabEntity *part_named(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_entity_count(p);i++)if(!strcmp(lab_entity_at(p,i)->name,name))return lab_entity_at(p,i);return NULL;}
static const LabFeature *feature_of(LabApp *a,LabId part,LabFeatureType type){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_feature_count(p);i++)if(lab_feature_at(p,i)->part==part&&lab_feature_at(p,i)->type==type)return lab_feature_at(p,i);return NULL;}
static void settle(LabApp *a,int w,int h,unsigned n){for(unsigned i=0;i<n;i++)lab_app_frame(a,w,h);}
static void select_part(LabApp *a){const LabEntity *e=part_named(a,"Box 139.104 g");CHECK(e);a->selected=e->id;a->selected_feature=0;}
static void s_home(LabApp *a){a->selected=0;a->selected_feature=0;}
static void s_part(LabApp *a){select_part(a);}
static void s_extrude(LabApp *a){select_part(a);const LabFeature *f=feature_of(a,a->selected,LAB_FEATURE_EXTRUDE);CHECK(f);lab_cad_select_feature(a,f->id);}
static void s_sketch(LabApp *a){select_part(a);const LabFeature *f=feature_of(a,a->selected,LAB_FEATURE_SKETCH);CHECK(f);lab_cad_select_feature(a,f->id);}
static void s_details(LabApp *a){s_part(a);}
static void s_sketch_mode(LabApp *a){s_sketch(a);lab_cad_edit_sketch(a,a->selected_feature,false);const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_element_count(p);i++)if(lab_element_at(p,i)->sketch==a->selected_feature){a->selected_element=lab_element_at(p,i)->id;break;}}
static void s_settings(LabApp *a){s_part(a);lab_ui_overlay_open(&a->ui,lab_id("settings"),LAB_LAYER_POPOVER,false);}
static void s_project(LabApp *a){s_part(a);lab_ui_overlay_open(&a->ui,lab_id("project"),LAB_LAYER_POPOVER,false);}
static void s_add(LabApp *a){s_part(a);lab_ui_overlay_open(&a->ui,lab_id("add"),LAB_LAYER_POPOVER,false);}
static void s_pattern(LabApp *a){s_part(a);lab_ui_overlay_open(&a->ui,lab_id("pattern"),LAB_LAYER_POPOVER,false);}
static void s_more(LabApp *a){s_home(a);lab_ui_overlay_open(&a->ui,lab_id("more"),LAB_LAYER_POPOVER,false);}
static void s_palette(LabApp *a){s_part(a);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='K',.ctrl=true});}
static void s_palette_query(LabApp *a){s_palette(a);settle(a,1280,800,2);for(const char *c="box";*c;c++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*c});}
static void s_assistant(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);}
static const LabElectricalDevice *device_named(LabApp *a,const char *name){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_device_count(p);i++)if(!strcmp(lab_device_at(p,i)->name,name))return lab_device_at(p,i);return NULL;}
static void s_circuit_empty(LabApp *a){lab_app_open_section(a,LAB_SECTION_CIRCUIT);}
static void s_circuit_home(LabApp *a){lab_app_open_section(a,LAB_SECTION_CIRCUIT);a->electrical_selected=a->net_selected=0;a->selected=0;}
static void s_circuit_device(LabApp *a){lab_app_open_section(a,LAB_SECTION_CIRCUIT);const LabElectricalDevice *d=device_named(a,"Driver0");CHECK(d);a->electrical_selected=d->id;a->net_selected=0;a->selected=d->entity;}
static void s_circuit_net(LabApp *a){lab_app_open_section(a,LAB_SECTION_CIRCUIT);const LabProject *p=lab_project(a->editor);CHECK(lab_enet_count(p));a->net_selected=lab_enet_at(p,1)->id;a->electrical_selected=0;}
static void s_circuit_menu(LabApp *a){s_circuit_device(a);lab_ui_overlay_open(&a->ui,lab_id("components"),LAB_LAYER_POPOVER,false);}
static void s_circuit_open(LabApp *a){   /* a component with nothing connected, no source, no ground: the warnings are on the schematic */
    lab_app_open_section(a,LAB_SECTION_CIRCUIT);LabElectricalDevice d=lab_device_default(LAB_E_RESISTOR);snprintf(d.name,sizeof d.name,"R1");LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_DEVICE,.device=d});CHECK(!r.code);a->electrical_selected=r.id;
    LabCommand n={.kind=LAB_SET_ENET};snprintf(n.enet.name,sizeof n.enet.name,"Lonely");CHECK(!lab_apply(a->editor,&n).code);}
static void s_code_empty(LabApp *a){lab_app_open_section(a,LAB_SECTION_CODE);}
static void s_code(LabApp *a){lab_app_open_section(a,LAB_SECTION_CODE);const LabProject *p=lab_project(a->editor);CHECK(lab_controller_count(p));a->controller_selected=lab_controller_at(p,0)->id;a->pin_selected=0;a->electrical_selected=0;}
static void s_code_pin(LabApp *a){s_code(a);const LabProject *p=lab_project(a->editor);CHECK(lab_pin_count(p));a->pin_selected=lab_pin_at(p,2)->id;}
static void s_code_sensor(LabApp *a){s_code(a);const LabProject *p=lab_project(a->editor);CHECK(lab_sensor_count(p));a->electrical_selected=lab_sensor_at(p,0)->id;}
static void s_code_error(LabApp *a){s_code(a);a->ui.focus=7300;snprintf(a->ui.edit,sizeof a->ui.edit,"s0 = clamp(s0 + dt*(0.3-adc_read(0)), -1, ;\npwm_set(2, s0);");a->ui.cursor=a->ui.anchor=strlen(a->ui.edit);}
static void s_code_menu(LabApp *a){s_code(a);lab_ui_overlay_open(&a->ui,lab_id("pins"),LAB_LAYER_POPOVER,false);}
static void s_long(LabApp *a){select_part(a);LabCommand c={.kind=LAB_RENAME,.id=a->selected};snprintf(c.name,sizeof c.name,"%s","A part whose name is far too long to fit any header, list row or title, with more words");lab_apply(a->editor,&c);}
#define S(n,f,c,l) {n,f,c,l,false,false,false,false,false}
#define ARM(n,f,c,l,d) {n,f,c,l,true,d,false,false,false}
static const Surface migrated[]={
    S("model: home (nothing selected)",s_home,false,false),S("model: part",s_part,false,false),S("model: extrude feature",s_extrude,false,false),S("model: sketch feature",s_sketch,false,false),
    S("model: sketch editing, element selected",s_sketch_mode,false,false),S("model: part with details",s_details,false,false),S("model: console open",s_part,true,false),S("model: long names",s_long,false,true),
    S("popover: view settings",s_settings,false,false),S("popover: project menu",s_project,false,false),S("popover: add",s_add,false,false),S("popover: pattern",s_pattern,false,false),S("popover: more questions",s_more,false,false),
    S("palette: Find or ask, empty",s_palette,false,false),S("palette: Find or ask, query",s_palette_query,false,false),
    /* UI-1b: Circuit and Code */
    S("circuit: empty",s_circuit_empty,false,false),ARM("circuit: nothing selected",s_circuit_home,false,false,false),ARM("circuit: component",s_circuit_device,false,false,false),ARM("circuit: component with details",s_circuit_device,false,false,true),
    ARM("circuit: net",s_circuit_net,false,false,false),ARM("circuit: components menu",s_circuit_menu,false,false,false),ARM("circuit: warnings on the schematic",s_circuit_open,false,false,false),ARM("circuit: console open",s_circuit_device,true,false,false),
    S("code: empty",s_code_empty,false,false),ARM("code: controller",s_code,false,false,false),ARM("code: pin",s_code_pin,false,false,false),ARM("code: sensor",s_code_sensor,false,false,false),ARM("code: diagnostic",s_code_error,false,false,false),ARM("code: pin menu",s_code_menu,false,false,false),
};
/* hosted surfaces: only the toolbar and the popovers of the shell belong to the gate; the editors keep their own regions (measured separately) */
static const Surface shell_only[]={S("toolbar over Assistant",s_assistant,false,false)};   /* the Assistant itself is migrated: see ui3[] below */

#include "ui2_fixture.h"
#include "ui3_fixture.h"
static void u_study_first(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
static void u_study_box(LabApp *a){open_study(a,question_named(a,LAB_Q_BUCKLING,"Box"));}
static void u_study_row(LabApp *a,unsigned row){u_study_box(a);lab_study_open_row(a,row);}
static void u_row_material(LabApp *a){u_study_row(a,LAB_STUDY_ROW_MATERIAL);}
static void u_row_support(LabApp *a){u_study_row(a,LAB_STUDY_ROW_SUPPORT);}
static void u_row_load(LabApp *a){u_study_row(a,LAB_STUDY_ROW_LOAD);}
static void u_row_limit(LabApp *a){u_study_row(a,LAB_STUDY_ROW_LIMIT);}
static void u_row_mesh(LabApp *a){u_study_row(a,LAB_STUDY_ROW_MESH);}
static void u_study_ghost(LabApp *a){   /* a new question with its support and load taken away: the ghosts and the first step of the path */
    LabId q=0;CHECK(!lab_question_create(a,LAB_Q_STATIC,question_named(a,LAB_Q_BUCKLING,"Box")?8:lab_question_default_part(a),&q).code);const LabProject *p=lab_project(a->editor);LabId drop[8];size_t n=0;
    for(size_t i=0;i<lab_structural_bc_count(p);i++)if(lab_structural_bc_at(p,i)->study==q&&n<8)drop[n++]=lab_structural_bc_at(p,i)->id;
    for(size_t i=0;i<lab_structural_load_count(p);i++)if(lab_structural_load_at(p,i)->study==q&&n<8)drop[n++]=lab_structural_load_at(p,i)->id;
    for(size_t i=0;i<n;i++){CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=drop[i]}).code);}open_study(a,q);}
static void make_many(LabApp *a,unsigned count){LabId part=question_named(a,LAB_Q_BUCKLING,"Box")?8:lab_question_default_part(a);for(unsigned i=0;i<count;i++)CHECK(!lab_question_create(a,(LabQuestionKind)(i%3),part,NULL).code);}
static void u_study_many(LabApp *a){make_many(a,30);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
static void u_result_many(LabApp *a){make_many(a,30);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}
static void u_study_support_missing(LabApp *a){u_study_ghost(a);LabId q=lab_study_selected(a);CHECK(!lab_question_set_support(a,q,false).code);}
static void u_study_running(LabApp *a){u_study_box(a);CHECK(!lab_hub_solve_question(a,lab_study_selected(a),0).code);}
static void u_study_cancelled(LabApp *a){u_study_box(a);LabId q=lab_study_selected(a);CHECK(!lab_hub_solve_question(a,q,0).code);lab_hub_cancel_question(a,q);double started=lab_monotonic_seconds();while(lab_hub_active(a,q)&&lab_monotonic_seconds()-started<30){lab_app_frame(a,1280,800);struct timespec t={0,10000000};nanosleep(&t,NULL);}}
static void u_study_ask(LabApp *a){u_study_box(a);lab_ui_overlay_open(&a->ui,lab_id("ask"),LAB_LAYER_POPOVER,false);}
static void u_study_more(LabApp *a){u_study_box(a);lab_ui_overlay_open(&a->ui,lab_id("more-questions"),LAB_LAYER_POPOVER,false);}
static void u_study_other(LabApp *a){u_study_box(a);lab_ui_overlay_open(&a->ui,lab_id("other"),LAB_LAYER_POPOVER,false);}
static void u_study_empty(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
static void u_result_overview(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_RESULT);lab_result_select(a,0);}
static void u_result_unsolved(LabApp *a){open_result(a,question_named(a,LAB_Q_BUCKLING,"Box"));}
static void u_result_empty(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}
static void u_result_fails(LabApp *a){adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_buckling,1e9).code);open_result(a,bar_buckling);}
static void u_result_meets(LabApp *a){adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_buckling,1e-3).code);open_result(a,bar_buckling);}
static void u_result_undetermined(LabApp *a){adopt_results(a,bar_static);CHECK(!lab_question_set_limit(a,bar_static,1e9).code);open_result(a,bar_static);}
static void u_result_static(LabApp *a){adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_static,1e9).code);open_result(a,bar_static);}
static void u_result_modal(LabApp *a){adopt_results(a,0);open_result(a,bar_modal);}
static void u_result_nolimit(LabApp *a){adopt_results(a,0);open_result(a,bar_path);}
static void u_result_stale(LabApp *a){adopt_results(a,0);const LabProject *p=lab_project(a->editor);LabId L=0;for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"w"))L=lab_parameter_at(p,i)->id;
    LabParameter edited=*lab_parameter(p,L);strcpy(edited.expression,"21 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=L,.parameter=edited}).code);open_result(a,bar_buckling);}
static void u_result_variant(LabApp *a){adopt_results(a,0);lab_app_open_chapter(a,LAB_CHAPTER_RESULT);lab_result_select(a,bar_buckling);lab_result_set_variant(a,bar_variant,false);}
static void u_result_compare(LabApp *a){u_result_variant(a);lab_result_set_variant(a,bar_variant,true);}
static void u_result_more(LabApp *a){u_result_fails(a);lab_ui_overlay_open(&a->ui,lab_id("more-results"),LAB_LAYER_POPOVER,false);}
static void u_home_bar(LabApp *a){adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_buckling,1e9).code);CHECK(!lab_question_set_limit(a,bar_static,1e9).code);a->selected=0;a->selected_feature=0;lab_app_open_section(a,LAB_SECTION_SHAPE);}
static void u_home_demo(LabApp *a){a->selected=0;a->selected_feature=0;}
static void u_result_chart(LabApp *a){adopt_results(a,0);open_result(a,bar_path);lab_result_show_chart(a,true);}
#define BAR(n,f,d) {n,f,false,false,false,d,true,false,false}
static const Surface ui2[]={
    S("study: first question",u_study_first,false,false),S("study: buckling question of the Box",u_study_box,false,false),S("study: Details open",u_study_box,false,false),
    S("study: material row open",u_row_material,false,false),S("study: support row open",u_row_support,false,false),S("study: load row open",u_row_load,false,false),S("study: limit row open",u_row_limit,false,false),S("study: mesh row open",u_row_mesh,false,false),
    S("study: ghost support and load (nothing set yet)",u_study_ghost,false,false),S("study: load missing",u_study_support_missing,false,false),S("study: running in the background",u_study_running,false,false),S("study: cancelled",u_study_cancelled,false,false),
    S("study: ask a question",u_study_ask,false,false),S("study: forty questions",u_study_many,false,false),S("result: forty questions",u_result_many,false,false),S("study: more questions",u_study_more,false,false),S("study: other analyses",u_study_other,false,false),S("study: console open",u_study_box,true,false),
    S("result: all requirements",u_result_overview,false,false),S("result: not evaluated",u_result_unsolved,false,false),
    BAR("result: FAILS with evidence",u_result_fails,false),BAR("result: MEETS with evidence",u_result_meets,false),BAR("result: UNDETERMINED (one solve)",u_result_undetermined,false),BAR("result: static, one solve and evidence",u_result_static,false),
    BAR("result: modal",u_result_modal,false),BAR("result: nonlinear path without a limit",u_result_nolimit,false),BAR("result: equilibrium-path chart",u_result_chart,false),BAR("result: out of date",u_result_stale,false),
    BAR("result: variant with the decision bar",u_result_variant,false),BAR("result: compare",u_result_compare,false),BAR("result: list of questions",u_result_more,false),BAR("result: Evidence and Details open",u_result_fails,true),
    BAR("home: needs attention and the strip",u_home_bar,false),S("home: demo",u_home_demo,false,false),
};

/* ---------- UI-3: the Assistant chapter, on the persisted tasks of the Box (a proposal, a run that could not judge), on the strip (a live run held at its third attempt, a draft, an agent), and on the settings ---------- */
static LabId task_named(LabApp *a,const char *part){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_task_count(p);i++)if(strstr(lab_task_at(p,i)->name,part))return lab_task_at(p,i)->id;return 0;}
static void as_open(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);settle(a,1280,800,2);}
static void as_select(LabApp *a,const char *part){as_open(a);LabId id=task_named(a,part);CHECK(id);lab_assistant_select_task(a,id);settle(a,1280,800,2);}
static void a_proposal(LabApp *a){as_select(a,"two tip-load cases");}
static void a_proposal_open(LabApp *a){a_proposal(a);AS(a)->scope_open=true;AS(a)->summary_open=true;}
static void a_undetermined(LabApp *a){as_select(a,"every load case");}
static void a_attempt_open(LabApp *a){a_undetermined(a);AS(a)->expanded=3;AS(a)->tried_all=true;}
static void a_stale(LabApp *a){a_proposal(a);LabId tw=ui3_parameter(a,"tw");LabParameter e=*lab_parameter(lab_project(a->editor),tw);strcpy(e.expression,"1.5 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=tw,.parameter=e}).code);}
static void a_applied(LabApp *a){a_proposal(a);CHECK(!lab_assistant_accept(a,task_named(a,"two tip-load cases")).code);}
static void a_undone(LabApp *a){a_applied(a);CHECK(!lab_undo(a->editor).code);}
static void a_rejected(LabApp *a){a_proposal(a);CHECK(!lab_assistant_reject(a,task_named(a,"two tip-load cases")).code);}
static void box_sentence(LabApp *a,bool details){
    as_open(a);lab_assistant_new_task(a);AsCompose *c=&AS(a)->compose;c->param[0]=ui3_parameter(a,"tw");c->param[1]=ui3_parameter(a,"tf");c->param_count=2;
    c->req[0]=ui3_requirement(a,"Buckling factor at least 3, lateral tip load");c->req[1]=ui3_requirement(a,"Buckling factor at least 3, vertical tip load");c->req_count=2;c->safer=1;c->details=details;
}
static void a_sentence_empty(LabApp *a){as_open(a);lab_assistant_new_task(a);}
static void a_sentence_box(LabApp *a){box_sentence(a,false);}
static void a_sentence_details(LabApp *a){box_sentence(a,true);}
static void a_sentence_refused(LabApp *a){box_sentence(a,false);AS(a)->compose.step=7e-4;AS(a)->compose.range_set=true;AS(a)->compose.lo=1e-3;AS(a)->compose.hi=2e-3;}
static void a_sentence_mass(LabApp *a){box_sentence(a,false);const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_requirement_count(p);i++)if(lab_requirement_at(p,i)->quantity==LAB_REQ_MASS){AS(a)->compose.req[AS(a)->compose.req_count++]=lab_requirement_at(p,i)->id;break;}}
static void overlay(LabApp *a,const char *name){lab_ui_overlay_open(&a->ui,lab_id(name),LAB_LAYER_POPOVER,false);}
static void a_pick_params(LabApp *a){a_sentence_empty(a);settle(a,1280,800,2);overlay(a,"pick-params");}
static void a_pick_sense(LabApp *a){a_sentence_empty(a);settle(a,1280,800,2);overlay(a,"pick-sense");}
static void a_pick_reqs(LabApp *a){a_sentence_box(a);settle(a,1280,800,2);overlay(a,"pick-reqs");}
static void a_pick_safer(LabApp *a){a_sentence_box(a);settle(a,1280,800,2);overlay(a,"pick-safer");}
static void a_pick_engine(LabApp *a){as_select(a,"two tip-load cases");overlay(a,"pick-engine");}
static void a_connect(LabApp *a){as_select(a,"two tip-load cases");overlay(a,"connect");}
static void a_settings(LabApp *a){as_open(a);lab_app_provider_config(a)->mode=LAB_PROVIDER_EXTERNAL;lab_assistant_settings_open(a);}
static void a_settings_local(LabApp *a){as_open(a);lab_app_provider_config(a)->mode=LAB_PROVIDER_LOCAL;lab_assistant_settings_open(a);}
static void a_settings_cloud(LabApp *a){as_open(a);lab_app_provider_config(a)->mode=LAB_PROVIDER_OPENAI;lab_assistant_settings_open(a);}
static void a_settings_refused(LabApp *a){a_settings_cloud(a);settle(a,1280,800,2);unsetenv("OPENAI_API_KEY");lab_acceptance_control(a,"Run",0);settle(a,1280,800,2);}
static void a_close_asked(LabApp *a){as_open(a);lab_assistant_select_task(a,task_named(a,"two tip-load cases"));CHECK(!lab_assistant_reject(a,task_named(a,"two tip-load cases")).code);CHECK(!lab_app_request_close(a));}
static void a_settings_popover(LabApp *a){as_open(a);lab_ui_overlay_open(&a->ui,lab_id("settings"),LAB_LAYER_POPOVER,false);}
static LabId strip_task(LabApp *a,unsigned engine,const char *name){
    lab_app_open_chapter(a,LAB_CHAPTER_ASSISTANT);ui3_say(a,true,engine);LabTask t;CHECK(!lab_assistant_compose_check(a,&t).code);if(name)snprintf(t.name,sizeof t.name,"%s",name);
    LabResult r=lab_task_set(a->editor,&t);CHECK(!r.code);settle(a,1280,800,2);lab_assistant_select_task(a,r.id);return r.id;
}
static void a_draft_local(LabApp *a){strip_task(a,LAB_TASK_ENGINE_LOCAL,NULL);}
static void a_waiting_agent(LabApp *a){strip_task(a,LAB_TASK_ENGINE_EXTERNAL,NULL);}
static void a_running(LabApp *a){ui3_running_at(a,3,1280,800);}
static void a_running_expanded(LabApp *a){ui3_running_at(a,4,1280,800);AS(a)->expanded=2;}
static void a_cancelled(LabApp *a){LabId id=ui3_running_at(a,3,1280,800);CHECK(!lab_assistant_cancel(a,id).code);for(unsigned i=0;i<200&&lab_task_state(a->editor,id)==LAB_TASK_RUNNING;i++)lab_app_frame(a,1280,800);CHECK(lab_task_state(a->editor,id)==LAB_TASK_CANCELLED);}
static void a_sixteen(LabApp *a){
    for(unsigned i=0;i<16;i++){char name[96];snprintf(name,sizeof name,"%s task %c%c%c: the strip as light as can be proved, with a name that is longer than a column",i%2?"Another":"A",(char)('a'+i),(char)('b'+i),(char)('c'+i));ui3_say(a,true,i%3==0?LAB_TASK_ENGINE_EXTERNAL:LAB_TASK_ENGINE_LOCAL);
        LabTask t;CHECK(!lab_assistant_compose_check(a,&t).code);snprintf(t.name,sizeof t.name,"%s",name);CHECK(!lab_task_set(a->editor,&t).code);}
    as_open(a);
}
static void a_long_name(LabApp *a){LabId id=strip_task(a,LAB_TASK_ENGINE_LOCAL,"A task whose name is far too long to fit any header, list row or title, with a great many more words than anyone would write");(void)id;}
static LabId external_task(LabApp *a,char token[33],unsigned points){
    CHECK(!lab_readable_set_auto_apply(a,false,false).code);
    LabId id=strip_task(a,LAB_TASK_ENGINE_EXTERNAL,NULL);ui3_open_session(a,token,"scripted bisection agent (no language model)");char args[600];
    snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"scripted-bisection-agent\",\"version\":\"1.0\"}",id);CHECK(!strstr(ui3_call(a,token,"task.claim",args),"\"error\""));
    char identity[LAB_TASK_CLIENT];snprintf(identity,sizeof identity,"%s",lab_task_run(a->editor,id)->client);
    const LabRequirement *rq=lab_requirement(lab_project(a->editor),ui3_requirement(a,"Buckling factor at least 2"));CHECK(!strstr(ui3_call(a,token,"draft.create","{}"),"\"error\""));
    for(unsigned n=0;n<points;n++){unsigned k=n?46:50;
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"index\":[%u]}",id,k);const char *point=ui3_call(a,token,"task.point",args);const char *at=strstr(point,"\"parameter\":\"");CHECK(at);char parameter[32];sscanf(at+13,"%31[^\"]",parameter);at=strstr(point,"\"expression\":\"");CHECK(at);char expression[64];sscanf(at+14,"%63[^\"]",expression);
        snprintf(args,sizeof args,"{\"id\":\"%s\",\"expression\":\"%s\"}",parameter,expression);CHECK(!strstr(ui3_call(a,token,"parameter.set",args),"\"error\""));
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"compute\":\"cpu\"}",rq->evidence[0]);CHECK(!strstr(ui3_call(a,token,"verification.study.run",args),"\"error\""));
        snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"%s\",\"index\":[%u]}",id,identity,k);CHECK(!strstr(ui3_call(a,token,"task.attempt.record",args),"\"error\""));}
    settle(a,1280,800,3);lab_assistant_select_task(a,id);return id;
}
static void a_agent_working(LabApp *a){char token[33];external_task(a,token,2);}
static void a_agent_proposed(LabApp *a){char token[33];LabId id=external_task(a,token,2);const LabTaskRun *run=lab_task_run(a->editor,id);unsigned best=run->attempts;
    for(unsigned i=0;i<run->attempts;i++){const LabTaskAttempt *x=lab_task_attempt(a->editor,id,i);if(x->admissible&&(best==run->attempts||x->value[0]<lab_task_attempt(a->editor,id,best)->value[0]))best=i;}CHECK(best<run->attempts);
    char args[400];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"client\":\"%s\",\"attempt\":%u}",id,run->client,best);CHECK(!strstr(ui3_call(a,token,"task.propose",args),"\"error\""));settle(a,1280,800,3);}
static void a_session_draft(LabApp *a){char token[33];external_task(a,token,2);lab_assistant_select_session(a,0);}
static void a_session_applied(LabApp *a){as_open(a);char token[33];ui3_open_session(a,token,"an agent that adds a part");CHECK(!strstr(ui3_call(a,token,"draft.create","{}"),"\"error\""));CHECK(!strstr(ui3_call(a,token,"part.create","{\"name\":\"Bracket made by an agent\"}"),"\"error\""));
    lab_assistant_select_session(a,0);settle(a,1280,800,3);CHECK(!lab_app_agent_call(a,0,"draft.commit","{}").code);settle(a,1280,800,3);}
static void a_session_rejected(LabApp *a){as_open(a);char token[33];ui3_open_session(a,token,"an agent that adds a part");CHECK(!strstr(ui3_call(a,token,"draft.create","{}"),"\"error\""));CHECK(!strstr(ui3_call(a,token,"part.create","{\"name\":\"Bracket made by an agent\"}"),"\"error\""));
    lab_assistant_select_session(a,0);settle(a,1280,800,3);CHECK(!lab_app_agent_call(a,0,"draft.discard","{}").code);settle(a,1280,800,3);}
static void a_session_calls(LabApp *a){a_session_applied(a);AS(a)->calls_open=true;}
static void a_no_agent(LabApp *a){as_open(a);}
#define STRIP(n,f) {n,f,false,false,false,false,false,true,false}
static const Surface ui3[]={
    S("assistant: proposal of the Box (persisted)",a_proposal,false,false),S("assistant: proposal, scope and summary open",a_proposal_open,false,false),S("assistant: could not judge (persisted)",a_undetermined,false,false),S("assistant: an undetermined attempt open",a_attempt_open,false,false),
    S("assistant: proposal out of date",a_stale,false,false),S("assistant: applied",a_applied,false,false),S("assistant: applied, later undone",a_undone,false,false),S("assistant: rejected",a_rejected,false,false),S("assistant: console open",a_proposal,true,false),
    S("assistant: sentence, empty",a_sentence_empty,false,false),S("assistant: sentence, said",a_sentence_box,false,false),S("assistant: sentence, details open",a_sentence_details,false,false),S("assistant: sentence refused by the core",a_sentence_refused,false,false),S("assistant: sentence with a mass limit",a_sentence_mass,false,false),
    S("popover: assistant, what changes",a_pick_params,false,false),S("popover: assistant, make it",a_pick_sense,false,false),S("popover: assistant, requirements",a_pick_reqs,false,false),S("popover: assistant, safer direction",a_pick_safer,false,false),S("popover: assistant, who runs a task",a_pick_engine,false,false),S("popover: assistant, connect an agent",a_connect,false,false),S("popover: settings with the Assistant",a_settings_popover,false,false),
    S("sheet: assistant settings, external agent",a_settings,false,false),S("sheet: assistant settings, local program",a_settings_local,false,false),S("sheet: assistant settings, a hosted model",a_settings_cloud,false,false),S("sheet: assistant settings, nothing started",a_settings_refused,false,false),S("sheet: closing with something unsaved",a_close_asked,false,false),
    S("assistant: no agent yet",a_no_agent,false,false),STRIP("assistant: an agent session with a draft",a_session_draft),S("assistant: a session applied",a_session_applied,false,false),S("assistant: a session rejected",a_session_rejected,false,false),S("assistant: the calls of a session",a_session_calls,false,false),
    STRIP("assistant: a task ready to run",a_draft_local),STRIP("assistant: a task waiting for an agent",a_waiting_agent),STRIP("assistant: running, three attempts",a_running),STRIP("assistant: running, an attempt open",a_running_expanded),STRIP("assistant: cancelled",a_cancelled),
    STRIP("assistant: an agent is working",a_agent_working),STRIP("assistant: an agent proposed",a_agent_proposed),STRIP("assistant: sixteen tasks, long names",a_sixteen),STRIP("assistant: a task with a very long name",a_long_name),
};
/* ---------- UI-4 step 3: the two-pane screen (the text, the scene, the round buttons, the popovers, a diagnostic, a conflict, the verdicts, the tabs) ---------- */
static LabTextDoc *model_doc(LabApp *a){return lab_textpane_doc(lab_readable_pane(a,0));}
static void r_text(LabApp *a){(void)a;}
static void r_scrolled(LabApp *a){settle(a,1280,800,2);lab_textpane_set_scroll(lab_readable_pane(a,0),900);}
static void r_focused(LabApp *a){settle(a,1280,800,2);LabTextDoc *d=model_doc(a);lab_textpane_focus(lab_readable_pane(a,0),&a->ui);lab_textdoc_select(d,lab_textdoc_line_start(d,3),lab_textdoc_line_end(d,6));}
static void r_diagnostic(LabApp *a){settle(a,1280,800,2);LabTextDoc *d=model_doc(a);const char *t=lab_textdoc_text(d),*at=strstr(t," mm");CHECK(at);size_t off=(size_t)(at-t)+1;lab_textdoc_select(d,off,off+2);CHECK(lab_textdoc_insert(d,"parsecs"));lab_readable_apply_now(a);CHECK(lab_readable_problems(a)>0);}
static void r_overlay(LabApp *a,const char *name){settle(a,1280,800,2);lab_ui_overlay_open(&a->ui,lab_id(name),LAB_LAYER_POPOVER,false);}
static void r_more(LabApp *a){r_overlay(a,"hud-more");}
static void r_add(LabApp *a){r_overlay(a,"hud-add");}
static void r_runs_on(LabApp *a){r_overlay(a,"runs-on");char words[64];lab_readable_agent_words(a,words,sizeof words);CHECK(!strcmp(words,"Agent: None"));}   /* no AI: exactly "Agent: None" (ui6, the owner's words) */
static void r_project(LabApp *a){r_overlay(a,"project");}   /* SAVE: save, open, reload and export in one menu */
static void r_notes(LabApp *a){lab_readable_set_tab(a,1);settle(a,1280,800,1);LabTextDoc *d=lab_textpane_doc(lab_readable_pane(a,1));CHECK(lab_textdoc_replace(d,"Ask the supplier about the 6061 sheet thickness.\nThe bracket must clear the cable tray by 12 mm."));}
static void r_assistant(LabApp *a){lab_readable_set_tab(a,2);}
static void r_verdicts(LabApp *a){adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_static,1e9).code);settle(a,1280,800,3);}
static void r_running(LabApp *a){settle(a,1280,800,2);CHECK(!lab_readable_run_all(a).code);CHECK(lab_hub_active(a,0));}
static void r_changed(LabApp *a){settle(a,1280,800,2);const LabProject *p=lab_project(a->editor);LabParameter e={0};for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"w"))e=*lab_parameter_at(p,i);CHECK(e.id);
    strcpy(e.expression,"22 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=e.id,.parameter=e}).code);settle(a,1280,800,1);CHECK(strstr(lab_textdoc_text(model_doc(a)),"w = 22 mm"));
    char said[200];LabColor c;lab_readable_bottom_line(a,said,sizeof said,&c);CHECK(!said[0]);}   /* a change no path named is marked, not said */
static void r_conflict(LabApp *a){settle(a,1280,800,2);LabTextDoc *d=model_doc(a);const char *t=lab_textdoc_text(d),*at=strstr(t,"static study");CHECK(at);at=strstr(at,"mesh ");CHECK(at);size_t off=(size_t)(at-t)+5;
    lab_textdoc_set_cursor(d,off,false);CHECK(lab_textdoc_insert(d,"1"));CHECK(!lab_question_set_force(a,bar_static,1234).code);settle(a,1280,800,1);CHECK(lab_readable_conflict(a));}
static void r_wide(LabApp *a){settle(a,1280,800,1);LabEvent e={.kind=LAB_EVENT_DOWN,.button=0,.x=lab_readable_viewport(a,1280,756).x-1,.y=300};lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=e.x,.y=e.y});lab_app_event(a,&e);
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=900,.y=300});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=900,.y=300});CHECK(lab_readable_viewport(a,1280,756).x>800);}
/* UI-4 step 4a: the folded and unfolded text, the card of an object, the + library searched and opened to every record type, the field with its legend and card, the
   deformation, the scene waiting for a face, the views and Docs. */
static void r_unfolded(LabApp *a){settle(a,1280,800,1);lab_textpane_unfold_all(lab_readable_pane(a,0),true);}
static LabSceneObject first_of(LabApp *a,LabSceneKind kind,const char *record){const AgentRecord *r=lab_agent_record(record);const LabProject *p=lab_project(a->editor);CHECK(r&&r->count(p));return (LabSceneObject){kind,0,*(const LabId*)r->at(p,0)};}
static void r_card(LabApp *a,LabSceneKind kind,const char *record){settle(a,1280,800,2);LabRect v=a->viewport;lab_readable_scene_open_card(a,first_of(a,kind,record),v.x+v.w*.5f,v.y+v.h*.5f);settle(a,1280,800,1);CHECK(lab_ui_overlay_is_open(&a->ui,lab_id("scene-object")));}
static void r_card_load(LabApp *a){r_card(a,SEL_LOAD,"structural.load");}
static void r_card_support(LabApp *a){r_card(a,SEL_SUPPORT,"structural.bc");}
static void r_card_part(LabApp *a){r_card(a,SEL_REGION,"structural.region");}
static void r_library_search(LabApp *a){r_overlay(a,"hud-add");a->ui.focus=LAB_LIBRARY_FIELD;snprintf(a->ui.edit,sizeof a->ui.edit,"steel");}
static void r_library_all(LabApp *a){r_overlay(a,"hud-add");a->readable->add_expanded=~0u;}
static void r_result(LabApp *a){settle(a,1280,800,1);adopt_results(a,0);CHECK(!lab_question_set_limit(a,bar_static,1e9).code);lab_readable_show_result(a,bar_static,0);settle(a,1280,800,3);CHECK(lab_readable_result_shown(a));}
static void r_deformation(LabApp *a){settle(a,1280,800,1);adopt_results(a,0);lab_readable_show_result(a,bar_static,1);settle(a,1280,800,3);CHECK(lab_readable_result_shown(a));}
static void r_picking(LabApp *a){settle(a,1280,800,2);lab_readable_scene_start_pick(a,first_of(a,SEL_LOAD,"structural.load"),"Click the face it acts on · Esc keeps the first face");}
static void r_views(LabApp *a){r_overlay(a,"views");}
static void r_docs(LabApp *a){r_overlay(a,"docs");}
/* UI-4 step 4b: an agent's isolated draft shown as a diff with its bar (shown, hidden, made on an older model), the lines it changed once accepted with who changed them
   (and the tooltip), the recent changes under ⋯, the agent selector with a connected agent. */
static void r_agent(LabApp *a,const char *model,char token[33]){
    char req[512];snprintf(req,sizeof req,"{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"session.create\",\"params\":{\"api_version\":2,\"goal\":\"a stiffer strip\",\"model\":\"%s\",\"permissions\":63}}",model);
    lab_agent_request(lab_app_agent_host(a),req,ui3_reply,sizeof ui3_reply);const char *at=strstr(ui3_reply,"\"session\":\"");CHECK(at);memcpy(token,at+11,32);token[32]=0;
    CHECK(!strstr(ui3_call(a,token,"draft.create","{}"),"\"error\""));
}
static void r_set(LabApp *a,const char *token,const char *name,const char *expression){
    const LabProject *p=lab_project(a->editor);LabId id=0;for(size_t i=0;i<lab_parameter_count(p)&&!id;i++)if(!strcmp(lab_parameter_at(p,i)->name,name))id=lab_parameter_at(p,i)->id;CHECK(id);
    char args[160];snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\",\"expression\":\"%s\"}",id,expression);CHECK(!strstr(ui3_call(a,token,"parameter.set",args),"\"error\""));
}
static void r_proposal(LabApp *a){settle(a,1280,800,2);CHECK(!lab_readable_set_auto_apply(a,false,false).code);char token[33];r_agent(a,"GPT",token);r_set(a,token,"L","1200 mm");r_set(a,token,"t","3 mm");settle(a,1280,800,2);
    CHECK(lab_readable_reviewing(a)&&a->readable->review.changes==2&&a->readable->review.valid&&!strcmp(a->readable->review.who,"GPT"));
    CHECK(strstr(lab_textdoc_text(model_doc(a)),"L = 1000 mm")&&!strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm"));}   /* the live text is untouched */
static void r_proposal_hidden(LabApp *a){r_proposal(a);a->readable->review.hidden=true;settle(a,1280,800,1);CHECK(!lab_readable_reviewing(a));}
static void r_proposal_stale(LabApp *a){r_proposal(a);const LabProject *p=lab_project(a->editor);LabParameter e={0};for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"W"))e=*lab_parameter_at(p,i);CHECK(e.id);
    strcpy(e.expression,"26 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=e.id,.parameter=e}).code);settle(a,1280,800,2);CHECK(lab_readable_reviewing(a)&&!a->readable->review.current&&!a->readable->review.valid);}
static void r_attributed(LabApp *a){r_proposal(a);CHECK(!lab_readable_review_decide(a,true).code);settle(a,1280,800,2);CHECK(!lab_readable_reviewing(a));
    const LabTextDoc *d=model_doc(a);const char *t=lab_textdoc_text(d),*at=strstr(t,"L = 1200 mm");CHECK(at);char who[40],tip[200];
    CHECK(lab_textpane_changed_by(lab_readable_pane(a,0),lab_textdoc_line_of(d,(size_t)(at-t)),lab_monotonic_seconds(),who,sizeof who,tip,sizeof tip)&&!strcmp(who,"GPT")&&strstr(tip,"not verified"));}
static void r_attributed_tooltip(LabApp *a){r_attributed(a);const LabTextDoc *d=model_doc(a);const char *t=lab_textdoc_text(d);LabRect box;
    CHECK(lab_textpane_author_rect(lab_readable_pane(a,0),lab_textdoc_line_of(d,(size_t)(strstr(t,"L = 1200 mm")-t)),&box));lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=box.x+box.w*.5f,.y=box.y+box.h*.5f});
    size_t line=lab_textdoc_line_of(d,(size_t)(strstr(t,"L = 1200 mm")-t));char tip[200];CHECK(lab_textpane_changed_by(lab_readable_pane(a,0),line,lab_monotonic_seconds(),NULL,0,tip,sizeof tip));
    snprintf(a->ui.hover_label,sizeof a->ui.hover_label,"%s",tip);a->ui.hover_since=lab_monotonic_seconds()-1;}   /* the pointer has rested there: the tooltip is on show */
static void r_recent(LabApp *a){r_attributed(a);lab_ui_overlay_open(&a->ui,lab_id("recent"),LAB_LAYER_POPOVER,false);CHECK(a->readable->recent_count>=1);}
static void r_runs_on_agent(LabApp *a){settle(a,1280,800,2);char token[33];r_agent(a,"Claude",token);r_overlay(a,"runs-on");}
/* The owner's notes on 4b: Agent changes set to Apply automatically (the agent menu with it, an agent's draft applied by itself once the session is quiet, a stale draft
   rejected with its note in the recent changes), the sentence of an undo, the view cube turned to the top. The quiet of the session is moved back instead of waited for. */
static void r_runs_on_auto(LabApp *a){settle(a,1280,800,2);CHECK(!lab_readable_set_auto_apply(a,true,false).code);AS(a)->compose.engine=LAB_TASK_ENGINE_EXTERNAL;r_overlay(a,"runs-on");
    char words[64];lab_readable_agent_words(a,words,sizeof words);CHECK(!strcmp(words,"Agent: API · auto"));}
/* Step 4e: the session goes on. Applied automatically once the agent pauses, the session stays open on the same draft: the agent's next edit after the pause works and is
   applied in its turn, and its own draft.commit still closes the session. */
static AgentSession *last_session(LabApp *a){LabAgentHost *h=lab_app_agent_host(a);return &h->sessions[lab_agent_session_count(h)-1];}
static void r_auto_applied(LabApp *a){settle(a,1280,800,2);CHECK(!lab_readable_set_auto_apply(a,true,false).code);char token[33];r_agent(a,"GPT",token);r_set(a,token,"L","1200 mm");settle(a,1280,800,2);
    CHECK(!lab_readable_reviewing(a)&&a->readable->review.waiting&&strstr(lab_textdoc_text(model_doc(a)),"L = 1000 mm"));   /* the agent has not paused yet: nothing on show, nothing applied */
    a->readable->review.quiet_since-=AUTO_SETTLE+1;settle(a,1280,800,3);const struct LabReadableUi *r=a->readable;
    CHECK(strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm")&&r->recent_count&&r->recent[0].automatic&&!strcmp(r->recent[0].who,"GPT"));
    CHECK(strstr(r->said,"Applied automatically (GPT): L 1000 mm → 1200 mm"));
    CHECK(last_session(a)->state==AGENT_READY&&last_session(a)->draft&&!lab_agent_draft_changes(lab_app_agent_host(a),lab_agent_session_count(lab_app_agent_host(a))-1));   /* open, nothing left to apply */
    a->readable->review.quiet_since-=5;r_set(a,token,"t","3 mm");settle(a,1280,800,2);   /* it pauses five seconds, then goes on: no error */
    CHECK(!lab_readable_reviewing(a)&&strstr(lab_textdoc_text(model_doc(a)),"t = 2 mm"));
    a->readable->review.quiet_since-=AUTO_SETTLE+1;settle(a,1280,800,3);CHECK(strstr(lab_textdoc_text(model_doc(a)),"t = 3 mm")&&strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm"));
    CHECK(last_session(a)->state==AGENT_READY);}
/* A draft whose changes were made on an older model (the person changed the live model in the meantime) is never forced and no longer thrown away by itself: the bar says so,
   and the agent can go on calling tools until the person decides. */
static void r_auto_stale(LabApp *a){settle(a,1280,800,2);CHECK(!lab_readable_set_auto_apply(a,true,false).code);char token[33];r_agent(a,"Claude",token);r_set(a,token,"t","3 mm");
    const LabProject *p=lab_project(a->editor);LabParameter e={0};for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,"W"))e=*lab_parameter_at(p,i);CHECK(e.id);
    strcpy(e.expression,"26 mm");CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=e.id,.parameter=e}).code);settle(a,1280,800,2);
    a->readable->review.quiet_since-=AUTO_SETTLE+1;settle(a,1280,800,3);const struct LabReadableUi *r=a->readable;
    CHECK(last_session(a)->state==AGENT_READY&&lab_readable_reviewing(a)&&!r->review.current&&!r->review.valid&&strstr(r->review.why,"older model"));
    CHECK(strstr(lab_textdoc_text(model_doc(a)),"t = 2 mm"));r_set(a,token,"L","1100 mm");settle(a,1280,800,2);CHECK(lab_readable_reviewing(a));}   /* the agent goes on: no error */
/* Ask before applying: Accept is applied and the session goes on; the agent's next edit is the next proposal. */
static void r_accept_goes_on(LabApp *a){r_proposal(a);LabAgentHost *h=lab_app_agent_host(a);char token[33];snprintf(token,sizeof token,"%s",lab_agent_session_token(h,lab_agent_session_count(h)-1));
    CHECK(!lab_readable_review_decide(a,true).code);settle(a,1280,800,2);CHECK(!lab_readable_reviewing(a)&&last_session(a)->state==AGENT_READY&&strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm"));
    r_set(a,token,"W","24 mm");settle(a,1280,800,2);CHECK(lab_readable_reviewing(a)&&a->readable->review.changes==1&&a->readable->review.valid);}
static void r_undone(LabApp *a){r_changed(a);CHECK(!lab_undo(a->editor).code);lab_readable_attribute(a,"undo","Undo");settle(a,1280,800,2);
    char said[200];LabColor c;lab_readable_bottom_line(a,said,sizeof said,&c);CHECK(!strncmp(said,"Undone: w 22 mm → ",strlen("Undone: w 22 mm → ")));}
static void r_cube_top(LabApp *a){settle(a,1280,800,2);float x,y;CHECK(lab_readable_cube_point(a,4,&x,&y));lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});settle(a,1280,800,2);CHECK(a->standard_view==4);}
/* ui6, the owner's hands-on review: the cube turned along an edge (out of a face view without the ▾ menu), ⋯ clicked while the pointer rests on it (no tooltip over its menu), the assistant
   tab as a list and one task, session or new task at a time (Details, ⋯), and the Assistant settings opened from the two-pane screen. */
static void finish_ease(LabApp *a){a->readable->view_ease_at-=10;settle(a,1280,800,2);CHECK(!lab_readable_view_easing(a));}
static void r_cube_edge(LabApp *a){r_cube_top(a);finish_ease(a);const int edge[3]={0,-1,1};float x,y;CHECK(lab_readable_cube_point_dir(a,edge,&x,&y));
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});settle(a,1280,800,2);
    finish_ease(a);CHECK(a->standard_view==7&&fabs(a->camera.pitch-LAB_PI/4)<1e-9);}
static void r_more_clicked(LabApp *a){settle(a,1280,800,2);LabRect b;CHECK(lab_ui_find(&a->ui,"More",0,&b));float x=b.x+b.w*.5f,y=b.y+b.h*.5f;
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});settle(a,1280,800,2);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});
    settle(a,1280,800,2);a->ui.hover_since-=5;settle(a,1280,800,1);CHECK(lab_ui_overlay_is_open(&a->ui,lab_id("hud-more"))&&!a->ui.tooltip_shown);}
static void r_as_tab(LabApp *a){lab_readable_set_tab(a,2);settle(a,1280,800,2);}
static void r_as_pick(LabApp *a,const char *part){r_as_tab(a);LabId id=task_named(a,part);CHECK(id);lab_assistant_select_task(a,id);lab_assistant_pane_open(a,true);settle(a,1280,800,2);CHECK(lab_assistant_pane_detail(a));}
static void r_as_task(LabApp *a){r_as_pick(a,"two tip-load cases");CHECK(lab_ui_find(&a->ui,"Accept",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Reject",0,&(LabRect){0}));}
static void r_as_details(LabApp *a){r_as_task(a);AS(a)->pane_details=true;}
static void r_as_undetermined(LabApp *a){r_as_pick(a,"every load case");AS(a)->pane_details=true;}
static void r_as_more(LabApp *a){r_as_task(a);lab_ui_overlay_open(&a->ui,lab_id("pane-more"),LAB_LAYER_POPOVER,false);}
static void r_as_new(LabApp *a){r_as_tab(a);lab_assistant_new_task(a);lab_assistant_pane_open(a,true);}
static void r_as_new_details(LabApp *a){r_as_new(a);AsCompose *c=&AS(a)->compose;c->param[0]=ui3_parameter(a,"tw");c->param[1]=ui3_parameter(a,"tf");c->param_count=2;
    c->req[0]=ui3_requirement(a,"Buckling factor at least 3, lateral tip load");c->req[1]=ui3_requirement(a,"Buckling factor at least 3, vertical tip load");c->req_count=2;c->safer=1;c->details=true;}
static void r_as_session(LabApp *a){settle(a,1280,800,2);CHECK(!lab_readable_set_auto_apply(a,false,false).code);char token[33];r_agent(a,"GPT",token);r_set(a,token,"L","1200 mm");r_set(a,token,"t","3 mm");
    r_as_tab(a);lab_assistant_select_session(a,lab_agent_session_count(lab_app_agent_host(a))-1);lab_assistant_pane_open(a,true);settle(a,1280,800,2);CHECK(lab_ui_find(&a->ui,"Apply",0,&(LabRect){0}));AS(a)->pane_details=true;}
static void r_as_history(LabApp *a){r_as_task(a);CHECK(!lab_assistant_reject(a,task_named(a,"two tip-load cases")).code);lab_assistant_pane_open(a,false);AS(a)->pane_history=true;settle(a,1280,800,2);}
static void r_as_settings(LabApp *a){settle(a,1280,800,2);lab_app_provider_config(a)->mode=LAB_PROVIDER_EXTERNAL;lab_assistant_settings_open(a);}
static void r_as_settings_program(LabApp *a){settle(a,1280,800,2);lab_app_provider_config(a)->mode=LAB_PROVIDER_LOCAL;lab_assistant_settings_open(a);}
static void r_as_settings_hosted(LabApp *a){settle(a,1280,800,2);lab_app_provider_config(a)->mode=LAB_PROVIDER_ANTHROPIC;lab_assistant_settings_open(a);}
/* UI-4 step 4e: the sketch mode of the scene (the plane, the bar of tools, a line and its guides, a length typed, the popover of a dimension, a fillet, an open profile said, the
   prompt after Done, a sketch of the text edited). The camera's ease is finished at once so that the points clicked are where the test computes them. */
static LabSketchSession *sk(LabApp *a){return &a->readable->sketch;}
static void sk_settle(LabApp *a){sk(a)->ease_at-=10;settle(a,1280,800,2);}
static void sk_screen(LabApp *a,double x_mm,double y_mm,float *x,float *y){CHECK(lab_readable_sketch_screen(a,(LabVec2){x_mm*1e-3,y_mm*1e-3},x,y));}
static void sk_click(LabApp *a,double x_mm,double y_mm){float x,y;sk_screen(a,x_mm,y_mm,&x,&y);lab_readable_sketch_click(a,x,y);}
static void sk_start(LabApp *a){settle(a,1280,800,2);lab_readable_sketch_begin(a,0);settle(a,1280,800,1);CHECK(sk(a)->stage==SKETCH_PLANE&&lab_ui_find(&a->ui,"Cancel sketch",0,&(LabRect){0}));}
static void sk_xy(LabApp *a){sk_start(a);CHECK(!lab_readable_sketch_plane(a,LAB_XY).code);sk_settle(a);CHECK(sk(a)->stage==SKETCH_DRAW&&lab_ui_find(&a->ui,"Done",0,&(LabRect){0})&&lab_ui_find(&a->ui,"Fillet",0,&(LabRect){0}));}
static void sk_rect(LabApp *a){sk_xy(a);lab_readable_sketch_set_tool(a,TOOL_RECT);sk_click(a,0,0);sk_click(a,60,40);settle(a,1280,800,1);CHECK(sk(a)->acts==1&&sk(a)->profile_ok);}
static void r_sk_plane(LabApp *a){sk_start(a);}
static void r_sk_line(LabApp *a){sk_xy(a);sk_click(a,0,0);sk_click(a,40,0);float x,y;sk_screen(a,.3,25,&x,&y);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});
    CHECK(sk(a)->clicks==2);}   /* the pointer near x = 0: a vertical guide through the first point */
static void r_sk_typed(LabApp *a){sk_xy(a);sk_click(a,0,0);float x,y;sk_screen(a,30,10,&x,&y);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});
    for(const char *c="100";*c;c++)lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=(unsigned char)*c});CHECK(sk(a)->typing&&!strcmp(sk(a)->typed[0],"100"));}
static void r_sk_dimension(LabApp *a){sk_rect(a);lab_readable_sketch_set_tool(a,TOOL_DIMENSION);float x,y;sk_screen(a,30,0,&x,&y);lab_readable_sketch_open_popover(a,x,y);settle(a,1280,800,1);
    CHECK(sk(a)->popping&&lab_ui_overlay_is_open(&a->ui,lab_id("sketch-pop"))&&sk(a)->pending.what==1&&!strcmp(sk(a)->pending.expression,"60 mm"));}
static void r_sk_fillet(LabApp *a){sk_rect(a);lab_readable_sketch_set_tool(a,TOOL_FILLET);float x,y;sk_screen(a,60,40,&x,&y);lab_readable_sketch_open_popover(a,x,y);CHECK(sk(a)->popping&&sk(a)->pending.a_point==2);
    CHECK(!lab_readable_sketch_apply_popover(a,"8 mm").code&&sk(a)->profile_ok&&sk(a)->acts==2&&!sk(a)->popping);char note[200];bool bad;CHECK(lab_readable_sketch_note(a,note,sizeof note,&bad)&&!bad&&strstr(note,"Closed profile"));}
static void r_sk_open(LabApp *a){sk_xy(a);sk_click(a,0,0);sk_click(a,40,0);sk_click(a,40,30);lab_readable_sketch_key(a,LAB_KEY_ENTER);settle(a,1280,800,1);
    char note[200];bool bad;CHECK(sk(a)->acts==1&&lab_readable_sketch_note(a,note,sizeof note,&bad)&&bad&&strstr(note,"Not a closed profile"));}
static void r_sk_done(LabApp *a){sk_rect(a);CHECK(!lab_readable_sketch_done(a).code&&sk(a)->stage==SKETCH_DONE);settle(a,1280,800,2);
    CHECK(strstr(lab_textdoc_text(model_doc(a)),"rectangle (0, 0) size (60 mm, 40 mm)")&&lab_ui_find(&a->ui,"Make it solid",0,&(LabRect){0}));}
static void r_sk_edit(LabApp *a){settle(a,1280,800,2);LabTextDoc *d=model_doc(a);const char *t=lab_textdoc_text(d),*at=strstr(t,"sketch \"Strip section\"");CHECK(at);size_t line=lab_textdoc_line_of(d,(size_t)(at-t));
    lab_textpane_focus(lab_readable_pane(a,0),&a->ui);lab_textdoc_set_cursor(d,(size_t)(at-t)+3,false);settle(a,1280,800,2);LabRect box;CHECK(lab_textpane_note_rect(lab_readable_pane(a,0),line,&box));
    LabId sketch=lab_readable_sketch_of_line(a,line);CHECK(sketch);lab_ui_clear_focus(&a->ui);lab_readable_sketch_begin(a,sketch);sk_settle(a);CHECK(sk(a)->stage==SKETCH_DRAW&&sk(a)->editing&&sk(a)->solved.count==1);}
#define SIMPLE(n,f,c,bar) {n,f,c,false,false,false,bar,false,true}
static const Surface ui4[]={
    SIMPLE("simple: the demo as text",r_text,false,false),SIMPLE("simple: the demo, scrolled",r_scrolled,false,false),SIMPLE("simple: the text focused, a selection",r_focused,false,false),
    SIMPLE("simple: a diagnostic",r_diagnostic,false,false),SIMPLE("simple: console open",r_text,true,false),SIMPLE("simple: the divider dragged",r_wide,false,false),
    SIMPLE("popover: simple, more",r_more,false,false),SIMPLE("popover: simple, add",r_add,false,false),SIMPLE("popover: simple, runs on",r_runs_on,false,false),
    SIMPLE("popover: simple, project",r_project,false,false),
    SIMPLE("simple: notes tab",r_notes,false,false),SIMPLE("simple: assistant tab",r_assistant,false,false),
    SIMPLE("simple: the bar with its verdicts",r_verdicts,false,true),SIMPLE("simple: running every question",r_running,false,true),SIMPLE("simple: changed elsewhere",r_changed,false,true),
    SIMPLE("simple: a conflict",r_conflict,false,true),
    SIMPLE("simple: details unfolded",r_unfolded,false,false),SIMPLE("popover: simple, the card of a load",r_card_load,false,true),SIMPLE("popover: simple, the card of a support",r_card_support,false,true),
    SIMPLE("popover: simple, the card of a part",r_card_part,false,true),SIMPLE("popover: simple, the library searched",r_library_search,false,false),SIMPLE("popover: simple, every record type",r_library_all,false,false),
    SIMPLE("simple: the field, its legend and card",r_result,false,true),SIMPLE("simple: the deformation",r_deformation,false,true),SIMPLE("simple: waiting for a face",r_picking,false,true),
    SIMPLE("popover: simple, views",r_views,false,false),SIMPLE("popover: simple, docs",r_docs,false,false),
    SIMPLE("simple: an agent's proposal as a diff",r_proposal,false,false),SIMPLE("simple: a proposal, hidden behind its bar",r_proposal_hidden,false,false),
    SIMPLE("simple: a proposal made on an older model",r_proposal_stale,false,false),SIMPLE("simple: changed by an agent",r_attributed,false,false),
    SIMPLE("simple: changed by an agent, its tooltip",r_attributed_tooltip,false,false),SIMPLE("popover: simple, recent changes",r_recent,false,false),
    SIMPLE("popover: simple, runs on with an agent connected",r_runs_on_agent,false,false),
    SIMPLE("popover: simple, agent menu, apply automatically",r_runs_on_auto,false,false),SIMPLE("simple: applied automatically by an agent",r_auto_applied,false,false),
    SIMPLE("simple: a stale draft waits for the person",r_auto_stale,false,false),SIMPLE("simple: accepted, the agent goes on",r_accept_goes_on,false,false),SIMPLE("simple: undone, said at the bottom",r_undone,false,true),
    SIMPLE("simple: the view cube, from the top",r_cube_top,false,false),
    /* ui6: the owner's hands-on review */
    SIMPLE("simple: the view cube, along an edge",r_cube_edge,false,false),SIMPLE("popover: simple, more, clicked with the pointer on it",r_more_clicked,false,false),
    SIMPLE("simple: assistant tab, a proposal",r_as_task,false,false),SIMPLE("simple: assistant tab, a proposal with Details",r_as_details,false,false),
    SIMPLE("simple: assistant tab, a run that could not judge",r_as_undetermined,false,false),SIMPLE("popover: simple, assistant tab, more actions",r_as_more,false,false),
    SIMPLE("simple: assistant tab, a new task",r_as_new,false,false),SIMPLE("simple: assistant tab, a new task with Details",r_as_new_details,false,false),
    SIMPLE("simple: assistant tab, an agent's session",r_as_session,false,false),SIMPLE("simple: assistant tab, the history open",r_as_history,false,false),
    SIMPLE("sheet: simple, assistant settings",r_as_settings,false,false),SIMPLE("sheet: simple, assistant settings, a local program",r_as_settings_program,false,false),
    SIMPLE("sheet: simple, assistant settings, a hosted model",r_as_settings_hosted,false,false),
    SIMPLE("simple: sketch, choosing the plane",r_sk_plane,false,false),SIMPLE("simple: sketch, a line and its guides",r_sk_line,false,false),SIMPLE("simple: sketch, a length typed",r_sk_typed,false,false),
    SIMPLE("popover: simple, sketch dimension",r_sk_dimension,false,false),SIMPLE("simple: sketch, a filleted corner",r_sk_fillet,false,false),SIMPLE("simple: sketch, an open profile said",r_sk_open,false,false),
    SIMPLE("simple: sketch done, make it a solid",r_sk_done,false,false),SIMPLE("simple: sketch, editing a sketch of the text",r_sk_edit,false,false),
};
/* Step 4e in real time, the scripted agent of the fixture: it edits, pauses five seconds, edits again and closes its own session. In both modes of Agent changes it never
   meets an error: asked, the person accepts during the pause and the second edit is the next proposal; automatic, the first edit goes in during the pause and the second
   one when the agent pauses again. */
static void wait_frames(LabApp *a,double seconds){double t0=lab_monotonic_seconds();while(lab_monotonic_seconds()-t0<seconds){settle(a,1280,800,1);struct timespec ts={0,20000000};nanosleep(&ts,NULL);}}
static void agent_pause_and_go_on(const char *project){
    for(unsigned mode=0;mode<2;mode++){
        LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;lab_app_open_simple(a);settle(a,1280,800,2);
        CHECK(!lab_readable_set_auto_apply(a,mode==1,false).code);char token[33];
        if(!mode){
            ui3_open_session(a,token,"without a draft");
            CHECK(strstr(ui3_call(a,token,"task.delete","{\"id\":\"98\"}"),"require draft.create"));
            CHECK(strstr(ui3_call(a,token,"variant.promote","{\"id\":\"98\"}"),"require draft.create"));
        }
        r_agent(a,"scripted agent",token);
        r_set(a,token,"L","1200 mm");
        if(!mode){
            uint64_t before=lab_project_revision(lab_project(a->editor));
            CHECK(strstr(ui3_call(a,token,"draft.commit","{}"),"PERMISSION_DENIED"));
            CHECK(strstr(ui3_call(a,token,"project.undo","{}"),"PERMISSION_DENIED"));
            uint64_t journal=lab_task_journal_serial(a->editor);
            CHECK(lab_task_state(a->editor,98)==LAB_TASK_PROPOSAL_READY);
            const char *writes[]={"task.accept","task.reject","task.cancel","task.purge","project.redo","project.save",
                "result.keep","result.restore","result.delete","result.unload","structural.result.store"};
            for(size_t i=0;i<sizeof writes/sizeof *writes;i++){
                const char *reply=ui3_call(a,token,writes[i],"{\"id\":\"98\"}");
                if(!strstr(reply,"PERMISSION_DENIED"))fprintf(stderr,"%s: %.150s\n",writes[i],reply);
                CHECK(strstr(reply,"PERMISSION_DENIED"));
            }
            CHECK(lab_project_revision(lab_project(a->editor))==before&&lab_task_journal_serial(a->editor)==journal);
            CHECK(lab_task_state(a->editor,98)==LAB_TASK_PROPOSAL_READY);
            CHECK(!strstr(ui3_call(a,token,"task.inspect","{\"id\":\"98\"}"),"\"error\""));
        }
        wait_frames(a,5);   /* the pause */
        if(mode==0){CHECK(lab_readable_reviewing(a)&&a->readable->review.changes==1);CHECK(!lab_readable_review_decide(a,true).code);settle(a,1280,800,2);}
        CHECK(strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm")&&last_session(a)->state==AGENT_READY);
        r_set(a,token,"t","3 mm");wait_frames(a,mode==1?AUTO_SETTLE+.8:.3);   /* it goes on: no error */
        if(mode==0){CHECK(lab_readable_reviewing(a)&&a->readable->review.changes==1);CHECK(!lab_readable_review_decide(a,true).code);settle(a,1280,800,2);}
        CHECK(strstr(lab_textdoc_text(model_doc(a)),"t = 3 mm")&&strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm"));
        if(!mode){
            /* Accept keeps the same external session open. Rejecting its next
               edit must not undo changes that the person already approved. */
            uint64_t accepted=lab_project_revision(lab_project(a->editor));
            CHECK(strstr(ui3_call(a,token,"draft.diff","{}"),"\"total\":0"));
            r_set(a,token,"L","1300 mm");settle(a,1280,800,3);
            CHECK(strstr(ui3_call(a,token,"draft.diff","{}"),"1300 mm"));
            CHECK(lab_readable_reviewing(a)&&!lab_readable_review_decide(a,false).code);
            settle(a,1280,800,2);
            CHECK(strstr(ui3_call(a,token,"session.inspect","{}"),"\"status\":\"REJECTED\""));
            CHECK(lab_project_revision(lab_project(a->editor))==accepted);
            CHECK(strstr(lab_textdoc_text(model_doc(a)),"L = 1200 mm")&&strstr(lab_textdoc_text(model_doc(a)),"t = 3 mm"));
        }
        else CHECK(!strstr(ui3_call(a,token,"draft.commit","{}"),"\"error\"")&&last_session(a)->state==AGENT_APPLIED);   /* its own commit still closes the session */
        settle(a,1280,800,2);CHECK(!lab_readable_reviewing(a));
        lab_app_destroy(a);free(a);
    }
}
/* Step 4e, the geometry of the sketch mode on its own: anchors, snapping (points, middles, centres, guides, the grid, exactly the decimal), a grid step, the polyline
   becoming a polygon or open lines (and the 32-point limit), the arc through three points. */
static void sketch_units(void){
    LabSketchElement rect={.id=7,.type=LAB_SKETCH_RECTANGLE};LabSolvedElement el={.definition=rect,.value={0,0,.06,.04}};LabSolvedSketch k={.elements=&el,.count=1};
    LabSketchAnchor an[16];size_t n=lab_sketch_anchors(&k,an,16);CHECK(n==8&&an[2].kind==LAB_SK_END&&an[2].p.x==.06&&an[2].p.y==.04&&an[4].kind==LAB_SK_MID&&an[4].p.x==.03&&an[4].p.y==0);
    LabSketchGrid g={5,0};CHECK(lab_sketch_grid_step(g)==.005&&lab_sketch_grid_round(.0449,g)==45*0.001&&lab_sketch_grid_round(-.0021,g)==0&&lab_sketch_grid_round(-.0049,g)==-5*0.001);   /* what "45 mm" evaluates to */
    LabSketchGrid g2=lab_sketch_grid(.3,30);CHECK(g2.mantissa==1&&g2.exponent==1);LabSketchGrid g3=lab_sketch_grid(.03,12);CHECK(g3.mantissa==2&&g3.exponent==0);
    LabSketchGrid gt={1,-1};CHECK(lab_sketch_grid_round(.00123,gt)==1.2*0.001);   /* 0.1 mm steps: "1.2 mm", not 12 times 0.1 */
    CHECK(lab_sketch_tidy(.045-.015)==30*0.001&&lab_sketch_tidy(.0123456789123)==.0123456789123&&lab_sketch_tidy(-.0060000000000000001)==-6*0.001);
    LabSketchSnap s=lab_sketch_snap((LabVec2){.0602,.0401},an,n,.001,g,true);CHECK(s.kind==LAB_SK_END&&s.point.x==.06&&s.point.y==.04);
    s=lab_sketch_snap((LabVec2){.0301,.0004},an,n,.001,g,true);CHECK(s.kind==LAB_SK_MID&&s.point.x==.03&&s.point.y==0);
    s=lab_sketch_snap((LabVec2){.0603,.0232},an,n,.001,g,true);CHECK(s.kind==LAB_SK_ALIGN&&s.vertical&&!s.horizontal&&s.point.x==.06&&s.point.y==25*0.001&&s.from_x.x==.06);   /* the x of the corner, the y on the grid */
    s=lab_sketch_snap((LabVec2){.0321,.0399},an,n,.001,g,true);CHECK(s.kind==LAB_SK_ALIGN&&s.horizontal&&s.point.y==.04&&s.point.x==30*0.001);
    s=lab_sketch_snap((LabVec2){.0221,.0171},an,n,.001,g,true);CHECK(s.kind==LAB_SK_GRID&&s.point.x==20*0.001&&s.point.y==15*0.001);
    LabSketchElement circ={.id=8,.type=LAB_SKETCH_CIRCLE};LabSolvedElement ce={.definition=circ,.value={.1,.1,.01}};LabSolvedSketch kc={.elements=&ce,.count=1};LabSketchAnchor ca[4];size_t cn=lab_sketch_anchors(&kc,ca,4);
    s=lab_sketch_snap((LabVec2){.1004,.0997},ca,cn,.001,g,true);CHECK(cn==1&&s.kind==LAB_SK_CENTER&&s.point.x==.1&&s.point.y==.1);
    /* polylines */
    LabVec2 c[40],out[LAB_POLYGON_POINTS+1];size_t m;
    c[0]=(LabVec2){0,0};c[1]=(LabVec2){.04,0};c[2]=(LabVec2){.04,.03};c[3]=(LabVec2){0,.03};c[4]=(LabVec2){0,0};
    CHECK(lab_sketch_polyline(c,5,1e-9,out,&m)==LAB_POLY_POLYGON&&m==4&&out[3].y==.03);
    CHECK(lab_sketch_polyline(c,4,1e-9,out,&m)==LAB_POLY_LINES&&m==4);
    c[5]=c[4];CHECK(lab_sketch_polyline(c,6,1e-9,out,&m)==LAB_POLY_POLYGON&&m==4);   /* a repeated click is dropped */
    c[1]=c[0];CHECK(lab_sketch_polyline(c,2,1e-9,out,&m)==LAB_POLY_NOTHING);
    LabVec2 tri[4]={{0,0},{.01,0},{0,0}};CHECK(lab_sketch_polyline(tri,3,1e-9,out,&m)==LAB_POLY_LINES&&m==3);   /* back on the start after two points: not a polygon */
    for(unsigned i=0;i<33;i++)c[i]=(LabVec2){cos(i*.19)*.05,sin(i*.19)*.05};CHECK(lab_sketch_polyline(c,33,1e-9,out,&m)==LAB_POLY_TOO_MANY);
    for(unsigned i=0;i<32;i++)c[i]=(LabVec2){cos(i*.19)*.05,sin(i*.19)*.05};c[32]=c[0];CHECK(lab_sketch_polyline(c,33,1e-9,out,&m)==LAB_POLY_POLYGON&&m==32);
    /* the arc through three points, counterclockwise as an element */
    LabVec2 o;double r,st,sw;CHECK(lab_sketch_arc3((LabVec2){.01,0},(LabVec2){0,.01},(LabVec2){.01*cos(.7),.01*sin(.7)},&o,&r,&st,&sw));
    CHECK(fabs(o.x)<1e-15&&fabs(o.y)<1e-15&&fabs(r-.01)<1e-15&&fabs(st)<1e-12&&fabs(sw-LAB_PI/2)<1e-12);
    CHECK(lab_sketch_arc3((LabVec2){0,.01},(LabVec2){.01,0},(LabVec2){.01*cos(.7),.01*sin(.7)},&o,&r,&st,&sw)&&fabs(st)<1e-12&&fabs(sw-LAB_PI/2)<1e-12);   /* clockwise from a: from b */
    CHECK(!lab_sketch_arc3((LabVec2){0,0},(LabVec2){.02,0},(LabVec2){.01,0},&o,&r,&st,&sw));
    CHECK(fabs(lab_sketch_segment_distance((LabVec2){.5,1},(LabVec2){0,0},(LabVec2){1,0})-1)<1e-15);
}
/* Step 4e end to end, headless, on an empty project: a rectangle on XY with a filleted corner, made a solid; a circle on its top face cut through. The text and the volume,
   exactly; the session's own undo; Esc; the limits. */
static double part_volume(LabApp *a){const LabProject *p=lab_project(a->editor);for(size_t i=0;i<lab_entity_count(p);i++){LabMeasurements m;if(!lab_cad_measure(a->cad,lab_entity_at(p,i)->id,&m).code&&m.bodies)return m.volume;}return 0;}
static void sketch_flow(void){
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));a->display_scale=1;lab_app_open_simple(a);settle(a,1280,800,2);
    CHECK(lab_readable_library_pick(a,"Profile (sketch)")&&sk(a)->stage==SKETCH_PLANE);
    CHECK(lab_readable_sketch_on_face(a,700,400).code==LAB_NOT_FOUND&&sk(a)->stage==SKETCH_PLANE);   /* no part: no face */
    CHECK(!lab_readable_sketch_plane(a,LAB_XY).code);sk_settle(a);CHECK(sk(a)->stage==SKETCH_DRAW&&fabs(a->camera.pitch-LAB_PI/2)<1e-3);
    uint64_t live=lab_project_revision(lab_project(a->editor));
    lab_readable_sketch_set_tool(a,TOOL_LINE);sk_click(a,0,0);sk_click(a,20,0);sk_click(a,20,20);CHECK(sk(a)->clicks==3);lab_readable_sketch_key(a,LAB_KEY_ESCAPE);CHECK(sk(a)->acts==1&&sk(a)->clicks==0);   /* Esc ends an open line */
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true});CHECK(sk(a)->acts==0);   /* Cmd-Z: the session's own undo */
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true,.shift=true});CHECK(sk(a)->acts==1);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true});CHECK(sk(a)->acts==0);
    CHECK(lab_project_revision(lab_project(a->editor))==live);   /* nothing reached the model */
    lab_readable_sketch_set_tool(a,TOOL_RECT);sk_click(a,0,0);sk_click(a,60,40);CHECK(sk(a)->acts==1&&sk(a)->profile_ok);
    lab_readable_sketch_set_tool(a,TOOL_FILLET);float x,y;sk_screen(a,60,40,&x,&y);lab_readable_sketch_open_popover(a,x,y);
    CHECK(lab_readable_sketch_apply_popover(a,"50 mm").code&&(strstr(sk(a)->pop_error,"too large")||(fprintf(stderr,"pop error: %s\n",sk(a)->pop_error),0))&&sk(a)->acts==1);   /* refused, and said where it was asked */
    CHECK(!lab_readable_sketch_apply_popover(a,"8 mm").code&&sk(a)->acts==2&&sk(a)->profile_ok);
    lab_readable_sketch_set_tool(a,TOOL_LINE);for(unsigned i=0;i<32;i++)sk_click(a,100+5*i,(i%2)*5);   /* a zigzag of 32 points, on the grid */
    CHECK(sk(a)->clicks==32);sk_click(a,260,0);CHECK(sk(a)->clicks==32&&a->readable->said_warn&&strstr(a->readable->said,"32 points"));
    lab_readable_sketch_key(a,LAB_KEY_ESCAPE);CHECK(sk(a)->acts==3);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='Z',.ctrl=true});CHECK(sk(a)->acts==2);
    CHECK(!lab_readable_sketch_done(a).code&&sk(a)->stage==SKETCH_DONE);settle(a,1280,800,3);
    const char *t=lab_textdoc_text(model_doc(a));
    if(!strstr(t,"fillet rectangle 1 corner 3 = 8 mm"))fprintf(stderr,"text after Done:\n%s\n",t);
    CHECK(strstr(t,"part \"Part 1\"")&&strstr(t,"sketch \"Sketch 1\" on XY")&&strstr(t,"rectangle (0, 0) size (60 mm, 40 mm)")&&strstr(t,"fillet rectangle 1 corner 3 = 8 mm"));
    CHECK(lab_undo(a->editor).code==LAB_OK);settle(a,1280,800,2);CHECK(!strstr(lab_textdoc_text(model_doc(a)),"Sketch 1"));CHECK(lab_redo(a->editor).code==LAB_OK);settle(a,1280,800,2);   /* Done: one undo step */
    CHECK(lab_readable_sketch_make(a,0,"thickness").code&&sk(a)->done_error[0]&&sk(a)->stage==SKETCH_DONE);   /* an unknown parameter: said in the prompt, nothing made */
    CHECK(!lab_readable_sketch_make(a,0,"10 mm").code&&sk(a)->stage==SKETCH_OFF);sk(a)->ease_at-=10;settle(a,1280,800,3);
    double area=60*40-(1-LAB_PI/4)*64,want=area*10*1e-9,v=part_volume(a);if(fabs(v-want)>1e-12*want)fprintf(stderr,"volume %.17g want %.17g\n",v,want);CHECK(fabs(v-want)<=1e-12*want);
    CHECK(strstr(lab_textdoc_text(model_doc(a)),"extrude \"Extrude 1\" from \"Sketch 1\" by 10 mm"));
    /* a circle on the top face, cut through */
    lab_readable_sketch_begin(a,0);settle(a,1280,800,1);double sx,sy;CHECK(lab_camera_project(&a->camera,a->viewport,lab_vec(.02,.02,.01),&sx,&sy));
    CHECK(!lab_readable_sketch_on_face(a,(float)sx,(float)sy).code&&sk(a)->stage==SKETCH_DRAW&&sk(a)->new_plane&&sk(a)->under);sk_settle(a);
    lab_readable_sketch_set_tool(a,TOOL_CIRCLE);sk_click(a,30,20);lab_readable_sketch_type(a,"6");lab_readable_sketch_key(a,LAB_KEY_ENTER);CHECK(sk(a)->acts==1&&sk(a)->profile_ok&&sk(a)->solved.elements[0].value[2]==6*0.001);
    CHECK(!lab_readable_sketch_done(a).code&&sk(a)->stage==SKETCH_DONE);settle(a,1280,800,2);CHECK(lab_ui_find(&a->ui,"Cut through Extrude 1",0,&(LabRect){0}));
    unsigned before=(unsigned)lab_history_entries(a->editor);
    CHECK(!lab_readable_sketch_make(a,2,"10 mm").code);sk(a)->ease_at-=10;settle(a,1280,800,3);CHECK(lab_history_entries(a->editor)==before+1);
    t=lab_textdoc_text(model_doc(a));if(!strstr(t,"cut \"Cut 1\" of \"Extrude 1\" with \"Hole 1\""))fprintf(stderr,"text after the cut:\n%s\n",t);
    CHECK(strstr(t,"plane \"top of Extrude 1\" on XY, offset 10 mm")&&strstr(t,"sketch \"Sketch 2\" on \"top of Extrude 1\": circle (30 mm, 20 mm) radius 6 mm")&&strstr(t,"extrude \"Hole 1\" from \"Sketch 2\" by -10 mm")&&strstr(t,"cut \"Cut 1\" of \"Extrude 1\" with \"Hole 1\""));
    want=(area-LAB_PI*36)*10*1e-9;v=part_volume(a);if(fabs(v-want)>1e-12*want)fprintf(stderr,"volume %.17g want %.17g\n",v,want);CHECK(fabs(v-want)<=1e-12*want);
    /* Esc twice: a session thrown away, the model untouched */
    live=lab_project_revision(lab_project(a->editor));lab_readable_sketch_begin(a,0);CHECK(!lab_readable_sketch_plane(a,LAB_XZ).code);sk_settle(a);lab_readable_sketch_set_tool(a,TOOL_CIRCLE);sk_click(a,100,10);lab_readable_sketch_type(a,"5");lab_readable_sketch_key(a,LAB_KEY_ENTER);
    CHECK(sk(a)->acts==1);lab_readable_sketch_key(a,LAB_KEY_ESCAPE);CHECK(sk(a)->stage==SKETCH_DRAW);lab_readable_sketch_key(a,LAB_KEY_ESCAPE);CHECK(sk(a)->stage==SKETCH_OFF&&lab_project_revision(lab_project(a->editor))==live);
    lab_app_destroy(a);free(a);
}
/* ui6: the view cube. A press on it that moves less than CUBE_DRAG is a click; beyond it the camera orbits with the pointer and the release snaps nothing. A click snaps to the face, the edge
   or the corner under it with an eased turn (finished at once here); a second click at once, or the home button, goes back to the iso view. After a snap nothing is locked: the scene orbits
   (left drag), pans (middle drag) and zooms (the wheel), and a turn under way gives up as soon as the person takes the camera. */
static void cube_down(LabApp *a,float x,float y){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});settle(a,1280,800,1);}
static void pointer(LabApp *a,float x,float y,int button,bool up){lab_app_event(a,&(LabEvent){.kind=up?LAB_EVENT_UP:LAB_EVENT_MOVE,.x=x,.y=y,.button=button,.dx=x-a->ui.mouse_x,.dy=y-a->ui.mouse_y});}
static void click_cube(LabApp *a,const int dir[3]){float x,y;CHECK(lab_readable_cube_point_dir(a,dir,&x,&y));int got[3];CHECK(lab_readable_cube_target(a,x,y,got)&&got[0]==dir[0]&&got[1]==dir[1]&&got[2]==dir[2]);
    cube_down(a,x,y);pointer(a,x,y,0,true);settle(a,1280,800,1);}
static void cube_gestures(const char *project){
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;lab_app_open_simple(a);settle(a,1280,800,3);
    LabRect cube;CHECK(lab_node_rect_named(a->tree,"view-cube",0,&cube));float cx=cube.x+cube.w*.5f,cy=cube.y+cube.h*.5f;LabCamera c0=a->camera;
    /* below the threshold: a click, not a drag (it snaps to the face under the press) */
    cube_down(a,cx,cy);pointer(a,cx+3,cy,0,false);CHECK(a->camera.yaw==c0.yaw&&a->camera.pitch==c0.pitch);int under[3];CHECK(lab_readable_cube_target(a,cx,cy,under));
    pointer(a,cx+3,cy,0,true);settle(a,1280,800,1);CHECK(lab_readable_view_easing(a));finish_ease(a);CHECK(a->camera.yaw!=c0.yaw||a->camera.pitch!=c0.pitch);
    /* beyond it: an orbit that follows the pointer, and a release that snaps nothing */
    c0=a->camera;cube_down(a,cx,cy);pointer(a,cx+CUBE_DRAG+6,cy+3,0,false);
    CHECK(fabs(a->camera.yaw-(c0.yaw-(CUBE_DRAG+6)*0.008))<1e-9&&!lab_readable_view_easing(a));   /* lab_camera_orbit: from the point of the press */
    pointer(a,cx+40,cy+20,0,false);LabCamera c1=a->camera;pointer(a,cx+40,cy+20,0,true);settle(a,1280,800,2);
    CHECK(a->camera.yaw==c1.yaw&&a->camera.pitch==c1.pitch&&!lab_readable_view_easing(a)&&a->standard_view==7);
    /* a drag that ended before any frame saw it (a script) is an orbit too */
    c0=a->camera;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=cx,.y=cy});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=cx,.y=cy});pointer(a,cx-30,cy,0,false);pointer(a,cx-30,cy,0,true);settle(a,1280,800,2);
    CHECK(a->camera.yaw!=c0.yaw&&!lab_readable_view_easing(a));
    /* the faces, an edge and a corner */
    lab_readable_view_home(a);finish_ease(a);
    const int top[3]={0,0,1},front_top[3]={0,-1,1},corner[3]={1,-1,1};
    click_cube(a,top);CHECK(a->standard_view==4);finish_ease(a);CHECK(fabs(a->camera.pitch-(LAB_PI/2-.00001))<1e-9);
    click_cube(a,front_top);finish_ease(a);CHECK(a->standard_view==7&&fabs(a->camera.pitch-LAB_PI/4)<1e-9&&fabs(remainder(a->camera.yaw+LAB_PI/2,2*LAB_PI))<1e-9);   /* out of the top without ▾ */
    click_cube(a,corner);finish_ease(a);CHECK(fabs(a->camera.pitch-asin(1/sqrt(3.)))<1e-9&&fabs(remainder(a->camera.yaw+LAB_PI/4,2*LAB_PI))<1e-9);
    /* nothing is locked after a snap: orbit, pan, zoom */
    click_cube(a,top);finish_ease(a);LabRect v=a->viewport;float sx=v.x+40,sy=v.y+v.h-60;c0=a->camera;
    pointer(a,sx,sy,0,false);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=sx,.y=sy});settle(a,1280,800,1);for(int k=1;k<=5;k++)pointer(a,sx+10*k,sy-4*k,0,false);pointer(a,sx+50,sy-20,0,true);settle(a,1280,800,1);
    CHECK(a->camera.yaw!=c0.yaw&&a->camera.pitch<c0.pitch-.01&&!lab_readable_view_easing(a));
    c0=a->camera;pointer(a,v.x+v.w*.5f,v.y+v.h*.5f,0,false);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_SCROLL,.x=v.x+v.w*.5f,.y=v.y+v.h*.5f,.scroll=2});CHECK(a->camera.distance<c0.distance);
    c0=a->camera;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=2,.x=v.x+v.w*.5f,.y=v.y+v.h*.5f});pointer(a,v.x+v.w*.5f+30,v.y+v.h*.5f,2,false);lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=2,.x=v.x+v.w*.5f+30,.y=v.y+v.h*.5f});
    CHECK(a->camera.target.x!=c0.target.x||a->camera.target.y!=c0.target.y||a->camera.target.z!=c0.target.z);settle(a,1280,800,1);
    /* a turn under way gives up when the person takes the camera */
    click_cube(a,front_top);CHECK(lab_readable_view_easing(a));double d=a->camera.distance*.5;a->camera.distance=d;settle(a,1280,800,2);CHECK(!lab_readable_view_easing(a)&&a->camera.distance==d);
    /* home: the button, and a double click on the cube */
    lab_acceptance_control(a,"Home view",0);settle(a,1280,800,1);finish_ease(a);CHECK(a->standard_view==6&&fabs(a->camera.pitch-.62)<1e-9);
    click_cube(a,top);finish_ease(a);float x,y;CHECK(lab_readable_cube_point(a,4,&x,&y));cube_down(a,x,y);pointer(a,x,y,0,true);cube_down(a,x,y);pointer(a,x,y,0,true);settle(a,1280,800,1);
    finish_ease(a);CHECK(a->standard_view==6);
    lab_app_destroy(a);free(a);
}
/* ui6: a tooltip hides on a press and when a menu opens, and comes back only after the pointer has left its control and returned; in the shared code (src/ui/ui.c), so it holds for the
   layout engine's controls (⋯, +) and for the old widgets alike. The delay of a tooltip is moved back instead of waited for. */
static void rest(LabApp *a){a->ui.hover_since-=5;settle(a,1280,800,1);}
static void tooltips_after_a_press(const char *project){
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;lab_app_open_simple(a);settle(a,1280,800,3);
    LabRect b;CHECK(lab_ui_find(&a->ui,"More",0,&b));float x=b.x+b.w*.5f,y=b.y+b.h*.5f;
    pointer(a,x,y,0,false);settle(a,1280,800,2);rest(a);CHECK(a->ui.tooltip_shown&&!strcmp(a->ui.tooltip,"All settings, the chapters, the console"));
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});settle(a,1280,800,1);rest(a);CHECK(!a->ui.tooltip_shown);   /* hidden on the press, before the release */
    pointer(a,x,y,0,true);settle(a,1280,800,2);rest(a);CHECK(lab_ui_overlay_is_open(&a->ui,lab_id("hud-more"))&&!a->ui.tooltip_shown);
    pointer(a,x+2,y+1,0,false);settle(a,1280,800,1);rest(a);rest(a);CHECK(!a->ui.tooltip_shown);   /* the pointer stays on the button: still hidden */
    LabRect v=a->viewport;pointer(a,v.x+v.w*.5f,v.y+v.h-20,0,false);settle(a,1280,800,1);pointer(a,x,y,0,false);settle(a,1280,800,1);CHECK(!a->ui.tooltip_shown);rest(a);CHECK(a->ui.tooltip_shown);   /* left and back: after its delay */
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});settle(a,1280,800,2);
    /* a press with no rest before it (a frame never saw the pointer there): the tooltip that comes up under the press is held too */
    CHECK(lab_ui_find(&a->ui,"Add",0,&b));x=b.x+b.w*.5f;y=b.y+b.h*.5f;lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=x,.y=y});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=x,.y=y});
    settle(a,1280,800,2);rest(a);rest(a);CHECK(lab_ui_overlay_is_open(&a->ui,lab_id("hud-add"))&&!a->ui.tooltip_shown);
    lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});settle(a,1280,800,2);lab_app_destroy(a);free(a);
    /* the old widgets: an icon button drawn with lab_ui_icon_button, through the same LabUi */
    LabUi u={0};LabCanvas c={0};CHECK(lab_canvas_init(&c,1<<16));LabRect r={40,40,28,28};
    #define FRAME(down,up,move) do{if(move)lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=mx,.y=my});if(down)lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=mx,.y=my});if(up)lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=mx,.y=my});\
        lab_canvas_reset(&c,400,300);lab_ui_begin(&u);(void)lab_ui_icon_button(&u,&c,r,LAB_ICON_SETTINGS,"Settings","View settings",false);u.hover_since-=5;lab_ui_finish(&u,&c);lab_ui_end(&u);}while(0)
    float mx=54,my=54;FRAME(false,false,true);FRAME(false,false,false);CHECK(u.tooltip_shown);
    FRAME(true,true,false);FRAME(false,false,false);CHECK(!u.tooltip_shown);
    mx=300;my=200;FRAME(false,false,true);mx=54;my=54;FRAME(false,false,true);FRAME(false,false,false);CHECK(u.tooltip_shown);
    #undef FRAME
    lab_canvas_destroy(&c);
}
static void audit_one(LabApp *a,const Surface *s,float w,float h,unsigned scale,unsigned theme,bool details);
static void audit_one(LabApp *a,const Surface *s,float w,float h,unsigned scale,unsigned theme,bool details){
    const LabTextSize text=lab_text_size_mode();
    a->display_scale=(float)scale;a->console_visible=s->console;
    if(s->simple){lab_app_open_simple(a);CHECK(lab_readable_active(a));}
    s->setup(a);settle(a,(int)w,(int)h,2);
    if(s->simple)CHECK(lab_readable_active(a)&&!lab_model_active(a));
    if(details){/* open Details through the control, as a user would */LabRect r;if(lab_ui_find(&a->ui,"Details",0,&r)){lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_MOVE,.x=r.x+r.w*.5f,.y=r.y+r.h*.5f});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=r.x+r.w*.5f,.y=r.y+r.h*.5f});lab_app_event(a,&(LabEvent){.kind=LAB_EVENT_UP,.button=0,.x=r.x+r.w*.5f,.y=r.y+r.h*.5f});}settle(a,(int)w,(int)h,2);}
    LabTextLog log={0};float status=s->console?176:44;lab_text_log_begin(&a->canvas,&log,(LabRect){0,h-status,w,status});
    lab_app_frame(a,(int)w,(int)h);lab_text_log_end(&a->canvas);
    LabAudit base,over;lab_tree_audit(a->tree,&base);lab_tree_audit(a->overlay_tree,&over);
    bool bad=base.total||over.total||log.cut||log.outside_window||a->canvas.overflow||lab_tree_overflowed(a->tree)||lab_tree_overflowed(a->overlay_tree);
    if(bad){
        fprintf(stderr,"surface '%s' %.0fx%.0f scale %u theme %u text %s: base=%u overlay=%u cut=%u outside=%u overflow=%d\n",s->name,w,h,scale,theme,lab_text_size_name(text),base.total,over.total,log.cut,log.outside_window,a->canvas.overflow);
        for(unsigned i=0;i<base.first_count&&i<5;i++)fprintf(stderr,"  base %s '%s' %.0f,%.0f,%.0f,%.0f\n",lab_audit_name(base.first[i].kind),base.first[i].text,base.first[i].ra.x,base.first[i].ra.y,base.first[i].ra.w,base.first[i].ra.h);
        for(unsigned i=0;i<over.first_count&&i<5;i++)fprintf(stderr,"  overlay %s '%s' %.0f,%.0f,%.0f,%.0f\n",lab_audit_name(over.first[i].kind),over.first[i].text,over.first[i].ra.x,over.first[i].ra.y,over.first[i].ra.w,over.first[i].ra.h);
        for(unsigned i=0;i<log.count;i++)if(log.items[i].cut)fprintf(stderr,"  text cut '%s' x=%.0f y=%.0f w=%.0f clip %.0f,%.0f,%.0f,%.0f\n",log.items[i].text,log.items[i].x,log.items[i].y,log.items[i].w,log.items[i].clip.x,log.items[i].clip.y,log.items[i].clip.w,log.items[i].clip.h);
        for(unsigned i=0;i<log.count;i++){const LabTextRecord *r=&log.items[i];if(r->x<0||r->y<0||r->x+r->w>w+.5f||r->y+r->h>h+.5f)fprintf(stderr,"  outside the window '%s' x=%.0f y=%.0f w=%.0f h=%.0f\n",r->text,r->x,r->y,r->w,r->h);}
    }
    if(bad){failed_states++;free(log.items);return;}   /* every failing state is reported, then the gate fails once at the end */
    CHECK(base.nodes>20&&base.texts>3);
    /* a popover or the palette that was asked for must really be in the tree under audit */
    if((!strncmp(s->name,"popover",7)||!strncmp(s->name,"palette",7))&&!(w>=2400&&!strcmp(s->name,"popover: more questions"))){/* at 2560 all nine questions fit in the strip: there is no overflow to open */{if(!(over.nodes>6&&over.texts>=2))fprintf(stderr,"overlay missing: %s %.0fx%.0f scale %u theme %u nodes=%u texts=%u\n",s->name,w,h,scale,theme,over.nodes,over.texts);CHECK(over.nodes>6&&over.texts>=2);}
    total_nodes+=base.nodes+over.nodes;}total_texts+=base.texts+over.texts;states_audited++;free(log.items);
}
static const char *arm_project;
static void run_surface(const char *demo,const Surface *s,bool details){
    const char *only=getenv("LAB_LAYOUT_ONLY");if(only&&!strstr(s->name,only))return;   /* development: one family of surfaces */
    const char *project=s->strip?ui3_strip_copy():s->bar?bar_project:s->arm?arm_project:demo;details=details||s->details;
    /* UI-1b: the text size is an axis of the matrix, Standard and Large, so every invariant holds for both. */
    for(unsigned text=LAB_TEXT_STANDARD;text<LAB_TEXT_SIZE_COUNT;text++)for(unsigned theme=1;theme<=3;theme++)for(unsigned size=0;size<5;size++)for(unsigned scale=1;scale<=2;scale++){
        LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));
        lab_theme_set(theme==1?LAB_THEME_DARK:theme==2?LAB_THEME_LIGHT:LAB_THEME_SYSTEM,theme==1);lab_text_size_set((LabTextSize)text);
        a->canvas.scale=(float)scale;
        audit_one(a,s,sizes[size][0],sizes[size][1],scale,theme,details);
        lab_app_destroy(a);free(a);
    }
    lab_text_size_set(LAB_TEXT_STANDARD);surfaces_audited++;
}
static void gate_can_fail(const char *project){
    /* a mutation: force a panel wider than the window and a label under the status bar; the audit must say so */
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;settle(a,1280,800,3);
    LabTree *t=a->tree;lab_tree_begin(t,(LabRect){0,0,1280,800},(LabRect){0,756,1280,44},1);
    lab_open(t,(LabNodeSpec){.id="bad",.axis=LAB_LAY_ROW,.w=LAB_PX(1500),.h=LAB_PX(40)});lab_leaf(t,(LabNodeSpec){.id="x",.w=LAB_PX(1400)});lab_leaf(t,(LabNodeSpec){.id="y",.w=LAB_PX(400)});lab_close(t);
    lab_open(t,(LabNodeSpec){.id="low",.w=LAB_PX(100),.h=LAB_PX(60)});lab_close(t);
    lab_tree_layout(t);LabAudit au;lab_tree_audit(t,&au);
    CHECK(au.counts[LAB_AUDIT_OUTSIDE_WINDOW]>0&&au.counts[LAB_AUDIT_CHILD_ESCAPES]>0);
    lab_app_destroy(a);free(a);
}
static void primary_actions(const char *demo){
    /* one primary action per surface in the states where the model is open */
    for(unsigned k=0;k<sizeof migrated/sizeof *migrated;k++){
        const char *project=migrated[k].bar?bar_project:migrated[k].arm?arm_project:demo;LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;migrated[k].setup(a);settle(a,1280,800,3);
        LabAudit au;lab_tree_audit(a->tree,&au);CHECK(au.counts[LAB_AUDIT_PRIMARY]==0);lab_tree_audit(a->overlay_tree,&au);CHECK(au.counts[LAB_AUDIT_PRIMARY]==0);
        lab_app_destroy(a);free(a);
    }
    for(unsigned k=0;k<sizeof ui2/sizeof *ui2;k++){
        const char *project=ui2[k].bar?bar_project:demo;LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;ui2[k].setup(a);settle(a,1280,800,3);
        LabAudit au;lab_tree_audit(a->tree,&au);if(au.counts[LAB_AUDIT_PRIMARY])fprintf(stderr,"more than one primary action: %s\n",ui2[k].name);CHECK(au.counts[LAB_AUDIT_PRIMARY]==0);lab_tree_audit(a->overlay_tree,&au);CHECK(au.counts[LAB_AUDIT_PRIMARY]==0);
        lab_app_destroy(a);free(a);
    }
    for(unsigned k=0;k<sizeof ui4/sizeof *ui4;k++){
        const char *project=ui4[k].bar?bar_project:demo;LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,project,false));a->display_scale=1;lab_app_open_simple(a);ui4[k].setup(a);settle(a,1280,800,3);
        LabAudit au;lab_tree_audit(a->tree,&au);if(au.counts[LAB_AUDIT_PRIMARY])fprintf(stderr,"more than one primary action: %s\n",ui4[k].name);CHECK(au.counts[LAB_AUDIT_PRIMARY]==0);lab_tree_audit(a->overlay_tree,&au);CHECK(au.counts[LAB_AUDIT_PRIMARY]==0);
        lab_app_destroy(a);free(a);
    }
}
/* UI-4 v0.1 "C2": the results of the window belong to the project. Solved, saved and reopened, the verdicts of the ask lines and the field on the scene come back without a solve; an edit
   after the reopen says "out of date: press ▶" (and an undo makes it current again); a result whose directory is gone or corrupt is left out cleanly, said once, and ▶ solves again. */
static size_t ask_notes(LabApp *a,char notes[][96],size_t capacity){
    LabTextDoc *d=model_doc(a);const char *t=lab_textdoc_text(d);size_t n=0;
    for(size_t l=0;l<lab_textdoc_lines(d)&&n<capacity;l++){const char *s=t+lab_textdoc_line_start(d,l);while(*s==' ')s++;if(strncmp(s,"ask ",4))continue;
        LabTextNote note;snprintf(notes[n++],96,"%s",lab_textpane_note(lab_readable_pane(a,0),l,&note)?note.text:"");}
    return n;
}
static unsigned notes_starting(char notes[][96],size_t n,const char *prefix){unsigned k=0;for(size_t i=0;i<n;i++)if(!strncmp(notes[i],prefix,strlen(prefix)))k++;return k;}
static LabApp *open_c2(const char *dir){LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,dir,false));a->display_scale=1;lab_app_open_simple(a);settle(a,1280,800,3);return a;}
static void results_survive_reopen(void){
    char dir[96],cmd[512];snprintf(dir,sizeof dir,"build/ui_layout_c2_%d.lab",(int)getpid());
    snprintf(cmd,sizeof cmd,"rm -rf %s %s.writer.lock && cp -R %s %s",dir,dir,bar_project,dir);CHECK(!system(cmd));
    LabApp *a=open_c2(dir);CHECK(!lab_results_count(a->editor));
    CHECK(!lab_question_set_limit(a,bar_static,1e9).code);settle(a,1280,800,2);
    CHECK(!lab_readable_run_all(a).code);wait_idle(a);settle(a,1280,800,3);
    char before[16][96],after[16][96];size_t asks=ask_notes(a,before,16);
    CHECK(asks>=2&&notes_starting(before,asks,"meets")+notes_starting(before,asks,"fails")+notes_starting(before,asks,"undetermined")==asks);
    CHECK(lab_readable_result_shown(a));LabId shown=a->readable->result_study;
    CHECK(lab_results_count(a->editor)>=4&&lab_hub_kept(a,LAB_ARCHIVE_STRUCTURAL,shown,lab_hub_live_hash(a)));   /* the solves are the project's */
    LabUnsaved u=lab_editor_unsaved(a->editor);CHECK(u.unsaved&&u.results);
    size_t kept=lab_results_count(a->editor);
    CHECK(!lab_save(a->editor,dir).code);a->saved_serial=lab_editor_content_serial(a->editor);lab_app_destroy(a);free(a);
    /* reopened: everything back, nothing solved */
    a=open_c2(dir);
    LabSolveInfo solves[LAB_SOLVE_TABLE];CHECK(!lab_hub_active(a,0)&&!lab_hub_solves(a,solves,LAB_SOLVE_TABLE));
    CHECK(lab_results_count(a->editor)==kept&&!lab_editor_unsaved(a->editor).unsaved);
    CHECK(ask_notes(a,after,16)==asks);for(size_t i=0;i<asks;i++)CHECK(!strcmp(before[i],after[i]));
    CHECK(lab_readable_result_shown(a)&&a->readable->result_study==shown);
    /* Dirty text cannot carry a verdict from the saved model, even before debounce. */
    LabTextDoc *doc=model_doc(a);
    lab_textdoc_set_cursor(doc,lab_textdoc_length(doc),false);CHECK(lab_textdoc_insert(doc,"\nwrong\n"));
    CHECK(lab_app_unsaved(a)&&!lab_app_request_close(a));
    lab_ui_overlay_close(&a->ui,lab_id("close-asked"));
    a->save_requested=true;a->quit_after_save=true;settle(a,1280,800,2);
    CHECK(!a->quit&&lab_readable_dirty(a)&&lab_app_unsaved(a)&&ask_notes(a,after,16)==asks);
    for(size_t i=0;i<asks;i++)CHECK(!after[i][0]);
    lab_app_reload(a);CHECK(lab_readable_dirty(a)&&strstr(lab_textdoc_text(doc),"wrong"));
    lab_app_destroy(a);free(a);a=open_c2(dir);
    /* an edit after the reopen: out of date, the field goes; undone, current again */
    char out[512];CHECK(!lab_console(a->editor,"param.set 1 t length \"2.5 mm\"",out,sizeof out).code);settle(a,1280,800,3);
    CHECK(ask_notes(a,after,16)==asks&&notes_starting(after,asks,"out of date: press ▶")>=1&&!notes_starting(after,asks,"meets"));CHECK(!lab_readable_result_shown(a));
    CHECK(!lab_undo(a->editor).code);settle(a,1280,800,3);CHECK(ask_notes(a,after,16)==asks);for(size_t i=0;i<asks;i++)CHECK(!strcmp(before[i],after[i]));
    a->saved_serial=lab_editor_content_serial(a->editor);lab_app_destroy(a);free(a);
    /* a result directory gone, another corrupt: the project opens, the rest works, it is said once, and ▶ solves again */
    snprintf(cmd,sizeof cmd,"cd %s/results && first=$(ls | head -1) && for f in \"$first\"/*; do [ -f \"$f\" ] && printf garbage > \"$f\"; done; ls | tail -n +2 | head -1 | xargs rm -rf",dir);CHECK(!system(cmd));
    a=open_c2(dir);char why[160];CHECK(lab_hub_unreadable(a,why,sizeof why)>=1&&why[0]);CHECK(lab_entity_count(lab_project(a->editor))==1);
    CHECK(strstr(a->readable->said,"could not be read")&&strstr(a->readable->said,"press ▶"));
    CHECK(lab_results_count(a->editor)==kept);   /* flagged, kept in the index: nothing dropped silently */
    CHECK(!lab_readable_run_all(a).code&&lab_hub_active(a,0));wait_idle(a);settle(a,1280,800,3);CHECK(ask_notes(a,after,16)==asks);for(size_t i=0;i<asks;i++)CHECK(!strcmp(before[i],after[i]));
    a->saved_serial=lab_editor_content_serial(a->editor);lab_app_destroy(a);free(a);
    snprintf(cmd,sizeof cmd,"rm -rf %s %s.writer.lock",dir,dir);CHECK(!system(cmd));
}
/* v0.1 (17 Dec 2026): a label of the scene is a display. The load of the strut demo (build/ui5-strut.lab, tmp/ui5/strut-demo.txt: a resultant of 6.579736267392906 N, the
   reference load of its buckling factor) read "6.579736267392906 N" on its arrow; it reads "6.58 N", the text keeps the exact number. */
static const char strut_demo[]=
    "part \"Strut\"\n  L = 1000 mm\n  b = 20 mm\n  t = 3.5 mm\n  sketch \"Strut section\" on YZ: rectangle (-b/2, -t/2) size (b, t)\n  extrude \"Strut\" from \"Strut section\" by L\n"
    "material \"steel\": density 7850 kg/m³, E 200 GPa, ν 0.3\n  expansion 0.000012 1/K\n  reference_temperature 20 °C\n  provenance \"handbook values\"\n"
    "buckling study \"Does it buckle\": beam, T10, mesh 250 mm, 1 mode\n  region \"Strut\" in \"steel\" at 20 °C\n  clamped plane x = 0 mm ± 0.001 mm of \"Strut\"\n"
    "  resultant force 6.579736267392906 N along -x at plane x = 1000 mm ± 0.001 mm of \"Strut\"\n";
static void scene_labels(void){
    char out[64];
    lab_readable_display_quantity(6.579736267392906,LAB_RU_FORCE,out,sizeof out);CHECK(!strcmp(out,"6.58 N"));
    lab_readable_display_quantity(2000,LAB_RU_FORCE,out,sizeof out);CHECK(!strcmp(out,"2000 N"));    /* the unit ladder of the formatter (kN from 10 kN), as the results show forces */
    lab_readable_display_quantity(23456.78,LAB_RU_FORCE,out,sizeof out);CHECK(!strcmp(out,"23.46 kN"));
    lab_readable_display_quantity(2.5e5,LAB_RU_PRESSURE,out,sizeof out);CHECK(!strcmp(out,"250 kPa"));
    lab_readable_display_quantity(9.80665,LAB_RU_ACCELERATION,out,sizeof out);CHECK(!strncmp(out,"9.807 ",6));   /* no kind of the formatter: four digits, the unit of the text */
    lab_readable_display_quantity(12.3456789,LAB_RU_MOMENT,out,sizeof out);CHECK(!strncmp(out,"12.35 ",6));
    lab_readable_display_quantity(.0125,LAB_RU_LENGTH,out,sizeof out);CHECK(!strcmp(out,"12.5 mm"));            /* the sketch dimensions */
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));a->display_scale=1;lab_theme_set(LAB_THEME_LIGHT,false);
    LabReadableReport report;LabEditor *draft=lab_readable_apply(a->editor,strut_demo,LAB_DEPTH_DETAIL,&report);
    if(!draft)for(size_t i=0;i<report.diagnostic_count&&i<LAB_READABLE_DIAGNOSTICS;i++)fprintf(stderr,"%u:%u %s\n",report.diagnostic[i].line,report.diagnostic[i].column,report.diagnostic[i].message);
    CHECK(draft&&!lab_editor_publish(a->editor,draft,lab_project_revision(lab_project(a->editor))).code);lab_editor_destroy(draft);
    lab_app_open_simple(a);settle(a,1440,900,4);
    LabTextLog log={0};lab_text_log_begin(&a->canvas,&log,(LabRect){0,0,0,0});lab_app_frame(a,1440,900);lab_text_log_end(&a->canvas);
    bool label=false,raw=false;LabRect v=a->viewport;   /* the scene: the text pane beside it keeps the exact number */
    for(unsigned i=0;i<log.count;i++){const LabTextRecord *t=&log.items[i];bool in=t->x>=v.x&&t->y>=v.y&&t->x<=v.x+v.w&&t->y<=v.y+v.h;if(in&&!strcmp(t->text,"6.58 N"))label=true;if(in&&strstr(t->text,"6.5797"))raw=true;}
    if(!label||raw)for(unsigned i=0;i<log.count;i++)fprintf(stderr,"  drawn '%s'\n",log.items[i].text);
    CHECK(label&&!raw);free(log.items);
    char *text=lab_readable_format(lab_project(a->editor),LAB_DEPTH_DETAIL);CHECK(text&&strstr(text,"resultant force 6.579736267392906 N"));free(text);   /* the text stays exact */
    lab_app_destroy(a);free(a);
    /* ui7: the label of a load is in the unit the text writes it in: the strut loaded with 2000 N is written "2 kN" by the text, and its arrow reads "2 kN", not "2000 N" (the ladder of the
       display formatter goes to kN at 10 kN) */
    char strut_2kn[sizeof strut_demo+16];snprintf(strut_2kn,sizeof strut_2kn,"%s",strut_demo);char *at=strstr(strut_2kn,"6.579736267392906 N");CHECK(at);
    {const char *rest=strstr(strut_demo,"6.579736267392906 N")+strlen("6.579736267392906 N");snprintf(at,sizeof strut_2kn-(size_t)(at-strut_2kn),"2000 N%s",rest);}
    a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));a->display_scale=1;
    draft=lab_readable_apply(a->editor,strut_2kn,LAB_DEPTH_DETAIL,&report);
    if(!draft)for(size_t i=0;i<report.diagnostic_count&&i<LAB_READABLE_DIAGNOSTICS;i++)fprintf(stderr,"%u:%u %s\n",report.diagnostic[i].line,report.diagnostic[i].column,report.diagnostic[i].message);
    CHECK(draft&&!lab_editor_publish(a->editor,draft,lab_project_revision(lab_project(a->editor))).code);lab_editor_destroy(draft);
    lab_app_open_simple(a);settle(a,1440,900,4);
    log=(LabTextLog){0};lab_text_log_begin(&a->canvas,&log,(LabRect){0,0,0,0});lab_app_frame(a,1440,900);lab_text_log_end(&a->canvas);
    bool kn=false,newtons=false;v=a->viewport;
    for(unsigned i=0;i<log.count;i++){const LabTextRecord *t=&log.items[i];bool in=t->x>=v.x&&t->y>=v.y&&t->x<=v.x+v.w&&t->y<=v.y+v.h;if(in&&!strcmp(t->text,"2 kN"))kn=true;if(in&&strstr(t->text,"2000"))newtons=true;}
    if(!kn||newtons)for(unsigned i=0;i<log.count;i++)fprintf(stderr,"  drawn '%s'\n",log.items[i].text);
    CHECK(kn&&!newtons);free(log.items);
    text=lab_readable_format(lab_project(a->editor),LAB_DEPTH_DETAIL);CHECK(text&&strstr(text,"resultant force 2 kN along -x"));free(text);   /* the same unit as the text */
    lab_app_destroy(a);free(a);
}
/* A new editor still reads readable.notes on its first frame. Keep these unsaved
   projects separate so the bracket comments never enter the default project. */
static LabApp *new_simple_project(const char *dir,const char *name){
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));
    snprintf(a->path,sizeof a->path,"%s/%s.lab",dir,name);
    lab_app_open_simple(a);settle(a,1280,800,2);
    return a;
}
static void bracket_demo(const char *dir){
    LabApp *a=new_simple_project(dir,"bracket");
    size_t n;const char *const *lines=lab_readable_bracket_demo(&n);
    char text[4096]={0};
    for(size_t i=0;i<n;i++){CHECK(strlen(text)+strlen(lines[i])+2<=sizeof text);strcat(text,lines[i]);strcat(text,"\n");}
    lab_textdoc_replace(model_doc(a),text);lab_readable_apply_now(a);settle(a,1280,800,3);
    const LabStructuralStudy *s=lab_structural_study_at(lab_project(a->editor),0);
    CHECK(s&&s->element_order==2);
    LabId id=s->id;
    CHECK(!lab_readable_run_all(a).code);wait_idle(a);settle(a,1280,800,4);
    const LabVerdicts *v=lab_hub_verdicts(a);CHECK(v&&v->valid&&v->count==2);
    const LabRequirementCheck *c=&v->outcomes[0].cases[0];
    CHECK(c->has_value&&c->levels==3&&v->outcomes[0].verdict==LAB_VERDICT_MEETS&&c->conservative<c->limit);
    lab_readable_show_result(a,id,1);settle(a,1280,800,3);
    char label[256];bool strong;lab_readable_scene_status(a,label,sizeof label,&strong);
    CHECK(strstr(label,"element mean")&&strstr(label,"mesh target"));
    printf("T10 bracket, %s. Nodal maximum %.6g mm, %s (%s)\n",label,1000*c->value,lab_verdict_name(v->outcomes[0].verdict),c->why_text);
    CHECK(!lab_question_set_force(a,id,150).code);settle(a,1280,800,3);
    CHECK(!lab_readable_run_all(a).code);wait_idle(a);settle(a,1280,800,4);
    v=lab_hub_verdicts(a);CHECK(v&&v->valid&&v->count==2);
    c=&v->outcomes[0].cases[0];
    CHECK(c->has_value&&c->levels==3&&v->outcomes[0].verdict==LAB_VERDICT_FAILS&&fabs(c->limit-.0005)<1e-10);
    printf("T10 bracket at 150 N, %.6g mm, %s (%s)\n",1000*c->value,lab_verdict_name(v->outcomes[0].verdict),c->why_text);
    lab_app_destroy(a);free(a);
}
static void modal_guard(const char *dir){
    LabApp *a=new_simple_project(dir,"modal");
    CHECK(lab_readable_library_pick(a,"Block"));settle(a,1280,800,3);
    LabId id=0;CHECK(!lab_question_create(a,LAB_Q_MODAL,lab_question_default_part(a),&id).code);
    CHECK(!lab_question_set_limit(a,id,1).code);settle(a,1280,800,2);
    CHECK(!lab_readable_run_all(a).code&&strstr(a->readable->said,"Mode tracking"));
    LabSolveInfo jobs[4];CHECK(lab_hub_solves(a,jobs,4)==1&&jobs[0].kind==LAB_JOB_STRUCTURAL);
    wait_idle(a);settle(a,1280,800,3);
    CHECK(lab_hub_solves(a,jobs,4)==1&&jobs[0].state==LAB_JOB_SUCCEEDED);
    const LabVerdicts *v=lab_hub_verdicts(a);
    CHECK(v&&v->valid&&v->count==1&&v->outcomes[0].verdict==LAB_VERDICT_UNDETERMINED);
    CHECK(v->outcomes[0].cases[0].has_value&&strstr(v->outcomes[0].cases[0].why_text,"cannot be tracked"));
    lab_app_destroy(a);free(a);
}
static void library_guards(const char *dir){
    LabApp *a=new_simple_project(dir,"library");
    lab_textdoc_replace(model_doc(a),
        "part \"He said \\\"hi\\\"\\\\caffè\"\n"
        "  sketch \"Profile\" on XY: rectangle (0, 0) size (20 mm, 20 mm)\n"
        "  extrude \"Body\" from \"Profile\" by 20 mm\n"
        "material \"alu\": density 2700 kg/m³, E 70 GPa, ν 0.33\n"
        "static study \"Bend\": T10, mesh 5 mm\n"
        "  region \"He said \\\"hi\\\"\\\\caffè\" in \"alu\" at 20 °C\n");
    lab_readable_apply_now(a);settle(a,1280,800,2);
    CHECK(!lab_readable_dirty(a)&&lab_structural_study_count(lab_project(a->editor))==1);
    CHECK(lab_readable_library_pick(a,"Moment"));
    CHECK(strstr(a->readable->said,"beam or shell")&&!lab_structural_load_count(lab_project(a->editor)));
    CHECK(lab_readable_library_pick(a,"Mesh check"));settle(a,1280,800,3);
    CHECK(lab_verification_study_count(lab_project(a->editor))==1);
    CHECK(lab_readable_library_pick(a,"Is it light enough?"));settle(a,1280,800,3);
    const LabProject *p=lab_project(a->editor);
    CHECK(!lab_readable_dirty(a)&&lab_requirement_count(p)==1);
    CHECK(lab_requirement_at(p,0)->target==lab_entity_at(p,0)->id);
    /* This incomplete solid has neither support nor load. A failed job must be visible. */
    CHECK(!lab_readable_run_all(a).code);wait_idle(a);settle(a,1280,800,3);
    CHECK(strstr(a->readable->run_message,"failed"));
    CHECK(lab_app_unsaved(a)&&!lab_readable_notes_pending(a));
    lab_app_reload(a);CHECK(a->confirm_reload&&lab_ui_overlay_is_open(&a->ui,lab_id("close-asked")));
    lab_ui_overlay_close(&a->ui,lab_id("close-asked"));
    lab_app_destroy(a);free(a);
}
static void tube_and_restart(void){
    LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));
    char dir[96],cmd[300];snprintf(dir,sizeof dir,"build/ui-tube-%d.lab",(int)getpid());
    snprintf(a->path,sizeof a->path,"%s",dir);
    CHECK(lab_app_restore_default(a));lab_app_open_simple(a);settle(a,1280,800,2);
    lab_textdoc_replace(model_doc(a),
        "part \"Tube\"\n  sketch \"Profile\" on XY\n"
        "    rectangle (0, 0) size (20 mm, 20 mm)\n"
        "    rectangle (1 mm, 1 mm) size (18 mm, 18 mm)\n"
        "  extrude \"Body\" from \"Profile\" by 300 mm\n");
    lab_readable_apply_now(a);settle(a,1280,800,2);
    CHECK(!lab_readable_dirty(a));LabId study=0;
    LabResult added=lab_question_create(a,LAB_Q_BUCKLING,lab_question_default_part(a),&study);
    CHECK(!added.code&&strstr(added.message,"rectangular"));
    char args[96],session[33];ui3_open_session(a,session,"tube checks");
    snprintf(args,sizeof args,"{\"id\":\"%" PRIu64 "\"}",study);
    const char *report=ui3_call(a,session,"structural.study.assumptions",args);
    CHECK(strstr(report,"Full rectangular beam assumed"));
    const char *area=strstr(report,"\"area_m2\":"),*ix=strstr(report,"\"Ixx_m4\":"),*iy=strstr(report,"\"Iyy_m4\":");
    CHECK(area&&ix&&iy);
    CHECK(fabs(strtod(area+10,NULL)-76e-6)<1e-14);
    CHECK(fabs(strtod(ix+9,NULL)-55024e-12/12)<1e-17&&fabs(strtod(iy+9,NULL)-55024e-12/12)<1e-17);
    CHECK(strstr(ui3_call(a,session,"structural.solve",args),"Full rectangular beam assumed"));
    CHECK(!lab_question_set_limit(a,study,50).code);settle(a,1280,800,2);
    CHECK(!lab_readable_run_all(a).code);wait_idle(a);settle(a,1280,800,3);
    const LabVerdicts *v=lab_hub_verdicts(a);
    CHECK(v&&v->valid&&v->count==1&&v->outcomes[0].verdict==LAB_VERDICT_UNDETERMINED);
    CHECK(strstr(v->outcomes[0].cases[0].why_text,"rectangular"));
    const LabIdealizationReport *scope=&v->outcomes[0].cases[0].scope.idealization;
    CHECK(!scope->in_range&&strstr(scope->warning,"Full rectangular beam assumed"));
    lab_readable_show_result(a,study,1);settle(a,1280,800,2);
    char label[256];bool strong;lab_readable_scene_status(a,label,sizeof label,&strong);
    CHECK(strstr(label,"Full rectangular beam assumed")&&strong);
    LabStructuralSection section=*lab_structural_section_at(lab_project(a->editor),0);
    section.family=1;section.web=section.flange=.002;
    CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.id=section.id,.structural_section=section}).code);
    CHECK(strstr(ui3_call(a,session,"structural.study.assumptions",args),"inconsistent with the CAD volume"));
    section.web=section.flange=.001;
    CHECK(!lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.id=section.id,.structural_section=section}).code);
    settle(a,1280,800,3);CHECK(!lab_readable_run_all(a).code);wait_idle(a);settle(a,1280,800,3);
    v=lab_hub_verdicts(a);CHECK(v&&v->valid&&v->count==1&&v->outcomes[0].verdict==LAB_VERDICT_FAILS);
    const char *corrected=ui3_call(a,session,"structural.solve",args);
    CHECK(strstr(corrected,"warning_messages")&&!strstr(corrected,"assumed")&&!strstr(corrected,"inconsistent"));
    a->save_requested=true;settle(a,1280,800,2);CHECK(!lab_app_unsaved(a));
    lab_app_destroy(a);free(a);
    a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));snprintf(a->path,sizeof a->path,"%s",dir);
    char long_socket[160];memset(long_socket,'a',sizeof long_socket-1);long_socket[sizeof long_socket-1]=0;
    CHECK(!lab_agent_ui_listen(a,long_socket)&&lab_app_owns_project(a)&&!*lab_app_agent_socket(a));
    CHECK(lab_app_restore_default(a)&&lab_entity_count(lab_project(a->editor))==1&&!lab_app_unsaved(a));
    lab_app_open_simple(a);settle(a,1280,800,2);
    LabTextDoc *notes=lab_textpane_doc(a->readable->notes);
    lab_textdoc_replace(notes,"still editing");
    CHECK(lab_readable_notes_pending(a)&&lab_app_unsaved(a)&&!lab_app_request_close(a));
    lab_ui_overlay_close(&a->ui,lab_id("close-asked"));
    lab_app_reload(a);
    CHECK(a->status_error&&lab_readable_notes_pending(a)&&!a->confirm_reload&&!lab_ui_overlay_is_open(&a->ui,lab_id("close-asked")));
    lab_readable_notes_flush(a);CHECK(!lab_readable_notes_pending(a));
    /* Loading an absent file must never advance the saved watermark. */
    snprintf(a->path,sizeof a->path,"%s/missing.lab",dir);
    uint64_t saved=a->saved_serial;
    CHECK(!lab_question_set_limit(a,study,60).code);settle(a,1280,800,2);
    CHECK(lab_app_unsaved(a)&&saved!=lab_editor_content_serial(a->editor));
    lab_app_reload(a);settle(a,1280,800,2);
    CHECK(lab_ui_find(&a->ui,"Discard and reload",0,&(LabRect){0}));
    lab_acceptance_control(a,"Discard and reload",0);settle(a,1280,800,2);
    CHECK(a->status_error&&a->saved_serial==saved&&lab_app_unsaved(a)&&lab_entity_count(lab_project(a->editor))==1);
    char token[33];
    for(unsigned i=0;i<9;i++)ui3_open_session(a,token,"desktop session");
    CHECK(last_session(a)->timeout==3600&&lab_app_agent_host(a)->limits.max_sessions==64);
    while(agent_free_slots(lab_app_agent_host(a))>4)ui3_open_session(a,token,"last slots");
    lab_agent_ui_tick(a);
    CHECK(a->readable->said_warn&&strstr(a->readable->said,"sessions remaining: 4"));
    lab_app_destroy(a);free(a);
    /* The native acceptance exercises local approval and Save in Ask. Keep
       the external SAVE contract covered on this disposable project in Auto. */
    a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,dir,false)&&!a->failed);
    lab_app_open_simple(a);CHECK(!lab_readable_set_auto_apply(a,true,false).code);
    ui3_open_session(a,token,"authorized external save");
    CHECK(!strstr(ui3_call(a,token,"draft.create","{}"),"\"error\""));
    CHECK(!strstr(ui3_call(a,token,"part.create","{\"name\":\"External API Part\"}"),"\"error\""));
    CHECK(!strstr(ui3_call(a,token,"draft.commit","{}"),"\"error\""));
    CHECK(lab_entity_count(lab_project(a->editor))==2&&lab_app_unsaved(a));
    CHECK(strstr(ui3_call(a,token,"project.save","{}"),"\"saved\":true"));
    lab_agent_ui_tick(a);CHECK(!lab_app_unsaved(a));
    CHECK(!lab_undo(a->editor).code&&lab_app_unsaved(a));
    lab_app_destroy(a);free(a);
    snprintf(cmd,sizeof cmd,"rm -rf %s %s.writer.lock",dir,dir);CHECK(!system(cmd));
}
#include "ui_state.h"
int main(int argc,char **argv){
    lab_test_ui_state();
    const char *project=argc>1?argv[1]:"build/ui_layout_demo.lab";arm_project=argc>2?argv[2]:"build/controlled-arm.lab";
    if(getenv("LAB_APPROVAL_ONLY")){agent_pause_and_go_on(project);puts("PASS Ask and Auto");return 0;}
    char dir[]="build/ui-simple-XXXXXX";CHECK(mkdtemp(dir));
    library_guards(dir);tube_and_restart();modal_guard(dir);bracket_demo(dir);
    CHECK(!rmdir(dir));
    scene_labels();if(getenv("LAB_SCENE_LABELS_ONLY")){puts("PASS: scene labels");return 0;}
    build_bar();cube_gestures(project);tooltips_after_a_press(project);results_survive_reopen();gate_can_fail(project);sketch_units();sketch_flow();agent_pause_and_go_on(project);primary_actions(project);
    for(unsigned k=0;k<sizeof migrated/sizeof *migrated;k++)run_surface(project,&migrated[k],k==5);
    for(unsigned k=0;k<sizeof shell_only/sizeof *shell_only;k++)run_surface(project,&shell_only[k],false);
    for(unsigned k=0;k<sizeof ui2/sizeof *ui2;k++)run_surface(project,&ui2[k],k==2);
    for(unsigned k=0;k<sizeof ui3/sizeof *ui3;k++)run_surface(project,&ui3[k],false);
    for(unsigned k=0;k<sizeof ui4/sizeof *ui4;k++)run_surface(project,&ui4[k],false);
    /* the empty project, where the only action is the primary one */
    {static const Surface simple_empty=SIMPLE("simple: empty project",r_text,false,false);for(unsigned size=0;size<5;size++){LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));lab_theme_set(LAB_THEME_LIGHT,false);audit_one(a,&simple_empty,sizes[size][0],sizes[size][1],1,2,false);lab_app_destroy(a);free(a);}}
    {static const Surface empty=S("model: empty project",s_home,false,false);for(unsigned size=0;size<5;size++){LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));lab_theme_set(LAB_THEME_LIGHT,false);audit_one(a,&empty,sizes[size][0],sizes[size][1],1,2,false);lab_app_destroy(a);free(a);}surfaces_audited++;}
    {static const Surface study_empty=S("study: empty project",u_study_empty,false,false),result_empty=S("result: empty project",u_result_empty,false,false),assistant_empty=S("assistant: empty project",a_sentence_empty,false,false);
        for(unsigned size=0;size<5;size++){LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));lab_theme_set(LAB_THEME_LIGHT,false);audit_one(a,&study_empty,sizes[size][0],sizes[size][1],1,2,false);lab_app_destroy(a);free(a);
            a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));lab_theme_set(LAB_THEME_LIGHT,false);audit_one(a,&result_empty,sizes[size][0],sizes[size][1],1,2,false);lab_app_destroy(a);free(a);
            a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,NULL,false));lab_theme_set(LAB_THEME_LIGHT,false);audit_one(a,&assistant_empty,sizes[size][0],sizes[size][1],1,2,false);lab_app_destroy(a);free(a);}}
    if(!getenv("LAB_LAYOUT_ONLY"))CHECK(surfaces_audited==sizeof migrated/sizeof *migrated+sizeof shell_only/sizeof *shell_only+sizeof ui2/sizeof *ui2+sizeof ui3/sizeof *ui3+sizeof ui4/sizeof *ui4+1);
    if(failed_states){fprintf(stderr,"FAIL: %u audited states violate the layout invariants\n",failed_states);return 1;}
    lab_app_destroy(scratch);free(scratch);
    printf("PASS: UI layout invariants, %u migrated surfaces, %u audited states (5 sizes x 3 appearances x 2 scales x 2 text sizes), %u nodes, %u texts, %d assertions\n",surfaces_audited,states_audited,total_nodes,total_texts,checks);
    return 0;
}
