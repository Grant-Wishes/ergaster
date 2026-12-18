#ifndef LAB_APP_H
#define LAB_APP_H
#include "lab/ui.h"
#include "lab/layout.h"
#include "lab/kit.h"
#include "lab/annotate.h"
#include "lab/evaluate.h"
#include "lab/experiment.h"
#include "lab/verification.h"
#include "lab/requirement.h"
typedef enum { LAB_WORKSPACE_BUILD, LAB_WORKSPACE_SIMULATE, LAB_WORKSPACE_ANALYZE, LAB_WORKSPACE_WIRE, LAB_WORKSPACE_CODE, LAB_WORKSPACE_AGENT } LabWorkspace;
/* The four chapters of the workbench; the model is always in scene. Model contains the three sections Shape, Circuit and Code (the former BUILD, WIRE and CODE workspaces); Study hosts SIMULATE,
   Result hosts ANALYZE and Assistant hosts AGENT until their own redesign. LabWorkspace stays the internal key of the surfaces that are still drawn by the old editors. */
typedef enum { LAB_CHAPTER_MODEL,LAB_CHAPTER_STUDY,LAB_CHAPTER_RESULT,LAB_CHAPTER_ASSISTANT } LabChapter;
typedef enum { LAB_SECTION_SHAPE,LAB_SECTION_CIRCUIT,LAB_SECTION_CODE } LabSection;
struct LabShellState;struct LabModelUi;struct LabHub;struct LabStudyUi;struct LabResultUi;struct LabReadableUi;struct LabTextPane;
typedef struct {
    LabEditor *editor;
    LabTree *tree,*overlay_tree;float display_scale;struct LabShellState *shell;struct LabModelUi *model;struct LabCircuitUi *circuit;struct LabCodeUi *code;
    LabVerificationResult *numerical;bool numerical_visible;float numerical_scroll,numerical_overflow;LabComputeBackend compute_backend;
    struct LabFluidUi *fluid;bool fluid_panel,fluid_acceptance;
    struct LabStructuralUi *structural;bool structural_panel,study_acceptance,mechanics_domain,hosted_heat;   /* hosted_heat: the old structural panel, kept only for the spatial heat studies (thermal FEM); every structural question is in Study and Result */
    struct LabAgentUi *agent;bool agent_acceptance;struct LabAssistantUi *assistant;bool assistant_acceptance;
    struct LabHub *hub;struct LabStudyUi *study;struct LabResultUi *result_ui;double frame_ms,frame_ms_max;
    /* UI-4 step 3: the two-pane screen (readable_shell.c). simple: it is the screen on show; false: the four chapters of UI-1..3 (⋯ → Advanced), which a person reaches from it and every
       scripted family of the earlier phases starts in. clipboard_owned: a text (malloc'd) the platform puts on the clipboard at the next frame and frees. */
    struct LabReadableUi *readable;bool simple,readable_acceptance;char *clipboard_owned;char open_document[LAB_PATH_CAP];   /* UI-4 4a: a file the platform opens with its application at the next frame (Docs) */char capture_path[LAB_PATH_CAP];   /* v0.1: LAB_CAPTURE_SELF, the frame drawn now is written there as a PNG (platform/native.c) */   /* UI-2: results.c, study.c, result.c; the cost of the last frame and the worst since the counter was cleared */
    LabCanvas canvas;
    LabUi ui;
    LabCamera camera;
    LabRect viewport;
    LabId selected;
    LabCadCache *cad,*simulation_cad;
    bool cad_mode,sketch_mode,sketch_new,show_construction,cad_acceptance,shell_acceptance;
    LabId selected_feature,selected_element,selected_constraint;
    LabReference picked_surface;uint64_t reported_error_generation;
    LabPlane new_plane;unsigned sketch_tool,draw_stage,quality,view_mode;
    LabVec2 draw_start,draw_second;LabId polygon_points[LAB_POLYGON_POINTS];unsigned polygon_count;
    int gizmo_axis;double gizmo_px,gizmo_py,gizmo_scale;LabTransform gizmo_start;
    LabCamera saved_camera;
    bool measure_mode;unsigned measure_count;LabVec3 measured[2];
    char parameter_name[64],parameter_expression[LAB_EXPR_CAP];
    unsigned constraint_tool;

    LabWorkspace workspace;
    LabExperiment *run,*experiments[32];size_t experiment_count,experiment_selected,compare_selected,plot_channel,secondary_channel;bool dual_plot;
    bool thermal_panel,thermal_colors,thermal_auto,thermal_acceptance;unsigned thermal_tab;LabId thermal_selected;double thermal_min,thermal_max;
    LabId mechanics_selected;unsigned mechanics_tab,overlays;
    bool simulation_running,mechanics_acceptance;double simulation_wall,simulation_accumulator,simulation_speed;
    LabId electrical_selected,net_selected,connect_terminal,controller_selected,pin_selected;
    double wire_zoom,wire_pan_x,wire_pan_y,wire_drag_x,wire_drag_y;
    bool wire_dragging,wire_moved,electrical_acceptance;
    LabId wire_drag_device;
    char material_name[96],material_density[64];

    char path[512],console[512],status[512],logs[64][160];
    int width,height,tree_scroll,log_scroll,drag_button;
    float inspector_scroll;
    bool quit,failed,acceptance,save_requested,quit_after_save,confirm_reload;
    char clipboard_request[512];unsigned thermal_page;LabId material_selected;bool new_material,wire_fitted;bool status_error;bool console_visible,settings_visible,open_requested,part_collapsed;
    float navigation_width,inspector_width;
    int splitter;
    uint64_t saved_serial;   /* lab_editor_content_serial at the last save or load: the revision plus the writes of the journal of the tasks (24C: a run or an attempt is unsaved content that no revision counts) */
    unsigned standard_view;
    LabId hovered_part;
    unsigned frames,acceptance_checks;
    FILE *log;
} LabApp;
typedef struct {const char *name,*description;LabIcon icon;} LabWorkspacePresentation;
LabChapter lab_app_chapter(const LabApp *app);
LabSection lab_app_section(const LabApp *app);
void lab_app_open_chapter(LabApp *app,LabChapter chapter);
void lab_app_open_section(LabApp *app,LabSection section);
bool lab_app_restore_default(LabApp *app);
void lab_app_reload(LabApp *app);
/* Shell (src/app/shell.c): toolbar with the chapters, popovers, the Find-or-ask palette. Declared in two trees per frame: the base tree before the hosted editors draw, the overlay tree after them. */
bool lab_shell_init(LabApp *app);
void lab_shell_destroy(LabApp *app);
void lab_shell_declare(LabApp *app,LabRect window,LabRect reserved);
void lab_specimen_declare(LabApp *app,LabRect window,LabRect reserved,const char *heading);
void lab_shell_run(LabApp *app);
void lab_shell_overlays(LabApp *app,LabRect window,LabRect reserved);
bool lab_shell_event(LabApp *app,const LabEvent *event);
bool lab_shell_palette_open(const LabApp *app);
/* ---- UI-4 step 3: the two-pane screen (src/app/readable_shell.c, docs/READABLE_MODEL.md) ----
   A thin top bar, at the left the project as readable text (tabs model, notes, assistant), at the right the 3D scene with three round buttons (▶ run every question, + add, ⋯ more).
   The text is the live model whoever changed it: after a revision made elsewhere it is formatted again, a pause in typing (or Enter) applies it as one undo step, an invalid text shows
   its diagnostics and leaves the model untouched. The four chapters stay reachable under ⋯ → Advanced. */
