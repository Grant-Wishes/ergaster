#ifndef LAB_JSON_H
#define LAB_JSON_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define LAB_JSON_BYTES 65536
#define LAB_JSON_NODES 8192
/* Bounded owning DOM. No borrowed input; child/next indices, 0 means absent. */
typedef enum { LJ_NULL,LJ_BOOL,LJ_NUMBER,LJ_STRING,LJ_ARRAY,LJ_OBJECT } LabJsonType;
typedef struct { LabJsonType type; unsigned child,next; char *key,*text; } LabJsonNode;
typedef struct { LabJsonNode *nodes; char *strings; unsigned count; size_t used; bool allocation_failed; } LabJson;
bool lab_json_parse(LabJson *json,const char *text);
void lab_json_free(LabJson *json);
unsigned lab_json_get(const LabJson *json,unsigned object,const char *key);
const char *lab_json_string(const LabJson *json,unsigned index);
bool lab_json_number(const LabJson *json,unsigned index,double *value);
bool lab_json_id(const LabJson *json,unsigned index,uint64_t *value);
typedef struct { char *data;size_t size,capacity;bool failed; } LabJsonWriter;
void lab_json_write(LabJsonWriter *w,const char *format,...);
void lab_json_quote(LabJsonWriter *w,const char *s);
void lab_json_emit(LabJsonWriter *w,const LabJson *j,unsigned i);
#endif
