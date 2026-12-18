#ifndef LAB_READABLE_H
#define LAB_READABLE_H
/* Phase UI-4 (docs/READABLE_MODEL.md): the project as text for people. Step 1, the generic layer; step 2, the phrasing layer (phrases nested in their
   owners, readable faces). records -> text (lab_readable_format) and text -> records (lab_readable_apply), both through the AgentRecord catalog and the
   metadata table src/text/field_meta.inc; exact numbers (src/text/quantity.c). Nothing here changes the project format, the Engineering API or labscript. */
#include "lab/core.h"

/* Unit kind of a double field: the SI unit of the record, the display unit of the text and the units the parser accepts. */
typedef enum {
    LAB_RU_NONE,      /* dimensionless: a factor, ratio, coefficient or tolerance */
    LAB_RU_SI,        /* dimensional but its unit depends on context the text does not model: a bare SI number */
    LAB_RU_VARIES,    /* the unit follows another field of the same record (load type, joint type, quantity, device type, ...) */
    LAB_RU_LENGTH,LAB_RU_AREA,LAB_RU_VOLUME,LAB_RU_ANGLE,LAB_RU_FORCE,LAB_RU_MOMENT,LAB_RU_STRESS,LAB_RU_PRESSURE,LAB_RU_LINE_LOAD,LAB_RU_PENALTY,
    LAB_RU_TEMPERATURE,LAB_RU_PER_KELVIN,LAB_RU_MASS,LAB_RU_DENSITY,LAB_RU_INERTIA,LAB_RU_TIME,LAB_RU_FREQUENCY,LAB_RU_PER_SECOND,LAB_RU_VELOCITY,
    LAB_RU_ACCELERATION,LAB_RU_ANGULAR_VELOCITY,LAB_RU_TURBULENT_ENERGY,LAB_RU_POWER,LAB_RU_HEAT_FLUX,LAB_RU_VOLUMETRIC_POWER,LAB_RU_THERMAL_CONDUCTANCE,
    LAB_RU_FILM,LAB_RU_CONDUCTIVITY,LAB_RU_SPECIFIC_HEAT,LAB_RU_HEAT_CAPACITY,LAB_RU_SPECIFIC_ENERGY,LAB_RU_VISCOSITY,LAB_RU_PUMP_CURVE,
    LAB_RU_VOLTAGE,LAB_RU_CURRENT,LAB_RU_RESISTANCE,LAB_RU_CAPACITANCE,LAB_RU_INDUCTANCE,LAB_RU_CONDUCTANCE,LAB_RU_CHARGE,LAB_RU_TORQUE_CONSTANT,LAB_RU_BACK_EMF,
    LAB_RU_MODULUS,   /* a stress-like material constant (Young's modulus, hardening): MPa below 1 GPa, GPa from 1 GPa */
    LAB_RU_KINDS
} LabReadableUnit;
/* Depth of a field: on the line, in the indented details, or hidden (IDs and model versions). A text shows the fields up to one depth. */
typedef enum { LAB_DEPTH_LINE, LAB_DEPTH_DETAIL, LAB_DEPTH_HIDDEN } LabReadableDepth;
#define LAB_DEPTH_ALL LAB_DEPTH_HIDDEN

/* One entry per (record, field) of the catalog. labels: "0 static|1 dynamic" for an enum, "flags x|y|z" for a bit set, else NULL.
   targets: the record type(s) an ID field references, "a|b" when polymorphic, "*" any record; NULL for other fields. */
typedef struct { const char *record,*field; unsigned char unit,depth; const char *labels,*targets; } LabFieldMeta;
size_t lab_field_meta_count(void);
const LabFieldMeta *lab_field_meta_at(size_t index);
const LabFieldMeta *lab_field_meta(const char *record,const char *field);

/* ---- exact quantities ---- */
const char *lab_unit_kind_name(LabReadableUnit unit);
/* The shortest decimal, in the display unit of the kind (or in `preferred` when that is one of its units), that parses back to exactly the binary64
   `si`; in the SI unit when no decimal of 17 significant digits or fewer exists in the display unit, or, for a unit with a factor or an offset (deg,
   degC), when its decimal is more than 3 significant digits longer than the SI one (-0.7 rad rather than -40.10704565915762 deg; 250 K rather than
   -23.14999999999998 degC; 126.85 degC for 400 K). False only when `capacity` is too small. */
bool lab_quantity_format(double si,LabReadableUnit unit,const char *preferred,char *out,size_t capacity);
/* "8 mm", "2 kN", "200 GPa", "20 °C", "1e-9", "-0"; a length, angle or dimensionless value may also be a CAD expression ("thickness + 2 mm",
   through lab_expression; parameter names are resolved in `project` when it is not NULL). Decimal prefixes are applied to the decimal text, so the
   result is the binary64 nearest to the written quantity. A dimensional value needs a unit, except zero (temperature always needs one). */