bool lab_readable_init(LabApp *app);
void lab_readable_destroy(LabApp *app);
bool lab_readable_active(const LabApp *app);
void lab_readable_restore_result(LabApp *app);   /* C2: the project was read again: show its saved result of the model as it is, as on opening */
/* The two-pane screen (from the chapters: "Simple view"). The chapters are left by lab_app_open_chapter / lab_app_open_section. */
void lab_app_open_simple(LabApp *app);
/* The rectangle of the 3D scene on the two-pane screen. */
LabRect lab_readable_viewport(const LabApp *app,float width,float status_y);
/* UI-4 step 4a: the height of the dark top bar; the scene of the two-pane screen draws itself (lab_readable_scene_render: the parts, what the text says on them, the result in place);
   the status bar is not on this screen unless the console is open (messages are said on the scene). */
float lab_readable_bar_height(void);
void lab_readable_scene_render(LabApp *app);
bool lab_readable_status_hidden(const LabApp *app);
LabColor lab_readable_clear_color(const LabApp *app);
/* Every frame before the screen is declared: an outside change formats the text again (or merges it under the person's edits), a pause applies the person's text. */
void lab_readable_tick(LabApp *app);
void lab_readable_declare(LabApp *app,LabRect window,LabRect reserved);
void lab_readable_after_run(LabApp *app);
void lab_readable_overlays(LabApp *app,LabRect window);
void lab_readable_overlays_after(LabApp *app);
bool lab_readable_event(LabApp *app,const LabEvent *event);
/* The clipboard of the platform: the selection of the focused pane (malloc'd; NULL when no pane has the keyboard), and a paste into it (false: no pane has the keyboard). */
char *lab_readable_selection(LabApp *app);
bool lab_readable_paste(LabApp *app,const char *text);
/* The assistant tab of the left pane hosts the Assistant chapter's content. */
bool lab_readable_assistant_tab(const LabApp *app);
/* Tests and acceptance: the panes, the tab, applying now, what the text reports, running every question. */
struct LabTextPane *lab_readable_pane(LabApp *app,unsigned tab);
void lab_readable_set_tab(LabApp *app,unsigned tab);
void lab_readable_apply_now(LabApp *app);
bool lab_readable_dirty(const LabApp *app);
bool lab_readable_notes_pending(const LabApp *app);
size_t lab_readable_problems(const LabApp *app);
bool lab_readable_conflict(const LabApp *app);
LabResult lab_readable_run_all(LabApp *app);
void lab_readable_acceptance_tick(LabApp *app);
const char *const *lab_readable_bracket_demo(size_t *lines);
/* UI-4 step 4b: the revision the live model is at now was made by `who` (a short word: "undo", "script", "Assistant", the identity an API session declared) and `tooltip`
   says it in a sentence. The text pane shows it in the gutter of the lines that change and in the recent changes under ⋯. Every path that changes the model outside the
   text calls it right after its change; a change with no attribution is shown as made "elsewhere". */
