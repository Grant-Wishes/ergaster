#ifndef LAB_TEXT_READABLE_INTERNAL_H
#define LAB_TEXT_READABLE_INTERNAL_H
/* Internal to src/text (docs/READABLE_MODEL.md): the generic layer (readable.c) and the phrasing layer (phrase.c) share the catalog index, the text
   buffer, the formatting of fields and the blocks of the parser. Nothing here is part of the public API. */
#include "lab/readable.h"
#include "quantity.h"
#include "../agent/records.h"
#include <locale.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FIELDS 48
#define TYPES 64
#define HANDLE 128
#define COMPONENTS 6
#define INDENT 2   /* spaces per level of nesting */

/* ---- the catalog, indexed once per call ---- */
typedef struct {
 const AgentRecord *r;const LabFieldMeta *meta[FIELDS];
 int name_field,type_field;size_t ref_base[FIELDS],ref_slots;
 unsigned char *defaults;const char *group;char short_name[40];
} Type;
typedef struct {
 size_t count;Type type[TYPES];
 LabTransform transform;LabDisplay display;LabStructuralDynamic dynamic;   /* from a scratch editor */
} Catalog;
const char *rd_group_of(const char *record);
unsigned rd_get_uint(const AgentRecord *r,const void *v,const char *name);
void rd_base_default(const Catalog *c,const AgentRecord *r,unsigned device_type,void *out);
bool rd_catalog_init(Catalog *c);
void rd_catalog_free(Catalog *c);
void rd_default_of(const Catalog *c,const Type *y,const void *like,unsigned char *out);
int rd_type_index(const Catalog *c,const char *name,size_t n);
int rd_field_index(const Type *y,const char *name,size_t n);   /* -1 when the record has no such field */

/* ---- containers ---- */
typedef struct {char *data;size_t size,capacity;bool failed;} Text;
void rd_put_n(Text *t,const char *s,size_t n);
void rd_put(Text *t,const char *format,...);
void rd_indent(Text *t,unsigned spaces);
typedef struct {const char **key;size_t *value,capacity;} Names;
bool rd_names_init(Names *m,size_t n);
void rd_names_free(Names *m);
size_t *rd_names_find(Names *m,const char *key,bool insert);
typedef struct {LabId id;unsigned type;size_t index;} IdSlot;
typedef struct {IdSlot *slot;size_t capacity;} IdMap;
const IdSlot *rd_id_find(const IdMap *m,LabId id);
bool rd_id_build(IdMap *m,const Catalog *c,const LabProject *p);
typedef char Handle[HANDLE];
Handle *rd_make_handles(const Type *y,const LabProject *p);
/* the handle make_handles gives to record `i` of a table whose names are `name[0..n)` ("" for none), in `out` (HANDLE bytes) for every i */
void rd_handles_of_names(const Type *y,const char *const *name,size_t n,Handle *out);

/* ---- units, labels ---- */
LabReadableUnit rd_unit_of(const Type *y,size_t k,const void *v,size_t element);
bool rd_per_element_unit(const Type *y,size_t k);
const char *rd_preferred_unit(const Type *y,size_t k,const void *v);
bool rd_label_of(const char *labels,unsigned value,char *out,size_t capacity);
bool rd_same_word(const char *a,size_t n,const char *b,size_t m);
bool rd_value_of_label(const char *labels,const char *s,size_t n,unsigned *out);

/* ---- formatting ---- */
typedef struct {const Catalog *c;const LabProject *p;IdMap ids;Handle *h[TYPES];Text out;} Format;
void rd_put_string(Text *t,const char *s,size_t width);
void rd_put_reference(Format *f,const LabFieldMeta *m,LabId id);
void rd_put_uint(Text *t,const LabFieldMeta *m,unsigned v);
void rd_put_double(Text *t,LabReadableUnit kind,const double *values,size_t count,const char *preferred,bool tuple);
bool rd_element_equal(const AgentField *a,const void *x,const void *y);
bool rd_field_equal(const AgentField *a,const void *x,const void *y);
void rd_put_field(Format *f,const Type *y,size_t k,const void *rec,const void *def,unsigned indent);
void rd_put_components(Format *f,LabId id,LabReadableDepth shown,unsigned indent);
/* the generic block of record `i` of type `t`: the header at `indent` and its field lines two spaces deeper */
void rd_put_block(Format *f,size_t t,size_t i,LabReadableDepth shown,unsigned indent);
/* the field lines of a record that differ from `implied` (a record of the same type), for the fields not `covered`, shown at `shown` */
void rd_put_details(Format *f,size_t t,const void *rec,const void *implied,const bool *covered,LabReadableDepth shown,unsigned indent);

