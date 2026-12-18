#include "lab/evaluate.h"
#include "text.h"
#include <inttypes.h>
#include <stdarg.h>
#include <string.h>
static bool copy(char *out,size_t cap,const char *s){if(strlen(s)>=cap)return false;strcpy(out,s);return true;}
static bool number(const char *s,unsigned *out){LabId id;if(!lab_parse_id(s,&id)||id>UINT32_MAX)return false;*out=(unsigned)id;return true;}
static int choice(const char *s,const char *const *names,unsigned n){for(unsigned i=0;i<n;i++)if(!strcmp(s,names[i]))return (int)i;return -1;}
static int plane(const char *s){const char *names[]={"XY","XZ","YZ"};return choice(s,names,3);}
static int axis(const char *s){const char *names[]={"X","Y","Z"};return choice(s,names,3);}
static bool output(char *out,size_t cap,const char *fmt,...){size_t n=strlen(out);va_list args;va_start(args,fmt);int v=vsnprintf(out+n,cap-n,fmt,args);va_end(args);return v>=0&&(size_t)v<cap-n;}
const char *lab_feature_type_name(LabFeatureType type){const char *names[]={"Sketch","Extrude","Revolve","Linear Pattern","Radial Pattern","Mirror","Plane","Union","Cut","Intersect"};return (unsigned)type<=LAB_FEATURE_LAST?names[type]:"Unknown";}
LabResult lab_cad_console(LabEditor *e,const LabTokens *t,char *out,size_t cap){
#define MATCH(s,n) (!strcmp(t->token[0],s)&&t->count==(n))
#define COPY(dst,s) do{if(!copy(dst,sizeof(dst),s))goto invalid;}while(0)
    LabCommand c={0};const LabProject *p=lab_project(e);LabId id=0;unsigned slot;int option;
    if(MATCH("cad.help",1)){output(out,cap,"part.create NAME | param.set PART NAME scalar|length|angle EXPR\nsketch.create PART XY|XZ|YZ NAME [PLANE_ID]\nsketch.point|line|rect|circle|arc SKETCH EXPRS...\nsketch.polygon SKETCH POINT_IDS...\nelement.set ID SLOT EXPR | element.fixed ID MASK | element.construction ID 0|1\nconstraint.add SKETCH TYPE A ENDPOINT B ENDPOINT EXPR (TYPE also fillet|chamfer: A a line end, a point or a rectangle with ENDPOINT its corner 0..3)\nfeature.extrude SKETCH DIST NAME [symmetric]\nfeature.revolve SKETCH X|Y|Z ANGLE NAME\nfeature.linear|radial INPUT X|Y|Z COUNT SPACING_OR_ANGLE NAME\nfeature.mirror INPUT XY|XZ|YZ OFFSET NAME\nfeature.union|cut|intersect A B NAME (one sweep: same plane and extent, a cut through A)\nplane.create PART XY|XZ|YZ OFFSET NAME\nfeature.set ID SLOT EXPR | feature.delete ID\ncad.inspect PART_OR_FEATURE | cad.measure PART\nstl.export PART PATH [0|1|2 QUALITY] [UNITS_PER_METRE]\n");return lab_result(LAB_OK,0,"CAD protocol v1");}
    if(MATCH("part.create",2)){c.kind=LAB_CREATE_PART;COPY(c.name,t->token[1]);return lab_apply(e,&c);}
    if(t->count<2||!lab_parse_id(t->token[1],&id))goto invalid;
    c.id=id;
    if(MATCH("param.set",5)){
        const char *kinds[]={"scalar","length","angle"};option=choice(t->token[3],kinds,3);if(option<0)goto invalid;
        c.kind=LAB_SET_PARAMETER;c.id=0;c.parameter.part=id;c.parameter.kind=(LabUnitKind)option;COPY(c.parameter.name,t->token[2]);COPY(c.parameter.expression,t->token[4]);
        for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *v=lab_parameter_at(p,i);if(v->part==id&&!strcmp(v->name,c.parameter.name))c.id=v->id;}
    } else if(MATCH("param.delete",2))c.kind=LAB_DELETE_PARAMETER;
    else if((!strcmp(t->token[0],"sketch.create")&&(t->count==4||t->count==5))||MATCH("plane.create",5)){
        option=plane(t->token[2]);if(option<0)goto invalid;c.kind=LAB_CREATE_FEATURE;c.feature=(LabFeature){.part=id,.type=LAB_FEATURE_SKETCH,.plane=(LabPlane)option,.version=1};
        if(!strcmp(t->token[0],"plane.create")){c.feature.type=LAB_FEATURE_PLANE;COPY(c.feature.expression[0],t->token[3]);COPY(c.feature.name,t->token[4]);}
        else {COPY(c.feature.name,t->token[3]);if(t->count==5&&!lab_parse_id(t->token[4],&c.feature.reference))goto invalid;}
    } else if(!strncmp(t->token[0],"sketch.",7)){
        const char *types[]={"point","line","rect","circle","arc","polygon"};option=choice(t->token[0]+7,types,6);if(option<0)goto invalid;
        c.kind=LAB_ADD_ELEMENT;c.element.sketch=id;c.element.type=(LabElementType)option;unsigned values=lab_element_value_count(c.element.type);c.element.fixed_mask=(1u<<values)-1;
        if(option==LAB_SKETCH_POLYGON){if(t->count<5)goto invalid;c.element.point_count=(unsigned)t->count-2;for(unsigned i=0;i<c.element.point_count;i++)if(!lab_parse_id(t->token[i+2],&c.element.points[i]))goto invalid;}
        else {if(t->count!=values+2)goto invalid;for(unsigned i=0;i<values;i++)COPY(c.element.expression[i],t->token[i+2]);}
    } else if(MATCH("element.set",4)||MATCH("element.fixed",3)||MATCH("element.construction",3)){
        const LabSketchElement *v=lab_element(p,id);if(!v)return lab_result(LAB_NOT_FOUND,id,"element missing");c.kind=LAB_EDIT_ELEMENT;c.element=*v;
        if(!number(t->token[2],&slot))goto invalid;
        if(MATCH("element.set",4)){if(slot>=lab_element_value_count(v->type))goto invalid;COPY(c.element.expression[slot],t->token[3]);}
        else if(MATCH("element.fixed",3)){if(slot>=64)goto invalid;c.element.fixed_mask=slot;}
        else {if(slot>1)goto invalid;c.element.construction=slot!=0;}
    } else if(MATCH("element.delete",2))c.kind=LAB_DELETE_ELEMENT;
    else if(MATCH("constraint.add",8)){
        const char *types[]={"coincident","horizontal","vertical","distance","radius","diameter","angle","parallel","perpendicular","equal","concentric","fillet","chamfer"};option=choice(t->token[2],types,13);if(option<0)goto invalid;
        c.kind=LAB_ADD_CONSTRAINT;c.constraint.sketch=id;c.constraint.type=(LabConstraintType)option;
        if(!lab_parse_id(t->token[3],&c.constraint.a)||!number(t->token[4],&c.constraint.a_point)||!lab_parse_id(t->token[5],&c.constraint.b)||!number(t->token[6],&c.constraint.b_point))goto invalid;
        COPY(c.constraint.expression,t->token[7]);
    } else if(MATCH("constraint.set",3)){const LabSketchConstraint *v=lab_constraint(p,id);if(!v)return lab_result(LAB_NOT_FOUND,id,"constraint missing");c.kind=LAB_EDIT_CONSTRAINT;c.constraint=*v;COPY(c.constraint.expression,t->token[2]);}
    else if(MATCH("constraint.delete",2))c.kind=LAB_DELETE_CONSTRAINT;
    else if(MATCH("feature.set",4)||MATCH("feature.rename",3)){
        const LabFeature *f=lab_feature(p,id);if(!f)return lab_result(LAB_NOT_FOUND,id,"feature missing");c.kind=LAB_EDIT_FEATURE;c.feature=*f;
        if(MATCH("feature.set",4)){if(!number(t->token[2],&slot)||slot>3)goto invalid;COPY(c.feature.expression[slot],t->token[3]);}else COPY(c.feature.name,t->token[2]);
    } else if(MATCH("feature.delete",2))c.kind=LAB_DELETE_FEATURE;
    else if(!strncmp(t->token[0],"feature.",8)){
        const LabFeature *input=lab_feature(p,id);if(!input)return lab_result(LAB_NOT_FOUND,id,"input missing");c.kind=LAB_CREATE_FEATURE;c.feature=(LabFeature){.part=input->part,.input=id,.version=1};
        if(MATCH("feature.extrude",4)||MATCH("feature.extrude",5)){c.feature.type=LAB_FEATURE_EXTRUDE;COPY(c.feature.expression[0],t->token[2]);COPY(c.feature.name,t->token[3]);if(t->count==5){if(strcmp(t->token[4],"symmetric"))goto invalid;c.feature.symmetric=true;}}
        else if(MATCH("feature.revolve",5)){c.feature.type=LAB_FEATURE_REVOLVE;option=axis(t->token[2]);if(option<0)goto invalid;c.feature.axis=(LabAxis)option;COPY(c.feature.expression[0],t->token[3]);COPY(c.feature.name,t->token[4]);}
        else if(MATCH("feature.linear",6)||MATCH("feature.radial",6)){c.feature.type=MATCH("feature.linear",6)?LAB_FEATURE_LINEAR:LAB_FEATURE_RADIAL;option=axis(t->token[2]);if(option<0)goto invalid;c.feature.axis=(LabAxis)option;COPY(c.feature.expression[0],t->token[3]);COPY(c.feature.expression[1],t->token[4]);COPY(c.feature.name,t->token[5]);}
        else if(MATCH("feature.union",4)||MATCH("feature.cut",4)||MATCH("feature.intersect",4)){
            c.feature.type=MATCH("feature.union",4)?LAB_FEATURE_UNION:MATCH("feature.cut",4)?LAB_FEATURE_CUT:LAB_FEATURE_INTERSECT;
            if(!lab_parse_id(t->token[2],&c.feature.reference))goto invalid;COPY(c.feature.name,t->token[3]);
        }
        else if(MATCH("feature.mirror",5)){c.feature.type=LAB_FEATURE_MIRROR;option=plane(t->token[2]);if(option<0)goto invalid;c.feature.plane=(LabPlane)option;COPY(c.feature.expression[0],t->token[3]);COPY(c.feature.name,t->token[4]);}
        else goto invalid;
    } else if(MATCH("cad.inspect",2)||MATCH("cad.measure",2)||(!strcmp(t->token[0],"stl.export")&&t->count>=3&&t->count<=5)){
        LabCadCache *cache=lab_cad_cache_create();if(!cache)return lab_result(LAB_OOM,id,"cache allocation failed");LabResult r=lab_cad_update(cache,p);if(r.code){lab_cad_cache_destroy(cache);return r;}
        if(!strcmp(t->token[0],"stl.export")){unsigned quality=1;double scale=1000;if((t->count>=4&&!number(t->token[3],&quality))||(t->count==5&&!lab_parse_double(t->token[4],&scale))){lab_cad_cache_destroy(cache);goto invalid;}r=lab_stl_export(cache,id,quality,scale,t->token[2]);}
        else {
            bool ok=true;const LabFeature *feature=lab_feature(p,id);LabId part=feature?feature->part:id;
            if(MATCH("cad.inspect",2)){
                for(size_t i=0;i<lab_feature_count(p);i++){const LabFeature *f=lab_feature_at(p,i);if(f->part!=part || (feature&&f->id!=id))continue;const LabEvaluatedFeature *v=lab_cad_feature(cache,f->id);ok=ok&&output(out,cap,"feature=%" PRIu64 " %s name=\"%s\" input=%" PRIu64,f->id,lab_feature_type_name(f->type),f->name,f->input);if(LAB_FEATURE_BOOLEAN(f->type))ok=ok&&output(out,cap," with=%" PRIu64,f->reference);ok=ok&&output(out,cap," status=%s: %s\n",lab_code_name(v->status.code),v->status.message);if(f->type==LAB_FEATURE_SKETCH)ok=ok&&output(out,cap,"DOF=%u rank=%u residual=%.9g constraints=%u redundant=%u\n",v->sketch.diagnostics.dof,v->sketch.diagnostics.rank,v->sketch.diagnostics.residual,v->sketch.diagnostics.rank+v->sketch.diagnostics.redundant,v->sketch.diagnostics.redundant);}
                for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *v=lab_parameter_at(p,i);if(v->part!=part)continue;LabQuantity q;lab_parameter_value(p,v->id,&q);ok=ok&&output(out,cap,"parameter=%" PRIu64 " %s = %s -> %.17g SI\n",v->id,v->name,v->expression,q.value);}
            }
            LabMeasurements m;r=lab_cad_measure(cache,part,&m);if(!r.code)ok=ok&&output(out,cap,"bodies=%zu volume=%.17g m^3 area=%.17g m^2\ncentroid=%.17g %.17g %.17g m\nbounds=%.17g %.17g %.17g to %.17g %.17g %.17g m\n",m.bodies,m.volume,m.area,m.centroid.x,m.centroid.y,m.centroid.z,m.minimum.x,m.minimum.y,m.minimum.z,m.maximum.x,m.maximum.y,m.maximum.z);
            if(MATCH("cad.inspect",2)&&out[0])r=lab_result(LAB_OK,id,"CAD inspected");
            if(!ok)r=lab_result(LAB_CONFLICT,id,"response buffer too small");
        }
        lab_cad_cache_destroy(cache);return r;
    } else goto invalid;
    return lab_apply(e,&c);
invalid:return lab_result(LAB_INVALID,id,"invalid CAD command; use cad.help");
#undef COPY
#undef MATCH
}