void lab_readable_attribute(LabApp *app,const char *who,const char *tooltip);
/* Unsaved is the content serial (the revision plus the writes of the journal of the tasks), never the revision alone. A window that is asked to close with something unsaved asks the person first. */
bool lab_app_unsaved(const LabApp *app);
bool lab_app_request_close(LabApp *app);
/* A study of any domain as the shell shows it: a name and its present state, never an invented verdict. */
typedef enum { LAB_STUDY_STRUCTURAL,LAB_STUDY_FLUID,LAB_STUDY_THERMAL } LabStudyKind;
typedef struct { LabStudyKind kind;LabId id;char name[96];LabState phase;unsigned warnings;char word[48],detail[96];bool attention;LabVerdictLook look;char confidence[24]; } LabStudyInfo;   /* look and confidence: the verdict of the core for a structural question (LAB_LOOK_NONE otherwise) */
size_t lab_app_studies(LabApp *app,LabStudyInfo *out,size_t capacity);
/* The glyph and the word of a study as every list shows them: the core's verdict with its own shape, or the work state; never a green mark for anything that is not a verdict that is met. */
void lab_study_info_status(LabTree *tree,const char *id,unsigned idx,const LabStudyInfo *study);
LabVerdictLook lab_look_of(LabVerdict verdict);
void lab_app_open_study(LabApp *app,const LabStudyInfo *study,bool result);
void lab_structural_ui_select_study(LabApp *app,LabId study);
void lab_fluid_ui_select_study(LabApp *app,LabId study);
size_t lab_fluid_ui_result_count(const LabApp *app);
/* An acceptance project always has a private, newly created parent. */
bool lab_acceptance_project(char path[96],bool copy_demo,bool copy_strip);
const char *lab_acceptance_agent_socket(LabApp *app,const char *private_project);
void lab_acceptance_control(LabApp *app,const char *label,unsigned field);
/* v0.1: a frame whose window size is not the previous frame's (a tiling window manager resizes a new window a few frames after it opened): the controls of the registry are
   those of the previous size, so a step that clicks one waits for the next frame. Called once per frame by the step-driven families (CAD, agent). */
