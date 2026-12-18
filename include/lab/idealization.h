#ifndef LAB_IDEALIZATION_H
#define LAB_IDEALIZATION_H
#include "lab/core.h"
#include "lab/evaluate.h"
/* Phase 24D-D. Which idealization a study uses (solid, beam, shell), WHY, and whether the choice is inside the range where it is valid.

   The interface chooses an idealization when it builds a question: a member much longer than it is thick is a beam (a solid mesh fine enough for a 2 mm strip of a metre does not converge), and a
   linear buckling question of a prismatic member is a beam (Euler) problem. Until now that rule lived in the window and left no trace in the model: a verdict said "beam" nowhere, and nobody
   could tell a deliberate choice from an accident. The rule is the core's now (`lab_idealization_advice`), the study records which rule chose its idealization (`LabStructuralStudy.idealization_rule`),
   and the verdict carries it in its scope (`LabScope.idealization`, requirement.h) and the study in its assumptions (`structural.study.assumptions`).

   A choice is OVERRIDABLE for each study through the API (`structural.study.set`): a change of `idealization` that does not state its rule is recorded as USER. `lab_idealization_report` says whether the
   choice is inside the range where the idealization is valid and, if it is not, why, in words: a warning, never a refusal (the person may know better), repeated by every verdict of the study. */
#define LAB_IDEAL_SLENDER_RATIO 8.0     /* length / largest cross-section dimension above which a member is a beam */
#define LAB_IDEAL_THIN_RATIO 0.1        /* wall thickness / smallest cross-section dimension up to which a section is a thin-walled shell */
typedef enum {LAB_IDEAL_SOLID,LAB_IDEAL_BEAM,LAB_IDEAL_SHELL,LAB_IDEAL_KINDS} LabIdealizationKind;      /* the values of LabStructuralStudy.idealization */
typedef enum {
 LAB_IDEAL_RULE_NONE,        /* no rule recorded: built by a script, a legacy project, or by whoever wrote the study */
 LAB_IDEAL_RULE_USER,        /* chosen explicitly (an edit of the idealization through the API or the window) */
 LAB_IDEAL_RULE_SLENDER,     /* the member is more than 8 times longer than its cross-section: a beam */
 LAB_IDEAL_RULE_COMPACT,     /* the member is not slender: a solid */
 LAB_IDEAL_RULE_BUCKLING,    /* a linear buckling question of a prismatic member: a beam */
 LAB_IDEAL_RULES
} LabIdealizationRule;
const char *lab_idealization_kind_name(unsigned kind);      /* "solid", "beam", "shell" */
const char *lab_idealization_rule_name(unsigned rule);      /* "none", "user", "slender", "compact", "buckling" */

/* What the rule says about a Part for a kind of question (a structural study type: 0 static, 1 modal, 2 nonlinear, 3 buckling). `cad` is updated with `p`. */
typedef struct {
 bool measured;double length,cross,ratio;     /* the longest dimension of the bounding box, the largest of the other two, their ratio */
 LabIdealizationKind suggested;LabIdealizationRule rule;
 char text[420];                              /* the suggestion and its reason, one sentence */
} LabIdealizationAdvice;
LabResult lab_idealization_advice(const LabProject *p,LabCadCache *cad,LabId part,unsigned study_type,LabIdealizationAdvice *out);

/* What a study uses and whether that is valid. From the records of the study for a beam or a shell (the length and the section it states); a solid is measured on the geometry when `cad` is given,
   otherwise it is reported without a ratio. */
typedef struct {
 bool present;                                /* false for a study that does not exist */
 LabIdealizationKind kind;LabIdealizationRule rule;
 bool measured;double length,cross,ratio;
 bool in_range;                               /* inside the range where the idealization is valid */
 bool advisory;                               /* valid, but the rule would have chosen another one (a solid for a slender member) */
 char text[420];                              /* "Beam idealization, chosen by rule: the member is 12 times longer than its cross-section (length 600 mm, section 50 mm; the rule says above 8)." */
 char warning[640];                           /* empty when in range */
} LabIdealizationReport;
/* Use a CAD cache already evaluated for p. Zero means no detected contradiction,
   not a proof of orientation, stiffness or shape equivalence. */
unsigned lab_beam_section_warning(const LabProject *p,const LabCadCache *cad,LabId study);
void lab_idealization_note_section(LabIdealizationReport *out,unsigned warning);
LabResult lab_idealization_report(const LabProject *p,LabCadCache *cad,LabId study,LabIdealizationReport *out);
#endif
