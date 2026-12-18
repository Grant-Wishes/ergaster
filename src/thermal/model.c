#include "internal.h"
#include "lab/thermal.h"
#include <math.h>
#include <string.h>
#define ACCESS(n,table,t,k) \
 size_t lab_##n##_count(const LabProject *p){return p?p->table##_count:0;} \
 const t *lab_##n##_at(const LabProject *p,size_t i){return p&&i<p->table##_count?p->table+i:NULL;} \
 const t *lab_##n(const LabProject *p,LabId id){const LabIndexEntry *v=lab_index(p,id);return v&&v->kind==k?p->table+v->index:NULL;}
ACCESS(thermal_material,thermal_materials,LabThermalMaterial,LAB_ID_TMAT)
ACCESS(thermal_node,thermal_nodes,LabThermalNode,LAB_ID_TNODE)
ACCESS(thermal_connection,thermal_connections,LabThermalConnection,LAB_ID_TCONNECTION)
ACCESS(thermal_boundary,thermal_boundaries,LabThermalBoundary,LAB_ID_TBOUNDARY)
ACCESS(thermal_coupling,thermal_couplings,LabThermalCoupling,LAB_ID_TCOUPLING)
ACCESS(thermal_settings,thermal_settings,LabThermalSettings,LAB_ID_TSETTINGS)
ACCESS(thermal_phase,thermal_phases,LabThermalPhase,LAB_ID_TPHASE)
#undef ACCESS
LabThermalSettings lab_thermal_defaults(void){return (LabThermalSettings){.version=1,.solver_version=1,.coupling_version=1,.iterations=4096,.interval=.05,.tolerance=1e-10};}
static bool quantity(double x,double lo,double hi){return isfinite(x)&&x>=lo&&x<=hi;}
LabResult lab_thermal_capacity(const LabProject *p,LabCadCache *cad,const LabThermalNode *n,double *capacity,bool *analytic){
    if(!p||!n||!capacity||!analytic)return lab_result(LAB_INVALID,0,"invalid thermal capacity query");
    *capacity=0;*analytic=false;
    if(n->policy==LAB_THERMAL_MANUAL){*capacity=n->capacity;*analytic=true;return lab_result(LAB_OK,n->id,"manual capacity J/K");}
    LabId material=lab_entity_material(p,n->entity);const LabThermalMaterial *m=NULL;
    for(size_t i=0;i<p->thermal_materials_count;i++)if(p->thermal_materials[i].material==material)m=p->thermal_materials+i;
    if(!m||!cad)return lab_result(LAB_REFERENCE_MISSING,n->id,"derived thermal mass requires evaluated Part and material specific heat");
    LabRigidBodyDefinition body={.entity=n->entity,.version=1,.motion=LAB_DYNAMIC,.mass_policy=LAB_MASS_AUTO};
    LabMassProperties mass;LabResult r=lab_mass_properties(p,cad,&body,&mass);if(r.code)return r;
    *capacity=mass.mass*m->specific_heat;*analytic=mass.analytic;
    if(!quantity(*capacity,1e-12,1e18))return lab_result(LAB_EVALUATION,n->id,"derived heat capacity outside supported range");
    return lab_result(LAB_OK,n->id,"capacity derived from evaluated geometry density and specific heat");
}
LabResult lab_thermal_validate(const LabProject *p){
#define CHECK(x,id,msg) do{if(!(x))return lab_result(LAB_INVALID,id,msg);}while(0)
#define VERSION(v,id) do{if((v)!=1)return lab_result(LAB_VERSION,id,"unsupported thermal model/solver version");}while(0)
    CHECK(p->thermal_nodes_count<=4096,0,"thermal node limit 4096 exceeded");
    for(size_t i=0;i<p->thermal_materials_count;i++){
        const LabThermalMaterial *v=p->thermal_materials+i;VERSION(v->version,v->id);
        CHECK(lab_material(p,v->material)&&lab_name_valid(v->provenance),v->id,"thermal material needs material and provenance");
        CHECK(quantity(v->specific_heat,1e-9,1e9)&&quantity(v->conductivity,0,1e9)&&quantity(v->emissivity,0,1)&&quantity(v->minimum_temperature,.001,1e6)&&quantity(v->maximum_temperature,v->minimum_temperature,1e6),v->id,"invalid thermal material SI properties or validity range");
        for(size_t j=0;j<i;j++)CHECK(p->thermal_materials[j].material!=v->material,v->id,"duplicate thermal material extension");
    }
    for(size_t i=0;i<p->thermal_nodes_count;i++){
        const LabThermalNode *v=p->thermal_nodes+i;VERSION(v->version,v->id);
        CHECK(lab_name_valid(v->name)&&v->policy<=LAB_THERMAL_DERIVED&&(!v->entity||lab_entity(p,v->entity))&&(v->policy!=LAB_THERMAL_DERIVED||v->entity),v->id,"invalid thermal node owner/name/policy");
        CHECK(quantity(v->capacity,v->policy==LAB_THERMAL_MANUAL?1e-12:0,1e18)&&quantity(v->initial_temperature,.001,1e6)&&quantity(v->maximum_temperature,v->initial_temperature,1e6),v->id,"invalid thermal capacity or kelvin temperatures");
        /* Multiple manual nodes per Part (e.g. winding/case) are intentional.
           Multiple derived full-Part capacities would double count its mass. */
        if(v->policy==LAB_THERMAL_DERIVED)for(size_t j=0;j<i;j++)CHECK(p->thermal_nodes[j].entity!=v->entity||p->thermal_nodes[j].policy!=LAB_THERMAL_DERIVED,v->id,"duplicate whole-Part derived thermal mass");
    }
    for(size_t i=0;i<p->thermal_connections_count;i++){
        const LabThermalConnection *v=p->thermal_connections+i;
        CHECK(v->a!=v->b&&lab_thermal_node(p,v->a)&&lab_thermal_node(p,v->b)&&v->type<=LAB_THERMAL_INSULATED&&quantity(v->conductance,0,1e12),v->id,"invalid thermal connection");
        CHECK(v->type!=LAB_THERMAL_CONDUCTANCE||v->conductance>0,v->id,"finite conduction requires positive W/K; use insulated for disconnected");
    }
    for(size_t i=0;i<p->thermal_boundaries_count;i++){
        const LabThermalBoundary *v=p->thermal_boundaries+i;
        CHECK(lab_thermal_node(p,v->node)&&v->type<=LAB_THERMAL_RADIATION&&quantity(v->power,-1e15,1e15)&&quantity(v->temperature,0,1e6)&&quantity(v->coefficient,0,1e9)&&quantity(v->area,0,1e12),v->id,"invalid thermal boundary");
        if(v->type!=LAB_THERMAL_HEAT)CHECK(v->temperature>=.001,v->id,"boundary temperature must be positive kelvin");
        if(v->type==LAB_THERMAL_CONVECTION)CHECK(v->area>0&&v->coefficient>0&&v->area*v->coefficient<=1e15,v->id,"convection requires positive h and area");
        if(v->type==LAB_THERMAL_RADIATION)CHECK(v->area>0&&v->coefficient>=0&&v->coefficient<=1,v->id,"radiation requires positive area and emissivity in [0,1]");
        if(v->type==LAB_THERMAL_FIXED)for(size_t j=0;j<i;j++)CHECK(p->thermal_boundaries[j].node!=v->node||p->thermal_boundaries[j].type!=LAB_THERMAL_FIXED,v->id,"duplicate fixed-temperature boundary");
    }
    for(size_t i=0;i<p->thermal_couplings_count;i++){
        const LabThermalCoupling *v=p->thermal_couplings+i;VERSION(v->version,v->id);const LabElectricalDevice *d=lab_device(p,v->device);
        CHECK(lab_thermal_node(p,v->node)&&d&&(d->type==LAB_E_RESISTOR||d->type==LAB_E_MOTOR||d->type==LAB_E_BATTERY),v->id,"heat coupling requires resistor, motor or battery and a thermal node");
        CHECK(quantity(v->alpha,-1,1)&&quantity(v->reference_temperature,.001,1e6)&&quantity(v->minimum_temperature,.001,v->reference_temperature)&&quantity(v->maximum_temperature,v->reference_temperature,1e6),v->id,"invalid resistance coefficient or validity temperatures");
        CHECK(1+v->alpha*(v->minimum_temperature-v->reference_temperature)>0&&1+v->alpha*(v->maximum_temperature-v->reference_temperature)>0,v->id,"resistance must remain positive across declared validity range");
        for(size_t j=0;j<i;j++)CHECK(p->thermal_couplings[j].device!=v->device,v->id,"electrical heat must have exactly one owner");
    }
    CHECK(p->thermal_settings_count<=1,0,"multiple thermal configurations");
    for(size_t i=0;i<p->thermal_settings_count;i++){
        const LabThermalSettings *v=p->thermal_settings+i;VERSION(v->version,v->id);VERSION(v->solver_version,v->id);VERSION(v->coupling_version,v->id);
        CHECK(v->coupling_mode<=1&&v->aitken<=1&&(!v->coupling_mode||(v->coupling_iterations>=2&&v->coupling_iterations<=128&&quantity(v->coupling_tolerance,1e-12,1e-2)&&quantity(v->relaxation,.01,1)))&&v->iterations>0&&v->iterations<=20000&&quantity(v->interval,1e-5,10)&&quantity(v->tolerance,1e-13,1e-5),v->id,"invalid thermal solver settings");
    }
    for(size_t i=0;i<p->thermal_phases_count;i++){
        const LabThermalPhase *v=p->thermal_phases+i;VERSION(v->version,v->id);bool thermal=false;
        for(size_t j=0;j<p->thermal_materials_count;j++)thermal|=p->thermal_materials[j].material==v->material;
        CHECK(lab_material(p,v->material)&&thermal,v->id,"phase change needs a material with a thermal material");
        CHECK(quantity(v->solidus,.001,1e6)&&quantity(v->liquidus,v->solidus+.01,1e6)&&quantity(v->latent_heat,1,1e9),v->id,"phase change needs 0 < solidus, liquidus >= solidus + 0.01 K, latent heat 1 J/kg to 1e9 J/kg");
        for(size_t j=0;j<i;j++)CHECK(p->thermal_phases[j].material!=v->material,v->id,"one phase change per material");
    }
    return lab_result(LAB_OK,0,"thermal definitions valid");
#undef VERSION
#undef CHECK
}
const LabThermalPhase *lab_thermal_phase_of(const LabProject *p,LabId material){for(size_t i=0;i<p->thermal_phases_count;i++)if(p->thermal_phases[i].material==material)return p->thermal_phases+i;return NULL;}
LabResult lab_thermal_mutate(LabProject *p,const LabCommand *c){
    LabId id=c->id;
    if(c->kind==LAB_DELETE_THERMAL){
#define DEL(table) for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){memmove(p->table+i,p->table+i+1,(p->table##_count-i-1)*sizeof *p->table);p->table##_count--;return lab_result(LAB_OK,id,"thermal record deleted");}
        DEL(thermal_materials) DEL(thermal_nodes) DEL(thermal_connections) DEL(thermal_boundaries) DEL(thermal_couplings) DEL(thermal_settings) DEL(thermal_phases)
#undef DEL
        return lab_result(LAB_NOT_FOUND,id,"thermal record not found");
    }
    if(!id&&p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
#define SET(kind,table,field,type) case kind:{type v=c->field;if(id){for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){v.id=id;p->table[i]=v;return lab_result(LAB_OK,id,"thermal record edited");}return lab_result(LAB_NOT_FOUND,id,"thermal record missing");}v.id=p->next_id++;LabResult r=lab_append_##table(p,&v);r.id=v.id;return r;}
    switch(c->kind){
        SET(LAB_SET_THERMAL_MATERIAL,thermal_materials,thermal_material,LabThermalMaterial)
        SET(LAB_SET_THERMAL_NODE,thermal_nodes,thermal_node,LabThermalNode)
        SET(LAB_SET_THERMAL_CONNECTION,thermal_connections,thermal_connection,LabThermalConnection)
        SET(LAB_SET_THERMAL_BOUNDARY,thermal_boundaries,thermal_boundary,LabThermalBoundary)
        SET(LAB_SET_THERMAL_COUPLING,thermal_couplings,thermal_coupling,LabThermalCoupling)
        SET(LAB_CONFIGURE_THERMAL,thermal_settings,thermal_settings,LabThermalSettings)
        SET(LAB_SET_THERMAL_PHASE,thermal_phases,thermal_phase,LabThermalPhase)
        default:return lab_result(LAB_INVALID,id,"unknown thermal command");
    }
#undef SET
}
