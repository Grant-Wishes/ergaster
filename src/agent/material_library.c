#include "agent_internal.h"
#include "internal.h"
#include "lab/material_library.h"
#include <inttypes.h>
#include <string.h>

/* Phase 25B: material.library.list / .describe / .apply over lab/material_library.h. */
static void entry_summary(LabJsonWriter *w,const LabLibraryMaterial *m){
 lab_json_write(w,"{\"key\":");lab_json_quote(w,m->key);lab_json_write(w,",\"name\":");lab_json_quote(w,m->name);
 lab_json_write(w,",\"class\":");lab_json_quote(w,lab_material_library_class_name(m->kind));
 lab_json_write(w,",\"basis\":");lab_json_quote(w,lab_material_library_basis_name(m->basis));
 lab_json_write(w,",\"standard\":");lab_json_quote(w,m->standard);lab_json_write(w,"}");
}
static void entry_detail(LabJsonWriter *w,const LabLibraryMaterial *m){
 lab_json_write(w,"{\"key\":");lab_json_quote(w,m->key);lab_json_write(w,",\"name\":");lab_json_quote(w,m->name);
 lab_json_write(w,",\"class\":");lab_json_quote(w,lab_material_library_class_name(m->kind));
 lab_json_write(w,",\"basis\":");lab_json_quote(w,lab_material_library_basis_name(m->basis));
 lab_json_write(w,",\"standard\":");lab_json_quote(w,m->standard);lab_json_write(w,",\"source\":");lab_json_quote(w,m->source);
 lab_json_write(w,",\"notes\":");lab_json_quote(w,m->notes);
 lab_json_write(w,",\"density_kg_m3\":%.17g",m->density);
 if(m->kind==LAB_LIBRARY_FLUID)lab_json_write(w,",\"viscosity_Pa_s\":%.17g,\"reference_temperature_K\":%.17g",m->viscosity,m->minimum_temperature);
 else{
  lab_json_write(w,",\"young_Pa\":%.17g,\"poisson\":%.17g,\"expansion_per_K\":%.17g",m->young,m->poisson,m->expansion);
  lab_json_write(w,",\"ductile\":%s",m->yield>0?"true":"false");
  if(m->yield>0)lab_json_write(w,",\"yield_Pa\":%.17g",m->yield);
  lab_json_write(w,",\"tensile_Pa\":%.17g",m->tensile);if(m->tensile_max>0)lab_json_write(w,",\"tensile_max_Pa\":%.17g",m->tensile_max);
  if(m->elongation>0)lab_json_write(w,",\"elongation\":%.17g",m->elongation);
  lab_json_write(w,",\"validity_K\":[%.17g,%.17g]",m->minimum_temperature,m->maximum_temperature);
 }
 lab_json_write(w,",\"conductivity_W_mK\":%.17g,\"specific_heat_J_kgK\":%.17g",m->conductivity,m->specific_heat);
 lab_json_write(w,",\"temperature_factors\":[");
 for(size_t i=0;i<m->factor_count;i++){if(i)lab_json_write(w,",");lab_json_write(w,"{\"celsius\":%.17g,\"young\":%.17g,\"yield\":%.17g}",m->factors[i].celsius,m->factors[i].young,m->factors[i].yield);}
 lab_json_write(w,"]}");
}
LabResult lab_agent_material_library(LabEditor *e,const char *name,const LabJson *j,unsigned a,LabJsonWriter *w){
 if(!strcmp(name,"material.library.list")){
  double offset=0,limit=32;unsigned n;
  if((n=lab_json_get(j,a,"offset"))&&!lab_json_number(j,n,&offset))return lab_result(LAB_INVALID,0,"offset must be a number");
  if((n=lab_json_get(j,a,"limit"))&&!lab_json_number(j,n,&limit))return lab_result(LAB_INVALID,0,"limit must be a number");
  const char *kind=(n=lab_json_get(j,a,"class"))?lab_json_string(j,n):NULL;
  if(offset<0||limit<1||limit>64)return lab_result(LAB_INVALID,0,"offset >= 0 and limit 1..64 required");
  size_t total=0,emitted=0,skip=(size_t)offset;lab_json_write(w,"{\"items\":[");
  for(size_t i=0;i<lab_material_library_count();i++){
   const LabLibraryMaterial *m=lab_material_library_at(i);if(kind&&strcmp(kind,lab_material_library_class_name(m->kind)))continue;
   if(total++<skip||emitted>=(size_t)limit)continue;
   if(emitted++)lab_json_write(w,",");
   entry_summary(w,m);
  }
  lab_json_write(w,"],\"total\":%zu,\"next_offset\":%zu,\"notice\":\"Library values name their standard and basis; they do not certify a design.\"}",total,skip+emitted);
  return lab_result(LAB_OK,0,"library listed");
 }
 unsigned n=lab_json_get(j,a,"key");const char *key=n?lab_json_string(j,n):NULL;
 const LabLibraryMaterial *m=lab_material_library_find(key);
 if(!m)return lab_result(LAB_NOT_FOUND,0,"unknown library key: material.library.list gives the keys");
 if(!strcmp(name,"material.library.describe")){entry_detail(w,m);return lab_result(LAB_OK,0,"library entry");}
 if(!strcmp(name,"material.library.apply")){
  LabLibraryApplied made;LabResult r=lab_material_library_apply(e,m,&made);if(r.code)return r;
  lab_json_write(w,"{\"key\":");lab_json_quote(w,m->key);
  lab_json_write(w,",\"material\":\"%" PRIu64 "\",\"structural_material\":\"%" PRIu64 "\",\"plastic\":\"%" PRIu64 "\",\"thermal_material\":\"%" PRIu64 "\",\"fluid_medium\":\"%" PRIu64 "\",\"temperature_points\":%zu}",
                 made.material,made.structural,made.plastic,made.thermal,made.medium,made.properties);
  return r;
 }
 return lab_result(LAB_NOT_FOUND,0,"unknown material library tool");
}
