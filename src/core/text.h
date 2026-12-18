#ifndef LAB_TEXT_H
#define LAB_TEXT_H
#include "internal.h"
#define LAB_LINE_CAP 2048
#define LAB_TOKEN_CAP 64
typedef struct { char text[LAB_LINE_CAP]; char *token[LAB_TOKEN_CAP]; size_t count; } LabTokens;
bool lab_tokenize(const char *line, LabTokens *out);
bool lab_parse_id(const char *s,LabId *out);
bool lab_parse_double(const char *s,double *out);
void lab_requirement_write(FILE *f,const LabProject *p);
void lab_requirement_write_one(FILE *f,const LabRequirement *requirement);
LabResult lab_requirement_read(LabProject *p,const LabTokens *t);
void lab_task_write(FILE *f,const LabProject *p);
void lab_task_journal_write(FILE *f,const LabTaskJournal *journal);
LabResult lab_task_read(LabProject *p,LabTaskJournal *journal,const LabTokens *t);
LabResult lab_task_journal_check(const LabTaskJournal *journal);
void lab_variant_write(FILE *f,const LabProject *p);
LabResult lab_variant_read(LabProject *p,const LabTokens *t);
void lab_verification_write(FILE *f,const LabProject *p);
LabResult lab_verification_read(LabProject *p,const LabTokens *t);
void lab_thermal_fem_write(FILE *f,const LabProject *p);
LabResult lab_thermal_fem_read(LabProject *p,const LabTokens *t);
void lab_fluid_write(FILE *f,const LabProject *p);
LabResult lab_fluid_read(LabProject *p,const LabTokens *t);
LabResult lab_fluid_console(LabEditor *e,const LabTokens *t,char *out,size_t capacity);
void lab_structural_write(FILE *f,const LabProject *p);
LabResult lab_structural_read(LabProject *p,const LabTokens *t);
LabResult lab_structural_console(LabEditor *e,const LabTokens *t,char *out,size_t capacity);
void lab_thermal_write(FILE *f,const LabProject *p);
LabResult lab_thermal_read(LabProject *p,const LabTokens *t);
LabResult lab_thermal_console(LabEditor *e,const LabTokens *t,char *out,size_t capacity);
void lab_electrical_write(FILE *f,const LabProject *p);
LabResult lab_electrical_read(LabProject *p,const LabTokens *t);
void lab_mechanics_write(FILE *f,const LabProject *p);
LabResult lab_mechanics_read(LabProject *p,const LabTokens *t);
void lab_cad_write(FILE *f,const LabProject *p);
LabResult lab_cad_read(LabProject *p,const LabTokens *t);
void lab_write_string(FILE *f,const char *s);
/* Phase 24D: the index of the results of the project (RESULTS, RESULT), result_store.c */
struct LabResultStore;
void lab_results_write(FILE *f,const struct LabResultStore *s);
LabResult lab_results_read_record(struct LabResultStore *s,const LabTokens *t);
LabResult lab_controller_console(LabEditor *editor,const LabTokens *tokens,char *out,size_t capacity);
LabResult lab_electrical_console(LabEditor *editor,const LabTokens *tokens,char *out,size_t capacity);
LabResult lab_mechanics_console(LabEditor *editor,const LabTokens *tokens,char *out,size_t capacity);
LabResult lab_cad_console(LabEditor *editor,const LabTokens *tokens,char *out,size_t capacity);
#endif
