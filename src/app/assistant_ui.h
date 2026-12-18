#ifndef LAB_ASSISTANT_UI_H
#define LAB_ASSISTANT_UI_H
/* UI-3. What the files of the Assistant chapter share (assistant.c the chapter, assistant_tasks.c the model of the column and the decisions, assistant_compose.c the sentence, assistant_agents.c the
   activity of the agents, assistant_settings.c the advanced settings). Private to src/app. */
#include "app.h"
#include "results.h"
#include "questions.h"
#include "agent_ui.h"
#include "lab/variant.h"
#include <string.h>
#include <time.h>

enum { AS_ROWS=80,AS_EVENTS=64,AS_LINES=12,AS_REQUESTS=LAB_TASK_REQUIREMENTS,AS_PARAMETERS=48 };
/* what the person asks to optimize: MINIMIZE the mass, MINIMIZE or MAXIMIZE the value of the variable, or only REACH the requirements with the least change */
enum { AS_SENSE_LIGHT,AS_SENSE_SMALL,AS_SENSE_LARGE,AS_SENSE_REACH,AS_SENSES };
enum { AS_FIELD_LO=9501,AS_FIELD_HI,AS_FIELD_STEP,AS_FIELD_EVALUATIONS,AS_FIELD_SECONDS,AS_FIELD_WORKERS,AS_FIELD_NAME,AS_FIELD_MODEL,AS_FIELD_ENDPOINT,AS_FIELD_GOAL,AS_FIELD_BUDGET };

/* The sentence "Make [..] [..] so that [..] stay met": the mapping onto the 24C record is in assistant_compose.c. `safer` is 0 until the person says it: it is never inferred. */
typedef struct {
    LabId editing;                         /* a task in DRAFT that the sentence edits (0: a new one) */
    LabId param[LAB_TASK_VARIABLE_PARAMETERS];unsigned param_count;
    unsigned sense,safer;                  /* safer: 0 not stated, 1 up (a larger value is safer), 2 down */
    double lo,hi,step,evaluations,seconds,workers;bool range_set;
    LabId req[AS_REQUESTS];unsigned req_count;
    unsigned engine;char name[96];bool name_set,details;
    uint64_t defaults_key;                 /* the parameters the suggested range was computed for */
    unsigned menu;                         /* the popover that is open: 0 none */
} AsCompose;
/* The changes of a session's draft in words (the draft is released when it is applied: what was applied is kept here, from the last time the window saw it). */
typedef struct { uint64_t revision;bool valid;unsigned count,total;char line[AS_LINES][176]; } AsChanges;

struct LabAssistantUi {
    LabAssistantView view;LabId task;size_t session;
    AsCompose compose;
    char message[240];
    unsigned expanded;bool tried_all,scope_open,summary_open,sentence_open,calls_open,evidence_open;
    LabAssistantEvent events[AS_EVENTS];size_t event_count;
    LabId seen_task[LAB_TASK_RUNS];LabTaskState seen_phase[LAB_TASK_RUNS];size_t seen_count;bool seen_ready;   /* the runs as the last frame saw them */
    AgentState seen_session[LAB_AGENT_SESSIONS];size_t seen_sessions;
    AsChanges changes[LAB_AGENT_SESSIONS];
    const LabTaskEvaluator *evaluator;
    LabId applied_task;uint64_t applied_revision;
    LabId running_task;LabTaskProgress progress;
    bool settings_open;unsigned settings_mode;
    bool pane_open,pane_details,pane_history;   /* ui6, the assistant tab of the two-pane screen: the list (false) or one task, session or new task; its Details; the history folded */
    LabAssistantRow rows[AS_ROWS];size_t row_count;
    struct { LabId task;uint64_t revision;unsigned state;bool stale,undone; } memo[LAB_TASK_RUNS];size_t memo_count;   /* what the core said of a run for the model as it was at that revision */
};
#define AS(a) ((a)->assistant)

/* ---- assistant_tasks.c ---- */
const char *as_engine_label(unsigned engine);
void as_glyph(LabTree *tree,const char *id,unsigned idx,const LabAssistantRow *row);
LabVerdictLook as_attempt_look(const LabTaskAttempt *attempt);
LabFormatKind as_variable_kind(const LabProject *project,const LabTaskVariable *variable);
void as_variable_names(const LabProject *project,const LabTaskVariable *variable,char *out,size_t capacity);
void as_value_text(char *out,size_t capacity,const LabProject *project,const LabTaskVariable *variable,double si);
const LabAssistantRow *as_row_of(LabApp *app,LabId task);
void as_say(LabApp *app,LabResult result);
void as_remember(LabApp *app,LabAssistantEventKind kind,LabId task,size_t session,const char *name,const char *engine,const char *what);
/* A one-line account of what a run changes, built from its recorded attempts: "tw, tf 1.4 mm → 1.44 mm" (the values are the journal's, the format the core's). */
void as_change_line(LabApp *app,const LabTaskRun *run,char *out,size_t capacity);
const LabTask *as_task_of(LabApp *app,LabId id,const LabTaskRun **run);
/* ---- assistant_compose.c ---- */
void as_compose_reset(LabApp *app);
const char *as_sense_text(const LabTask *task);
void as_compose_declare(LabApp *app,float width,bool compact);   /* compact (ui6, the assistant tab): no captions; range, budget and name behind Details */
void as_compose_after_run(LabApp *app);
void as_compose_overlays(LabApp *app);
void as_compose_overlays_after(LabApp *app);
bool as_compose_ready(LabApp *app,LabTask *task,char *why,size_t capacity);
/* ---- assistant_agents.c ---- */
void as_agents_tick(LabApp *app);
void as_agents_column(LabApp *app);
void as_agents_detail(LabApp *app);
void as_agents_after_run(LabApp *app);
void as_open_runs(LabApp *app,AgentSession *session);
const char *as_session_word(const AgentSession *session);
void as_connect_card(LabApp *app,LabTree *tree,bool compact);
void as_session_glyph(LabTree *tree,const char *id,unsigned idx,const AgentSession *session);
const AsChanges *as_session_changes(LabApp *app,size_t index);   /* what its draft changes (or changed), in words; refreshed */
const char *as_provider_label(const char *provider);
/* UI-4 step 4b: the identity a session declared (its model, the client it named for a task, or its provider), and whether its draft can be applied now (the rule of Apply). */
void as_session_who(const AgentSession *session,char *out,size_t capacity);
bool as_session_applicable(LabApp *app,size_t index,bool *open_draft,bool *current);
/* ---- assistant.c ---- */
void as_sentence_readonly(LabApp *app,const LabTask *task);
#endif
