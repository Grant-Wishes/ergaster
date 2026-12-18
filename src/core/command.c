#include "internal.h"
#include "lab/cad.h"
#include <stdlib.h>
#include <string.h>

void lab_history_free(LabSnapshot *s) {
    while(s) { LabSnapshot *next=s->next; lab_project_free(&s->project); free(s); s=next; }
}
LabEditor *lab_editor_create(void) {
    LabEditor *e=calloc(1,sizeof *e); if(e) { e->project.next_id=1;e->history_limit=64;e->history_byte_limit=64*1024*1024;e->project.revision=++e->revision;e->results=lab_results_create();if(!e->results){free(e);return NULL;}lab_results_mark_new(e->results,e->revision); } return e;
}
void lab_editor_destroy(LabEditor *e) {
    if(!e) return;
    lab_project_free(&e->project); lab_history_free(e->undo); lab_history_free(e->redo); lab_history_free(e->transaction); lab_task_journal_free(&e->journal); lab_results_free(e->results); free(e);
}
bool lab_in_transaction(const LabEditor *e) { return e && e->transaction; }
static void restore(LabProject *dst, LabProject *src) {
    LabId high=dst->next_id; lab_project_free(dst); *dst=*src; memset(src,0,sizeof *src);
    if(dst->next_id<high) dst->next_id=high;
}
LabResult lab_begin(LabEditor *e) {
    if(!e) return lab_result(LAB_INVALID,0,"null editor");
    if(e->transaction) return lab_result(LAB_CONFLICT,0,"transaction already active");
    LabSnapshot *s=calloc(1,sizeof *s);
    if(!s || !lab_project_clone(&s->project,&e->project)) { free(s); return lab_result(LAB_OOM,0,"snapshot allocation failed"); }
    e->transaction=s; e->changed=false; return lab_result(LAB_OK,0,"transaction begun");
}
LabResult lab_commit(LabEditor *e) {
    if(!e || !e->transaction) return lab_result(LAB_CONFLICT,0,"no transaction");
    if(e->changed) {
        e->transaction->next=e->undo; e->undo=e->transaction;
        lab_history_free(e->redo); e->redo=NULL;
    } else lab_history_free(e->transaction);
    e->transaction=NULL; e->changed=false; lab_history_trim(e);return lab_result(LAB_OK,0,"transaction committed");
}
LabResult lab_rollback(LabEditor *e) {
    if(!e || !e->transaction) return lab_result(LAB_CONFLICT,0,"no transaction");
    restore(&e->project,&e->transaction->project); free(e->transaction); e->transaction=NULL; e->changed=false;
    e->project.revision=++e->revision;return lab_result(LAB_OK,0,"transaction rolled back");
}
static LabResult history(LabEditor *e,bool redo) {
    if(!e || e->transaction) return lab_result(LAB_CONFLICT,0,"history unavailable during transaction");
    LabSnapshot **from=redo?&e->redo:&e->undo, **to=redo?&e->undo:&e->redo;
    if(!*from) return lab_result(LAB_NOT_FOUND,0,"history empty");
    LabSnapshot *s=*from; *from=s->next;
    LabProject p=e->project; e->project=s->project; s->project=p;
    if(e->project.next_id<p.next_id) e->project.next_id=p.next_id;
    s->next=*to; *to=s;e->project.revision=++e->revision;lab_history_trim(e);
    return lab_result(LAB_OK,0,redo?"redone":"undone");
}
LabResult lab_undo(LabEditor *e) { return history(e,false); }
LabResult lab_redo(LabEditor *e) { return history(e,true); }
static bool descendant(const LabProject *p,LabId id,LabId ancestor) {
    while(id) { if(id==ancestor) return true; const LabEntity *e=lab_entity(p,id); if(!e) return false; id=e->parent; }
    return false;
}
static LabResult set_component(LabProject *p,LabComponent c) {
    for(size_t i=0;i<p->components_count;i++) if(p->components[i].entity==c.entity && p->components[i].type==c.type) { p->components[i]=c; return lab_result(LAB_OK,c.entity,"component updated"); }
    return lab_append_components(p,&c);
}
static LabResult mutate(LabProject *p,const LabCommand *c) {
    const LabIndexEntry *entry=lab_index(p,c->id);
    LabEntity *e=entry&&entry->kind==LAB_ID_ENTITY?p->entities+entry->index:NULL;
    if(c->kind>=LAB_DELETE && c->kind<=LAB_SET_DISPLAY && !e) return lab_result(LAB_NOT_FOUND,c->id,"entity not found");
    LabResult r=lab_result(LAB_OK,c->id,"command applied");
    if(c->kind==LAB_CREATE || c->kind==LAB_CREATE_PART || (c->kind>=LAB_GRAPH_CREATE && c->kind<=LAB_CONNECT)) {
        if(p->next_id==UINT64_MAX) return lab_result(LAB_CONFLICT,0,"ID space exhausted");
    }
    switch(c->kind) {
    case LAB_CREATE: case LAB_CREATE_PART: {
        if(p->entities_count>=LAB_LIMIT) return lab_result(LAB_CONFLICT,0,"entity limit reached");
        if(!lab_name_valid(c->name) || (unsigned)c->entity_type>LAB_ASSEMBLY) return lab_result(LAB_INVALID,0,"invalid entity name or type");
        if(c->parent && !lab_entity(p,c->parent)) return lab_result(LAB_NOT_FOUND,c->parent,"parent not found");
        LabEntity entity={.id=p->next_id++,.parent=c->parent,.type=c->kind==LAB_CREATE_PART?LAB_PART:c->entity_type}; memcpy(entity.name,c->name,LAB_NAME_CAP);
        r=lab_append_entities(p,&entity); if(r.code) return r;
        r=set_component(p,(LabComponent){.entity=entity.id,.type=LAB_TRANSFORM,.value.transform=lab_transform_identity()}); if(r.code) return r;
        r=set_component(p,(LabComponent){.entity=entity.id,.type=LAB_DISPLAY,.value.display={{0.32,0.64,0.82},true}}); if(r.code) return r;
        if(c->kind==LAB_CREATE && c->entity_type==LAB_PART) { r=set_component(p,(LabComponent){.entity=entity.id,.type=LAB_GEOMETRY,.value.box=c->box}); if(r.code) return r; }
        r.id=entity.id; break;
    }
    case LAB_DELETE: {
        bool *remove=calloc(p->entities_count,sizeof *remove);
        if(!remove) return lab_result(LAB_OOM,0,"deletion allocation failed");
        for(size_t i=0;i<p->entities_count;i++) remove[i]=descendant(p,p->entities[i].id,c->id);
        for(size_t i=0;i<p->nodes_count;i++) if(descendant(p,p->nodes[i].entity,c->id)) { free(remove); return lab_result(LAB_CONFLICT,c->id,"entity referenced by domain graph"); }
        size_t n=0;
        for(size_t i=0;i<p->constraints_count;i++) if(!descendant(p,lab_feature(p,p->constraints[i].sketch)->part,c->id)) p->constraints[n++]=p->constraints[i];
        p->constraints_count=n;n=0;
        for(size_t i=0;i<p->elements_count;i++) if(!descendant(p,lab_feature(p,p->elements[i].sketch)->part,c->id)) p->elements[n++]=p->elements[i];
        p->elements_count=n;n=0;
        for(size_t i=0;i<p->features_count;i++) if(!descendant(p,p->features[i].part,c->id)) p->features[n++]=p->features[i];
        p->features_count=n;n=0;
        for(size_t i=0;i<p->parameters_count;i++) if(!descendant(p,p->parameters[i].part,c->id)) p->parameters[n++]=p->parameters[i];
        p->parameters_count=n;n=0;
        for(size_t i=0;i<p->components_count;i++) if(!descendant(p,p->components[i].entity,c->id)) p->components[n++]=p->components[i];
        p->components_count=n; n=0;
        for(size_t i=0;i<p->entities_count;i++) if(!remove[i]) p->entities[n++]=p->entities[i];
        p->entities_count=n; free(remove); break;
    }
    case LAB_RENAME:
        if(!lab_name_valid(c->name)) return lab_result(LAB_INVALID,c->id,"name must be 1-95 valid UTF-8 bytes");
        memcpy(e->name,c->name,LAB_NAME_CAP); break;
    case LAB_REPARENT:
        if(c->parent && !lab_entity(p,c->parent)) return lab_result(LAB_NOT_FOUND,c->parent,"parent not found");
        if(descendant(p,c->parent,c->id)) return lab_result(LAB_CONFLICT,c->id,"hierarchy cycle rejected");
        e->parent=c->parent; break;
    case LAB_SET_TRANSFORM: r=set_component(p,(LabComponent){.entity=c->id,.type=LAB_TRANSFORM,.value.transform=c->transform}); break;
    case LAB_SET_BOX: r=set_component(p,(LabComponent){.entity=c->id,.type=LAB_GEOMETRY,.value.box=c->box}); break;
    case LAB_SET_DISPLAY: r=set_component(p,(LabComponent){.entity=c->id,.type=LAB_DISPLAY,.value.display=c->display}); break;
    case LAB_GRAPH_CREATE: {
        if(!lab_name_valid(c->name)) return lab_result(LAB_INVALID,0,"invalid graph name");
        LabGraph g={.id=p->next_id++,.acyclic=c->acyclic}; memcpy(g.name,c->name,LAB_NAME_CAP);
        r=lab_append_graphs(p,&g); r.id=g.id; break;
    }
    case LAB_NODE_CREATE: {
        LabNode n={p->next_id++,c->parent,c->id}; r=lab_append_nodes(p,&n); r.id=n.id; break;
    }
    case LAB_PORT_CREATE: {
        if(!lab_name_valid(c->name)) return lab_result(LAB_INVALID,0,"invalid port name");
        LabPort port={.id=p->next_id++,.node=c->parent}; memcpy(port.name,c->name,LAB_NAME_CAP);
        r=lab_append_ports(p,&port); r.id=port.id; break;
    }
    case LAB_CONNECT: {
        LabConnection edge={p->next_id++,c->id,c->other}; r=lab_append_connections(p,&edge); r.id=edge.id; break;
    }
    default: if(c->kind==LAB_SET_STRUCTURAL_DYNAMIC)return lab_structural_mutate(p,c);
    if(c->kind==LAB_SET_THERMAL_PHASE)return lab_thermal_mutate(p,c);
    if(c->kind>=LAB_SET_TASK)return lab_task_mutate(p,c);
    if(c->kind>=LAB_SET_REQUIREMENT)return lab_requirement_mutate(p,c);
    if(c->kind>=LAB_SET_VERIFICATION)return lab_verification_mutate(p,c);
    if(c->kind>=LAB_SET_THERMAL_FEM_STUDY)return lab_thermal_fem_mutate(p,c);
        if(c->kind>=LAB_SET_FLUID_MEDIUM)return lab_fluid_mutate(p,c);
        if(c->kind>=LAB_SET_STRUCTURAL_MATERIAL)return lab_structural_mutate(p,c);
        if(c->kind>=LAB_SET_THERMAL_MATERIAL)return lab_thermal_mutate(p,c);
    if(c->kind>=LAB_SET_ENET)return lab_electrical_mutate(p,c);
    return c->kind>=LAB_SET_MATERIAL ? lab_mechanics_mutate(p,c):lab_cad_mutate(p,c);
    }
    return r;
}
/* Takes ownership only on success. Failure leaves candidate and editor intact. */
static LabResult publish_candidate(LabEditor *e,LabProject *candidate) {
    LabSnapshot *snapshot=NULL;
    if(!e->transaction) {
        snapshot=calloc(1,sizeof *snapshot);
        if(!snapshot)return lab_result(LAB_OOM,0,"history allocation failed");
    }
    if(candidate->next_id<e->project.next_id)candidate->next_id=e->project.next_id;
    if(e->transaction) {lab_project_free(&e->project);e->changed=true;}
    else {snapshot->project=e->project;snapshot->next=e->undo;e->undo=snapshot;lab_history_free(e->redo);e->redo=NULL;}
    e->project=*candidate;memset(candidate,0,sizeof *candidate);
    e->project.revision=++e->revision;lab_history_trim(e);
    return lab_result(LAB_OK,0,"candidate published");
}
LabResult lab_apply(LabEditor *e,const LabCommand *c) {
    if(!e || !c) { if(e && e->transaction) (void)lab_rollback(e); return lab_result(LAB_INVALID,0,"null command or editor"); }
    LabProject candidate;
    if(!lab_project_clone(&candidate,&e->project)) { if(e->transaction) (void)lab_rollback(e); return lab_result(LAB_OOM,0,"candidate allocation failed"); }
    LabResult r=mutate(&candidate,c);
    if(!r.code) { LabResult indexed=lab_reindex(&candidate);if(indexed.code) r=indexed; }
    if(!r.code) { LabResult v=lab_validate(&candidate); if(v.code) { r=v; if(r.code==LAB_INVARIANT) r.code=LAB_INVALID; } }
    if(!r.code) {LabResult published=publish_candidate(e,&candidate);if(published.code)r=published;}
    lab_project_free(&candidate);
    if(r.code && e->transaction)(void)lab_rollback(e);
    return r;
}

