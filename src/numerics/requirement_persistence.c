#include "text.h"
#include <inttypes.h>
#include <limits.h>
#include <string.h>

/* Phase 24B. REQUIREMENT and VARIANT records of the LAB 17 manifest. Written by hand (not by tools/record_codegen.py: the records carry arrays). A requirement is one line with its eight
   (study, evidence) pairs always present, zero filled; a variant is one VARIANT line followed by one VARIANT_OVERRIDE line per override, because sixteen expressions of 127 bytes do not fit a
   manifest line (LAB_LINE_CAP). Neither record is part of the model hash (lab_definition_hash). */
void lab_requirement_write_one(FILE *f,const LabRequirement *r){
 fprintf(f,"REQUIREMENT %" PRIu64 " %u %u %u %u %u %.17g %" PRIu64 " %u %.17g %" PRIu64 " %u %u %.17g %.17g %.17g %.17g %.17g %.17g %u",
         r->id,r->version,r->quantity,r->qualifier,r->sense,r->limit_source,r->limit,r->limit_material,r->limit_property,r->safety_factor,r->target,r->axis,r->region,r->x0,r->y0,r->z0,r->x1,r->y1,r->z1,r->count);
 for(unsigned k=0;k<LAB_REQUIREMENT_CASES;k++)fprintf(f," %" PRIu64 " %" PRIu64,r->study[k],r->evidence[k]);
 fputc(' ',f);lab_write_string(f,r->unit);fputc(' ',f);lab_write_string(f,r->name);fputc('\n',f);
}
void lab_requirement_write(FILE *f,const LabProject *p){
 for(size_t i=0;i<p->requirements_count;i++)lab_requirement_write_one(f,p->requirements+i);
}
void lab_variant_write(FILE *f,const LabProject *p){
 for(size_t i=0;i<p->variants_count;i++){
  const LabVariant *v=p->variants+i;
  fprintf(f,"VARIANT %" PRIu64 " %u ",v->id,v->version);lab_write_string(f,v->name);fputc(' ',f);lab_write_string(f,v->note);fputc('\n',f);
  for(unsigned k=0;k<v->count;k++){fprintf(f,"VARIANT_OVERRIDE %" PRIu64 " %u %" PRIu64 " ",v->id,k,v->parameter[k]);lab_write_string(f,v->expression[k]);fputc('\n',f);}
 }
}
#define UINT(index,field) do{LabId n;if(!lab_parse_id(t->token[index],&n)||n>UINT_MAX)goto bad;field=(unsigned)n;}while(0)
#define ID(index,field) do{if(!lab_parse_id(t->token[index],&field))goto bad;}while(0)
#define REAL(index,field) do{if(!lab_parse_double(t->token[index],&field))goto bad;}while(0)
LabResult lab_requirement_read(LabProject *p,const LabTokens *t){
 if(!strcmp(t->token[0],"REQUIREMENT")&&t->count==20+2*LAB_REQUIREMENT_CASES+3){
  LabRequirement r={0};
  ID(1,r.id);UINT(2,r.version);UINT(3,r.quantity);UINT(4,r.qualifier);UINT(5,r.sense);UINT(6,r.limit_source);REAL(7,r.limit);ID(8,r.limit_material);UINT(9,r.limit_property);REAL(10,r.safety_factor);ID(11,r.target);
  UINT(12,r.axis);UINT(13,r.region);REAL(14,r.x0);REAL(15,r.y0);REAL(16,r.z0);REAL(17,r.x1);REAL(18,r.y1);REAL(19,r.z1);UINT(20,r.count);
  for(unsigned k=0;k<LAB_REQUIREMENT_CASES;k++){ID(21+2*k,r.study[k]);ID(22+2*k,r.evidence[k]);}
  const char *unit=t->token[21+2*LAB_REQUIREMENT_CASES],*name=t->token[22+2*LAB_REQUIREMENT_CASES];
  if(strlen(unit)>=sizeof r.unit||strlen(name)>=sizeof r.name||!lab_name_valid(name))goto bad;
  strcpy(r.unit,unit);strcpy(r.name,name);
  if(p->requirements_count&&r.id<=p->requirements[p->requirements_count-1].id)goto bad;
  return lab_append_requirements(p,&r);
 }
bad:return lab_result(LAB_MALFORMED,0,"invalid requirement record");
}
LabResult lab_variant_read(LabProject *p,const LabTokens *t){
 if(!strcmp(t->token[0],"VARIANT")&&t->count==5){
  LabVariant v={0};ID(1,v.id);UINT(2,v.version);
  if(strlen(t->token[3])>=sizeof v.name||strlen(t->token[4])>=sizeof v.note||!lab_name_valid(t->token[3]))goto bad;
  strcpy(v.name,t->token[3]);strcpy(v.note,t->token[4]);
  if(p->variants_count&&v.id<=p->variants[p->variants_count-1].id)goto bad;
  return lab_append_variants(p,&v);
 }
 if(!strcmp(t->token[0],"VARIANT_OVERRIDE")&&t->count==5&&p->variants_count){
  LabVariant *v=p->variants+p->variants_count-1;LabId id,parameter;unsigned k;
  ID(1,id);UINT(2,k);ID(3,parameter);
  if(id!=v->id||k!=v->count||k>=LAB_VARIANT_OVERRIDES||strlen(t->token[4])>=LAB_EXPR_CAP)goto bad;
  v->parameter[k]=parameter;strcpy(v->expression[k],t->token[4]);v->count++;return lab_result(LAB_OK,id,"override read");
 }
bad:return lab_result(LAB_MALFORMED,0,"invalid variant record");
}
