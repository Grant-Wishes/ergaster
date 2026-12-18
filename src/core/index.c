#include "internal.h"
#include <stdlib.h>
#include <string.h>
static size_t hash_id(LabId id) {
    id^=id>>30;id*=UINT64_C(0xbf58476d1ce4e5b9);id^=id>>27;id*=UINT64_C(0x94d049bb133111eb);id^=id>>31;return (size_t)id;
}
const LabIndexEntry *lab_index(const LabProject *p,LabId id) {
    if(!p || !id || !p->index_capacity) return NULL;
    size_t slot=hash_id(id)&(p->index_capacity-1);
    while(p->index[slot].id) { if(p->index[slot].id==id) return &p->index[slot];slot=(slot+1)&(p->index_capacity-1); }
    return NULL;
}
LabResult lab_reindex(LabProject *p) {
    free(p->index);p->index=NULL;p->index_capacity=0;
    size_t total=0;
#define COUNT(name,type) total+=p->name##_count;
    LAB_TABLES(COUNT)
#undef COUNT
    total-=p->components_count;
    if(!total) return lab_result(LAB_OK,0,"empty index");
    size_t capacity=16;while(capacity<total*2) capacity*=2;
    p->index=calloc(capacity,sizeof *p->index);
    if(!p->index) return lab_result(LAB_OOM,0,"ID index allocation failed");
    p->index_capacity=capacity;
#define INSERT(table,k) for(size_t i=0;i<p->table##_count;i++) { \
    LabId id=p->table[i].id; if(!id || id>=p->next_id) return lab_result(LAB_INVARIANT,id,"invalid allocator/reference ID"); \
    size_t slot=hash_id(id)&(capacity-1); while(p->index[slot].id) { if(p->index[slot].id==id) return lab_result(LAB_INVARIANT,id,"duplicate stable ID");slot=(slot+1)&(capacity-1); } \
    p->index[slot]=(LabIndexEntry){.id=id,.kind=k,.index=i,.component={SIZE_MAX,SIZE_MAX,SIZE_MAX}}; }
    INSERT(entities,LAB_ID_ENTITY) INSERT(graphs,LAB_ID_GRAPH) INSERT(nodes,LAB_ID_NODE)
    INSERT(ports,LAB_ID_PORT) INSERT(connections,LAB_ID_CONNECTION) INSERT(parameters,LAB_ID_PARAMETER)
    INSERT(features,LAB_ID_FEATURE) INSERT(elements,LAB_ID_ELEMENT) INSERT(constraints,LAB_ID_CONSTRAINT)
INSERT(materials,LAB_ID_MATERIAL) INSERT(material_pairs,LAB_ID_PAIR) INSERT(material_links,LAB_ID_MATERIAL_LINK)
    INSERT(bodies,LAB_ID_BODY) INSERT(colliders,LAB_ID_COLLIDER) INSERT(joints,LAB_ID_JOINT) INSERT(actuators,LAB_ID_ACTUATOR) INSERT(settings,LAB_ID_SETTINGS)
    INSERT(enets,LAB_ID_ENET) INSERT(devices,LAB_ID_DEVICE) INSERT(terminals,LAB_ID_TERMINAL) INSERT(symbols,LAB_ID_SYMBOL) INSERT(wires,LAB_ID_WIRE)
    INSERT(controllers,LAB_ID_CONTROLLER) INSERT(pins,LAB_ID_PIN) INSERT(signals,LAB_ID_SIGNAL) INSERT(logic,LAB_ID_LOGIC) INSERT(sensors,LAB_ID_SENSOR) INSERT(esettings,LAB_ID_ESETTINGS)
    INSERT(thermal_materials,LAB_ID_TMAT) INSERT(thermal_nodes,LAB_ID_TNODE) INSERT(thermal_connections,LAB_ID_TCONNECTION) INSERT(thermal_boundaries,LAB_ID_TBOUNDARY) INSERT(thermal_couplings,LAB_ID_TCOUPLING) INSERT(thermal_settings,LAB_ID_TSETTINGS) INSERT(structural_boundaries,LAB_ID_SBOUNDARY) INSERT(structural_submodels,LAB_ID_SSUBMODEL) INSERT(structural_sections,LAB_ID_SSECTION) INSERT(structural_idealizations,LAB_ID_SIDEALIZATION) INSERT(structural_materials,LAB_ID_SMATERIAL) INSERT(structural_studies,LAB_ID_SSTUDY) INSERT(structural_regions,LAB_ID_SREGION) INSERT(structural_bcs,LAB_ID_SBC) INSERT(structural_loads,LAB_ID_SLOAD) INSERT(structural_plastics,LAB_ID_SPLASTIC) INSERT(structural_properties,LAB_ID_SPROPERTY) INSERT(structural_nonlinears,LAB_ID_SNONLINEAR) INSERT(structural_dynamics,LAB_ID_SDYNAMIC) INSERT(thermal_phases,LAB_ID_TPHASE) INSERT(structural_paths,LAB_ID_SPATH) INSERT(structural_contacts,LAB_ID_SCONTACT) INSERT(fluid_mediums,LAB_ID_FMEDIUM) INSERT(fluid_nodes,LAB_ID_FNODE) INSERT(fluid_components,LAB_ID_FCOMPONENT) INSERT(fluid_studys,LAB_ID_FSTUDY) INSERT(fluid_bcs,LAB_ID_FBC) INSERT(fluid_interfaces,LAB_ID_FINTERFACE) INSERT(thermal_fem_studys,LAB_ID_TFSTUDY) INSERT(thermal_fem_bcs,LAB_ID_TFBC) INSERT(verification_studys,LAB_ID_VERIFICATION) INSERT(requirements,LAB_ID_REQUIREMENT) INSERT(variants,LAB_ID_VARIANT) INSERT(tasks,LAB_ID_TASK)
#undef INSERT
    for(size_t i=0;i<p->components_count;i++) {
        LabComponent *c=&p->components[i];LabIndexEntry *entry=(LabIndexEntry*)lab_index(p,c->entity);
        if(!entry || entry->kind!=LAB_ID_ENTITY || c->type<1 || c->type>3) return lab_result(LAB_INVARIANT,c->entity,"invalid component owner/type");
        if(entry->component[c->type-1]!=SIZE_MAX) return lab_result(LAB_INVARIANT,c->entity,"duplicate component");
        entry->component[c->type-1]=i;
    }
    return lab_result(LAB_OK,0,"indexed");
}
size_t lab_project_bytes(const LabProject *p) {
    size_t total=sizeof *p+p->index_capacity*sizeof *p->index;
#define SIZE(name,type) total+=p->name##_count*sizeof(type);
    LAB_TABLES(SIZE)
#undef SIZE
    return total;
}
uint64_t lab_project_revision(const LabProject *p) { return p?p->revision:0; }
