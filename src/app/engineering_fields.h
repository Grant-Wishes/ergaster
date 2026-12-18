#ifndef LAB_ENGINEERING_FIELDS_H
#define LAB_ENGINEERING_FIELDS_H
#include "app.h"
#include "../agent/records.h"
void lab_engineering_enum_name(const char *record,const char *field,unsigned value,char *out,size_t capacity);
bool lab_engineering_choice(LabApp *app,const char *description,unsigned *value,LabRect rect);
bool lab_engineering_enum(LabApp *app,const char *record,const char *field,unsigned *value,LabRect rect);
void lab_field_label(char *out,size_t capacity,const char *key);
void lab_record_name(const LabProject *project,const AgentRecord *record,const void *value,char *out,size_t capacity);
bool lab_engineering_fields(LabApp *app,const AgentRecord *record,void *data,unsigned first_id,unsigned page,float x,float *y,float width);
unsigned lab_engineering_pages(const AgentRecord *record);
void lab_scientific_axes(LabCanvas *canvas,const LabPlotTransform *plot,const char *title,const char *xunit,const char *yunit);
void lab_warning_callout(LabCanvas *canvas,LabRect area,float *y,const char *message);
void lab_result_legend(LabCanvas *canvas,LabRect area,const char *quantity,const char *unit,double lo,double hi);
bool lab_engineering_reference(LabApp *app,const char *record,const char *field,LabId *value,float x,float *y,float width);
bool lab_engineering_reference_name(LabApp *app,const char *record,const char *field,LabId value,char *name,size_t capacity);
LabId lab_engineering_reference_next(LabApp *app,const char *record,const char *field,LabId value);
void lab_engineering_choice_name(const char *description,unsigned value,char *out,size_t capacity);
unsigned lab_engineering_choice_next(const char *description,unsigned value);
const char *lab_engineering_enum_description(const char *record,const char *field);
const char *lab_engineering_unit(const AgentRecord *record,const AgentField *field,const void *data);
#endif
