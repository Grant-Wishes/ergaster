#ifndef LAB_REQUIREMENT_H
#define LAB_REQUIREMENT_H
#include "lab/core.h"
#include "lab/format.h"
#include "lab/idealization.h"
#include "lab/verification.h"
#include "lab/structural.h"
#include "lab/thermal_fem.h"
/* Phase 24B. Requirements and the answer to "does it hold, with what margin, how far can I trust that". The record is requirement_types.h; this header is the project accessors, the
   validation, and the evaluation: a pure function from the project definition and the results somebody supplies to a verdict, a margin, a confidence and a scope. Nothing here solves
   anything, keeps a result or reads the clock. docs/REQUIREMENTS.md is the specification and the reasoning; the rules below are the short form.

   VERDICT (conservative, the logic of tools/autodesign/certification.py ported to C so that the core and AutoDesign agree on the global gates of the Box, tests/test_requirement_autodesign.py):
     MEETS         only when the CONSERVATIVE end of the evidence band satisfies the limit;
     FAILS         only when even the OPTIMISTIC end violates it;
     UNDETERMINED  everything else: no evidence of the numerical error (one level), evidence that is unusable, a quantity whose identity is not established, a band that crosses the limit;
     NOT_EVALUATED nothing to judge: no result, a stale result, a missing source.
   A verdict never rests on a single solve: the numerical error of one discretization is unknown, so one level is UNDETERMINED whatever the value (`within` still tells which side of the
   limit the value alone is on, labelled as not a verdict).
   MARGIN  limit / value for "<=", value / limit for ">=" (above 1 the requirement holds with that reserve), with the band; for a temperature in kelvin, which has no natural zero, the
   difference limit - value. CONFIDENCE and SCOPE are separate from the verdict; see below. */
size_t lab_requirement_count(const LabProject *p);
const LabRequirement *lab_requirement_at(const LabProject *p,size_t index);
const LabRequirement *lab_requirement(const LabProject *p,LabId id);
const char *lab_requirement_quantity_name(unsigned quantity);       /* "stress", "displacement", "buckling_factor", "frequency", "temperature_max", "mass" */
LabFormatKind lab_requirement_format_kind(unsigned quantity);
/* "184 MPa", "1.6 mm", "3", "400 Hz", "350 K" / "75 C", "0.2 kg" -> SI value and the canonical unit symbol. A unit of another quantity is refused (INVALID, naming the units that fit). */
LabResult lab_requirement_parse_limit(unsigned quantity,const char *text,double *si,char unit[16]);
/* The limit in SI: the stated one, or the yield stress of the material divided by the safety factor. LAB_REFERENCE_MISSING when the material or its yield record is gone. */
LabResult lab_requirement_limit(const LabProject *p,const LabRequirement *r,double *limit);
/* Is the verification study `evidence` the measurement of this quantity of this study, in the region the requirement asks for? LAB_OK or LAB_INVALID with the reason. Checked when the requirement is
   set AND whenever it is evaluated, because the verification study can be edited afterwards. */
LabResult lab_requirement_check_evidence(const LabProject *p,const LabRequirement *r,unsigned index);

typedef enum {LAB_VERDICT_NOT_EVALUATED,LAB_VERDICT_MEETS,LAB_VERDICT_FAILS,LAB_VERDICT_UNDETERMINED} LabVerdict;
/* NOT_ASSESSED: nothing usable to assess. INDICATIVE: one solve (or evidence that does not bound the error): a value, no convergence study. CONVERGED: at least three converged levels of
   a refinement that does not diverge, an error band of at most 25 % of the value, and a bound after the geometric tail rule: evidence good enough for a verdict (this is NOT the
   NumericalConfidence GOOD, which also asks the criterion and no model warning). VERIFIED: CONVERGED plus the validity checks that apply (stress status CONVERGED, identity of the mode
   established, balance measured and passing, no model warning, a complete load path) - lab_evidence_verified() is the one source of that test. */
typedef enum {LAB_CONFIDENCE_NOT_ASSESSED,LAB_CONFIDENCE_INDICATIVE,LAB_CONFIDENCE_CONVERGED,LAB_CONFIDENCE_VERIFIED} LabConfidence;
typedef enum {
 LAB_WHY_NONE,
 LAB_WHY_NO_RESULT,             /* nothing solved for this case */
 LAB_WHY_STALE,                 /* the result was produced by another definition than the one judged */
 LAB_WHY_SOURCE_MISSING,        /* the study, the evidence study, the material or its yield no longer exists */
 LAB_WHY_SOURCE_UNAVAILABLE,    /* the core has nothing that produces this quantity (a linearized stress needs the local zone pipeline) */
 LAB_WHY_EVIDENCE_INCOMPATIBLE, /* the linked verification study does not measure this quantity here any more */
 LAB_WHY_NO_EVIDENCE,           /* one solve: the numerical error is unknown */
 LAB_WHY_EVIDENCE_UNUSABLE,     /* fewer than three levels, a level that did not converge, a diverging series, a band above 25 % of the value, increments that do not decay */
 LAB_WHY_STATUS_NOT_ACCEPTED,   /* the stress is a singularity or unverified, or the critical mode is not identified */
 LAB_WHY_BAND_STRADDLES,        /* the conservative end violates the limit and the optimistic end meets it */
 LAB_WHY_SOLVE_NOT_CONVERGED,   /* the solve does not meet its own residual criterion */
 LAB_WHY_SIGN_CHANGE,           /* the quantity changes sign between levels, or a buckling factor is not positive */
 LAB_WHY_COUNT
} LabVerdictWhy;
const char *lab_verdict_name(LabVerdict verdict);
const char *lab_confidence_name(LabConfidence confidence);
const char *lab_why_name(LabVerdictWhy why);

