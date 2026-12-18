#include "internal.h"
#include "lab/fluid.h"
#include "lab/thermal_fem.h"
#include <math.h>
#include <string.h>
#define ACCESS(n,table,t,k) \
 size_t lab_##n##_count(const LabProject *p){return p?p->table##_count:0;} \
 const t *lab_##n##_at(const LabProject *p,size_t i){return p&&i<p->table##_count?p->table+i:NULL;} \
 const t *lab_##n(const LabProject *p,LabId id){const LabIndexEntry *v=lab_index(p,id);return v&&v->kind==k?p->table+v->index:NULL;}
ACCESS(fluid_medium,fluid_mediums,LabFluidMedium,LAB_ID_FMEDIUM)
ACCESS(fluid_node,fluid_nodes,LabFluidNode,LAB_ID_FNODE)
ACCESS(fluid_component,fluid_components,LabFluidComponent,LAB_ID_FCOMPONENT)
ACCESS(fluid_study,fluid_studys,LabFluidStudy,LAB_ID_FSTUDY)
ACCESS(fluid_bc,fluid_bcs,LabFluidBC,LAB_ID_FBC)
ACCESS(fluid_interface,fluid_interfaces,LabFluidInterface,LAB_ID_FINTERFACE)
#undef ACCESS
LabResult lab_fluid_mutate(LabProject *p,const LabCommand *c){LabId id=c->id;
if(c->kind==LAB_DELETE_FLUID){
#define DEL(table) for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){memmove(p->table+i,p->table+i+1,(p->table##_count-i-1)*sizeof *p->table);p->table##_count--;return lab_result(LAB_OK,id,"fluid record deleted");}
DEL(fluid_mediums) DEL(fluid_nodes) DEL(fluid_components) DEL(fluid_studys) DEL(fluid_bcs) DEL(fluid_interfaces)
#undef DEL
return lab_result(LAB_NOT_FOUND,id,"fluid record missing");}
if(!id&&p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
#define SET(kind,table,field,type) case kind:{type v=c->field;if(id){for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){v.id=id;p->table[i]=v;return lab_result(LAB_OK,id,"fluid record edited");}return lab_result(LAB_NOT_FOUND,id,"fluid record missing");}v.id=p->next_id++;LabResult r=lab_append_##table(p,&v);r.id=v.id;return r;}
switch(c->kind){
SET(LAB_SET_FLUID_MEDIUM,fluid_mediums,fluid_medium,LabFluidMedium)
SET(LAB_SET_FLUID_NODE,fluid_nodes,fluid_node,LabFluidNode)
SET(LAB_SET_FLUID_COMPONENT,fluid_components,fluid_component,LabFluidComponent)
SET(LAB_SET_FLUID_STUDY,fluid_studys,fluid_study,LabFluidStudy)
SET(LAB_SET_FLUID_BC,fluid_bcs,fluid_bc,LabFluidBC)
SET(LAB_SET_FLUID_INTERFACE,fluid_interfaces,fluid_interface,LabFluidInterface)
default:return lab_result(LAB_INVALID,id,"unknown fluid command");}
#undef SET
}
LabFluidStudy lab_fluid_defaults(void){return (LabFluidStudy){.version=1,.nx=32,.ny=32,.iterations=4000,.width=1,.height=1,.depth=1,.dt=.001,.tolerance=1e-9,.temperature=293.15,.name="CFD study",.turbulent_k=.001,.turbulent_omega=1,.turbulent_prandtl=.9,.k_floor=1e-12,.omega_floor=1e-10,.turbulence_relaxation=1,.turbulence_tolerance=1e-6,.yplus_limit=2,.gas_gamma=1.4,.gas_constant=287.05,.reference_pressure=101325,.compressible_cfl=.4};}
static bool range(double x,double lo,double hi){return isfinite(x)&&x>=lo&&x<=hi;}
LabResult lab_fluid_validate(const LabProject *p){
#define CHECK(x,id,msg) do{if(!(x))return lab_result(LAB_INVALID,id,msg);}while(0)
 CHECK(p->fluid_nodes_count<=1024&&p->fluid_components_count<=1024&&p->fluid_studys_count<=32,0,"fluid limits: 1024 nodes/components, 32 studies");
 for(size_t i=0;i<p->fluid_mediums_count;i++){const LabFluidMedium *v=p->fluid_mediums+i;CHECK(v->version==1&&lab_name_valid(v->name)&&lab_name_valid(v->provenance)&&range(v->density,1e-6,1e6)&&range(v->viscosity,1e-12,1e6)&&range(v->specific_heat,1e-6,1e9)&&range(v->conductivity,0,1e6)&&range(v->temperature,.001,1e6),v->id,"invalid incompressible medium SI properties/version");}
 for(size_t i=0;i<p->fluid_nodes_count;i++){const LabFluidNode *v=p->fluid_nodes+i;CHECK(lab_fluid_medium(p,v->medium)&&(!v->thermal_node||lab_thermal_node(p,v->thermal_node)),v->id,"fluid medium/thermal reference missing");CHECK(v->type<=2&&lab_name_valid(v->name)&&range(v->pressure,-1e12,1e12)&&range(v->elevation,-1e6,1e6)&&range(v->volume,1e-12,1e9)&&range(v->area,1e-12,1e9)&&range(v->temperature,.001,1e6)&&range(v->conductance,0,1e12)&&range(v->power,-1e12,1e12),v->id,"invalid fluid node/tank parameters");}
 for(size_t i=0;i<p->fluid_nodes_count;i++){const LabFluidNode *v=p->fluid_nodes+i;CHECK(v->type!=1||(!v->thermal_node&&v->conductance==0&&v->power==0),v->id,"infinite reservoirs prescribe temperature; put heat exchange on a finite node");}
 for(size_t i=0;i<p->fluid_components_count;i++){const LabFluidComponent *v=p->fluid_components+i;const LabFluidNode *a=lab_fluid_node(p,v->a),*b=lab_fluid_node(p,v->b);CHECK(a&&b&&a!=b&&a->medium==b->medium,v->id,"component requires distinct nodes of identical medium");CHECK(v->type<=3&&lab_name_valid(v->name)&&range(v->length,0,1e9)&&range(v->diameter,1e-9,1e5)&&range(v->roughness,0,v->diameter)&&range(v->loss,0,1e15)&&range(v->opening,0,1)&&range(v->pressure,-1e12,1e12)&&range(v->curve,0,1e30),v->id,"invalid fluid component SI values");CHECK(v->type!=0||v->length>0,v->id,"pipe length must be positive");CHECK(v->type!=1||v->loss>0,v->id,"minor loss K must be positive");CHECK(v->type!=2||v->loss>0,v->id,"valve K must be positive");}
 for(size_t i=0;i<p->fluid_studys_count;i++){const LabFluidStudy *v=p->fluid_studys+i;CHECK(v->version==1&&lab_fluid_medium(p,v->medium)&&(!v->obstacle||lab_entity(p,v->obstacle))&&lab_name_valid(v->name),v->id,"invalid CFD study references/version");CHECK((v->nz==0||(v->nz>=4&&v->nz<=128&&(size_t)v->nx*v->ny*v->nz<=2097152))&&v->advection<=1&&range(v->w,-1e6,1e6)&&range(v->az,-1e9,1e9)&&v->nx>=4&&v->nx<=256&&v->ny>=4&&v->ny<=256&&v->iterations>0&&v->iterations<=100000&&range(v->x,-1e9,1e9)&&range(v->y,-1e9,1e9)&&range(v->z,-1e9,1e9)&&range(v->width,1e-9,1e6)&&range(v->height,1e-9,1e6)&&range(v->depth,1e-9,1e6)&&range(v->dt,1e-12,1e6)&&range(v->tolerance,1e-12,1e-3)&&range(v->temperature,.001,1e6)&&range(v->u,-1e6,1e6)&&range(v->v,-1e6,1e6)&&range(v->ax,-1e9,1e9)&&range(v->ay,-1e9,1e9),v->id,"invalid bounded 2D CFD grid/settings");}
 for(size_t i=0;i<p->fluid_studys_count;i++){
  const LabFluidStudy *v=p->fluid_studys+i;
  CHECK(v->flow_model<=2,v->id,"unsupported CFD flow model");
  const double values[]={v->turbulent_k,v->turbulent_omega,v->turbulent_prandtl,v->k_floor,v->omega_floor,v->turbulence_relaxation,v->turbulence_tolerance,v->yplus_limit,v->gas_gamma,v->gas_constant,v->reference_pressure,v->compressible_cfl};
  for(size_t k=0;k<sizeof values/sizeof *values;k++)CHECK(isfinite(values[k])&&values[k]>=0,v->id,"nonfinite/negative advanced CFD setting");
  if(v->flow_model==1)CHECK(range(v->turbulent_k,1e-20,1e12)&&range(v->turbulent_omega,1e-20,1e15)&&range(v->turbulent_prandtl,.1,10)&&range(v->k_floor,1e-20,v->turbulent_k)&&range(v->omega_floor,1e-20,v->turbulent_omega)&&range(v->turbulence_relaxation,.01,1)&&range(v->turbulence_tolerance,1e-12,1e-2)&&range(v->yplus_limit,.1,5),v->id,"invalid wall-resolved SST controls");
  if(v->flow_model==2)CHECK(range(v->gas_gamma,1.01,2)&&range(v->gas_constant,1,1e5)&&range(v->reference_pressure,1e-3,1e12)&&range(v->compressible_cfl,.001,.5),v->id,"invalid ideal-gas/CFL settings");
 }
 for(size_t i=0;i<p->fluid_bcs_count;i++){const LabFluidBC *v=p->fluid_bcs+i;CHECK(lab_fluid_study(p,v->study)&&(!v->thermal_node||lab_thermal_node(p,v->thermal_node))&&v->face<(lab_fluid_study(p,v->study)->nz?6u:4u)&&v->type<=4&&v->thermal<=3,v->id,"invalid CFD boundary reference/type");CHECK(v->type!=4||v->thermal==0,v->id,"periodic boundary cannot prescribe external thermal flux");CHECK(v->thermal!=3||v->thermal_node,v->id,"solid boundary requires thermal node");CHECK(range(v->w,-1e6,1e6)&&range(v->u,-1e6,1e6)&&range(v->v,-1e6,1e6)&&range(v->pressure,-1e12,1e12)&&range(v->temperature,.001,1e6)&&range(v->flux,-1e12,1e12)&&range(v->coefficient,0,1e12),v->id,"invalid CFD boundary SI values");for(size_t j=0;j<i;j++)CHECK(p->fluid_bcs[j].study!=v->study||p->fluid_bcs[j].face!=v->face,v->id,"duplicate CFD boundary face");}
 for(size_t i=0;i<p->fluid_interfaces_count;i++){
  const LabFluidInterface *v=p->fluid_interfaces+i;const LabFluidStudy *s=lab_fluid_study(p,v->study);
  const LabStructuralRegion *region=lab_structural_region(p,v->region);const LabThermalFemStudy *thermal=v->mode?lab_thermal_fem_study(p,v->target):NULL;
  CHECK(s&&region&&lab_name_valid(v->name)&&v->mode<=1&&v->face<(s->nz?6u:4u)&&v->role<=2&&v->pressure<=1&&v->shear<=1&&range(v->tolerance,1e-12,.01)&&range(v->reference_pressure,0,1e12),v->id,"invalid fluid interface definition");
  CHECK(v->mode?(thermal&&thermal->mesh_study==region->study):(lab_structural_study(p,v->target)&&v->target==region->study),v->id,"fluid interface target/region mismatch");
  CHECK(lab_feature(p,v->generator)&&lab_feature(p,v->generator)->part==region->part&&(!v->element||lab_cad_face_element(p,v->element)),v->id,"fluid interface semantic CAD references missing");
  CHECK(v->mode||v->pressure||v->shear,v->id,"load transfer selects pressure and/or shear");
 }
#undef CHECK
 return lab_result(LAB_OK,0,"fluid definitions valid");
}
