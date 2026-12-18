#ifndef LAB_VARIANT_H
#define LAB_VARIANT_H
#include "lab/core.h"
#include "lab/evaluate.h"
/* Phase 24B-C. A variant is a persistent, named alternative of the project: overrides of CAD parameter expressions against the BASELINE (the project as it is). Nothing else varies - loads,
   boundary conditions, mesh settings, study settings are shared by every variant, and so is the topology. A parameter the variant does not override follows the baseline when the baseline
   changes. The model hash (lab_definition_hash) ignores the variant table, so a result belongs to the DEFINITION it was computed on (since Phase 24D: to the dependency of its study on that definition, include/lab/dependency.h), not to a variant: baseline, a variant equal to it, and
   the promoted variant all see the same results. docs/VARIANTS.md has the relation to drafts and sessions. */
size_t lab_variant_count(const LabProject *p);
const LabVariant *lab_variant_at(const LabProject *p,size_t index);
const LabVariant *lab_variant(const LabProject *p,LabId id);
/* The project with the overrides applied, as an independent editor holding neither variants nor requirements (the definition a solve sees). `variant` 0 is the baseline itself.
   LAB_INVALID with the reason when an override does not evaluate (dimension, cycle, a feature that fails): a variant can be stored and still be invalid for the current baseline;
   that is a state reported at compare and solve time, never an error that blocks a baseline edit. */
LabResult lab_variant_materialize(const LabProject *base,LabId variant,LabEditor **out);
/* The same on explicit overrides (also what a command validates with). One clone, one validation. */
LabResult lab_project_with_overrides(const LabProject *source,const LabId *parameters,const char (*expressions)[LAB_EXPR_CAP],size_t count,LabProject *out);
/* Parameter-level differences between a variant and the baseline, in the order of the overrides. */
typedef struct {LabId parameter,part;char name[64];char baseline[LAB_EXPR_CAP],variant[LAB_EXPR_CAP];bool evaluated;double baseline_si,variant_si;LabUnitKind kind;} LabVariantChange;
size_t lab_variant_changes(const LabProject *base,const LabVariant *variant,LabVariantChange *out,size_t capacity);
/* Mass of the Parts of a definition from the definition itself (volume of the evaluated solids times the density of the material the structural regions give them, or the material link):
   exact for extruded and revolved profiles, no solve. `parts` counts the Parts that contributed; `unknown` the ones without a material or a solid. */
typedef struct {double mass;size_t parts,unknown;bool exact;double tolerance;} LabDefinitionMass;
LabResult lab_definition_mass(const LabProject *project,LabCadCache *cache,LabId part,LabDefinitionMass *out);   /* part 0: every Part */
#endif
