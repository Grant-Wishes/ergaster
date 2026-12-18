#ifndef LAB_DEPENDENCY_H
#define LAB_DEPENDENCY_H
#include "lab/core.h"
#include "lab/evaluate.h"
#include "lab/structural.h"
#include "lab/thermal_fem.h"
#include "lab/verification.h"
/* Phase 24D-B. What a result DEPENDS ON, as one number.

   A result is current for a definition when the inputs that influence it are the same, not when the whole project is: adding a question (a study, a region, a support, a load, a requirement, a
   verification study), editing a limit, renaming anything, or defining a variant must not make the results of other studies stale. `lab_definition_hash` (the whole model) answered "has anything
   changed"; this answers "has anything changed that this study reads". docs/RESULT_STORE.md has the reasoning and the audit of what a structural solve reads.

   STRUCTURAL STUDY S. The hash is taken of a canonical text: the records of the closure of S written by the persistence writers (so that a field added to a record and to its writer is covered
   without anyone remembering this file), every label blanked (name, provenance, colour), plus
     * the EVALUATED value of every CAD parameter that a section or an idealization of S refers to,
     * the signature of the EVALUATED geometry of each Part the regions of S use (the bodies and profiles the CAD kernel produces, their placement, the world transform of the Part and the feature
       status: lab_cad_part_signature, the one the FEM mesh cache already keys on). A parameter the Part does not use, or the name of a parameter, does not matter; the wall thickness does.
   The closure of S: the study, its regions, supports, loads, the boundary records whose source is one of those, the idealizations of its regions and their sections, the structural and base
   material of each region with its plastic and property records, the thermal node a region refers to (a job solves with the node's initial temperature), the nonlinear, path and contact records,
   and the submodel record of S with the closure of its global study. Not in it: other studies, other Parts, requirements, variants, tasks, verification studies, names, the ID allocator,
   mechanics, electrical, thermal network, fluid.
   VERIFICATION (the evidence of a refinement ladder). Domain 0: the record of the ladder with its name blanked, and the closure of the target study as it is at EACH LEVEL, after the same edit the
   run makes (lab_verification_level_apply: the ladder replaces the mesh size or the tolerance or the step controls of the study at every level, so those fields of the study do not matter to it;
   the fields it only bounds, like the minimum step, do). Other domains: the whole-model identity plus the record of the ladder.
   Everything without a closure of its own (spatial heat FEM, CFD, circuits, mechanics) depends on the WHOLE MODEL (`precise` false): it can only over-invalidate.

   NOT a dependency: the producer (mesher, solver, model version), the compute backend and the memory budget. They are attributes of the result; a result is current when its dependency is equal
   AND its producer is the one of this build (the store compares them separately).

   A dependency that could not be computed (an allocation failed, the record is missing) is `known == false` and is never equal to anything, itself included: unknown is never current. */
#define LAB_DEPENDENCY_SCHEME 1
typedef struct {uint64_t hash;bool known;bool precise;} LabDependency;
/* Two dependencies are the same only when both are known and the hashes are equal. */
bool lab_dependency_equal(LabDependency a,LabDependency b);

/* A context borrows `project` for its whole life (the project must not change), owns the CAD cache and remembers what it computed: one evaluation of the geometry serves every study asked of
   the same definition. Create one per definition judged; destroy it before the project goes. */
typedef struct LabDependencyContext LabDependencyContext;
LabDependencyContext *lab_dependency_context_create(const LabProject *project);
void lab_dependency_context_destroy(LabDependencyContext *context);
LabDependency lab_dependency_structural(LabDependencyContext *context,LabId study);
LabDependency lab_dependency_verification(LabDependencyContext *context,LabId verification);
LabDependency lab_dependency_thermal_fem(LabDependencyContext *context,LabId study);
/* The same without a context (one study of one project). */
LabDependency lab_study_dependency(const LabProject *project,LabId study);
LabDependency lab_verification_dependency(const LabProject *project,LabId verification);

/* The text the dependency of a structural study is the hash of (tests and the audit of a result that is not current). Written to `out`; returns the length or 0. */
size_t lab_dependency_text(const LabProject *project,LabId study,char *out,size_t capacity);

/* What one level of a refinement ladder changes in its target study, in ONE place: the run uses it to edit the study it solves, the dependency of the evidence uses it to know what the ladder
   overrides. `n` is the nonlinear record of the study (or its defaults) and is the one edited for the nonlinear kinds; the return value says which record changed (true: `n`, false: `s`).
   `modes` is the mode count a retry asks for (0: none). `v` is the ladder (its kind, domain, initial resolution and ratio); `resolution` the level's, v->initial / v->ratio^k.
   A structural mesh ladder of ratio 2 on a solid sweep writes level k as the first level refined k times (size v->initial, refinement k: docs/NUMERICAL_VERIFICATION.md). */
bool lab_verification_level_apply(LabStructuralStudy *s,LabStructuralNonlinear *n,const LabVerificationDefinition *v,double resolution,unsigned modes);

/* A BOOK holds the dependency contexts of the judged definition and of every definition a result was frozen with, so that a call that judges many results evaluates each geometry once. The
   questions are "is this result current for that study (or ladder) of the judged definition?": the dependency recomputed from the result's own frozen definition against the judged one. A result
   without a frozen definition falls back to the stored whole-model hash (as before this phase); unknown is not current. */
typedef struct LabDependencyBook LabDependencyBook;
LabDependencyBook *lab_dependency_book_create(const LabProject *judged);
void lab_dependency_book_destroy(LabDependencyBook *book);
/* Borrowed, valid for the lifetime of this dependency context. */
const LabCadCache *lab_dependency_cad(LabDependencyContext *context);
LabDependencyContext *lab_dependency_book_judged(LabDependencyBook *book);
bool lab_dependency_book_structural(LabDependencyBook *book,const LabStructuralResult *result,LabId study);
bool lab_dependency_book_verification(LabDependencyBook *book,const LabVerificationResult *result,LabId evidence);
bool lab_dependency_book_thermal_fem(LabDependencyBook *book,const LabThermalFemResult *result,LabId study);
#endif