size_t lab_history_entries(const LabEditor *e) {
    size_t n=0;if(e) { for(const LabSnapshot *s=e->undo;s;s=s->next)n++;for(const LabSnapshot *s=e->redo;s;s=s->next)n++; }return n;
}
size_t lab_history_bytes(const LabEditor *e) {
    size_t n=0;if(e) { for(const LabSnapshot *s=e->undo;s;s=s->next)n+=sizeof *s+lab_project_bytes(&s->project);for(const LabSnapshot *s=e->redo;s;s=s->next)n+=sizeof *s+lab_project_bytes(&s->project); }return n;
}
void lab_history_trim(LabEditor *e) {
    while(lab_history_entries(e)>e->history_limit || lab_history_bytes(e)>e->history_byte_limit) {
        LabSnapshot **list=e->undo?&e->undo:&e->redo;if(!*list)break;
        while((*list)->next) { list=&(*list)->next; }
        lab_history_free(*list);*list=NULL;
    }
}
void lab_history_limits(LabEditor *e,size_t entries,size_t bytes) { if(e) { e->history_limit=entries;e->history_byte_limit=bytes;lab_history_trim(e); } }

LabEditor *lab_editor_fork(const LabEditor *source) {
    if(!source || source->transaction)return NULL;
    LabEditor *e=lab_editor_create();if(!e)return NULL;
    lab_project_free(&e->project);
    if(!lab_project_clone(&e->project,&source->project)){lab_editor_destroy(e);return NULL;}
    e->revision=source->revision;e->history_limit=source->history_limit;e->history_byte_limit=source->history_byte_limit;return e;
}
LabResult lab_editor_publish(LabEditor *live,const LabEditor *draft,uint64_t expected) {
    if(!live||!draft||live==draft)return lab_result(LAB_INVALID,0,"invalid draft");
    if(live->transaction||draft->transaction)return lab_result(LAB_CONFLICT,0,"transaction active");
    if(live->project.revision!=expected)return lab_result(LAB_CONFLICT,0,"project revision changed");
    LabResult r=lab_validate(&draft->project);if(r.code)return r;
    LabProject copy;
    if(!lab_project_clone(&copy,&draft->project))return lab_result(LAB_OOM,0,"draft allocation failed");
    r=publish_candidate(live,&copy);lab_project_free(&copy);
    return r.code?r:lab_result(LAB_OK,0,"draft published as one editing transaction");
}