/* SCOPE: what the verdict covers and what it does not, as stable codes with generated text. A title never claims more than `verified` says. */
#define LAB_SCOPE_ITEMS 12
typedef enum {
 /* verified */
 LAB_SCOPE_LINEAR_STABILITY,LAB_SCOPE_PERFECT_GEOMETRY,LAB_SCOPE_ELASTIC_MATERIAL,LAB_SCOPE_LINEAR_STATIC,LAB_SCOPE_NOMINAL_NORMAL_STRESS,LAB_SCOPE_RAW_VON_MISES,LAB_SCOPE_MEAN_DISPLACEMENT_IN_REGION,
 LAB_SCOPE_FREE_VIBRATION,LAB_SCOPE_THERMAL_FIELD,LAB_SCOPE_MASS_OF_DEFINITION,LAB_SCOPE_DISCRETIZATION_BOUNDED,LAB_SCOPE_LISTED_LOAD_CASES,
 /* not verified */
 LAB_SCOPE_IDEALIZATION,   /* the idealization of the study (solid, beam, shell) and the rule that chose it: LabScope.idealization.text (Phase 24D) */
 LAB_SCOPE_NOT_YIELD,LAB_SCOPE_NOT_IMPERFECTIONS,LAB_SCOPE_NOT_COLLAPSE,LAB_SCOPE_NOT_FATIGUE,LAB_SCOPE_NOT_LOCAL_CONCENTRATIONS,LAB_SCOPE_NOT_LOAD_INTRODUCTION,LAB_SCOPE_NOT_OTHER_LOAD_CASES,
 LAB_SCOPE_NOT_SHEAR_COMBINATION,LAB_SCOPE_NOT_CODE_COMPLIANCE,LAB_SCOPE_NOT_PRELOAD,LAB_SCOPE_NOT_MODEL_FORM,LAB_SCOPE_NOT_DYNAMIC_LOADS,LAB_SCOPE_NOT_MATERIAL_VARIATION,LAB_SCOPE_NOT_DISCRETIZATION_ERROR,
 /* Phase 25A, the collapse requirement. Appended: the codes are persisted as bit positions (the scope sets of the task results), so none may move. */
 LAB_SCOPE_ELASTOPLASTIC_J2,LAB_SCOPE_LARGE_ROTATIONS,LAB_SCOPE_COLLAPSE_LOWER_BOUND,   /* verified (the scope sets of the task results are 32-bit: LAB_SCOPE_COUNT must stay <= 32) */
 LAB_SCOPE_NOT_FRACTURE,LAB_SCOPE_NOT_LOCAL_INSTABILITY,                                  /* not verified */
 LAB_SCOPE_COUNT
} LabScopeCode;
typedef struct {unsigned verified_count,not_verified_count;LabScopeCode verified[LAB_SCOPE_ITEMS],not_verified[LAB_SCOPE_ITEMS];
 LabIdealizationReport idealization;   /* Phase 24D: what the study idealizes the member as, why, and whether that is inside the range where it is valid (present is false for a mass or a heat requirement) */
} LabScope;
const char *lab_scope_name(LabScopeCode code);       /* stable machine name, "linear_stability" */
const char *lab_scope_text(LabScopeCode code);       /* sentence for a person, "linear (eigenvalue) instability" */
/* The sentence of item `index` of the verified or the not verified list as it applies to THIS verdict: the generic text of the code, except for LAB_SCOPE_IDEALIZATION, whose sentence names the idealization
   used, the rule that chose it and the numbers (and the warning, when the choice is outside its range). The interface prints this one. */
const char *lab_scope_item_text(const LabScope *scope,bool verified,unsigned index);

/* What somebody supplies for one case. Any pointer can be NULL. `result` is one solve of the study; `evidence` the completed refinement study linked to the case; `thermal` for a temperature. */
typedef struct {const LabStructuralResult *result;const LabVerificationResult *evidence;const LabThermalFemResult *thermal;} LabRequirementSource;
/* Returns false when the caller has nothing for this (study, evidence). The caller owns every result for the whole call. */
typedef bool (*LabRequirementLookup)(void *user,LabId study,LabId evidence,LabRequirementSource *out);