/* ---- parsing ---- */
typedef struct {const char *text;size_t length;unsigned line,column;} Span;
typedef struct {int block;LabId keep;} Ref;   /* block >= 0: a block of the text; -1 none; -2 keep `keep` (an ID: a deleted target, or one found in the draft) */
enum {PENDING_NONE,PENDING_CREATE,PENDING_EDIT,PENDING_PATCH,PENDING_FACE,DONE};
enum {BLOCK_GENERIC,BLOCK_PHRASE};
typedef struct {
 unsigned type,line;char handle[HANDLE];
 Span value[FIELDS],component[COMPONENTS];bool given[FIELDS],component_given[COMPONENTS];
 unsigned char *data;Ref *ref;long live;LabId id;int state;LabResult error;
 LabTransform transform;LabDisplay display;LabBox box;bool has_box;
 /* phase UI-4 step 2: phrases and nesting */
 int kind;                  /* BLOCK_GENERIC: `type "handle"` header; BLOCK_PHRASE: a phrase, its handle derived from `name` like the formatter does */
 int parent;                /* the block this one is written inside, -1 at the top */
 int phrase;                /* the phrase kind (phrase.c) */
 Span text;                 /* the phrase from its keyword to the end of its line, or an inline point of a polygon */
 char name[HANDLE];         /* the name the handle stands for: a phrase's own name, a generic block's name line or handle */
 unsigned char *preset;bool preset_given[FIELDS];Ref *preset_ref;   /* the fields the phrase states; detail lines override them */
 int partner;               /* the structural.material of a material phrase and back, -1 */
 int aux;                   /* a polygon: its first inline point block, -1 */
 int face,face_part;        /* an orientation face name (1 + orientation) resolved on the draft, the entity block it names; 0 none */
 Span face_span;
} Block;
typedef struct {
 const Catalog *c;const LabProject *live;LabReadableReport *report;LabReadableDepth shown;
 Block *block;size_t blocks,block_capacity;
 Names handle_block[TYPES];      /* handle -> block index + 1, per type */
 LabReadableLine *lines;size_t line_capacity;   /* lab_readable_lines: the kind of every line read, NULL otherwise */
 Handle *live_handle[TYPES];long *live_block[TYPES];IdMap live_ids;
} Parse;
void rd_diagnose(LabReadableReport *r,unsigned line,unsigned column,const char *format,...);
void rd_trim(const char **s,size_t *n);
bool rd_unquote(const char *s,size_t n,char *out,size_t capacity,size_t *used,const char **error);
int rd_find_block(Parse *x,unsigned type,const char *handle);
bool rd_parse_unsigned(const char *p,size_t n,unsigned *out);
bool rd_split_tuple(Parse *x,Span s,Span *part,size_t capacity,size_t *count,Span *after);
Block *rd_new_block(Parse *x,unsigned type,unsigned line,int kind,int parent);   /* NULL when out of memory (reported) */
/* a field line `name value` of block b (p..p+m is the trimmed line, s the line start); false with a diagnostic */
bool rd_field_line(Parse *x,Block *b,const char *s,const char *p,size_t m,unsigned line);
/* the typed form of a reference, `type "handle"`, or none: the target block (or -1 for none); false with a diagnostic */
bool rd_typed_reference(Parse *x,Span s,const char *targets,int *block);

/* ---- the phrasing layer (phrase.c) ---- */
/* The project as phrased text into f->out; false on allocation failure. */
bool rd_phrase_format(Format *f,LabReadableDepth shown);
/* A line that is not a generic header, written inside block `parent` (-1 at the top): the blocks of its phrase. Returns the block that lines written
   deeper belong to (>= 0), -1 when none can be, -2 after a diagnostic. p..p+m is the trimmed line, s its start. */
int rd_phrase_line(Parse *x,int parent,const char *s,const char *p,size_t m,unsigned line);
/* The block that a detail line `word ...` written under phrase block `b` belongs to (b or its partner), -1 when `word` is not one of their fields. */
int rd_phrase_detail(Parse *x,int b,const char *word,size_t n);
/* After reading: the handles of the phrase blocks, as the formatter derives them from their names. */
void rd_phrase_handles(Parse *x);
/* After the blocks are matched to the live records by handle: a terminal written on a device's line is the terminal of that device, never one of
   another device that a shift of positions gave it the handle of (a device replaced by another one at its place): such a match is undone. */
void rd_phrase_match(Parse *x);
/* Before rd_parse_block: the fields every phrase states (its values and the references its nesting implies). */
bool rd_phrase_values(Parse *x);
/* After rd_parse_block: the references a phrase writes by name, label or face. */
bool rd_phrase_references(Parse *x);
/* A record type whose name is also the keyword of a phrase (`material "steel": ...`, `net "GND": ground`, `body of "Arm"`): its line is a generic header only
   when it is exactly `type "handle"`. */
bool rd_phrase_keyword(const char *record);
/* Orientation face names, on the draft once everything else is applied: the semantic reference of each, or a diagnostic. */
bool rd_phrase_faces(Parse *x,LabEditor *draft);
#endif
