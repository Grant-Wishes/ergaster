#include "lab/cad.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define ACCESSOR(singular,plural,type,kind_id) \
size_t lab_##singular##_count(const LabProject *p) { return p?p->plural##_count:0; } \
const type *lab_##singular##_at(const LabProject *p,size_t i) { return p && i<p->plural##_count?&p->plural[i]:NULL; } \
const type *lab_##singular(const LabProject *p,LabId id) { const LabIndexEntry *e=lab_index(p,id);return e && e->kind==kind_id?&p->plural[e->index]:NULL; }
ACCESSOR(feature,features,LabFeature,LAB_ID_FEATURE)
ACCESSOR(parameter,parameters,LabParameter,LAB_ID_PARAMETER)
ACCESSOR(element,elements,LabSketchElement,LAB_ID_ELEMENT)
ACCESSOR(constraint,constraints,LabSketchConstraint,LAB_ID_CONSTRAINT)
#undef ACCESSOR
unsigned lab_element_value_count(LabElementType type) {
    static const unsigned counts[]={2,4,4,3,5,0};return (unsigned)type<6?counts[type]:0;
}
LabUnitKind lab_element_value_kind(LabElementType type,unsigned slot) { return type==LAB_SKETCH_ARC && slot>=3?LAB_ANGLE:LAB_LENGTH; }
typedef struct { const LabProject *p;LabId part,stack[64];unsigned depth; } Resolve;
static bool resolve(void *context,const char *name,LabQuantity *out) {
    Resolve *r=context;const LabParameter *param=NULL;
    for(size_t i=0;i<r->p->parameters_count;i++) {
        const LabParameter *p=&r->p->parameters[i];
        if(!strcmp(name,p->name) && (p->part==r->part || !p->part)) { if(!param || p->part==r->part) param=p; }
    }
    if(!param || r->depth==64) return false;
    for(unsigned i=0;i<r->depth;i++) if(r->stack[i]==param->id) return false;
    r->stack[r->depth++]=param->id;LabId old=r->part;r->part=param->part;
    LabExpressionResult value=lab_expression_as(param->expression,param->kind,resolve,r);
    r->part=old;r->depth--;if(!value.ok) return false;*out=value.quantity;return true;
}
LabExpressionResult lab_project_expression(const LabProject *p,LabId part,const char *expression,LabUnitKind kind) {
    Resolve r={.p=p,.part=part};return lab_expression_as(expression,kind,resolve,&r);
}
LabResult lab_parameter_value(const LabProject *p,LabId id,LabQuantity *out) {
    const LabParameter *param=lab_parameter(p,id);if(!param || !out) return lab_result(LAB_NOT_FOUND,id,"parameter not found");
    Resolve r={.p=p,.part=param->part};
    if(!resolve(&r,param->name,out)) return lab_result(LAB_INVALID,id,"invalid/cyclic parameter expression");
    return lab_result(LAB_OK,id,"parameter evaluated");
}
bool lab_cad_face_element(const LabProject *p,LabId id) {
    if(lab_element(p,id)) return true;
    const LabSketchConstraint *c=lab_constraint(p,id);return c && LAB_CONSTRAINT_CORNER(c->type);
}
static bool terminated(const char *s,size_t n) { return memchr(s,0,n)!=NULL; }
static bool feature_visit(const LabProject *p,size_t i,unsigned char *state,unsigned depth) {
    if(state[i]==2) return true;
    if(state[i]==1 || depth>128) return false;
    state[i]=1;LabId deps[2]={p->features[i].input,p->features[i].reference};
    for(int j=0;j<2;j++) if(deps[j]) {
        const LabIndexEntry *dep=lab_index(p,deps[j]);if(!dep || dep->kind!=LAB_ID_FEATURE || !feature_visit(p,dep->index,state,depth+1)) return false;
    }
    state[i]=2;return true;
}
LabResult lab_cad_validate(const LabProject *p) {
#define REQUIRE(x,id,msg) do { if(!(x)) return lab_result(LAB_INVALID,id,msg); } while(0)
    for(size_t i=0;i<p->parameters_count;i++) {
        const LabParameter *v=&p->parameters[i];
        REQUIRE(terminated(v->name,sizeof v->name) && lab_parameter_name_valid(v->name),v->id,"invalid parameter name");
        REQUIRE(terminated(v->expression,sizeof v->expression) && (unsigned)v->kind<=LAB_ANGLE,v->id,"invalid parameter definition");
        REQUIRE(!v->part || (lab_entity(p,v->part) && lab_entity(p,v->part)->type==LAB_PART),v->id,"parameter Part missing");
        for(size_t j=0;j<i;j++) REQUIRE(v->part!=p->parameters[j].part || strcmp(v->name,p->parameters[j].name),v->id,"duplicate parameter name in scope");
        LabQuantity q;LabResult r=lab_parameter_value(p,v->id,&q);if(r.code) return r;
    }
    for(size_t i=0;i<p->features_count;i++) {
        const LabFeature *f=&p->features[i];const LabEntity *owner=lab_entity(p,f->part);
        REQUIRE(owner && owner->type==LAB_PART,f->id,"feature Part missing");
        REQUIRE(!lab_component(p,f->part,LAB_GEOMETRY),f->id,"analytic Box Part cannot own CAD features; create a native Part");
        REQUIRE(!f->symmetric || f->type==LAB_FEATURE_EXTRUDE,f->id,"symmetric flag is only valid for Extrude");
        REQUIRE(lab_name_valid(f->name) && (unsigned)f->type<=LAB_FEATURE_LAST,f->id,"invalid feature name/type");
        if(f->version!=LAB_GEOMETRY_VERSION) return lab_result(LAB_VERSION,f->id,"unsupported geometry evaluator version");
        REQUIRE((unsigned)f->plane<=LAB_YZ && (unsigned)f->axis<=LAB_AXIS_Z,f->id,"invalid semantic construction reference");
        if(f->type==LAB_FEATURE_SKETCH || f->type==LAB_FEATURE_PLANE) REQUIRE(!f->input,f->id,"construction/sketch cannot consume solid input");
        else {
            const LabFeature *input=lab_feature(p,f->input);
            if(!input) return lab_result(LAB_REFERENCE_MISSING,f->id,"input feature missing");
            REQUIRE(input->part==f->part,f->id,"cross-Part feature dependency rejected");
            bool profile=f->type==LAB_FEATURE_EXTRUDE || f->type==LAB_FEATURE_REVOLVE;
            if(LAB_FEATURE_BOOLEAN(f->type)) REQUIRE(input->type==LAB_FEATURE_EXTRUDE || input->type==LAB_FEATURE_REVOLVE || LAB_FEATURE_BOOLEAN(input->type),f->id,"the first body of a Boolean must be an Extrude, a Revolve or a Boolean");
            else REQUIRE(profile?input->type==LAB_FEATURE_SKETCH:(input->type!=LAB_FEATURE_SKETCH && input->type!=LAB_FEATURE_PLANE),f->id,"wrong input feature type");
        }
        if(LAB_FEATURE_BOOLEAN(f->type)) {
            /* B, the second body: any solid output of the same Part (an Extrude, a Revolve, a pattern, a mirror, a Boolean) */
            const LabFeature *ref=lab_feature(p,f->reference);
            if(!ref) return lab_result(LAB_REFERENCE_MISSING,f->id,"the second body of the Boolean is missing");
            REQUIRE(ref->part==f->part,f->id,"cross-Part feature dependency rejected");
            REQUIRE(ref->type!=LAB_FEATURE_SKETCH && ref->type!=LAB_FEATURE_PLANE,f->id,"the second body of a Boolean must be a solid feature");
            REQUIRE(f->reference!=f->input,f->id,"a Boolean of a body with itself");
        } else if(f->reference) {
            const LabFeature *ref=lab_feature(p,f->reference);
            if(!ref) return lab_result(LAB_REFERENCE_MISSING,f->id,"construction reference missing");
            REQUIRE(ref->part==f->part && ref->type==LAB_FEATURE_PLANE && f->type==LAB_FEATURE_SKETCH,f->id,"expected same-Part construction plane");
        }
        for(int j=0;j<4;j++) REQUIRE(terminated(f->expression[j],LAB_EXPR_CAP),f->id,"unterminated feature expression");
        if(LAB_FEATURE_BOOLEAN(f->type)) for(int j=0;j<4;j++) REQUIRE(!f->expression[j][0],f->id,"a Boolean has no expressions");
        if(f->type!=LAB_FEATURE_SKETCH && !LAB_FEATURE_BOOLEAN(f->type)) {
            unsigned count=f->type==LAB_FEATURE_LINEAR || f->type==LAB_FEATURE_RADIAL?2:1;
            for(unsigned j=0;j<count;j++) {
                LabUnitKind kind=f->type==LAB_FEATURE_REVOLVE || (f->type==LAB_FEATURE_RADIAL && j==1)?LAB_ANGLE:LAB_LENGTH;
                if((f->type==LAB_FEATURE_LINEAR || f->type==LAB_FEATURE_RADIAL) && !j) kind=LAB_SCALAR;
                LabExpressionResult value=lab_project_expression(p,f->part,f->expression[j],kind);
                REQUIRE(value.ok,f->id,value.message);
            }
        }
    }
    if(p->features_count) {
        unsigned char *state=calloc(p->features_count,1);if(!state) return lab_result(LAB_OOM,0,"feature dependency validation allocation failed");
        for(size_t i=0;i<p->features_count;i++) if(!feature_visit(p,i,state,0)) { free(state);return lab_result(LAB_CONFLICT,p->features[i].id,"feature cycle or dependency depth exceeded"); }
        free(state);
    }
    for(size_t i=0;i<p->elements_count;i++) {
        const LabSketchElement *e=&p->elements[i];const LabFeature *sketch=lab_feature(p,e->sketch);
        REQUIRE(sketch && sketch->type==LAB_FEATURE_SKETCH,e->id,"sketch element owner missing");
        REQUIRE((unsigned)e->type<=LAB_SKETCH_POLYGON && e->fixed_mask<64,e->id,"invalid element kind/fixed mask");
        for(unsigned k=0;k<lab_element_value_count(e->type);k++) {
            REQUIRE(terminated(e->expression[k],LAB_EXPR_CAP),e->id,"unterminated element expression");
            LabExpressionResult r=lab_project_expression(p,sketch->part,e->expression[k],lab_element_value_kind(e->type,k));REQUIRE(r.ok,e->id,r.message);
        }
        REQUIRE(e->point_count<=LAB_POLYGON_POINTS,e->id,"polygon vertex limit");
        if(e->type==LAB_SKETCH_POLYGON) {
            REQUIRE(e->point_count>=3,e->id,"polygon needs at least three points");
            for(unsigned j=0;j<e->point_count;j++) { const LabSketchElement *v=lab_element(p,e->points[j]);REQUIRE(v && v->sketch==e->sketch && v->type==LAB_SKETCH_POINT,e->id,"polygon point reference missing"); }
        } else REQUIRE(!e->point_count,e->id,"unexpected polygon references");
    }
    for(size_t i=0;i<p->constraints_count;i++) {
        const LabSketchConstraint *c=&p->constraints[i];const LabFeature *sketch=lab_feature(p,c->sketch);const LabSketchElement *a=lab_element(p,c->a),*b=lab_element(p,c->b);
        REQUIRE(sketch && sketch->type==LAB_FEATURE_SKETCH && a && a->sketch==c->sketch,c->id,"constraint owner/element missing");
        REQUIRE((unsigned)c->type<=LAB_CONSTRAINT_LAST && terminated(c->expression,LAB_EXPR_CAP),c->id,"invalid constraint");
        REQUIRE(!c->b || (b && b->sketch==c->sketch),c->id,"constraint second element missing");
        bool corner=LAB_CONSTRAINT_CORNER(c->type);
        REQUIRE(c->a_point<(corner && a->type==LAB_SKETCH_RECTANGLE?4u:2u) && c->b_point<2,c->id,"invalid endpoint selector");
        if(c->type==LAB_COINCIDENT || (c->type>=LAB_PARALLEL && c->type<=LAB_CONCENTRIC)) REQUIRE(b,c->id,"constraint needs two elements");
        if(corner) {
            /* the corner: a line end (and the other line's end), a polygon point, or a rectangle corner 0..3 */
            REQUIRE(a->type==LAB_SKETCH_LINE || a->type==LAB_SKETCH_POINT || a->type==LAB_SKETCH_RECTANGLE,c->id,"a fillet or chamfer is on a line end, a polygon point or a rectangle corner (v0.1: line-line corners)");
            if(b) REQUIRE(a->type==LAB_SKETCH_LINE && b->type==LAB_SKETCH_LINE,c->id,"a fillet or chamfer between two elements needs two lines");
            else REQUIRE(!c->b_point,c->id,"invalid endpoint selector");
            if(a->type==LAB_SKETCH_POINT) REQUIRE(!c->a_point,c->id,"invalid endpoint selector");
            LabExpressionResult r=lab_project_expression(p,sketch->part,c->expression,LAB_LENGTH);REQUIRE(r.ok,c->id,r.message);
        }
        if(c->type==LAB_HORIZONTAL || c->type==LAB_VERTICAL || c->type==LAB_ANGLE_CONSTRAINT || c->type==LAB_PARALLEL || c->type==LAB_PERPENDICULAR) REQUIRE(a->type==LAB_SKETCH_LINE,c->id,"constraint requires line");
        if(c->type==LAB_PARALLEL || c->type==LAB_PERPENDICULAR) REQUIRE(b->type==LAB_SKETCH_LINE,c->id,"second element must be line");
        if(c->type==LAB_RADIUS || c->type==LAB_DIAMETER || c->type==LAB_CONCENTRIC) REQUIRE(a->type==LAB_SKETCH_CIRCLE || a->type==LAB_SKETCH_ARC,c->id,"constraint requires circle/arc");
        if(c->type==LAB_CONCENTRIC) REQUIRE(b->type==LAB_SKETCH_CIRCLE || b->type==LAB_SKETCH_ARC,c->id,"second element must be circle/arc");
        REQUIRE(a->type!=LAB_SKETCH_POLYGON && (!b || b->type!=LAB_SKETCH_POLYGON),c->id,"constraint requires geometric element, not polygon container");
        if(c->type==LAB_DISTANCE && !b) REQUIRE(a->type==LAB_SKETCH_LINE,c->id,"single-element distance requires line");
        if(c->type==LAB_EQUAL) REQUIRE((a->type==LAB_SKETCH_LINE && b->type==LAB_SKETCH_LINE) || ((a->type==LAB_SKETCH_CIRCLE || a->type==LAB_SKETCH_ARC) && (b->type==LAB_SKETCH_CIRCLE || b->type==LAB_SKETCH_ARC)),c->id,"Equal requires two lines or two radii");
        if(c->type==LAB_DISTANCE || c->type==LAB_RADIUS || c->type==LAB_DIAMETER || c->type==LAB_ANGLE_CONSTRAINT) {
            LabExpressionResult r=lab_project_expression(p,sketch->part,c->expression,c->type==LAB_ANGLE_CONSTRAINT?LAB_ANGLE:LAB_LENGTH);REQUIRE(r.ok,c->id,r.message);
        }
    }
    return lab_result(LAB_OK,0,"valid");
#undef REQUIRE
}
static LabResult erase_feature(LabProject *p,LabId id) {
    if(!lab_feature(p,id)) return lab_result(LAB_NOT_FOUND,id,"feature not found");
    for(size_t i=0;i<p->features_count;i++) if(p->features[i].input==id || p->features[i].reference==id) return lab_result(LAB_CONFLICT,id,"feature has dependents; delete downstream features first");
    size_t n=0;
    for(size_t i=0;i<p->elements_count;i++) if(p->elements[i].sketch!=id) p->elements[n++]=p->elements[i];
    p->elements_count=n;
    n=0;for(size_t i=0;i<p->constraints_count;i++) if(p->constraints[i].sketch!=id) p->constraints[n++]=p->constraints[i];
    p->constraints_count=n;
    n=0;for(size_t i=0;i<p->features_count;i++) if(p->features[i].id!=id) p->features[n++]=p->features[i];
    p->features_count=n;
    return lab_result(LAB_OK,id,"feature deleted");
}
LabResult lab_cad_mutate(LabProject *p,const LabCommand *c) {
    bool create=c->kind==LAB_CREATE_FEATURE || c->kind==LAB_ADD_ELEMENT || c->kind==LAB_ADD_CONSTRAINT || (c->kind==LAB_SET_PARAMETER && !c->id);
    if(create && p->next_id==UINT64_MAX) return lab_result(LAB_CONFLICT,0,"ID space exhausted");
    LabId id=create?p->next_id++:c->id;LabResult r=lab_result(LAB_OK,id,"CAD command applied");
#define UPDATE(table,type,value) do { const LabIndexEntry *entry=lab_index(p,id);if(!entry || entry->kind!=type) return lab_result(LAB_NOT_FOUND,id,"CAD record not found"); p->table[entry->index]=value; } while(0)
    switch(c->kind) {
    case LAB_SET_PARAMETER: { LabParameter v=c->parameter;v.id=id;if(create) r=lab_append_parameters(p,&v);else UPDATE(parameters,LAB_ID_PARAMETER,v);break; }
    case LAB_DELETE_PARAMETER: {
        if(!lab_parameter(p,id)) return lab_result(LAB_NOT_FOUND,id,"parameter missing");
        size_t n=0;
        for(size_t i=0;i<p->parameters_count;i++) if(p->parameters[i].id!=id) p->parameters[n++]=p->parameters[i];
        p->parameters_count=n;break;
    }
    case LAB_CREATE_FEATURE: case LAB_EDIT_FEATURE: { if(!create){const LabFeature *old=lab_feature(p,id);if(old&&(old->type!=c->feature.type||old->part!=c->feature.part||old->version!=c->feature.version))return lab_result(LAB_CONFLICT,id,"feature type, owner and evaluator version are immutable; create a new feature");}LabFeature f=c->feature;f.id=id;if(create) r=lab_append_features(p,&f);else UPDATE(features,LAB_ID_FEATURE,f);break; }
    case LAB_DELETE_FEATURE:return erase_feature(p,id);
    case LAB_ADD_ELEMENT: case LAB_EDIT_ELEMENT: { if(!create){const LabSketchElement *old=lab_element(p,id);if(old&&(old->type!=c->element.type||old->sketch!=c->element.sketch))return lab_result(LAB_CONFLICT,id,"element type and sketch owner are immutable; create a new element");}LabSketchElement e=c->element;e.id=id;if(create) r=lab_append_elements(p,&e);else UPDATE(elements,LAB_ID_ELEMENT,e);break; }
    case LAB_DELETE_ELEMENT: {
        if(!lab_element(p,id)) return lab_result(LAB_NOT_FOUND,id,"element missing");
        for(size_t i=0;i<p->constraints_count;i++) if(p->constraints[i].a==id || p->constraints[i].b==id) return lab_result(LAB_CONFLICT,id,"element has constraints");
        for(size_t i=0;i<p->elements_count;i++) for(unsigned j=0;j<p->elements[i].point_count;j++) if(p->elements[i].points[j]==id) return lab_result(LAB_CONFLICT,id,"point belongs to polygon");
        size_t n=0;for(size_t i=0;i<p->elements_count;i++) if(p->elements[i].id!=id) p->elements[n++]=p->elements[i];
    p->elements_count=n;break;
    }
    case LAB_ADD_CONSTRAINT:case LAB_EDIT_CONSTRAINT: { LabSketchConstraint v=c->constraint;v.id=id;if(create) r=lab_append_constraints(p,&v);else UPDATE(constraints,LAB_ID_CONSTRAINT,v);break; }
    case LAB_DELETE_CONSTRAINT: {
        if(!lab_constraint(p,id)) return lab_result(LAB_NOT_FOUND,id,"constraint missing");
        size_t n=0;
        for(size_t i=0;i<p->constraints_count;i++) if(p->constraints[i].id!=id) p->constraints[n++]=p->constraints[i];
    p->constraints_count=n;break;
    }
    default:return lab_result(LAB_INVALID,0,"unknown CAD command");
    }
    r.id=id;return r;
#undef UPDATE
}
