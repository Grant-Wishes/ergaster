#include "lab/thermal_fem.h"
#include "internal.h"
#include <math.h>
#include <string.h>
#define ACCESS(n,table,t,k) size_t lab_thermal_fem_##n##_count(const LabProject *p){return p?p->table##_count:0;} const t *lab_thermal_fem_##n##_at(const LabProject *p,size_t i){return p&&i<p->table##_count?p->table+i:NULL;} const t *lab_thermal_fem_##n(const LabProject *p,LabId id){const LabIndexEntry *v=lab_index(p,id);return v&&v->kind==k?p->table+v->index:NULL;}
ACCESS(study,thermal_fem_studys,LabThermalFemStudy,LAB_ID_TFSTUDY)
ACCESS(bc,thermal_fem_bcs,LabThermalFemBC,LAB_ID_TFBC)
#undef ACCESS
LabResult lab_thermal_fem_mutate(LabProject *p,const LabCommand *c){
 if(c->kind==LAB_DELETE_THERMAL_FEM){
#define DEL(table) for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==c->id){memmove(p->table+i,p->table+i+1,(p->table##_count-i-1)*sizeof *p->table);p->table##_count--;return lab_result(LAB_OK,c->id,"thermal FEM record deleted");}
 DEL(thermal_fem_studys) DEL(thermal_fem_bcs)
#undef DEL
 return lab_result(LAB_NOT_FOUND,c->id,"thermal FEM record missing");}
 if(!c->id&&p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
#define SET(kind,table,field,t) case kind:{t v=c->field;if(c->id){for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==c->id){v.id=c->id;p->table[i]=v;return lab_result(LAB_OK,c->id,"thermal FEM edited");}return lab_result(LAB_NOT_FOUND,c->id,"thermal FEM record missing");}v.id=p->next_id++;LabResult r=lab_append_##table(p,&v);r.id=v.id;return r;}
 switch(c->kind){SET(LAB_SET_THERMAL_FEM_STUDY,thermal_fem_studys,thermal_fem_study,LabThermalFemStudy) SET(LAB_SET_THERMAL_FEM_BC,thermal_fem_bcs,thermal_fem_bc,LabThermalFemBC) default:return lab_result(LAB_INVALID,c->id,"unknown thermal FEM command");}
#undef SET
}
static bool quantity(double v,double low,double high){return isfinite(v)&&v>=low&&v<=high;}
LabResult lab_thermal_fem_validate(const LabProject *p){
#define CHECK(v,id,text) if(!(v))return lab_result(LAB_INVALID,id,text)
 CHECK(p->thermal_fem_studys_count<=128,0,"thermal FEM study limit");
 for(size_t i=0;i<p->thermal_fem_studys_count;i++){const LabThermalFemStudy *v=p->thermal_fem_studys+i;CHECK(v->version==1&&v->type<=1&&v->steps>=1&&v->steps<=10000&&v->iterations>=1&&v->iterations<=100000&&lab_name_valid(v->name)&&lab_structural_study(p,v->mesh_study),v->id,"invalid thermal FEM settings/mesh study");CHECK(quantity(v->dt,1e-9,1e9)&&quantity(v->initial_temperature,.001,1e6)&&quantity(v->tolerance,1e-12,1e-3)&&quantity(v->source,-1e15,1e15),v->id,"invalid thermal FEM SI parameters");}
 for(size_t i=0;i<p->thermal_fem_bcs_count;i++){const LabThermalFemBC *v=p->thermal_fem_bcs+i;const LabThermalFemStudy *s=lab_thermal_fem_study(p,v->study);const LabStructuralRegion *r=lab_structural_region(p,v->region);CHECK(s&&r&&r->study==s->mesh_study&&v->selector<=2&&v->role<=2&&v->axis<=2&&v->type<=2,v->id,"thermal FEM boundary reference/type invalid");CHECK(quantity(v->coordinate,-1e9,1e9)&&quantity(v->tolerance,1e-12,1e3)&&quantity(v->temperature,.001,1e6)&&quantity(v->flux,-1e15,1e15)&&quantity(v->coefficient,0,1e12),v->id,"invalid thermal FEM boundary SI values");if(v->selector==0){const LabFeature *f=lab_feature(p,v->generator);CHECK(f&&f->part==r->part&&(!v->element||lab_cad_face_element(p,v->element)),v->id,"thermal FEM semantic reference missing");}}
#undef CHECK
 return lab_result(LAB_OK,0,"thermal FEM definitions valid");
}
