#include "text.h"
#include <inttypes.h>
#include <string.h>
void lab_cad_write(FILE *f,const LabProject *p) {
    for(size_t i=0;i<p->parameters_count;i++) {
        const LabParameter *v=&p->parameters[i];fprintf(f,"PARAM %" PRIu64 " %" PRIu64 " %u ",v->id,v->part,(unsigned)v->kind);
        lab_write_string(f,v->name);fputc(' ',f);lab_write_string(f,v->expression);fputc('\n',f);
    }
    for(size_t i=0;i<p->features_count;i++) {
        const LabFeature *v=&p->features[i];
        fprintf(f,"FEATURE %" PRIu64 " %" PRIu64 " %u %u %u %u %u %" PRIu64 " %" PRIu64 " ",v->id,v->part,(unsigned)v->type,v->version,(unsigned)v->plane,(unsigned)v->axis,v->symmetric?1:0,v->input,v->reference);
        lab_write_string(f,v->name);for(int k=0;k<4;k++) { fputc(' ',f);lab_write_string(f,v->expression[k]); }fputc('\n',f);
    }
    for(size_t i=0;i<p->elements_count;i++) {
        const LabSketchElement *v=&p->elements[i];
        fprintf(f,"ELEMENT %" PRIu64 " %" PRIu64 " %u %u %u",v->id,v->sketch,(unsigned)v->type,v->construction?1:0,v->fixed_mask);
        for(int k=0;k<LAB_ELEMENT_VALUES;k++) { fputc(' ',f);lab_write_string(f,v->expression[k]); }fputc('\n',f);
        for(unsigned j=0;j<v->point_count;j++) fprintf(f,"VERTEX %" PRIu64 " %u %" PRIu64 "\n",v->id,j,v->points[j]);
    }
    for(size_t i=0;i<p->constraints_count;i++) {
        const LabSketchConstraint *v=&p->constraints[i];
        fprintf(f,"CONSTRAINT %" PRIu64 " %" PRIu64 " %u %" PRIu64 " %u %" PRIu64 " %u ",v->id,v->sketch,(unsigned)v->type,v->a,v->a_point,v->b,v->b_point);
        lab_write_string(f,v->expression);fputc('\n',f);
    }
}
static bool copy(char *out,size_t cap,const char *in) { if(strlen(in)>=cap)return false;strcpy(out,in);return true; }
LabResult lab_cad_read(LabProject *p,const LabTokens *t) {
    LabId v[9]={0};
#define MATCH(tag,count) (!strcmp(t->token[0],tag) && t->count==(count))
#define NUMBERS(n) for(int i=0;i<n;i++) if(!lab_parse_id(t->token[i+1],&v[i])) goto bad
#define COPY(dst,index) if(!copy(dst,sizeof(dst),t->token[index])) goto bad
#define ORDER(table,value) if(p->table##_count && value<=p->table[p->table##_count-1].id) goto bad
    if(!strcmp(t->token[0],"PARAM") && t->count==6) {
        NUMBERS(3);if(v[2]>LAB_ANGLE)goto bad;
        LabParameter q={.id=v[0],.part=v[1],.kind=(LabUnitKind)v[2]};COPY(q.name,4);COPY(q.expression,5);ORDER(parameters,q.id);return lab_append_parameters(p,&q);
    }
    if(!strcmp(t->token[0],"FEATURE") && t->count==15) {
        NUMBERS(9);if(v[2]>LAB_FEATURE_LAST || v[3]>UINT32_MAX || v[4]>LAB_YZ || v[5]>LAB_AXIS_Z || v[6]>1)goto bad;
        LabFeature q={.id=v[0],.part=v[1],.type=(LabFeatureType)v[2],.version=(uint32_t)v[3],.plane=(LabPlane)v[4],.axis=(LabAxis)v[5],.symmetric=v[6]!=0,.input=v[7],.reference=v[8]};
        COPY(q.name,10);for(int k=0;k<4;k++) { COPY(q.expression[k],11+k); }ORDER(features,q.id);return lab_append_features(p,&q);
    }
    if(!strcmp(t->token[0],"ELEMENT") && t->count==12) {
        NUMBERS(5);if(v[2]>LAB_SKETCH_POLYGON || v[3]>1 || v[4]>=64)goto bad;
        LabSketchElement q={.id=v[0],.sketch=v[1],.type=(LabElementType)v[2],.construction=v[3]!=0,.fixed_mask=(unsigned)v[4]};
        for(int k=0;k<6;k++) { COPY(q.expression[k],6+k); }ORDER(elements,q.id);return lab_append_elements(p,&q);
    }
    if(!strcmp(t->token[0],"VERTEX") && t->count==4) {
        NUMBERS(3);if(!p->elements_count || v[1]>=LAB_POLYGON_POINTS)goto bad;
        LabSketchElement *e=&p->elements[p->elements_count-1];if(e->id!=v[0] || e->type!=LAB_SKETCH_POLYGON || e->point_count!=v[1])goto bad;
        e->points[e->point_count++]=v[2];return lab_result(LAB_OK,e->id,"polygon vertex read");
    }
    if(!strcmp(t->token[0],"CONSTRAINT") && t->count==9) {
        NUMBERS(7);if(v[2]>LAB_CONSTRAINT_LAST || v[4]>(LAB_CONSTRAINT_CORNER(v[2])?3u:1u) || v[6]>1)goto bad;   /* a corner of a rectangle is 0..3 */
        LabSketchConstraint q={.id=v[0],.sketch=v[1],.type=(LabConstraintType)v[2],.a=v[3],.a_point=(unsigned)v[4],.b=v[5],.b_point=(unsigned)v[6]};
        COPY(q.expression,8);ORDER(constraints,q.id);return lab_append_constraints(p,&q);
    }
bad:return lab_result(LAB_MALFORMED,0,"invalid CAD record");
#undef MATCH
#undef NUMBERS
#undef COPY
#undef ORDER
}
