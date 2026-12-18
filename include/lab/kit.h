#ifndef LAB_KIT_H
#define LAB_KIT_H
/* UI-1 component kit: every widget is a small subtree of the layout engine, so it is laid out, hit-tested, themed and audited like everything else. Colours, sizes and radii come from the design tokens
   (include/lab/design.h): one accent, one primary action per surface (the audit enforces it), status and trust always with a word, never colour alone. Builders return the id of the node they create
   (the first, interactive one), so a surface can ask lab_clicked_id(tree,id) or lab_clicked_idx(tree,"name",&i). */
#include "lab/layout.h"
/* Button flag: the 28-point compact height of toolbars. */
#define LAB_KIT_COMPACT (1u<<16)
typedef enum { LAB_BUTTON_PRIMARY,LAB_BUTTON_SECONDARY,LAB_BUTTON_TERTIARY,LAB_BUTTON_DANGER } LabButtonKind;
/* Work state of a study or a source: a word and a shape, never red/green alone. */
typedef enum { LAB_STATE_NOT_SET,LAB_STATE_READY,LAB_STATE_RUNNING,LAB_STATE_DONE,LAB_STATE_WARNING,LAB_STATE_FAILED } LabState;
/* How far to rely on a number. The component exists in this phase; the data that drives it arrives with the verdicts of phase 24B. */
typedef enum { LAB_TRUST_VERIFIED,LAB_TRUST_RELIABLE,LAB_TRUST_INDICATIVE,LAB_TRUST_DOUBTFUL } LabTrust;
typedef enum { LAB_PILL_NEUTRAL,LAB_PILL_SUCCESS,LAB_PILL_WARNING,LAB_PILL_ERROR,LAB_PILL_INFO } LabPillKind;
typedef enum { LAB_BANNER_INFO,LAB_BANNER_SUCCESS,LAB_BANNER_WARNING,LAB_BANNER_ERROR } LabBannerKind;
LabTextStyle lab_kit_text_style(float size,bool bold,LabRole role);
/* Medium is the weight of short labels (buttons, chips, values): at these sizes the regular stems are too thin to read at a glance. */
LabTextStyle lab_kit_label_style(float size,LabWeight weight,LabRole role);
LabTextStyle lab_kit_body(LabRole role);      /* 14 */
LabTextStyle lab_kit_body_medium(LabRole role);
LabTextStyle lab_kit_caption(LabRole role);   /* 13, the floor */
LabTextStyle lab_kit_caption_medium(LabRole role);
LabTextStyle lab_kit_headline(void);          /* 16 semibold */
LabTextStyle lab_kit_title(void);             /* 20 semibold */
LabTextStyle lab_kit_display(void);           /* 30 semibold: one key number or verdict word per screen */
unsigned lab_kit_label(LabTree *tree,const char *id,unsigned idx,const char *text,LabTextStyle style,LabSize w);
unsigned lab_kit_spacer(LabTree *tree,float weight);
unsigned lab_kit_hairline(LabTree *tree,bool vertical);
unsigned lab_kit_button(LabTree *tree,const char *id,unsigned idx,const char *label,LabIcon icon,LabButtonKind kind,unsigned flags,LabSize w);
unsigned lab_kit_icon_button(LabTree *tree,const char *id,unsigned idx,LabIcon icon,const char *help,unsigned flags);
/* A segmented control: one track, a selected segment lifted onto it. A click gives lab_clicked_idx(tree,id,&i). */
unsigned lab_kit_segmented(LabTree *tree,const char *id,const char *const *labels,unsigned count,unsigned selected,float min_segment,bool fill);
/* Assumption chip ("Steel ▾", "Load: not set"): dashed when the thing is missing. */
unsigned lab_kit_chip(LabTree *tree,const char *id,unsigned idx,const char *label,unsigned flags,bool chevron);
unsigned lab_kit_pill(LabTree *tree,const char *id,unsigned idx,const char *label,LabPillKind kind);
/* A card: lab_kit_card_begin ... children ... lab_kit_card_end. Interactive when `interactive`. */
unsigned lab_kit_card_begin(LabTree *tree,const char *id,unsigned idx,LabSize w,bool interactive,unsigned flags);
void lab_kit_card_end(LabTree *tree);
/* Inspector rows: caption + control, aligned in two columns by construction. */
unsigned lab_kit_section_title(LabTree *tree,const char *text);
unsigned lab_kit_row_quantity(LabTree *tree,const char *id,unsigned idx,const char *label,double *value,const char *unit);
unsigned lab_kit_row_text(LabTree *tree,const char *id,unsigned idx,const char *label,const char *value);
unsigned lab_kit_row_value(LabTree *tree,const char *id,unsigned idx,const char *label,const char *value,LabRole role);
unsigned lab_kit_quantity(LabTree *tree,const char *id,unsigned idx,double *value,const char *unit,LabSize w);
unsigned lab_kit_text_field(LabTree *tree,const char *id,unsigned idx,const char *value,LabSize w);
/* A big number with a caption ("139.1 g", "Mass"). */
unsigned lab_kit_metric(LabTree *tree,const char *id,unsigned idx,const char *value,const char *caption);
unsigned lab_kit_banner(LabTree *tree,const char *id,LabBannerKind kind,const char *title,const char *text);
unsigned lab_kit_status(LabTree *tree,const char *id,unsigned idx,LabState state,const char *label);
unsigned lab_kit_trust(LabTree *tree,const char *id,unsigned idx,LabTrust trust,const char *label);
const char *lab_kit_state_word(LabState state);
/* Only the glyph of a state (no word): for chips and cards whose word is somewhere else. DONE is green: not for something that is not a verdict met. */
unsigned lab_kit_state_glyph(LabTree *tree,const char *id,unsigned idx,LabState state);
/* UI-2. The look of a verdict of the core, a shape AND a colour that no other state shares: MEETS a green disc with a check (the only green element a verdict may produce), FAILS a red square with a
   cross, UNDETERMINED an amber hollow diamond with a question mark, NOT_EVALUATED a dashed ring, NONE nothing. The word beside it is passed by the caller (it comes from the core). */
typedef enum { LAB_LOOK_MEETS,LAB_LOOK_FAILS,LAB_LOOK_UNDETERMINED,LAB_LOOK_NOT_EVALUATED,LAB_LOOK_NONE } LabVerdictLook;
unsigned lab_kit_verdict(LabTree *tree,const char *id,unsigned idx,LabVerdictLook look,const char *label);
/* How far to rely on a number as bars, in the accent colour and never green or red (a confidence is not a verdict): 0..3 bars filled (NOT_ASSESSED, INDICATIVE, CONVERGED, VERIFIED), then the word. */
unsigned lab_kit_confidence(LabTree *tree,const char *id,unsigned idx,unsigned bars,const char *label);
/* A progress bar with the accent fill; `fraction` is clamped to 0..1. */
unsigned lab_kit_progress(LabTree *tree,const char *id,unsigned idx,double fraction,LabSize w);
/* Every component in its states, for the reference sheet and the tests. */
void lab_kit_gallery(LabTree *tree);
const char *lab_kit_trust_word(LabTrust trust);
/* A popover anchored to a rectangle; content is declared until lab_kit_popover_end. `overlay` is the id string passed to lab_ui_overlay_open (lab_id). Returns false (and declares nothing) when it is not open. */
bool lab_kit_popover_begin(LabTree *tree,LabUi *ui,const char *overlay,LabRect anchor,LabPlace place,float width);
void lab_kit_popover_end(LabTree *tree);
#endif