bool lab_acceptance_resizing(const LabApp *app);
bool lab_acceptance_try(LabApp *app,const char *label,unsigned field);
/* Screenshot synchronisation for the manual gates (never changes a check): when LAB_ACCEPTANCE_HOLD_DIR is set, writes <dir>/hold-<name> and waits (at most 60 s) for <dir>/go-<name>;
   the window then shows the last presented frame, which an external tool can capture. */
void lab_acceptance_hold(LabApp *app,const char *name);
const LabWorkspacePresentation *lab_workspace_presentation(LabWorkspace workspace);
void lab_app_switch_workspace(LabApp *app,LabWorkspace workspace);
void lab_app_frame_selection(LabApp *app,bool all);
double lab_app_pixel_radius(const LabApp *app,LabVec3 at,double pixels);
void lab_app_standard_view(LabApp *app,unsigned view);
bool lab_app_init(LabApp *app,const char *path,bool acceptance);
void lab_app_destroy(LabApp *app);
void lab_app_event(LabApp *app,const LabEvent *event);
void lab_app_frame(LabApp *app,int width,int height);
/* Automated acceptance injects the same project-owned input events as platform. */
void lab_acceptance_tick(LabApp *app);
void lab_app_status(LabApp *app,LabResult result);
/* Scripted UI sessions (src/app/ui_driver.c), active only with LAB_UX_SCRIPT. */
bool lab_ux_active(void);
void lab_ux_tick(LabApp *app);
void lab_ux_frame_begin(LabApp *app,LabRect reserved);
void lab_ux_frame_end(LabApp *app);
struct LabStructuralResult;
size_t lab_structural_ui_result_count(const LabApp *app);
/* Rows by which the structural navigation list overflows the window (the mouse wheel scrolls that many). */
int lab_structural_nav_rows(const LabApp *app);
const struct LabStructuralResult *lab_structural_ui_result(const LabApp *app,size_t index);
struct LabCfd;
void lab_fluid_ui(LabApp *app);
void lab_fluid_acceptance_tick(LabApp *app);
void lab_fluid_ui_tick(LabApp *app);
void lab_fluid_ui_destroy(LabApp *app);
bool lab_fluid_event(LabApp *app,const LabEvent *event);
const struct LabCfd *lab_fluid_ui_result(const LabApp *app,size_t index);
/* On success adopts the result; on failure caller retains ownership. */
LabResult lab_structural_ui_adopt(LabApp *app,struct LabStructuralResult *result);
void lab_structural_ui(LabApp *app);
void lab_structural_render(LabApp *app);
void lab_structural_labels(LabApp *app);
void lab_structural_ui_destroy(LabApp *app);
bool lab_structural_event(LabApp *app,const LabEvent *event);
void lab_study_acceptance_tick(LabApp *app);
void lab_thermal_acceptance_tick(LabApp *app);
void lab_thermal_ui(LabApp *app);
void lab_thermal_list(LabApp *app);
void lab_thermal_legend(LabApp *app);
bool lab_thermal_entity_color(LabApp *app,LabId entity,LabColor *color);
void lab_mechanics_ui(LabApp *app);
void lab_mechanics_render(LabApp *app);
void lab_mechanics_clock(LabApp *app);
void lab_mechanics_destroy(LabApp *app);
bool lab_mechanics_event(LabApp *app,const LabEvent *event);
LabResult lab_mechanics_start(LabApp *app);
LabResult lab_mechanics_finish(LabApp *app);
void lab_mechanics_acceptance_tick(LabApp *app);
bool lab_electrical_event(LabApp *app,const LabEvent *event);
void lab_electrical_acceptance_tick(LabApp *app);
LabResult lab_app_open_project(LabApp *app,const char *path);
bool lab_agent_ui_init(LabApp *app);
bool lab_app_owns_project(const LabApp *app);
bool lab_agent_ui_listen(LabApp *app,const char *socket_path);
void lab_agent_ui_destroy(LabApp *app);
void lab_agent_ui_tick(LabApp *app);
void lab_agent_acceptance_tick(LabApp *app);
void lab_assistant_acceptance_tick(LabApp *app);
void lab_cad_render(LabApp *app);
void lab_cad_render_part(LabApp *app,LabId part,bool selected);
bool lab_cad_event(LabApp *app,const LabEvent *event);
void lab_cad_acceptance_tick(LabApp *app);
void lab_shell_acceptance_tick(LabApp *app);
void lab_cad_new_part(LabApp *app);
LabResult lab_cad_apply(LabApp *app,LabCommand command);
void lab_cad_select_feature(LabApp *app,LabId feature);
void lab_cad_edit_sketch(LabApp *app,LabId sketch,bool is_new);
void lab_cad_finish_sketch(LabApp *app,bool commit);
void lab_cad_create_feature(LabApp *app,LabFeatureType type);
void lab_cad_delete_selected(LabApp *app);
void lab_cad_add_constraint(LabApp *app);
bool lab_cad_gizmo_point(LabApp *app,unsigned axis,LabVec3 *origin,LabVec3 *end);
/* The Model chapter, section Shape (src/app/model.c). */
bool lab_model_init(LabApp *app);
void lab_model_destroy(LabApp *app);
bool lab_model_active(const LabApp *app);
/* The height of the strip of questions under the model: the viewport of the Model chapter is the workspace without it. */
float lab_model_strip_height(void);
void lab_model_declare(LabApp *app,LabRect window,LabRect reserved,float left,float right);
void lab_model_after_run(LabApp *app);
void lab_model_overlays(LabApp *app,LabRect window);
void lab_model_overlays_after(LabApp *app);
bool lab_model_event(LabApp *app,const LabEvent *event);
/* Builders of model.c shared with the other sections. */
void lab_model_caption(LabTree *tree,const char *text,LabRole role);
void lab_model_group_title(LabTree *tree,const char *text);
void lab_model_list_row(LabTree *tree,const char *id,unsigned index,LabIcon icon,const char *label,const char *trailing,unsigned depth,unsigned flags,LabRole role);
void lab_model_field_row(LabTree *tree,unsigned field_id,unsigned index,const char *label,const char *value,float width);
void lab_model_quantity_row(LabTree *tree,unsigned field_id,const char *label,double value,const char *unit,float width);
void lab_model_choice_row(LabTree *tree,const char *id,unsigned index,const char *label,const char *value,bool enabled);
void lab_model_header(LabApp *app,const char *title,const char *subtitle,bool deletable);
void lab_model_details_toggle(LabApp *app);
bool lab_model_details_open(const LabApp *app);
void lab_model_show_details(LabApp *app,bool open);   /* UI-4: ⋯ → All settings for the selection */
void lab_model_tool(LabTree *tree,const char *id,unsigned index,const char *label,unsigned flags,bool primary,bool chevron);
void lab_model_menu_item(LabTree *tree,const char *id,unsigned index,const char *label,const char *detail,LabIcon icon);
/* UI-2: the Study chapter (study.c) and the Result chapter (result.c) for structural studies; the other physics keep their hosted editors. */
enum { LAB_STUDY_ROW_MATERIAL=1,LAB_STUDY_ROW_SUPPORT,LAB_STUDY_ROW_LOAD,LAB_STUDY_ROW_LIMIT,LAB_STUDY_ROW_MESH };
bool lab_study_init(LabApp *app);
void lab_study_destroy(LabApp *app);
bool lab_study_active(const LabApp *app);
LabId lab_study_selected(const LabApp *app);
void lab_study_select(LabApp *app,LabId question);
void lab_study_open_row(LabApp *app,unsigned row);
void lab_study_ask(LabApp *app);
void lab_study_declare(LabApp *app,LabRect window,LabRect reserved,float right);
void lab_study_render(LabApp *app);
void lab_study_after_run(LabApp *app);
void lab_study_overlays(LabApp *app);
void lab_study_overlays_after(LabApp *app);
bool lab_study_event(LabApp *app,const LabEvent *event);
enum { LAB_STUDY_NOTE_MATERIAL=1,LAB_STUDY_NOTE_SUPPORT,LAB_STUDY_NOTE_LOAD,LAB_STUDY_NOTE_GHOST_LOAD,LAB_STUDY_NOTE_GHOST_SUPPORT };
bool lab_study_note_rect(const LabApp *app,unsigned id,LabRect *rect);
bool lab_result_init(LabApp *app);
void lab_result_destroy(LabApp *app);
bool lab_result_active(const LabApp *app);
LabId lab_result_selected(const LabApp *app);
void lab_result_select(LabApp *app,LabId question);
void lab_result_show_chart(LabApp *app,bool chart);
LabId lab_result_variant(const LabApp *app);
bool lab_result_compare(const LabApp *app);
void lab_result_set_variant(LabApp *app,LabId variant,bool compare);
void lab_result_declare(LabApp *app,LabRect window,LabRect reserved);
void lab_result_render(LabApp *app);
void lab_result_chart(LabApp *app);
void lab_result_after_run(LabApp *app);
void lab_result_overlays(LabApp *app);
void lab_result_overlays_after(LabApp *app);
bool lab_result_event(LabApp *app,const LabEvent *event);
/* The Model chapter, section Circuit (src/app/circuit.c): the schematic is drawn under the layout tree, the rest is declared with the engine. */
struct LabCircuitUi;struct LabCodeUi;
bool lab_circuit_ui_init(LabApp *app);
void lab_circuit_ui_destroy(LabApp *app);
void lab_circuit_render(LabApp *app);
bool lab_circuit_wants_primary(LabApp *app);
void lab_circuit_centre(LabApp *app,LabRect view);
void lab_circuit_hud(LabApp *app,LabRect view);
void lab_circuit_inspector(LabApp *app);
void lab_circuit_after_run(LabApp *app);
void lab_circuit_overlays(LabApp *app);
void lab_circuit_overlays_after(LabApp *app);
/* The Model chapter, section Code (src/app/code.c). */
bool lab_code_init(LabApp *app);
void lab_code_destroy(LabApp *app);
bool lab_code_wants_primary(LabApp *app);
void lab_code_centre(LabApp *app,LabRect view);
void lab_code_inspector(LabApp *app);
void lab_code_after_run(LabApp *app);
void lab_code_overlays(LabApp *app);
void lab_code_overlays_after(LabApp *app);
void lab_cad_new_sketch(LabApp *app);
LabResult lab_app_verify(LabApp *a,unsigned domain,LabId target);
void lab_numerical_panel(LabApp *a);
void lab_compute_ui(LabApp *a,float x,float y);

void lab_app_load_runs(LabApp *a);

LabRect lab_structural_viewport(const LabApp *a);

void lab_electrical_terminal_position(LabApp *a,const LabElectricalTerminal *terminal,double *x,double *y);
#include "assistant.h"
#endif
