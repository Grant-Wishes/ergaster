#ifndef LAB_TEXTDOC_H
#define LAB_TEXTDOC_H
/* Phase UI-4 step 3 (docs/READABLE_MODEL.md): the document model of the text pane. One UTF-8 buffer of any length (no 1 KB limit), an index of its lines, a caret and a
   selection on codepoint boundaries, and the text's own undo: typing is grouped into runs, a move of the caret, a line break or lab_textdoc_break_undo closes a group.
   Pure and deterministic: no drawing, no clock, no platform. The widget that draws it is src/ui/textpane.c. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct LabTextDoc LabTextDoc;
typedef enum { LAB_MOVE_LEFT,LAB_MOVE_RIGHT,LAB_MOVE_WORD_LEFT,LAB_MOVE_WORD_RIGHT,LAB_MOVE_LINE_START,LAB_MOVE_LINE_END,LAB_MOVE_DOC_START,LAB_MOVE_DOC_END } LabTextMove;

LabTextDoc *lab_textdoc_create(void);   /* NULL on allocation failure */
void lab_textdoc_destroy(LabTextDoc *doc);
const char *lab_textdoc_text(const LabTextDoc *doc);   /* NUL-terminated; valid until the next change */
size_t lab_textdoc_length(const LabTextDoc *doc);
uint64_t lab_textdoc_revision(const LabTextDoc *doc);  /* changes with every edit, undo, redo and replacement */

/* Lines are counted from 0; a text with n line breaks has n + 1 lines. */
size_t lab_textdoc_lines(const LabTextDoc *doc);
size_t lab_textdoc_line_start(const LabTextDoc *doc,size_t line);
size_t lab_textdoc_line_end(const LabTextDoc *doc,size_t line);   /* the offset of its line break, or the length for the last line */
size_t lab_textdoc_line_of(const LabTextDoc *doc,size_t offset);

/* The caret and the selection, byte offsets on codepoint boundaries; the selection is [min(anchor, cursor), max(anchor, cursor)). */
size_t lab_textdoc_cursor(const LabTextDoc *doc);
size_t lab_textdoc_anchor(const LabTextDoc *doc);
void lab_textdoc_selection(const LabTextDoc *doc,size_t *lo,size_t *hi);
void lab_textdoc_set_cursor(LabTextDoc *doc,size_t offset,bool extend);
void lab_textdoc_select(LabTextDoc *doc,size_t anchor,size_t cursor);
void lab_textdoc_select_all(LabTextDoc *doc);
void lab_textdoc_move(LabTextDoc *doc,LabTextMove move,bool extend);
/* The word around an offset (letters, digits, '_', '.' and any non-ASCII codepoint), for a double click; an empty range between two spaces. */
void lab_textdoc_word_at(const LabTextDoc *doc,size_t offset,size_t *lo,size_t *hi);

/* Editing replaces the selection. False when the text is not valid UTF-8 or memory runs out: then nothing changed. Inserted text loses its carriage returns and other control
   characters, a tab becomes two spaces (the indentation of the readable text counts spaces). */
bool lab_textdoc_insert(LabTextDoc *doc,const char *text);
bool lab_textdoc_newline(LabTextDoc *doc);                 /* a line break that keeps the indentation of the line it breaks */
bool lab_textdoc_backspace(LabTextDoc *doc,bool word);     /* in the indentation of a line it goes back to the previous stop of two spaces */
bool lab_textdoc_delete(LabTextDoc *doc,bool word);
bool lab_textdoc_indent(LabTextDoc *doc,bool outdent);     /* every line of the selection by two spaces, one undo step */
char *lab_textdoc_copy(const LabTextDoc *doc);             /* the selection, malloc'd ("" when it is empty); NULL on allocation failure */

bool lab_textdoc_undo(LabTextDoc *doc);
bool lab_textdoc_redo(LabTextDoc *doc);
bool lab_textdoc_can_undo(const LabTextDoc *doc);
bool lab_textdoc_can_redo(const LabTextDoc *doc);
void lab_textdoc_break_undo(LabTextDoc *doc);

/* Replaces the whole text from outside (the live model). The caret keeps its line and column, clamped to the new line; the undo history is cleared, because its offsets no
   longer apply. False on allocation failure or invalid UTF-8 (nothing changed). */
bool lab_textdoc_replace(LabTextDoc *doc,const char *text);
#endif
