#ifndef LAB_TEXT_QUANTITY_H
#define LAB_TEXT_QUANTITY_H
/* Internal to src/text: the unit tables of quantity.c for the formatter and parser of the readable model. Callers set the C numeric locale. */
#include "lab/readable.h"
/* The unit, one for all `values`, in which each value is written exactly: the preferred symbol when it is a unit of the kind, else the display unit of the
   kind (a magnitude ladder uses the largest magnitude), else the SI unit; a unit with a factor or an offset (deg, degC) gives way to the SI unit
   when no exact decimal of 17 digits exists in it or when its decimal is more than 3 significant digits longer than the SI one. */
int lab_q_display_unit(LabReadableUnit kind,const double *values,size_t count,const char *preferred);
/* The number of `si` in unit `unit` of the kind (shortest exact decimal; "nan", "inf" when not finite). False when no exact text exists or no room. */
bool lab_q_number(double si,LabReadableUnit kind,int unit,char *out,size_t capacity);
const char *lab_q_symbol(LabReadableUnit kind,int unit);
/* A value "number [unit]" or an expression; `fallback` is the unit index a value without its own unit takes (a tuple's unit), -1 none. */
bool lab_q_parse(const char *text,size_t length,LabReadableUnit kind,int fallback,const LabProject *project,double *si,char *message,size_t capacity);
/* The index of the unit of the kind spelled by text[0..length), -1 when none. */
int lab_q_find_unit(LabReadableUnit kind,const char *text,size_t length);
/* The canonical spelling of a unit: the first unit of the kind with the same scale and offset (C and degC are written °C), -1 for -1. */
int lab_q_canonical(LabReadableUnit kind,int unit);
#endif