bool lab_quantity_parse(const char *text,LabReadableUnit unit,const LabProject *project,double *si,char *message,size_t capacity);

/* ---- the text ---- */
/* GENERIC: one block per record in catalog order grouped by domain, a header `type "handle"` and an indented `field value` line for each field shown at
   `shown` that differs from the default record of its type. PHRASED: the same records, the common ones as phrases nested in their owners (part, sketch,
   material, study, ask; docs/READABLE_MODEL.md, "Phrases"), every other one in its generic block. Handles are names (unique within the type) or generated
   (`load 2`). The parser reads both styles, mixed. */
typedef enum { LAB_READABLE_PHRASED, LAB_READABLE_GENERIC } LabReadableStyle;
/* The project as text in `style`. malloc'd, NULL on allocation failure. */
char *lab_readable_format_style(const LabProject *project,LabReadableDepth shown,LabReadableStyle style);
/* The project as phrased text (lab_readable_format_style with LAB_READABLE_PHRASED). */
char *lab_readable_format(const LabProject *project,LabReadableDepth shown);
/* The handle the text gives to record `index` of catalog type `record`; false when there is none. */
bool lab_readable_handle(const LabProject *project,const char *record,size_t index,char *out,size_t capacity);
/* The default record of a catalog type (r->size bytes); for a device, of the device type of `like` (type 0 when NULL). */
bool lab_readable_default(const char *record,const void *like,void *out);

typedef struct { unsigned line,column; char message[192]; } LabReadableDiagnostic;
#define LAB_READABLE_DIAGNOSTICS 32
typedef struct {
    size_t created,edited,deleted;                 /* records of the difference that was applied */
    size_t diagnostic_count;                       /* every problem found; the first LAB_READABLE_DIAGNOSTICS are kept */
    LabReadableDiagnostic diagnostic[LAB_READABLE_DIAGNOSTICS];
} LabReadableReport;
/* Mode A: parse `text` (generic blocks and phrases, mixed; written at depth `shown`: fields deeper than that keep their live values) against `live`,
   compute the difference per record (create, edit, delete; references by handle, by name in the scope of a phrase, or by face) and apply it to a fork of
   `live`. A face named by its orientation is resolved on the geometry the text describes; a name that no longer fits exactly one face is a diagnostic. Returns the draft, to be published as one undo step with
   lab_editor_publish(live,draft,lab_project_revision(lab_project(live))), and destroyed by the caller. Returns NULL with diagnostics when the text is
   invalid or the difference cannot be applied: nothing is ever partially applied, `live` is never touched. */
LabEditor *lab_readable_apply(const LabEditor *live,const char *text,LabReadableDepth shown,LabReadableReport *report);
/* The structure of a text for the view (folding, the selection between the text and the scene), read with the reader of lab_readable_apply and
   applying nothing; a text with problems gives what can be read. RECORD: a line that writes a record (a phrase or a generic header); its first record
   and, when `live` has it (matched by handle as lab_readable_apply matches), its index in its table. DETAIL: a field line of the record of line
   `owner` that the line depth does not show (a phrase's detail lines, the detail fields of a generic block); FIELD: a field line of a generic block
   at the line depth. */
typedef enum { LAB_LINE_OTHER,LAB_LINE_BLANK,LAB_LINE_COMMENT,LAB_LINE_RECORD,LAB_LINE_FIELD,LAB_LINE_DETAIL } LabReadableLineKind;
typedef struct { unsigned char kind;int owner;const char *record;long live; } LabReadableLine;   /* owner: a line from 0, -1; record: a catalog name (static), NULL */
/* One entry per line, up to `capacity`; returns the number of lines of the text. With `live` NULL every line is OTHER. */
size_t lab_readable_lines(const LabProject *live,const char *text,LabReadableLine *out,size_t capacity);

/* UI-4 step 4b (src/text/comments.c; docs/READABLE_MODEL.md, "Notes and comments"): the comments of a text and where they go when the text is written again. A comment is
   a run of lines that start with '#' (not the formatter's section headings: the comment lines `formatted` writes at column 0), attached to the next line that writes a record,
   by the record's ID (record: its catalog name) when `live` has it, else by `key` (the words of that line up to its first ':') and their occurrence; no record after it:
   the end of the text. `lines` holds the comment without its indentation, malloc'd. */
typedef struct { char record[40];LabId id;char key[200];unsigned occurrence;char *lines; } LabReadableComment;
bool lab_readable_comments(const LabProject *live,const char *text,const char *formatted,LabReadableComment **out,size_t *count);
/* `text` with every comment put back directly above its record at its indentation (one already there is left alone; one whose record is gone goes to the end).
   malloc'd; NULL when nothing had to be added. */
char *lab_readable_comments_place(const LabProject *live,const char *text,const LabReadableComment *comments,size_t count);
bool lab_readable_comments_equal(const LabReadableComment *a,size_t na,const LabReadableComment *b,size_t nb);
void lab_readable_comments_free(LabReadableComment *comments,size_t count);
#endif
