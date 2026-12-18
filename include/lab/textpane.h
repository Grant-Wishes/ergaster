#ifndef LAB_TEXTPANE_H
#define LAB_TEXTPANE_H
/* Phase UI-4 step 3: the text pane, the widget that draws a LabTextDoc (include/lab/textdoc.h) inside a leaf of the layout engine. Soft-wrapped lines with a line-number gutter,
   vertical scrolling, caret and selection with the mouse (click, shift-click, double click for a word, triple click for a line, drag) and the keyboard (arrows, word and line
   moves, Home/End, Page Up/Down, shift to select, Cmd-A/C/X/V, Cmd-Z and Shift-Cmd-Z for the text's own undo), the indentation kept on Enter, Tab and Shift-Tab, the colours of
   the readable grammar (keywords, names, quantities, comments), inline diagnostics (a squiggle under the column and the message on a row of its own), a note at the end of a
   line (the verdict of an `ask` line) and a glow on lines that changed elsewhere. Deterministic: every position comes from the font metrics; the clock is passed in.

   Focus is LabUi.focus == the pane's id (a literal below 0x80000000, like the console's 200 and the code editor's 7300): an unclaimed click elsewhere, Escape or an overlay that
   opens take it away, and while the pane has it the global one-key shortcuts of the window are off. The press is claimed in lab_textpane_draw (the layers of the frame decide
   who gets it); the keyboard and the wheel go through lab_textpane_event. */
#include "lab/layout.h"
#include "lab/textdoc.h"

typedef enum { LAB_TEXTPANE_PLAIN,LAB_TEXTPANE_READABLE } LabTextSyntax;
/* line and column from 0, in bytes of the line; length 0: to the end of the word at the column */
typedef struct { size_t line,column,length;char message[192]; } LabTextDiagnostic;
/* drawn after the last character of the line, or on a row below it when it does not fit there */
typedef struct { size_t line;LabIcon icon;LabRole role;char text[96];bool action; } LabTextNote;   /* action (step 4e): a link ("edit sketch"); a press on it is reported by lab_textpane_take_action and leaves the caret where it was */
/* What an event did: `edited` the text changed, `enter` a line break was typed, `clipboard` a malloc'd text to put on the clipboard (Cmd-C, Cmd-X), the caller frees it. */
typedef struct { bool edited,enter;char *clipboard; } LabTextPaneResult;
typedef struct LabTextPane LabTextPane;

LabTextPane *lab_textpane_create(unsigned focus_id,LabTextSyntax syntax,const char *label);   /* label: the name of the control in the registry ("Model text") */
void lab_textpane_destroy(LabTextPane *pane);
LabTextDoc *lab_textpane_doc(LabTextPane *pane);
unsigned lab_textpane_id(const LabTextPane *pane);
void lab_textpane_set_placeholder(LabTextPane *pane,const char *text);
/* Both are copied; a call with the same content as before changes nothing (the layout is kept). */
void lab_textpane_set_diagnostics(LabTextPane *pane,const LabTextDiagnostic *diagnostics,size_t count);
void lab_textpane_set_notes(LabTextPane *pane,const LabTextNote *notes,size_t count);
/* The note at the end of a line (tests: the verdict of an ask line as the person reads it); false when the line has none. */
bool lab_textpane_note(const LabTextPane *pane,size_t line,LabTextNote *out);
size_t lab_textpane_diagnostic_count(const LabTextPane *pane);
/* A line changed by someone else: its background glows for a few seconds and the gutter keeps a mark a little longer. */
void lab_textpane_mark_changed(LabTextPane *pane,size_t line,double now);
size_t lab_textpane_changed_count(const LabTextPane *pane,double now);   /* lines still marked */
void lab_textpane_clear_changed(LabTextPane *pane);                     /* every mark gone (a text written again from scratch: its lines are other lines) */
/* UI-4 step 4b: the same, with who changed it. `who` is a short word written in the gutter of the first line of each changed run (in place of its number, while the mark
   lasts), `tooltip` the sentence under the pointer over the gutter of any of its lines; both are copied (the pane keeps the last 32 authors). NULL: "Changed elsewhere". */
void lab_textpane_mark_changed_by(LabTextPane *pane,size_t line,double now,const char *who,const char *tooltip);
/* Who changed a line that is still marked (the short word and the tooltip); false when the line is not marked or has no author. */
bool lab_textpane_changed_by(const LabTextPane *pane,size_t line,double now,char *who,size_t who_capacity,char *tooltip,size_t tooltip_capacity);
/* The box of the author word drawn in the gutter of a line at the last draw (tests and acceptance: where to hover for the tooltip); false when none is on show. */
bool lab_textpane_author_rect(const LabTextPane *pane,size_t line,LabRect *rect);

