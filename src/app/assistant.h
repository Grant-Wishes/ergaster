#ifndef LAB_ASSISTANT_H
#define LAB_ASSISTANT_H
/* UI-3. The Assistant chapter: what the person delegates, what was done, what is proposed (docs/UI3_REPORT.md). It speaks in TASKS (24C: docs/TASKS.md) and in the activity of agents that work through the
   Engineering API (24A: docs/AGENT_SESSIONS.md). Nothing here keeps a record of its own: a task is a table of the project, a run and its attempts are the journal of the editor, a session is the host's;
   the screens derive everything from them every frame, so an edit made anywhere (console, agent, undo) is what they show. The honesty rules R7-R10 (tests/test_ui_rules.c): the summary of an outcome,
   the reason of an attempt and the words of "no solution" are the core's, never ours; an UNDETERMINED attempt never looks like a success; NO_SOLUTION and NOT_DETERMINABLE say what the core says,
   including that it is not evidence that none exists; the identity of an external agent is "declared, not verified". */
/* Included at the end of app.h, once LabApp exists. */
#include "lab/task_engine.h"
#include <time.h>
typedef enum { LAB_ASSISTANT_NONE,LAB_ASSISTANT_COMPOSE,LAB_ASSISTANT_TASK,LAB_ASSISTANT_SESSION } LabAssistantView;
/* One task of the column, as every list shows it. `phase` is the state machine's (docs/TASKS.md); `word` is what the column says; none of it is composed from a verdict. */
typedef struct {
    LabId id;char name[96];LabTaskState phase;unsigned engine,reason;
    bool template_present,has_run,stale,undone,claimed,here;       /* here: this window's own run is working on it */
    bool attention;unsigned attempts,evaluations;double seconds;
    char word[48],meta[96];
} LabAssistantRow;
/* What the person was told when the project changed hands: a task that was accepted, rejected or cancelled, or a session that was applied or discarded, seen by the window while it lived. The core's
   journal keeps what happened (the proposal, the verdicts, who); it keeps no clock, so the time is the window's, and an event of an earlier session has none. */
typedef enum { LAB_EVENT_TASK_ACCEPTED,LAB_EVENT_TASK_REJECTED,LAB_EVENT_TASK_CANCELLED,LAB_EVENT_SESSION_APPLIED,LAB_EVENT_SESSION_REJECTED } LabAssistantEventKind;
typedef struct { LabAssistantEventKind kind;time_t when;LabId task;size_t session;char name[96],engine[120],what[200];uint64_t revision; } LabAssistantEvent;

bool lab_assistant_init(LabApp *app);
void lab_assistant_destroy(LabApp *app);
/* A project was opened: the selection, the sentence and the memory of what was seen are dropped. */
void lab_assistant_reset(LabApp *app);
bool lab_assistant_active(const LabApp *app);
/* Every frame, authoritative thread: sees the runs and sessions change state, remembers what was applied or rejected, follows the newest session. */
void lab_assistant_tick(LabApp *app);
LabAssistantView lab_assistant_view(const LabApp *app);
LabId lab_assistant_task(const LabApp *app);
size_t lab_assistant_session(const LabApp *app);
void lab_assistant_select_task(LabApp *app,LabId task);
void lab_assistant_select_session(LabApp *app,size_t index);
size_t lab_assistant_rows(LabApp *app,LabAssistantRow *out,size_t capacity);
size_t lab_assistant_events(const LabApp *app,LabAssistantEvent *out,size_t capacity);

/* ---- the sentence ---- */
void lab_assistant_new_task(LabApp *app);
/* The task the sentence says, with the core's own check: LAB_OK, or the reason the core would refuse it (or what is still missing). `task` may be NULL. */
LabResult lab_assistant_compose_check(LabApp *app,LabTask *task);
/* Fills the sentence from a task (a copy to run again, or a draft to edit when `edit`). */
void lab_assistant_compose_from(LabApp *app,const LabTask *task,bool edit);
/* The primary button of the sentence: creates the task (one undo step) and, on this Mac, starts it. */
LabResult lab_assistant_delegate(LabApp *app);

/* ---- the decisions ---- */
LabResult lab_assistant_run(LabApp *app,LabId task);
LabResult lab_assistant_cancel(LabApp *app,LabId task);
LabResult lab_assistant_accept(LabApp *app,LabId task);
LabResult lab_assistant_reject(LabApp *app,LabId task);
/* "Compare": the Result chapter, in Compare, on the variant the run proposed. */
void lab_assistant_compare(LabApp *app,LabId task);
/* The Result chapter says, for a variant that a run proposed, who judged it and what the core said of it (false: the variant is not a proposal). */
bool lab_assistant_proposal_note(LabApp *app,LabId variant,char *out,size_t capacity);

/* ---- the chapter, declared with the layout engine (assistant.c) ---- */
void lab_assistant_declare(LabApp *app,LabRect window,LabRect reserved);
/* UI-4: the same content in one column of `width` (the assistant tab of the two-pane screen): what is open first, the tasks and the agents under it. */
void lab_assistant_declare_pane(LabApp *app,float width);
/* ui6: the assistant tab shows its list (false) or one task, session or new task (true); tests and acceptance. */
bool lab_assistant_pane_detail(const LabApp *app);
void lab_assistant_pane_open(LabApp *app,bool open);
void lab_assistant_after_run(LabApp *app);
void lab_assistant_overlays(LabApp *app);
void lab_assistant_overlays_after(LabApp *app);
bool lab_assistant_event(LabApp *app,const LabEvent *event);
/* The Assistant settings (advanced), a sheet that opens from the settings of the toolbar over any chapter. */
void lab_assistant_settings_open(LabApp *app);
bool lab_assistant_settings_is_open(const LabApp *app);
void lab_assistant_settings_overlay(LabApp *app,LabRect window);
void lab_assistant_settings_overlay_after(LabApp *app);
/* Tests only: the evaluator the next local run uses (NULL: the real one), as the tests of 24C substitute an analytic one. */
void lab_assistant_use_evaluator(LabApp *app,const LabTaskEvaluator *evaluator);
#endif
