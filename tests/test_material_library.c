/* Phase 25B: the built-in material library (src/core/material_library.c). Every entry is checked for physical consistency
   and for what its records can hold (provenance length, table order); every entry is applied to a fresh project, which must
   validate; undo removes an application; an application inside an open transaction joins it; unknown keys are refused. */
#include "lab/material_library.h"
#include "lab/mechanics.h"
#include "lab/structural.h"
#include "lab/thermal.h"
#include "lab/fluid.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL material library %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static const char *entry;
#define CHECK_ENTRY(x) do{if(!(x)){fprintf(stderr,"FAIL material library %d (%s): %s\n",__LINE__,entry,#x);exit(1);}}while(0)
int main(void){
 size_t n=lab_material_library_count(),metals=0,polymers=0,minerals=0,fluids=0,ductile=0,tables=0;
 CHECK(n>=20);CHECK(!lab_material_library_find("no such material")&&!lab_material_library_find(NULL)&&!lab_material_library_at(n));
 for(size_t i=0;i<n;i++){
  const LabLibraryMaterial *m=lab_material_library_at(i);entry=m->key;
  CHECK_ENTRY(m->key&&*m->key&&m->name&&*m->name&&m->standard&&*m->standard&&m->source&&*m->source&&m->notes&&*m->notes);
  CHECK_ENTRY(lab_material_library_find(m->key)==m);   /* unique keys */
  char provenance[256];int length=snprintf(provenance,sizeof provenance,"Library 1 %s: %s, %s values",m->key,m->standard,lab_material_library_basis_name(m->basis));CHECK_ENTRY(length>0&&length<96);   /* never truncated */
  CHECK_ENTRY(strlen(m->name)<96);
  CHECK_ENTRY(m->density>0&&m->conductivity>0&&m->specific_heat>0);
  for(int c=0;c<3;c++)CHECK_ENTRY(m->color[c]>=0&&m->color[c]<=1);
  switch(m->kind){case LAB_LIBRARY_METAL:metals++;break;case LAB_LIBRARY_POLYMER:polymers++;break;case LAB_LIBRARY_MINERAL:minerals++;break;case LAB_LIBRARY_FLUID:fluids++;break;}
  if(m->kind==LAB_LIBRARY_FLUID){CHECK_ENTRY(m->viscosity>0&&m->minimum_temperature>0&&!m->young&&!m->yield&&!m->factor_count);continue;}
  CHECK_ENTRY(m->young>1e8&&m->young<1e12&&m->poisson>0&&m->poisson<.5&&m->expansion>0&&m->expansion<2e-4);
  CHECK_ENTRY(m->tensile>0&&(m->tensile_max==0||m->tensile_max>m->tensile));
  CHECK_ENTRY(m->yield==0||(m->yield<=m->tensile&&m->yield>m->young*1e-5));
  CHECK_ENTRY(m->elongation>=0&&m->elongation<5);   /* polymers can exceed 100 % at break */
  CHECK_ENTRY(m->minimum_temperature>0&&m->minimum_temperature<m->maximum_temperature);
  CHECK_ENTRY(m->kind==LAB_LIBRARY_METAL||m->yield==0);   /* J2 data only for metals */
  if(m->yield>0)ductile++;
  if(m->factor_count){tables++;CHECK_ENTRY(m->factor_count<=64&&m->factors[0].young==1&&m->factors[0].yield==1);
   for(size_t k=0;k<m->factor_count;k++){CHECK_ENTRY(m->factors[k].young>0&&m->factors[k].young<=1&&m->factors[k].yield>0&&m->factors[k].yield<=1);if(k)CHECK_ENTRY(m->factors[k].celsius>m->factors[k-1].celsius);}}
 }
 CHECK(metals>=10&&polymers>=4&&minerals>=2&&fluids>=2&&ductile>=8&&tables>=2);
 /* every entry applies to a fresh project, which validates; the records carry the source */
 for(size_t i=0;i<n;i++){
  const LabLibraryMaterial *m=lab_material_library_at(i);entry=m->key;LabEditor *e=lab_editor_create();CHECK(e);
  LabLibraryApplied made;LabResult r=lab_material_library_apply(e,m,&made);
  if(r.code)fprintf(stderr,"%s: %s\n",m->key,r.message);
  CHECK_ENTRY(!r.code&&!lab_in_transaction(e));
  const LabProject *p=lab_project(e);
  if(m->kind==LAB_LIBRARY_FLUID){
   CHECK_ENTRY(made.medium&&!made.material&&lab_fluid_medium_count(p)==1);
   const LabFluidMedium *f=lab_fluid_medium_at(p,0);CHECK_ENTRY(f->density==m->density&&f->viscosity==m->viscosity&&!strncmp(f->provenance,"Library ",8));
  }else{
   CHECK_ENTRY(made.material&&made.structural&&made.thermal&&!made.medium);
   CHECK_ENTRY((made.plastic!=0)==(m->yield>0));
   CHECK_ENTRY(made.properties==m->factor_count*(m->yield>0?2:1));
   CHECK_ENTRY(lab_structural_plastic_count(p)==(m->yield>0?1u:0u)&&lab_structural_property_count(p)==made.properties);
   const LabStructuralMaterial *s=lab_structural_material(p,made.structural);CHECK_ENTRY(s&&s->young==m->young&&s->poisson==m->poisson&&strstr(s->provenance,m->key));
   if(made.plastic){const LabStructuralPlastic *pl=lab_structural_plastic_at(p,0);CHECK_ENTRY(pl->yield==m->yield&&pl->hardening==m->young/100&&pl->plastic_limit>0&&pl->plastic_limit<=.05);}
  }
  CHECK_ENTRY(!lab_undo(e).code);p=lab_project(e);
  CHECK_ENTRY(lab_fluid_medium_count(p)==0&&lab_structural_plastic_count(p)==0&&lab_structural_property_count(p)==0);
  lab_editor_destroy(e);
 }
 /* two applications are two independent materials; one inside an open transaction joins it and leaves it open */
 {LabEditor *e=lab_editor_create();CHECK(e);const LabLibraryMaterial *m=lab_material_library_find("S355JR");CHECK(m&&m->factor_count);
  LabLibraryApplied a,b;CHECK(!lab_material_library_apply(e,m,&a).code&&!lab_material_library_apply(e,m,&b).code&&a.structural!=b.structural&&a.material!=b.material);
  CHECK(lab_structural_property_count(lab_project(e))==2*a.properties);
  CHECK(!lab_begin(e).code);LabLibraryApplied c;CHECK(!lab_material_library_apply(e,lab_material_library_find("water-20C"),&c).code&&c.medium&&lab_in_transaction(e));
  CHECK(!lab_rollback(e).code&&lab_fluid_medium_count(lab_project(e))==0);
  CHECK(lab_material_library_apply(e,NULL,&c).code==LAB_INVALID);
  lab_editor_destroy(e);}
 printf("material library: %zu entries (%zu metals, %zu polymers, %zu minerals, %zu fluids; %zu with J2 data, %zu with temperature tables): consistency, application, undo, transactions PASS\n",n,metals,polymers,minerals,fluids,ductile,tables);
 return 0;
}
