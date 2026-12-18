#include "text.h"
#include <inttypes.h>
#include <locale.h>
#include <stdarg.h>
#include <string.h>

static bool append(char *out,size_t cap,const char *fmt,...) {
    size_t used=strlen(out); if(used>=cap) return false;
    va_list args; va_start(args,fmt); int n=vsnprintf(out+used,cap-used,fmt,args); va_end(args);
    return n>=0 && (size_t)n<cap-used;
}
static LabResult execute(LabEditor *e,const LabTokens *t,char *out,size_t cap) {
#define MATCH(s,n) (!strcmp(t->token[0],s) && t->count==(n))
    if(!strncmp(t->token[0],"part.",5)||!strncmp(t->token[0],"param.",6)||!strncmp(t->token[0],"sketch.",7)||!strncmp(t->token[0],"element.",8)||!strncmp(t->token[0],"constraint.",11)||!strncmp(t->token[0],"feature.",8)||!strncmp(t->token[0],"plane.",6)||!strncmp(t->token[0],"cad.",4)||!strncmp(t->token[0],"stl.",4)) return lab_cad_console(e,t,out,cap);
    if(!strncmp(t->token[0],"material.",9)||!strncmp(t->token[0],"body.",5)||!strncmp(t->token[0],"collider.",9)||!strncmp(t->token[0],"joint.",6)||!strncmp(t->token[0],"actuator.",9)||!strncmp(t->token[0],"sim.",4)||!strncmp(t->token[0],"mech.",5)||!strncmp(t->token[0],"experiment.",11))return lab_mechanics_console(e,t,out,cap);
    if(!strncmp(t->token[0],"ctrl.",5)||!strncmp(t->token[0],"digital.",8)||!strncmp(t->token[0],"sensor.",7)||!strcmp(t->token[0],"e.coupling"))return lab_controller_console(e,t,out,cap);
    if(!strncmp(t->token[0],"fluid.",6))return lab_fluid_console(e,t,out,cap);
    if(!strncmp(t->token[0],"structural.",11))return lab_structural_console(e,t,out,cap);
    if(!strncmp(t->token[0],"thermal.",8))return lab_thermal_console(e,t,out,cap);
    if(!strncmp(t->token[0],"e.",2))return lab_electrical_console(e,t,out,cap);
    LabCommand c={0};
    if(MATCH("begin",1)) return lab_begin(e);
    if(MATCH("commit",1)) return lab_commit(e);
    if(MATCH("rollback",1)) return lab_rollback(e);
    if(MATCH("undo",1)) return lab_undo(e);
    if(MATCH("redo",1)) return lab_redo(e);
    if(MATCH("save",2)) return lab_save(e,t->token[1]);
    if(MATCH("load",2)) return lab_load(e,t->token[1]);
    if(MATCH("help",1)) {
        if(!append(out,cap,"cad.help for parametric CAD commands\nentity.create box|generic|assembly \"name\" [parent]\nentity.rename ID \"name\" | entity.delete ID | entity.reparent ID PARENT\nentity.move|rotate|scale|size ID X Y Z (SI, radians)\nbegin | commit | rollback | undo | redo | list | inspect ID\ngraph.create \"name\" cyclic|dag | graph.node GRAPH ENTITY\ngraph.port NODE \"name\" | graph.connect FROM_PORT TO_PORT\nsave \"directory.lab\" | load \"directory.lab\"\n")) return lab_result(LAB_CONFLICT,0,"response buffer too small");
        return lab_result(LAB_OK,0,"help");
    }
    if(MATCH("list",1)) {
        for(size_t i=0;i<lab_entity_count(lab_project(e));i++) {
            const LabEntity *entity=lab_entity_at(lab_project(e),i);
            if(!append(out,cap,"%" PRIu64 " parent=%" PRIu64 " type=%u name=\"%s\"\n",entity->id,entity->parent,(unsigned)entity->type,entity->name)) return lab_result(LAB_CONFLICT,0,"response buffer too small");
        }
        return lab_result(LAB_OK,0,"listed");
    }
    if(MATCH("inspect",2)) {
        if(!lab_parse_id(t->token[1],&c.id)) goto invalid;
        const LabEntity *entity=lab_entity(lab_project(e),c.id);
        if(!entity) return lab_result(LAB_NOT_FOUND,c.id,"entity not found");
        const LabTransform *v=&lab_component(lab_project(e),c.id,LAB_TRANSFORM)->value.transform;
        if(!append(out,cap,"id=%" PRIu64 " parent=%" PRIu64 " type=%u name=\"%s\"\nposition=%.17g %.17g %.17g\nrotation=%.17g %.17g %.17g\nscale=%.17g %.17g %.17g\n",entity->id,entity->parent,(unsigned)entity->type,entity->name,v->position[0],v->position[1],v->position[2],v->rotation[0],v->rotation[1],v->rotation[2],v->scale[0],v->scale[1],v->scale[2])) return lab_result(LAB_CONFLICT,0,"response buffer too small");
        const LabComponent *box=lab_component(lab_project(e),c.id,LAB_GEOMETRY);
        if(box && !append(out,cap,"box=%.17g %.17g %.17g\n",box->value.box.size[0],box->value.box.size[1],box->value.box.size[2])) return lab_result(LAB_CONFLICT,0,"response buffer too small");
        return lab_result(LAB_OK,c.id,"inspected");
    }
    if(!strcmp(t->token[0],"entity.create") && (t->count==3 || t->count==4)) {
        c.kind=LAB_CREATE; c.box=(LabBox){{1,1,1}};
        if(!strcmp(t->token[1],"box")) c.entity_type=LAB_PART;
        else if(!strcmp(t->token[1],"generic")) c.entity_type=LAB_GENERIC;
        else if(!strcmp(t->token[1],"assembly")) c.entity_type=LAB_ASSEMBLY;
        else goto invalid;
        if(!lab_name_valid(t->token[2]) || strlen(t->token[2])>=LAB_NAME_CAP) goto invalid;
        strcpy(c.name,t->token[2]);
        if(t->count==4 && !lab_parse_id(t->token[3],&c.parent)) goto invalid;
        return lab_apply(e,&c);
    }
    if(MATCH("graph.create",3)) {
        c.kind=LAB_GRAPH_CREATE;
        if(!lab_name_valid(t->token[1]) || strlen(t->token[1])>=LAB_NAME_CAP) goto invalid;
        strcpy(c.name,t->token[1]); c.acyclic=!strcmp(t->token[2],"dag");
        if(!c.acyclic && strcmp(t->token[2],"cyclic")) goto invalid;
        return lab_apply(e,&c);
    }
    if(MATCH("graph.node",3)) { c.kind=LAB_NODE_CREATE; if(!lab_parse_id(t->token[1],&c.parent) || !lab_parse_id(t->token[2],&c.id)) goto invalid; return lab_apply(e,&c); }
    if(MATCH("graph.port",3)) { c.kind=LAB_PORT_CREATE; if(!lab_parse_id(t->token[1],&c.parent) || !lab_name_valid(t->token[2]) || strlen(t->token[2])>=LAB_NAME_CAP) goto invalid; strcpy(c.name,t->token[2]); return lab_apply(e,&c); }
    if(MATCH("graph.connect",3)) { c.kind=LAB_CONNECT; if(!lab_parse_id(t->token[1],&c.id) || !lab_parse_id(t->token[2],&c.other)) goto invalid; return lab_apply(e,&c); }
    if(t->count<2 || !lab_parse_id(t->token[1],&c.id)) goto invalid;
    if(MATCH("entity.delete",2)) c.kind=LAB_DELETE;
    else if(MATCH("entity.rename",3)) {
        c.kind=LAB_RENAME; if(!lab_name_valid(t->token[2]) || strlen(t->token[2])>=LAB_NAME_CAP) goto invalid; strcpy(c.name,t->token[2]);
    } else if(MATCH("entity.reparent",3)) { c.kind=LAB_REPARENT; if(!lab_parse_id(t->token[2],&c.parent)) goto invalid; }
    else if(MATCH("entity.move",5) || MATCH("entity.rotate",5) || MATCH("entity.scale",5) || MATCH("entity.size",5)) {
        const LabComponent *existing=lab_component(lab_project(e),c.id,LAB_TRANSFORM);
        if(!existing) return lab_result(LAB_NOT_FOUND,c.id,"entity not found");
        c.kind=LAB_SET_TRANSFORM; c.transform=existing->value.transform;
        double *values=c.transform.position;
        if(!strcmp(t->token[0],"entity.rotate")) values=c.transform.rotation;
        if(!strcmp(t->token[0],"entity.scale")) values=c.transform.scale;
        if(!strcmp(t->token[0],"entity.size")) { c.kind=LAB_SET_BOX; values=c.box.size; }
        for(int k=0;k<3;k++) if(!lab_parse_double(t->token[k+2],&values[k])) goto invalid;
    } else goto invalid;
    return lab_apply(e,&c);
invalid: return lab_result(LAB_INVALID,0,"invalid command; use help for syntax");
#undef MATCH
}
LabResult lab_console(LabEditor *e,const char *line,char *out,size_t cap) {
    if(!e || !line || !out || !cap) return lab_result(LAB_INVALID,0,"invalid console arguments");
    out[0]=0; LabTokens t;
    LabResult r=lab_result(LAB_INVALID,0,"invalid command text");
    locale_t loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);
    if(!loc) r=lab_result(LAB_OOM,0,"numeric locale allocation failed");
    else { locale_t old=uselocale(loc); if(lab_tokenize(line,&t) && t.count) r=execute(e,&t,out,cap); uselocale(old); freelocale(loc); }
    if(r.code && lab_in_transaction(e)) (void)lab_rollback(e);
    if(r.code || !out[0]) snprintf(out,cap,"%s id=%" PRIu64 ": %s",lab_code_name(r.code),r.id,r.message);
    return r;
}
