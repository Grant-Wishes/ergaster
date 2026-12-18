#include "lab/utf8.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>

LabResult lab_result(LabCode code, LabId id, const char *message) {
    LabResult r = {.code=code,.id=id};
    snprintf(r.message,sizeof r.message,"%s",message); return r;
}
const char *lab_code_name(LabCode code) {
    static const char *names[]={"OK","INVALID_ARGUMENT","NOT_FOUND","CONFLICT","MALFORMED_PROJECT","UNSUPPORTED_VERSION","OUT_OF_MEMORY","INVARIANT_VIOLATION","IO_ERROR","REFERENCE_MISSING","REFERENCE_AMBIGUOUS","EVALUATION_ERROR","FEM_MESH_FAILED","FEM_BAD_ELEMENT","FEM_SINGULAR_SYSTEM","FEM_NONCONVERGENCE","FEM_INVALID_MATERIAL","FEM_RESULT_STALE","MESH_UNSUPPORTED_GEOMETRY","FLUID_NETWORK_NONCONVERGENCE","FLUID_SINGULAR_NETWORK","CFD_GRID_FAILED","CFD_INVALID_BOUNDARY","CFD_PRESSURE_NONCONVERGENCE","CFD_DIVERGED","CFD_CFL_EXCEEDED","CFD_MASS_IMBALANCE","CFD_STALE_RESULT","COMPUTE_BACKEND_UNAVAILABLE","GPU_ALLOCATION_FAILED","GPU_KERNEL_FAILED","GPU_UNSUPPORTED_OPERATION","CANCELLED","PROJECT_FORMAT_UNSUPPORTED","RESULT_FORMAT_UNSUPPORTED","NONLINEAR_NONCONVERGENCE","NONLINEAR_STEP_TOO_SMALL","NONLINEAR_MAX_ITERATIONS","NONLINEAR_INVALID_STATE","MATERIAL_RETURN_MAPPING_FAILED","CONTACT_NONCONVERGENCE","UNSUPPORTED_NONLINEAR_COMBINATION","TURBULENCE_NONCONVERGENCE","TURBULENCE_INVALID_STATE","TURBULENCE_WALL_RESOLUTION_INVALID","COMPRESSIBLE_INVALID_STATE","COMPRESSIBLE_NONCONVERGENCE","COMPRESSIBLE_CFL_EXCEEDED","COMPRESSIBLE_BOUNDARY_INVALID","COMPRESSIBLE_OUTSIDE_VALIDATED_REGIME","CHT_INTERFACE_MAPPING_FAILED","CHT_NONCONVERGENCE","FLUID_STRUCTURE_MAPPING_FAILED"};
    return (unsigned)code < sizeof names/sizeof names[0] ? names[code] : "UNKNOWN";
}
void lab_log(FILE *stream, LabLogLevel level, const char *message) {
    static const char *names[]={"ERROR","WARN","INFO","DEBUG"};
    if(stream && (unsigned)level<4) fprintf(stream,"[%s] %s\n",names[level],message);
}
LabTransform lab_transform_identity(void) { return (LabTransform){.scale={1,1,1}}; }
const LabProject *lab_project(const LabEditor *e) { return e ? &e->project : NULL; }
LabId lab_next_id(const LabProject *p) { return p ? p->next_id : 0; }
#define ACCESSOR(singular,plural,type) \
size_t lab_##singular##_count(const LabProject *p) { return p ? p->plural##_count : 0; } \
const type *lab_##singular##_at(const LabProject *p,size_t i) { return p && i<p->plural##_count ? &p->plural[i] : NULL; }
ACCESSOR(entity,entities,LabEntity)
ACCESSOR(graph,graphs,LabGraph)
ACCESSOR(node,nodes,LabNode)
ACCESSOR(port,ports,LabPort)
ACCESSOR(connection,connections,LabConnection)
const LabEntity *lab_entity(const LabProject *p,LabId id) {
    const LabIndexEntry *entry=lab_index(p,id);
    if(entry) return entry->kind==LAB_ID_ENTITY?&p->entities[entry->index]:NULL;
    if(p && !p->index) for(size_t i=0;i<p->entities_count;i++) if(p->entities[i].id==id) return &p->entities[i];
    return NULL;
}
const LabComponent *lab_component(const LabProject *p,LabId id,LabComponentType type) {
    const LabIndexEntry *entry=lab_index(p,id);
    if(entry && entry->kind==LAB_ID_ENTITY && type>=LAB_TRANSFORM && type<=LAB_DISPLAY) {
        size_t i=entry->component[type-1]; return i==SIZE_MAX?NULL:&p->components[i];
    }
    if(p && !p->index) for(size_t i=0;i<p->components_count;i++) if(p->components[i].entity==id && p->components[i].type==type) return &p->components[i];
    return NULL;
}
size_t lab_children(const LabProject *p,LabId parent,LabId *ids,size_t cap) {
    size_t n=0;
    if(p) for(size_t i=0;i<p->entities_count;i++) if(p->entities[i].parent==parent) {
        if(ids && n<cap) ids[n]=p->entities[i].id;
        n++;
    }
    return n;
}
bool lab_name_valid(const char *s) {
    if(!s || !s[0]) return false;
    size_t n=strnlen(s,LAB_NAME_CAP);return n<LAB_NAME_CAP&&lab_utf8_valid(s,n,false);
}
/* Typed wrappers avoid aliasing a typed pointer object through void **. */
static void *append_record(void *array,size_t *count,size_t size,const void *item,LabResult *r) {
    if(*count>=LAB_LIMIT*3u) { *r=lab_result(LAB_CONFLICT,0,"table limit reached"); return array; }
    void *grown=realloc(array,(*count+1)*size);
    if(!grown) { *r=lab_result(LAB_OOM,0,"allocation failed"); return array; }
    memcpy((char*)grown+*count*size,item,size); ++*count;
    *r=lab_result(LAB_OK,0,"ok"); return grown;
}
#define APPEND(name,type) \
LabResult lab_append_##name(LabProject *p,const type *item) { \
    LabResult r; p->name=append_record(p->name,&p->name##_count,sizeof *item,item,&r); return r; \
}
LAB_TABLES(APPEND)
#undef APPEND
void lab_project_free(LabProject *p) {
#define FREE(name,type) free(p->name);
    LAB_TABLES(FREE)
#undef FREE
    free(p->index); memset(p,0,sizeof *p);
}
bool lab_project_clone(LabProject *d,const LabProject *s) {
    memset(d,0,sizeof *d); d->next_id=s->next_id; d->revision=s->revision;
#define COPY(name,type) if(s->name##_count) { d->name=malloc(s->name##_count*sizeof(type)); if(!d->name) goto fail; memcpy(d->name,s->name,s->name##_count*sizeof(type)); d->name##_count=s->name##_count; }
    LAB_TABLES(COPY)
#undef COPY
    if(lab_reindex(d).code) goto fail;
    return true;
fail: lab_project_free(d); return false;
}
static const LabNode *node(const LabProject *p,LabId id) {
    for(size_t i=0;i<p->nodes_count;i++) if(p->nodes[i].id==id) return &p->nodes[i];
    return NULL;
}
static const LabPort *port(const LabProject *p,LabId id) {
    for(size_t i=0;i<p->ports_count;i++) if(p->ports[i].id==id) return &p->ports[i];
    return NULL;
}
LabResult lab_validate(const LabProject *p) {
#define REQUIRE(x,msg) do { if(!(x)) return lab_result(LAB_INVARIANT,0,msg); } while(0)
    REQUIRE(p && p->next_id,"invalid allocator");
#define IDS(name) for(size_t i=0;i<p->name##_count;i++) { LabId id=p->name[i].id; REQUIRE(id && id<p->next_id && lab_index(p,id),"invalid or duplicate ID"); }
    IDS(entities) IDS(graphs) IDS(nodes) IDS(ports) IDS(connections)
#undef IDS
    for(size_t i=0;i<p->entities_count;i++) {
        const LabEntity *e=&p->entities[i];
        REQUIRE(lab_name_valid(e->name) && e->type<=LAB_ASSEMBLY,"invalid entity");
        LabId parent=e->parent; size_t depth=0;
        while(parent) { const LabEntity *a=lab_entity(p,parent); REQUIRE(a && ++depth<=p->entities_count,"missing parent or hierarchy cycle"); parent=a->parent; }
        REQUIRE(lab_component(p,e->id,LAB_TRANSFORM) && lab_component(p,e->id,LAB_DISPLAY),"missing mandatory component");
    }
    for(size_t i=0;i<p->components_count;i++) {
        const LabComponent *c=&p->components[i];
        REQUIRE(lab_entity(p,c->entity),"orphan component");
        REQUIRE(lab_component(p,c->entity,c->type)==c,"component index invariant");
        if(c->type==LAB_TRANSFORM) {
            for(int k=0;k<3;k++) REQUIRE(isfinite(c->value.transform.position[k]) && fabs(c->value.transform.position[k])<=1e9 && isfinite(c->value.transform.rotation[k]) && fabs(c->value.transform.rotation[k])<=1e6 && isfinite(c->value.transform.scale[k]) && c->value.transform.scale[k]>=1e-6 && c->value.transform.scale[k]<=1e6,"invalid transform");
        } else if(c->type==LAB_GEOMETRY) {
            for(int k=0;k<3;k++) REQUIRE(isfinite(c->value.box.size[k]) && c->value.box.size[k]>=1e-6 && c->value.box.size[k]<=1e6,"invalid box dimensions");
        } else if(c->type==LAB_DISPLAY) {
            for(int k=0;k<3;k++) REQUIRE(isfinite(c->value.display.color[k]) && c->value.display.color[k]>=0 && c->value.display.color[k]<=1,"invalid color");
        } else REQUIRE(false,"unknown component");
    }
    for(size_t i=0;i<p->graphs_count;i++) REQUIRE(lab_name_valid(p->graphs[i].name),"invalid graph name");
    for(size_t i=0;i<p->nodes_count;i++) {
        bool found=false;
        for(size_t j=0;j<p->graphs_count;j++) found |= p->graphs[j].id==p->nodes[i].graph;
        REQUIRE(found && lab_entity(p,p->nodes[i].entity),"invalid graph node reference");
    }
    for(size_t i=0;i<p->ports_count;i++) REQUIRE(node(p,p->ports[i].node) && lab_name_valid(p->ports[i].name),"invalid port");
    for(size_t i=0;i<p->connections_count;i++) {
        const LabPort *a=port(p,p->connections[i].from), *b=port(p,p->connections[i].to);
        REQUIRE(a && b && node(p,a->node)->graph==node(p,b->node)->graph,"invalid connection");
        for(size_t j=0;j<i;j++) REQUIRE(p->connections[j].from!=a->id || p->connections[j].to!=b->id,"duplicate connection");
    }
    /* Kahn's algorithm checks only graphs explicitly requiring acyclicity. */
    if(p->nodes_count) {
        size_t *degree=calloc(p->nodes_count,sizeof *degree); bool *done=calloc(p->nodes_count,sizeof *done);
        if(!degree || !done) { free(degree); free(done); return lab_result(LAB_OOM,0,"graph validation allocation failed"); }
        for(size_t g=0;g<p->graphs_count;g++) if(p->graphs[g].acyclic) {
            memset(degree,0,p->nodes_count*sizeof *degree); memset(done,0,p->nodes_count*sizeof *done);
            size_t remaining=0;
            for(size_t n=0;n<p->nodes_count;n++) if(p->nodes[n].graph==p->graphs[g].id) remaining++;
            for(size_t c=0;c<p->connections_count;c++) for(size_t n=0;n<p->nodes_count;n++) if(port(p,p->connections[c].to)->node==p->nodes[n].id) degree[n]++;
            while(remaining) {
                bool progress=false;
                for(size_t n=0;n<p->nodes_count;n++) if(p->nodes[n].graph==p->graphs[g].id && !done[n] && !degree[n]) {
                    done[n]=true; remaining--; progress=true;
                    for(size_t c=0;c<p->connections_count;c++) if(port(p,p->connections[c].from)->node==p->nodes[n].id)
                        for(size_t k=0;k<p->nodes_count;k++) if(port(p,p->connections[c].to)->node==p->nodes[k].id) degree[k]--;
                }
                if(!progress) { free(degree); free(done); return lab_result(LAB_INVARIANT,0,"domain graph cycle"); }
            }
        }
        free(degree); free(done);
    }
    LabResult cad=lab_cad_validate(p);
    if(cad.code)return cad;
    LabResult mechanics=lab_mechanics_validate(p);
    if(mechanics.code)return mechanics;
    LabResult electrical=lab_electrical_validate(p);
    if(electrical.code)return electrical;
    LabResult thermal=lab_thermal_validate(p);if(thermal.code)return thermal;LabResult structural=lab_structural_validate(p);if(structural.code)return structural;LabResult fluid=lab_fluid_validate(p);if(fluid.code)return fluid;LabResult tf=lab_thermal_fem_validate(p);if(tf.code)return tf;LabResult vr=lab_verification_validate(p);if(vr.code)return vr;LabResult rq=lab_requirement_validate(p);return rq.code?rq:lab_task_validate(p);
#undef REQUIRE
}
