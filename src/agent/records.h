#ifndef LAB_AGENT_RECORDS_H
#define LAB_AGENT_RECORDS_H
#include "lab/json.h"
#include "lab/core.h"
typedef enum { AF_ID,AF_UINT,AF_BOOL,AF_DOUBLE,AF_STRING } AgentFieldType;
typedef struct {const char *name;AgentFieldType type;size_t offset,count,width;const char *description;} AgentField;
typedef struct {
 const char *name,*description;LabCommandKind create,edit;size_t offset,size;
 const AgentField *fields;size_t field_count;
 size_t (*count)(const LabProject *);const void *(*at)(const LabProject *,size_t);
} AgentRecord;
const char *lab_agent_field_description(const AgentRecord *record,const AgentField *field);
size_t lab_agent_record_count(void);
const AgentRecord *lab_agent_record_at(size_t i);
const AgentRecord *lab_agent_record(const char *name);
void lab_agent_record_write(LabJsonWriter *w,const AgentRecord *r,const void *value);
void lab_agent_record_schema(LabJsonWriter *w,const AgentRecord *r);
LabResult lab_agent_record_apply(LabEditor *e,const AgentRecord *r,const LabJson *j,unsigned args);
/* The record a create through lab_agent_record_apply starts from (r->size bytes; a device by its type), before any argument field is assigned. */
void lab_agent_record_initial(const AgentRecord *r,unsigned device_type,void *out);
#endif