typedef struct {
 LabId study,evidence;
 LabVerdict verdict;LabVerdictWhy why;char why_text[200];
 bool has_value;double value;               /* the number judged: the finest level of the evidence, else the single solve; SI */
 bool has_band;double band;                 /* half-width of the numerical error, SI, >= 0 */
 double optimistic,conservative;            /* value -+ band, ordered for this sense */
 bool limit_ok;double limit;                /* the limit in force, SI */
 bool within;                               /* the value alone is on the right side of the limit. Not a verdict. */
 bool margin_ok;bool margin_difference;     /* margin_difference: limit - value (kelvin), otherwise a ratio */
 double margin,margin_low,margin_high;      /* margin_high is +infinity when the optimistic value reaches zero */
 LabConfidence confidence;char confidence_text[360];
 unsigned levels;                           /* refinement levels behind the band */
 bool stale;
 bool lower_bound;                          /* Phase 25A: the verdict rests on a lower bound of the model (a path that stayed stable and within the allowable strain up to a load factor), not on an error band */
 LabScope scope;
 char title[440];                           /* "Linear critical load factor >= 3: met (linear (eigenvalue) instability, perfect geometry, elastic material)": names the quantity actually computed; never cut in the middle of a scope phrase (test_requirement.c) */
} LabRequirementCheck;
typedef struct {
 LabId requirement;
 LabVerdict verdict;                        /* FAILS if a case fails; MEETS only if every case meets; NOT_EVALUATED only if none was evaluated; else UNDETERMINED */
 LabConfidence confidence;                  /* the lowest of the cases */
 bool margin_ok;bool margin_difference;double margin_low;   /* the smallest low margin */
 unsigned count,governing;                  /* governing: the case that decides (the failing / least margin one) */
 LabRequirementCheck cases[LAB_REQUIREMENT_CASES];
 char title[480];
} LabRequirementOutcome;
/* `project` is the definition being judged (a materialized variant for a variant): the staleness of a result is its definition hash against this project's, and a mass is computed from it. */
LabResult lab_requirement_evaluate(const LabProject *project,const LabRequirement *requirement,LabRequirementLookup lookup,void *user,LabRequirementOutcome *out);

/* "What needs attention": the requirements of the project that FAIL or are UNDETERMINED, worst first (FAILS by margin, then UNDETERMINED by how close the conservative end is to the limit);
   the ones that were not evaluated are counted apart. `order` receives indices into the project's requirements, `outcomes` is filled for ALL of them (capacity = requirement count). */
typedef struct {size_t failing,undetermined,not_evaluated,meeting;size_t order[LAB_REQUIREMENT_LIMIT];size_t attention;} LabAttention;
LabResult lab_requirements_evaluate_all(const LabProject *project,LabRequirementLookup lookup,void *user,LabRequirementOutcome *outcomes,size_t capacity,LabAttention *attention);

/* The band and the conservative bound of a refinement series, exactly the rules of certification.py: conservative(). Exposed because the two implementations are compared by a test on the same
   golden vectors, and so that AutoDesign can one day delegate. value > 0 means the series is `upper` (quantity limited from above). */
typedef struct {bool ok;double fine,band,optimistic,conservative;char reason[160];} LabEvidenceBound;
LabEvidenceBound lab_evidence_bound(const LabVerificationStudy *study,const LabNumericalEvidence *evidence,bool upper,bool magnitude);
/* The same for the identity-free series of the lowest factor of every level, with its own Celik GCI (tools/autodesign/evidence.py celik_gci), certification.py mode_gate(). */
LabEvidenceBound lab_evidence_bound_lowest_factor(const LabVerificationStudy *study,const LabNumericalEvidence *evidence,bool upper);
/* The gate of one refinement series, the three gates of certification.py in one function: NUMERIC (numeric_gate: displacement, frequency of an untracked series, temperature), STRESS (stress_gate without the
   nominal shear) and MODE (mode_gate: buckling factor and frequency of a tracked mode). `accepted` is false when the quantity's identity is not established (stress status, mode status): the band
   is then reported but can only establish a violation (a singular or hotspot stress whose OPTIMISTIC end is already beyond the limit), never a pass. */
typedef enum {LAB_GATE_NUMERIC,LAB_GATE_STRESS,LAB_GATE_MODE} LabGateKind;
typedef struct {LabVerdict verdict;LabVerdictWhy why;char reason[200];bool has_band,accepted,hotspot_bounded;double fine,band,optimistic,conservative;} LabEvidenceGate;
LabEvidenceGate lab_evidence_gate(const LabVerificationStudy *study,const LabNumericalEvidence *evidence,LabGateKind kind,double limit,bool upper,bool magnitude);
bool lab_celik_gci(const double *values,const double *resolutions,size_t count,double *order,double *gci_relative,double *gci_absolute);
#endif