/* UI-4 step 4b: a read-only pane (an agent's proposal shown as a diff): the caret, the selection, the scroll and Cmd-C work, nothing edits the text. */
void lab_textpane_set_readonly(LabTextPane *pane,bool readonly);
/* The lines of a diff: kind[line] 0 unchanged, 1 added (a green background and + in the gutter), 2 removed (red and −); number[line] the number written in the
   gutter (0: none, so that an added line has no number of the live text). Copied; count 0 clears it. */
enum { LAB_DIFF_SAME,LAB_DIFF_ADDED,LAB_DIFF_REMOVED };
void lab_textpane_set_diff(LabTextPane *pane,const unsigned char *kind,const unsigned *number,size_t count);

bool lab_textpane_focused(const LabTextPane *pane,const LabUi *ui);
void lab_textpane_focus(LabTextPane *pane,LabUi *ui);
/* Scroll offset in points from the top of the content; kept across replacements of the text. */
float lab_textpane_scroll(const LabTextPane *pane);
void lab_textpane_set_scroll(LabTextPane *pane,float scroll);
/* Keep the caret in view at the next draw. */
void lab_textpane_reveal(LabTextPane *pane);

/* Draws into `rect` (the box of a custom leaf), registers the control, and takes the press of this frame when it began on the pane. */
void lab_textpane_draw(LabTextPane *pane,LabUi *ui,LabCanvas *canvas,LabRect rect,double now);
/* Keyboard (when focused), wheel (over the pane, not under an overlay), and the modifiers of a press. True when the event was the pane's. */
bool lab_textpane_event(LabTextPane *pane,LabUi *ui,const LabEvent *event,LabTextPaneResult *result);
/* Inserts text at the caret (a paste); false when the pane is not focused or the text is not valid UTF-8. */
bool lab_textpane_paste(LabTextPane *pane,const LabUi *ui,const char *text);

/* UI-4 step 4a. The look: colours of the grammar, the type size, the line height, the gutter. A pane without a style uses the design tokens. */
typedef struct {
    LabColor background,text,keyword,name,quantity,comment,number,number_current,fold,success,accent,warning,error,muted,selection,caret;
    float size,line_height,gutter,pad_top,note_size;bool bold_keywords;
} LabTextPaneStyle;
void lab_textpane_set_style(LabTextPane *pane,const LabTextPaneStyle *style);   /* copied; NULL: the tokens */

/* Folding, a view state of the pane: the text, its undo and the round trip are untouched. The caller says which lines are details of which line (`owner[line]`,
   -1 for none) through `fn`, called once per revision of the document before its rows are laid out (so the rows never lag a keystroke). By default every
   owner is folded: its details are hidden and "▸ N more" ends its line; a click on it (or on the chevron in the gutter) or Cmd-Alt-] / Cmd-Alt-[ on the
   caret's line opens or closes it. A folded block opens by itself when the caret lands in one of its details (an edit, an undo) or a diagnostic is on one.
   The state follows the lines through edits and replacements (lines before and after a change keep theirs). */
typedef void (*LabTextFoldFn)(void *user,const char *text,size_t lines,int *owner);
void lab_textpane_set_folding(LabTextPane *pane,LabTextFoldFn fn,void *user);
void lab_textpane_unfold_all(LabTextPane *pane,bool unfolded);   /* every block open (true) or folded (false), the explicit choices dropped */
bool lab_textpane_all_unfolded(const LabTextPane *pane);
size_t lab_textpane_details(LabTextPane *pane,size_t line);       /* the detail lines of an owner line */
bool lab_textpane_folded(LabTextPane *pane,size_t line);           /* an owner line whose details are hidden */
bool lab_textpane_line_hidden(LabTextPane *pane,size_t line);
size_t lab_textpane_hidden_lines(LabTextPane *pane);
void lab_textpane_set_fold(LabTextPane *pane,size_t line,bool open);
/* The marker "▸ N more" of a folded owner line after the last layout, in window coordinates; false when it is not on show. */
bool lab_textpane_fold_marker(const LabTextPane *pane,size_t line,LabRect *rect);
/* Scrolls a line into view and puts the caret at its start (the scene selecting a block); its block opens when the line is hidden. */
void lab_textpane_show_line(LabTextPane *pane,size_t line,double now);
/* A line highlighted as selected from outside (the object selected in the scene), -1 for none. */
void lab_textpane_set_highlight(LabTextPane *pane,long line);

/* Step 4e: the press of this frame on an action note (its line); false when there was none. The box of the action note of a line at the last layout (tests). */
bool lab_textpane_take_action(LabTextPane *pane,size_t *line);
bool lab_textpane_note_rect(const LabTextPane *pane,size_t line,LabRect *rect);
/* Geometry of the last layout, for tests and acceptance: the rows of the content, the box of the caret, the offset under a point. */
size_t lab_textpane_rows(const LabTextPane *pane);
bool lab_textpane_caret_rect(const LabTextPane *pane,LabRect *rect);
size_t lab_textpane_offset_at(const LabTextPane *pane,float x,float y);
#endif
