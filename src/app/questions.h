#ifndef LAB_QUESTIONS_H
#define LAB_QUESTIONS_H
/* UI-2. A QUESTION is what the person asks of the model: one structural study with its assumptions (material, support, load), the limit it must respect (a requirement of phase 24B) and the evidence
   that backs the answer (a verification study). The chapters Study and Result and the home of the project all speak in questions; the record types stay in the console and the API. Nothing here keeps
   state: a question is derived from the project and the results archive every time it is needed, so an edit made anywhere (console, agent, undo) is always what the screens show. */
#include "results.h"

typedef enum { LAB_Q_STATIC,LAB_Q_MODAL,LAB_Q_BUCKLING,LAB_Q_NONLINEAR,LAB_Q_KINDS } LabQuestionKind;
/* The next thing to do, in the order of the path bar: Material, Support, Load, Run. DONE: a result of the definition on screen exists. */
typedef enum { LAB_STEP_MATERIAL,LAB_STEP_SUPPORT,LAB_STEP_LOAD,LAB_STEP_RUN,LAB_STEP_DONE } LabStep;
typedef struct {
    LabId study,region,part,material,requirement,evidence;
    char name[LAB_NAME_CAP],part_name[LAB_NAME_CAP];
    LabQuestionKind kind;
    unsigned supports,loads,requirements;bool needs_load,idealized;
    LabStep step;
    bool judged;LabVerdict verdict;LabConfidence confidence;   /* the worst verdict of the requirements that name this study, from the core; judged: there is one */
    bool has_result,stale,attention;unsigned active;          /* a result of the live definition; a result exists only for another one; needs a look; unfinished jobs */
} LabQuestion;

const char *lab_question_title(LabQuestionKind kind);      /* "How far does it deflect under load?" */
const char *lab_question_kind_name(LabQuestionKind kind);  /* "Static", "Modal", "Buckling", "Nonlinear path" */
LabQuestionKind lab_question_kind_of(const LabStructuralStudy *study);
/* The questions of the project in the order the screens show them: those that need attention first (failing, undetermined, stale), then the unsolved, then the answered; stable inside a group. */
size_t lab_questions(LabApp *app,LabQuestion *out,size_t capacity);
bool lab_question(LabApp *app,LabId study,LabQuestion *out);
/* A requirement that names the study, and its index in the list of verdicts (-1 when the verdicts do not cover it). */
const LabRequirement *lab_question_requirement(const LabProject *project,LabId study,unsigned *case_index);

/* ---- making and changing a question: every function is one undo step ---- */
/* The part a new question would be asked of: the selected part, else the first part with a solid. 0 when the model has none. */
LabId lab_question_default_part(LabApp *app);
LabResult lab_question_create(LabApp *app,LabQuestionKind kind,LabId part,LabId *study);
/* A nonlinear path from a buckling question that has been solved: the same part, support and load as a shell, aimed at 1.5 times the factor the linear question found. `buckling` 0 or not a buckling question: refused. */
LabResult lab_question_follow_buckling(LabApp *app,LabId buckling,LabId *study);
LabResult lab_question_set_material(LabApp *app,LabId study,LabId structural_material);
/* Presets of materials the model does not hold yet: 0 steel, 1 aluminium. Creates the base and the structural material and selects it. */
LabResult lab_question_add_material(LabApp *app,LabId study,unsigned preset);
LabResult lab_question_set_support(LabApp *app,LabId study,bool at_end);              /* fixed face at the start (minimum) or at the end (maximum) along the long axis */
LabResult lab_question_default_load(LabApp *app,LabId study);                        /* the load a person most likely means: at the free end, across (static) or along (buckling) the long axis */
LabResult lab_question_set_force(LabApp *app,LabId study,double newtons);            /* scales the load records so that their resultant has this magnitude */
LabResult lab_question_set_direction(LabApp *app,LabId study,unsigned axis,bool negative);   /* one load record only */
LabResult lab_question_set_limit(LabApp *app,LabId study,double value_si);           /* creates or edits the requirement of the question */
LabResult lab_question_set_mesh(LabApp *app,LabId study,double size_m);
/* The numbers of Details: solver and ladder. Each is validated here and then by the core; a refusal is returned and shown, never swallowed. */
typedef enum { LAB_NUM_TOLERANCE,LAB_NUM_ITERATIONS,LAB_NUM_MODES,LAB_NUM_LEVELS,LAB_NUM_FIRST_SIZE,LAB_NUM_RATIO } LabQuestionNumber;
LabResult lab_question_set_number(LabApp *app,LabId study,LabQuestionNumber which,double value);
/* The convergence study that carries the evidence of the question: the one its requirement links, else any that refines its mesh. NULL when there is none. */
const LabVerificationDefinition *lab_question_ladder(const LabProject *project,LabId study);
/* What the records say, for the rows of the inspector and the glyphs on the model. */
double lab_question_force(const LabProject *project,LabId study,double vector[3]);   /* resultant of the force loads (N): magnitude, and the vector */
typedef struct { bool valid;LabVec3 point;LabVec3 normal;unsigned axis;double size[3];LabVec3 minimum,maximum;LabMatrix matrix; } LabAnchor;
/* The face a support or a load sits on, in the part's own frame (for drawing: apply `matrix`). */
bool lab_question_support_anchor(LabApp *app,LabId study,LabAnchor *out);
bool lab_question_load_anchor(LabApp *app,LabId study,LabAnchor *out);
/* Where a load would probably go if there is none: the free end opposite the support. */
bool lab_question_ghost_anchor(LabApp *app,LabId study,LabAnchor *out);
unsigned lab_question_long_axis(const LabMeasurements *m);
const char *lab_question_material_name(const LabProject *project,LabId structural_material,char *out,size_t capacity);
#endif
