#ifndef LAB_REQUIREMENT_TYPES_H
#define LAB_REQUIREMENT_TYPES_H
/* Phase 24B. Two persistent records of the project definition, both about WHAT THE USER WANTS rather than what the model is, so neither enters the model hash (lab_definition_hash): editing
   a limit or a variant never makes a result stale.

   REQUIREMENT: a quantity of one or more solved studies, a limit with a direction, a readable name. "Does it hold, with what margin, how far can I trust that" is computed from it by
   lab_requirement_evaluate (requirement.h); the record only says what is asked.
   VARIANT: a named alternative of the project, defined as overrides of CAD parameter expressions against the baseline (variant.h). No topology change: only parameters vary. */
#define LAB_REQUIREMENT_VERSION 1
#define LAB_REQUIREMENT_CASES 8      /* load cases / studies one requirement covers; the verdict is the worst case */
#define LAB_REQUIREMENT_LIMIT 64
#define LAB_VARIANT_VERSION 1
#define LAB_VARIANT_OVERRIDES 16
#define LAB_VARIANT_LIMIT 32
/* COLLAPSE_FACTOR (Phase 25A): the load factor at which an elastoplastic shell path ends (limit point, loss of stability, or the plastic strain reaching the allowable of the material), at least the limit; sense AT_LEAST, a
   stated limit, evidence = a mesh ladder of metric 12. docs/COLLAPSE_REQUIREMENT.md. */
typedef enum {LAB_REQ_STRESS,LAB_REQ_DISPLACEMENT,LAB_REQ_BUCKLING_FACTOR,LAB_REQ_FREQUENCY,LAB_REQ_TEMPERATURE_MAX,LAB_REQ_MASS,LAB_REQ_COLLAPSE_FACTOR,LAB_REQ_QUANTITIES} LabRequirementQuantity;
/* qualifier, by quantity. Stress: which stress is limited. Displacement: the modulus or one component (a component is limited in modulus). */
enum {LAB_REQ_STRESS_NOMINAL,LAB_REQ_STRESS_LINEARIZED,LAB_REQ_STRESS_VON_MISES_PEAK};
enum {LAB_REQ_DISPLACEMENT_MAGNITUDE,LAB_REQ_DISPLACEMENT_X,LAB_REQ_DISPLACEMENT_Y,LAB_REQ_DISPLACEMENT_Z};
enum {LAB_REQ_AT_MOST,LAB_REQ_AT_LEAST};                  /* sense: value <= limit, value >= limit */
enum {LAB_REQ_LIMIT_VALUE,LAB_REQ_LIMIT_MATERIAL};        /* limit_source: the stated number, or a property of a material divided by a safety factor */
enum {LAB_REQ_PROPERTY_YIELD=1};                          /* limit_property: initial yield stress of the material's LabStructuralPlastic (the same numbering as structural.property) */
/* One requirement. `study[i]`/`evidence[i]` are parallel: the study that produces the quantity (structural, or thermal FEM for a temperature) and the optional verification study that supplies the
   convergence evidence of that very quantity (target = the study, a compatible metric, the same region). 0 evidence: the case can be judged at best INDICATIVE. Mass needs no study (count 0, `target` is the Part).
   `region`: the quantity is read in the box (x0..z1, SI metres) - only used when the case has no evidence; with evidence the region is the verification's own. */
typedef struct {
 LabId id;unsigned version,quantity,qualifier,sense,limit_source;
 double limit;                          /* SI: Pa, m, 1, Hz, K, kg. With limit_source MATERIAL the allowable is computed, this field is ignored */
 LabId limit_material;unsigned limit_property;double safety_factor;   /* LabStructuralMaterial ID, property, >= 1 */
 LabId target;                          /* Part / entity or structural region the quantity belongs to (informative; the Part of a mass requirement) */
 unsigned axis;                         /* nominal stress: the normal stress along this global axis 0 X, 1 Y, 2 Z (0: the member axis of the boom families) */
 unsigned region;double x0,y0,z0,x1,y1,z1;
 unsigned count;LabId study[LAB_REQUIREMENT_CASES],evidence[LAB_REQUIREMENT_CASES];
 char unit[16];                         /* display unit of the limit: "MPa", "mm", "Hz", "kg", "K", "" */
 char name[96];
} LabRequirement;
/* One variant: parameter IDs and the expression text that replaces the baseline's (the dimensional parser of PARAMETERS_AND_UNITS.md). Parameters not overridden follow the baseline. */
typedef struct {
 LabId id;unsigned version,count;
 LabId parameter[LAB_VARIANT_OVERRIDES];
 char expression[LAB_VARIANT_OVERRIDES][LAB_EXPR_CAP];
 char name[96],note[160];
} LabVariant;
#endif
