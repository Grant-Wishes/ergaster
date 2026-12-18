/* Phase UI-4, step 2 (docs/READABLE_MODEL.md, "Phrases"): the phrasing layer of the readable model.
   A phrase is sugar for the fields of one record (or of two: a material and its structural constants) and the record it is written inside: it parses to
   exactly the record its generic block gives. The formatter writes a record as a phrase only when the phrase states it exactly (its other fields follow as
   generic `field value` detail lines); otherwise the record keeps its generic block, nested at the same place. The parser reads both styles, mixed.
   Nesting follows ownership: parameters and features in their part, elements and constraints in their sketch, regions, supports, loads and convergence
   studies in their study. A table must come back in its own order when a text builds a project, so a kind of record is nested only while the nested order of
   its records is the order of its table; otherwise every record of that kind keeps its generic block at the place of its kind.
   Both directions are written next to each other below, phrase by phrase, so that what the formatter writes is visibly what the parser reads. */
#include "readable_internal.h"
#include "faces.h"
#include "lab/cad.h"
#include "lab/electrical.h"
#include "lab/requirement.h"
#include "lab/structural.h"
#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {P_PART=1,P_ASSEMBLY,P_PARAMETER,P_SKETCH,P_FEATURE,P_ELEMENT,P_POINT,P_CONSTRAINT,P_MATERIAL,P_SMATERIAL,P_STUDY,P_REGION,P_SUPPORT,P_LOAD,P_CONVERGENCE,P_ASK,
 /* step 4b */
 P_NET,P_DEVICE,P_TERMINAL,P_CONTROLLER,P_PIN,P_SENSOR,P_SIGNAL,P_LOGIC,P_SYMBOL,P_WIRE,P_SETTINGS,P_BODY,P_COLLIDER,P_JOINT,P_ACTUATOR,P_FRICTION,P_LINK,
 P_TMATERIAL,P_PHASE,P_TNODE,P_TCONN,P_TBOUND,P_COUPLING,P_TSTUDY,P_TBC,P_MEDIUM,P_FNODE,P_FCOMP,P_FSTUDY,P_FBC};
typedef struct {int entity,parameter,feature,element,constraint,material,smaterial,study,region,bc,load,verification,requirement,thermal_study;
 int net,device,terminal,symbol,wire,controller,pin,signal,logic,sensor,esettings,material_pair,material_link,body,collider,joint,actuator,settings,
  tmaterial,phase,tnode,tconn,tbound,coupling,tsettings,tstudy,tbc,medium,fnode,fcomp,fstudy,fbc;} Ix;
static int T(const Catalog *c,const char *name){return rd_type_index(c,name,strlen(name));}
static Ix index_of(const Catalog *c){
 return (Ix){T(c,"entity"),T(c,"parameter"),T(c,"feature"),T(c,"element"),T(c,"constraint"),T(c,"material"),T(c,"structural.material"),T(c,"structural.study"),
  T(c,"structural.region"),T(c,"structural.bc"),T(c,"structural.load"),T(c,"verification.study"),T(c,"requirement"),T(c,"thermal_fem.study"),
  T(c,"net"),T(c,"device"),T(c,"terminal"),T(c,"symbol"),T(c,"wire"),T(c,"controller"),T(c,"pin"),T(c,"signal"),T(c,"logic"),T(c,"sensor"),T(c,"electrical_settings"),
  T(c,"material_pair"),T(c,"material_link"),T(c,"body"),T(c,"collider"),T(c,"joint"),T(c,"actuator"),T(c,"settings"),
  T(c,"thermal.material"),T(c,"thermal.phase"),T(c,"thermal.node"),T(c,"thermal.connection"),T(c,"thermal.boundary"),T(c,"thermal.coupling"),T(c,"thermal.settings"),
  T(c,"thermal_fem.study"),T(c,"thermal_fem.bc"),T(c,"fluid.medium"),T(c,"fluid.node"),T(c,"fluid.component"),T(c,"fluid.study"),T(c,"fluid.bc")};
}

/* ---- fields by name ---- */
static const AgentField *fld(const Type *y,const char *name){int k=rd_field_index(y,name,strlen(name));return k>=0?y->r->fields+k:NULL;}
static int fk(const Type *y,const char *name){return rd_field_index(y,name,strlen(name));}
static unsigned gu(const Type *y,const void *v,const char *f){const AgentField *a=fld(y,f);unsigned u=0;if(a)memcpy(&u,(const char*)v+a->offset,sizeof u);return u;}
static double gd(const Type *y,const void *v,const char *f,size_t e){const AgentField *a=fld(y,f);double d=0;if(a)memcpy(&d,(const char*)v+a->offset+e*a->width,sizeof d);return d;}
static LabId gi(const Type *y,const void *v,const char *f,size_t e){const AgentField *a=fld(y,f);LabId d=0;if(a)memcpy(&d,(const char*)v+a->offset+e*a->width,sizeof d);return d;}
static bool gb(const Type *y,const void *v,const char *f){const AgentField *a=fld(y,f);bool d=false;if(a)memcpy(&d,(const char*)v+a->offset,sizeof d);return d;}
static const char *gs(const Type *y,const void *v,const char *f,size_t e){const AgentField *a=fld(y,f);return a?(const char*)v+a->offset+e*a->width:"";}
static size_t gw(const Type *y,const char *f){const AgentField *a=fld(y,f);return a?a->width:0;}
static bool same_double(double a,double b){return !memcmp(&a,&b,sizeof a);}

/* ---- words of the grammar ---- */
static const char *const element_words[]={"point","line","rectangle","circle","arc","polygon"};
static const char *const study_words[]={"static","modal","nonlinear","buckling","transient"};
static const char *const load_words[]={"force","traction","pressure","gravity","moment","line load","resultant force"};
static const char *const kind_words[]={"number","length","angle"};
static const char *const xyz_words[]={"X","Y","Z"};
static const char *const plane_words[]={"XY","XZ","YZ"};
static const char *const feature_words[]={"sketch","extrude","revolve","linear pattern","radial pattern","mirror","plane","union","cut","intersect"};
static const char *const constraint_words[]={"coincident","horizontal","vertical","distance","radius","diameter","angle","parallel","perpendicular","equal","concentric","fillet","chamfer"};
static const char *const convergence_words[]={"mesh","time","tolerance","coupling","load step"};
static const LabReadableUnit convergence_units[]={LAB_RU_LENGTH,LAB_RU_TIME,LAB_RU_NONE,LAB_RU_TIME,LAB_RU_NONE};
static const char *const quantity_words[]={"stress","displacement","buckling factor","frequency","temperature","mass","collapse factor"};
static const LabReadableUnit quantity_units[]={LAB_RU_STRESS,LAB_RU_LENGTH,LAB_RU_NONE,LAB_RU_FREQUENCY,LAB_RU_TEMPERATURE,LAB_RU_MASS,LAB_RU_NONE};
static const char *const stress_words[]={"stress","linearized stress","von Mises stress"};
#define COUNT(a) (sizeof a/sizeof *a)

/* The kind of a parameter that its expression implies: angle with an angle unit (deg, rad, °), length with any other letter (a unit or a name), a number
   otherwise. The kind word is written only when the parameter's kind is another. */
static bool unit_word(const char *e,const char *w){
 size_t n=strlen(w);
 for(const char *p=strstr(e,w);p;p=strstr(p+1,w)){bool before=p==e||!(isalnum((unsigned char)p[-1])||p[-1]=='_'),after=!(isalnum((unsigned char)p[n])||p[n]=='_');if(before&&after)return true;}
 return false;
}
static unsigned implied_kind(const char *e){
 if(strstr(e,"\xC2\xB0")||unit_word(e,"deg")||unit_word(e,"rad"))return 2;
 for(const char *p=e;*p;p++)if(isalpha((unsigned char)*p)||(unsigned char)*p>=0x80)return 1;
 return 0;
}
/* A CAD expression is written as it is when the phrase can find where it ends: not empty, no space at either end, no quote, colon, control character or
   leading ~, balanced parentheses, and in a clause (or a list) no comma outside parentheses; otherwise it is quoted. */
enum {TO_LINE_END,IN_CLAUSE};
static bool bare(const char *e,size_t width,int context){
 size_t n=strnlen(e,width);if(!n||n==width||isspace((unsigned char)e[0])||isspace((unsigned char)e[n-1])||e[0]=='~')return false;
 int depth=0;
 for(size_t i=0;i<n;i++){
  unsigned char c=(unsigned char)e[i];
  if(c<0x20||c==0x7f||c=='"'||c==':')return false;
  if(c=='(')depth++;else if(c==')'){if(!depth)return false;depth--;}
  else if(c==','&&!depth&&context==IN_CLAUSE)return false;
 }
 return !depth;
}
static bool identifier(const char *s,size_t width){
 size_t n=strnlen(s,width);if(!n||n==width||!(isalpha((unsigned char)s[0])||s[0]=='_'))return false;
 for(size_t i=1;i<n;i++)if(!(isalnum((unsigned char)s[i])||s[i]=='_'))return false;
 return true;
}
/* The unit stored with a requirement's limit when the limit is written with the unit at index `unit` of `kind`: its spelling among the units of a limit
   (lab_requirement_parse_limit), "" when it is none of them. */
static void requirement_unit(unsigned quantity,LabReadableUnit kind,int unit,char out[16]){
 out[0]=0;int canonical=lab_q_canonical(kind,unit);if(canonical<0)return;
 char text[48];snprintf(text,sizeof text,"1 %s",lab_q_symbol(kind,canonical));double si;char spelled[16];
 if(!lab_requirement_parse_limit(quantity,text,&si,spelled).code)memcpy(out,spelled,16);
}

/* =====================================================================================================================================================
   records -> text
   ===================================================================================================================================================== */
typedef struct {LabId part;LabNamedFace *faces;size_t count;bool ok;} PartFaces;
typedef struct {
 Format *f;const Catalog *c;const LabProject *p;LabReadableDepth shown;Ix t;
 bool nest[TYPES];                                   /* this kind of record is written inside its owner */
 unsigned char *done[TYPES],*phrased[TYPES];long last[TYPES];bool violated[TYPES];
 LabCadCache *cad;bool cad_tried;PartFaces *pf;size_t pf_count;
} Out;
static const Type *ty(const Out *o,int t){return o->c->type+t;}
static size_t n_of(const Out *o,int t){return t<0?0:ty(o,t)->r->count(o->p);}
static const void *rec(const Out *o,int t,size_t i){return ty(o,t)->r->at(o->p,i);}
static LabId id_of(const Out *o,int t,size_t i){return *(const LabId*)rec(o,t,i);}
static Text *txt(Out *o){return &o->f->out;}
/* the record an ID names, of type `t`; false when it is none of that type */
static bool find(const Out *o,LabId id,int t,size_t *index){const IdSlot *s=rd_id_find(&o->f->ids,id);if(!s||(int)s->type!=t)return false;if(index)*index=s->index;return true;}
static const char *name_of(const Out *o,int t,size_t i){const Type *y=ty(o,t);return y->name_field>=0?(const char*)rec(o,t,i)+y->r->fields[y->name_field].offset:"";}
static void visit(Out *o,int t,size_t i){
 if(o->done[t][i])return;
 if(o->last[t]>=(long)i)o->violated[t]=true;
 o->last[t]=(long)i;o->done[t][i]=1;
}
/* a phrase is written into a piece of text first: it is kept, or dropped for the generic block */
static Text piece_begin(Out *o){Text saved=o->f->out;o->f->out=(Text){0};return saved;}
static void piece_end(Out *o,Text saved,bool keep){
 Text piece=o->f->out;o->f->out=saved;
 if(piece.failed)o->f->out.failed=true;else if(keep&&piece.size)rd_put_n(&o->f->out,piece.data,piece.size);
 free(piece.data);
}
static void put_name(Out *o,const char *s,size_t width){rd_put_string(txt(o),s,width);}
static void put_expr(Out *o,const char *e,size_t width,int context){if(bare(e,width,context))rd_put_n(txt(o),e,strnlen(e,width));else rd_put_string(txt(o),e,width);}
static void put_typed(Out *o,int t,size_t i){rd_put(txt(o),"%s ",ty(o,t)->r->name);put_name(o,o->f->h[t][i],HANDLE);}
static void put_q(Out *o,LabReadableUnit kind,double v,const char *preferred){rd_put_double(txt(o),kind,&v,1,preferred,false);}
/* the details of a phrase: every field not stated by it that differs from `implied` (the default record with the values the phrase derives) */
static void details(Out *o,int t,const void *r,const unsigned char *implied,const bool *covered,unsigned indent){rd_put_details(o->f,(size_t)t,r,implied,covered,o->shown,indent);}
static void cover(const Type *y,bool *covered,const char *field){int k=fk(y,field);if(k>=0)covered[k]=true;}

/* ---- references a phrase writes by name: the same lookups as the parser (lookup() below), on the live records ---- */
/* how many records of type t have the name `key` and pass `keep` */
typedef bool (*Keep)(const Out*,int,size_t,const void*);
static size_t named(const Out *o,int t,const char *key,size_t width,Keep keep,const void *arg){
 size_t n=0;if(t<0)return 0;
 for(size_t i=0;i<n_of(o,t);i++)if(!strncmp(name_of(o,t,i),key,width)&&(!keep||keep(o,t,i,arg)))n++;
 return n;
}
/* an entity: by its name, unique among the entities */
static bool put_entity(Out *o,LabId id){
 size_t i;if(!id){rd_put(txt(o),"none");return true;}if(!find(o,id,o->t.entity,&i))return false;
 const char *name=name_of(o,o->t.entity,i);
 if(named(o,o->t.entity,name,LAB_NAME_CAP,NULL,NULL)==1)put_name(o,name,LAB_NAME_CAP);else put_typed(o,o->t.entity,i);
 return true;
}
/* a feature of part `part`: by its name among the features of that part */
static bool in_part(const Out *o,int t,size_t i,const void *part){return gi(ty(o,t),rec(o,t,i),"part",0)==*(const LabId*)part;}
static bool put_feature(Out *o,LabId id,LabId part){
 size_t i;if(!id){rd_put(txt(o),"none");return true;}if(!find(o,id,o->t.feature,&i))return false;
 const char *name=name_of(o,o->t.feature,i);
 if(named(o,o->t.feature,name,LAB_NAME_CAP,in_part,&part)==1&&in_part(o,o->t.feature,i,&part))put_name(o,name,LAB_NAME_CAP);else put_typed(o,o->t.feature,i);
 return true;
}
/* a structural material: by the name of its material, unique among the structural materials */
static const char *smaterial_key(const Out *o,size_t i){size_t m;LabId material=gi(ty(o,o->t.smaterial),rec(o,o->t.smaterial,i),"material",0);return find(o,material,o->t.material,&m)?name_of(o,o->t.material,m):NULL;}
static bool put_smaterial(Out *o,LabId id){
 size_t i;if(!id){rd_put(txt(o),"none");return true;}if(!find(o,id,o->t.smaterial,&i))return false;
 const char *key=smaterial_key(o,i);size_t n=0;
 if(key)for(size_t j=0;j<n_of(o,o->t.smaterial);j++){const char *other=smaterial_key(o,j);if(other&&!strcmp(other,key))n++;}
 if(key&&n==1)put_name(o,key,LAB_NAME_CAP);else put_typed(o,o->t.smaterial,i);
 return true;
}
/* a study (structural or thermal FEM) or a verification study: by its name among the records the field can name */
static bool put_study(Out *o,LabId id){
 size_t i;int t=o->t.study;if(!id){rd_put(txt(o),"none");return true;}
 if(!find(o,id,t,&i)){t=o->t.thermal_study;if(t<0||!find(o,id,t,&i))return false;}
 const char *name=name_of(o,t,i);
 if(named(o,o->t.study,name,96,NULL,NULL)+named(o,o->t.thermal_study,name,96,NULL,NULL)==1)put_name(o,name,96);else put_typed(o,t,i);
 return true;
}
static bool put_verification(Out *o,LabId id){
 size_t i;if(!id){rd_put(txt(o),"none");return true;}if(!find(o,id,o->t.verification,&i))return false;
 const char *name=name_of(o,o->t.verification,i);
 if(named(o,o->t.verification,name,96,NULL,NULL)==1)put_name(o,name,96);else put_typed(o,o->t.verification,i);
 return true;
}

/* ---- the elements of a sketch and their labels: `circle 2` is the second circle of the sketch, in the order of the table ---- */
static bool element_label(Out *o,LabId sketch,LabId id,char *out,size_t capacity){
 size_t i;if(!find(o,id,o->t.element,&i))return false;
 const Type *y=ty(o,o->t.element);const void *e=rec(o,o->t.element,i);unsigned type=gu(y,e,"type");if(type>=COUNT(element_words)||gi(y,e,"sketch",0)!=sketch)return false;
 unsigned k=0;for(size_t j=0;j<=i;j++){const void *v=rec(o,o->t.element,j);if(gi(y,v,"sketch",0)==sketch&&gu(y,v,"type")==type)k++;}
 snprintf(out,capacity,"%s %u",element_words[type],k);return true;
}
static bool profile_element(const Type *y,const void *e){unsigned t=gu(y,e,"type");return t>=1&&t<=5&&!gb(y,e,"construction");}
/* a fillet or chamfer constraint by its label among the corners of its kind in the sketch: `fillet 2` (the face its corner makes is `side 1 of fillet 2 of "feature"`) */
static const char *const corner_words[]={"fillet","chamfer"};
static bool corner_label(Out *o,LabId sketch,LabId id,char *out,size_t capacity){
 size_t i;if(!find(o,id,o->t.constraint,&i))return false;
 const LabSketchConstraint *c=rec(o,o->t.constraint,i);if(!LAB_CONSTRAINT_CORNER(c->type)||c->sketch!=sketch)return false;
 unsigned k=0;for(size_t j=0;j<=i;j++){const LabSketchConstraint *v=rec(o,o->t.constraint,j);if(v->sketch==sketch&&v->type==c->type)k++;}
 snprintf(out,capacity,"%s %u",corner_words[c->type-LAB_FILLET],k);return true;
}

static void emit(Out *o,int t,size_t i,unsigned indent);
static void emit_generic(Out *o,int t,size_t i,unsigned indent){rd_put_block(o->f,(size_t)t,i,o->shown,indent);visit(o,t,i);}

/* ---- part "name" / assembly "name": the entity, its parameters and features inside ---- */
static void emit_parameter(Out *o,size_t i,unsigned indent);
static void emit_feature(Out *o,size_t i,unsigned indent);
static void emit_entity(Out *o,size_t i,unsigned indent){
 int t=o->t.entity;const Type *y=ty(o,t);const LabEntity *e=rec(o,t,i);
 if(e->type!=LAB_PART&&e->type!=LAB_ASSEMBLY){emit_generic(o,t,i,indent);return;}
 rd_indent(txt(o),indent);rd_put(txt(o),e->type==LAB_PART?"part ":"assembly ");put_name(o,e->name,sizeof e->name);rd_put_n(txt(o),"\n",1);
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,e,implied);bool covered[FIELDS]={0};cover(y,covered,"type");cover(y,covered,"name");
 details(o,t,e,implied,covered,indent+INDENT);rd_put_components(o->f,e->id,o->shown,indent+INDENT);
 visit(o,t,i);o->phrased[t][i]=1;
 if(e->type!=LAB_PART)return;
 if(o->nest[o->t.parameter])for(size_t j=0;j<n_of(o,o->t.parameter);j++)if(!o->done[o->t.parameter][j]&&gi(ty(o,o->t.parameter),rec(o,o->t.parameter,j),"part",0)==e->id)emit_parameter(o,j,indent+INDENT);
 if(o->nest[o->t.feature])for(size_t j=0;j<n_of(o,o->t.feature);j++)if(!o->done[o->t.feature][j]&&gi(ty(o,o->t.feature),rec(o,o->t.feature,j),"part",0)==e->id)emit_feature(o,j,indent+INDENT);
}
/* ---- [number|length|angle] name = expression ---- */
static void emit_parameter(Out *o,size_t i,unsigned indent){
 int t=o->t.parameter;const LabParameter *v=rec(o,t,i);
 if((unsigned)v->kind>2){emit_generic(o,t,i,indent);return;}
 rd_indent(txt(o),indent);
 if(implied_kind(v->expression)!=(unsigned)v->kind)rd_put(txt(o),"%s ",kind_words[v->kind]);
 if(identifier(v->name,sizeof v->name))rd_put_n(txt(o),v->name,strlen(v->name));else put_name(o,v->name,sizeof v->name);
 rd_put(txt(o)," = ");put_expr(o,v->expression,sizeof v->expression,TO_LINE_END);rd_put_n(txt(o),"\n",1);
 visit(o,t,i);   /* part, kind, name and expression: every field */
}
/* ---- features: sketch "name" on XY, extrude "name" from "sketch" by d, ... ---- */
static void emit_element_run(Out *o,LabId sketch,unsigned indent,bool *single_phrase,size_t *lines);
static void emit_constraint(Out *o,size_t i,LabId sketch,unsigned indent);
static void emit_feature(Out *o,size_t i,unsigned indent){
 int t=o->t.feature;const Type *y=ty(o,t);const LabFeature *v=rec(o,t,i);
 if((unsigned)v->type>LAB_FEATURE_LAST||(unsigned)v->plane>2||(unsigned)v->axis>2){emit_generic(o,t,i,indent);return;}
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,v,implied);bool covered[FIELDS]={0};
 cover(y,covered,"part");cover(y,covered,"type");cover(y,covered,"name");
 /* the expression slots a phrase states: extrude/revolve/mirror/plane the first, patterns the first two; the others must be empty */
 unsigned slots=v->type==LAB_FEATURE_SKETCH||LAB_FEATURE_BOOLEAN(v->type)?0:v->type==LAB_FEATURE_LINEAR||v->type==LAB_FEATURE_RADIAL?2:1;bool fits=true;
 for(unsigned s=slots;s<4;s++)fits=fits&&!v->expression[s][0];
 if(slots||LAB_FEATURE_BOOLEAN(v->type))cover(y,covered,"expression");
 Text saved=piece_begin(o);
 rd_indent(txt(o),indent);rd_put(txt(o),"%s ",feature_words[v->type]);put_name(o,v->name,sizeof v->name);
 switch(v->type){
 case LAB_FEATURE_SKETCH:
  rd_put(txt(o)," on ");
  if(v->reference){fits=fits&&put_feature(o,v->reference,v->part);cover(y,covered,"reference");}
  else{rd_put(txt(o),"%s",plane_words[v->plane]);cover(y,covered,"plane");cover(y,covered,"reference");}
  break;
 case LAB_FEATURE_EXTRUDE:case LAB_FEATURE_REVOLVE:
  rd_put(txt(o)," from ");fits=fits&&put_feature(o,v->input,v->part);rd_put(txt(o)," by ");put_expr(o,v->expression[0],LAB_EXPR_CAP,IN_CLAUSE);cover(y,covered,"input");
  if(v->type==LAB_FEATURE_EXTRUDE){if(v->symmetric)rd_put(txt(o),", symmetric");cover(y,covered,"symmetric");}
  else{rd_put(txt(o),", about %s",xyz_words[v->axis]);cover(y,covered,"axis");}
  break;
 case LAB_FEATURE_LINEAR:case LAB_FEATURE_RADIAL:
  rd_put(txt(o)," of ");fits=fits&&put_feature(o,v->input,v->part);rd_put(txt(o)," %s %s, count ",v->type==LAB_FEATURE_LINEAR?"along":"about",xyz_words[v->axis]);
  put_expr(o,v->expression[0],LAB_EXPR_CAP,IN_CLAUSE);rd_put(txt(o),", %s ",v->type==LAB_FEATURE_LINEAR?"spacing":"step");put_expr(o,v->expression[1],LAB_EXPR_CAP,IN_CLAUSE);
  cover(y,covered,"input");cover(y,covered,"axis");break;
 case LAB_FEATURE_UNION:case LAB_FEATURE_CUT:case LAB_FEATURE_INTERSECT:
  /* union "name" of "A" with "B" | cut "name" of "A" with "B" | intersect "name" of "A" with "B" */
  rd_put(txt(o)," of ");fits=fits&&put_feature(o,v->input,v->part);rd_put(txt(o)," with ");fits=fits&&put_feature(o,v->reference,v->part);
  cover(y,covered,"input");cover(y,covered,"reference");break;
 case LAB_FEATURE_MIRROR:case LAB_FEATURE_PLANE:
  if(v->type==LAB_FEATURE_MIRROR){rd_put(txt(o)," of ");fits=fits&&put_feature(o,v->input,v->part);cover(y,covered,"input");}
  rd_put(txt(o)," %s %s",v->type==LAB_FEATURE_MIRROR?"across":"on",plane_words[v->plane]);cover(y,covered,"plane");
  if(v->expression[0][0]){rd_put(txt(o),", offset ");put_expr(o,v->expression[0],LAB_EXPR_CAP,IN_CLAUSE);}
  break;
 }
 if(!fits){piece_end(o,saved,false);emit_generic(o,t,i,indent);return;}
 rd_put_n(txt(o),"\n",1);
 /* the line, its details and the elements and constraints of a sketch; a sketch with one phrase and nothing else is written on one line */
 size_t line_end=txt(o)->size;
 details(o,t,v,implied,covered,indent+INDENT);
 bool has_details=txt(o)->size>line_end;
 visit(o,t,i);o->phrased[t][i]=1;
 if(v->type==LAB_FEATURE_SKETCH){
  size_t before=txt(o)->size,lines=0;bool single=false;
  if(o->nest[o->t.element])emit_element_run(o,v->id,indent+INDENT,&single,&lines);
  if(o->nest[o->t.constraint])for(size_t j=0;j<n_of(o,o->t.constraint);j++)if(gi(ty(o,o->t.constraint),rec(o,o->t.constraint,j),"sketch",0)==v->id){
   size_t mark=txt(o)->size;emit_constraint(o,j,v->id,indent+INDENT);lines++;
   single=lines==1&&txt(o)->size>mark&&memchr(txt(o)->data+mark,'\n',txt(o)->size-mark)==txt(o)->data+txt(o)->size-1&&o->phrased[o->t.constraint][j];
  }
  if(!has_details&&lines==1&&single&&!txt(o)->failed){
   /* `sketch "name" on XY: <the one phrase>` */
   char *data=txt(o)->data;size_t child=before+indent+INDENT,length=txt(o)->size-child;
   memmove(data+before-1+2,data+child,length);data[before-1]=':';data[before]=' ';txt(o)->size=before+1+length;data[txt(o)->size]=0;
  }
 }
 piece_end(o,saved,true);
}
/* ---- elements: [construction] point (x, y) | line (x1, y1) to (x2, y2) | rectangle (x, y) size (w, h) | circle (x, y) radius r |
        arc (x, y) radius r, start a, sweep s | polygon (x1, y1) (x2, y2) ... | polygon point 1, point 2, ... ; a value written ~v is free (solved from v) ---- */
static void put_value(Out *o,const LabSketchElement *e,unsigned slot,int context){
 if(!(e->fixed_mask>>slot&1))rd_put_n(txt(o),"~",1);
 const char *v=e->expression[slot];
 if(!v[0]&&!(e->fixed_mask>>slot&1))return;   /* `~` alone: free, no start value */
 put_expr(o,v,LAB_EXPR_CAP,context);
}
static bool element_fits(const LabSketchElement *e){
 unsigned values=lab_element_value_count(e->type);
 if((unsigned)e->type>LAB_SKETCH_POLYGON||e->fixed_mask>>values)return false;
 for(unsigned s=values;s<LAB_ELEMENT_VALUES;s++)if(e->expression[s][0])return false;
 if(e->type!=LAB_SKETCH_POLYGON){if(e->point_count)return false;for(unsigned j=0;j<LAB_POLYGON_POINTS;j++)if(e->points[j])return false;}
 else{if(e->point_count>LAB_POLYGON_POINTS)return false;for(unsigned j=e->point_count;j<LAB_POLYGON_POINTS;j++)if(e->points[j])return false;}
 return true;
}
static bool inline_point(const LabSketchElement *e,LabId sketch){return e->sketch==sketch&&e->type==LAB_SKETCH_POINT&&!e->construction&&element_fits(e);}
static void put_element_body(Out *o,const LabSketchElement *e){
 rd_put(txt(o),"%s%s ",e->construction?"construction ":"",element_words[e->type]);
 switch(e->type){
 case LAB_SKETCH_POINT:rd_put_n(txt(o),"(",1);put_value(o,e,0,IN_CLAUSE);rd_put_n(txt(o),", ",2);put_value(o,e,1,IN_CLAUSE);rd_put_n(txt(o),")",1);break;
 case LAB_SKETCH_LINE:case LAB_SKETCH_RECTANGLE:
  rd_put_n(txt(o),"(",1);put_value(o,e,0,IN_CLAUSE);rd_put_n(txt(o),", ",2);put_value(o,e,1,IN_CLAUSE);rd_put(txt(o),") %s (",e->type==LAB_SKETCH_LINE?"to":"size");
  put_value(o,e,2,IN_CLAUSE);rd_put_n(txt(o),", ",2);put_value(o,e,3,IN_CLAUSE);rd_put_n(txt(o),")",1);break;
 case LAB_SKETCH_CIRCLE:case LAB_SKETCH_ARC:
  rd_put_n(txt(o),"(",1);put_value(o,e,0,IN_CLAUSE);rd_put_n(txt(o),", ",2);put_value(o,e,1,IN_CLAUSE);rd_put(txt(o),") radius ");put_value(o,e,2,IN_CLAUSE);
  if(e->type==LAB_SKETCH_ARC){rd_put(txt(o),", start ");put_value(o,e,3,IN_CLAUSE);rd_put(txt(o),", sweep ");put_value(o,e,4,IN_CLAUSE);}
  break;
 default:break;
 }
}
/* the elements of a sketch in table order; a polygon whose points are the elements just before it, in its order, takes them inline */
static void emit_element_run(Out *o,LabId sketch,unsigned indent,bool *single,size_t *lines){
 int t=o->t.element;size_t n=n_of(o,t);size_t *own=malloc((n?n:1)*sizeof *own),count=0;if(!own){txt(o)->failed=true;return;}
 for(size_t j=0;j<n;j++)if(gi(ty(o,t),rec(o,t,j),"sketch",0)==sketch)own[count++]=j;
 for(size_t k=0;k<count;k++){
  const LabSketchElement *e=rec(o,t,own[k]);size_t mark=txt(o)->size;bool phrase=false;
  /* the polygon that takes the run of points starting here */
  size_t run=0;while(k+run<count&&inline_point(rec(o,t,own[k+run]),sketch))run++;
  size_t at=SIZE_MAX;
  for(size_t r=run;r>=1&&at==SIZE_MAX;r--){
   if(k+r>=count)continue;const LabSketchElement *p=rec(o,t,own[k+r]);
   if(p->type!=LAB_SKETCH_POLYGON||p->point_count!=r||!element_fits(p)||p->fixed_mask)continue;
   bool same=true;for(unsigned s=0;s<LAB_ELEMENT_VALUES&&same;s++)same=!p->expression[s][0];
   for(size_t j=0;j<r&&same;j++)same=p->points[j]==((const LabSketchElement*)rec(o,t,own[k+j]))->id;
   if(same)at=k+r;
  }
  if(at!=SIZE_MAX){
   const LabSketchElement *p=rec(o,t,own[at]);
   rd_indent(txt(o),indent);rd_put(txt(o),"%spolygon",p->construction?"construction ":"");
   for(size_t j=k;j<at;j++){const LabSketchElement *q=rec(o,t,own[j]);rd_put_n(txt(o)," (",2);put_value(o,q,0,IN_CLAUSE);rd_put_n(txt(o),", ",2);put_value(o,q,1,IN_CLAUSE);rd_put_n(txt(o),")",1);visit(o,t,own[j]);o->phrased[t][own[j]]=1;}
   rd_put_n(txt(o),"\n",1);visit(o,t,own[at]);o->phrased[t][own[at]]=1;phrase=true;k=at;
  }else if(element_fits(e)&&e->type!=LAB_SKETCH_POLYGON){
   rd_indent(txt(o),indent);put_element_body(o,e);rd_put_n(txt(o),"\n",1);visit(o,t,own[k]);o->phrased[t][own[k]]=1;phrase=true;
  }else if(element_fits(e)&&e->type==LAB_SKETCH_POLYGON&&!e->fixed_mask){
   Text saved=piece_begin(o);bool ok=e->point_count>0;
   for(unsigned s=0;s<LAB_ELEMENT_VALUES&&ok;s++)ok=!e->expression[s][0];
   rd_indent(txt(o),indent);rd_put(txt(o),"%spolygon ",e->construction?"construction ":"");
   for(unsigned j=0;j<e->point_count&&ok;j++){
    char label[48];size_t q;ok=element_label(o,sketch,e->points[j],label,sizeof label)&&find(o,e->points[j],t,&q)&&((const LabSketchElement*)rec(o,t,q))->type==LAB_SKETCH_POINT;
    if(ok)rd_put(txt(o),"%s%s",j?", ":"",label);
   }
   rd_put_n(txt(o),"\n",1);piece_end(o,saved,ok);
   if(ok){visit(o,t,own[k]);o->phrased[t][own[k]]=1;phrase=true;}else emit_generic(o,t,own[k],indent);
  }else emit_generic(o,t,own[k],indent);
  (*lines)++;
  *single=*lines==1&&phrase&&memchr(txt(o)->data+mark,'\n',txt(o)->size-mark)==txt(o)->data+txt(o)->size-1;
 }
 free(own);
}
/* ---- constraints: distance line 1 = 20 mm | coincident point 1, line 2 end | radius circle 1 = r | ... ---- */
/*      fillet point 4 = 5 mm | chamfer line 1 end, line 2 = 2 mm | fillet rectangle 1 corner 3 = 5 mm (a corner of a rectangle, counted from 1) */
static void emit_constraint(Out *o,size_t i,LabId sketch,unsigned indent){
 int t=o->t.constraint;const LabSketchConstraint *c=rec(o,t,i);char a[48],b[48];size_t ai;
 bool corner=LAB_CONSTRAINT_CORNER(c->type)&&find(o,c->a,o->t.element,&ai)&&((const LabSketchElement*)rec(o,o->t.element,ai))->type==LAB_SKETCH_RECTANGLE;
 bool fits=(unsigned)c->type<COUNT(constraint_words)&&c->a_point<(corner?4u:2u)&&c->b_point<2&&element_label(o,sketch,c->a,a,sizeof a)&&(c->b?!corner&&element_label(o,sketch,c->b,b,sizeof b):!c->b_point);
 if(!fits){emit_generic(o,t,i,indent);return;}
 rd_indent(txt(o),indent);rd_put(txt(o),"%s %s",constraint_words[c->type],a);
 if(corner)rd_put(txt(o)," corner %u",c->a_point+1);else if(c->a_point)rd_put(txt(o)," end");
 if(c->b)rd_put(txt(o),", %s%s",b,c->b_point?" end":"");
 bool dimension=c->type==LAB_DISTANCE||c->type==LAB_RADIUS||c->type==LAB_DIAMETER||c->type==LAB_ANGLE_CONSTRAINT||LAB_CONSTRAINT_CORNER(c->type);
 if(dimension||c->expression[0]){rd_put(txt(o)," = ");put_expr(o,c->expression,sizeof c->expression,TO_LINE_END);}
 rd_put_n(txt(o),"\n",1);visit(o,t,i);o->phrased[t][i]=1;
}
/* ---- material "name": density 7800 kg/m³, E 200 GPa, ν 0.3 (the material and its one structural.material) ---- */
static long merged(Out *o,size_t material){
 if(!o->nest[o->t.smaterial])return -1;
 const Type *y=ty(o,o->t.smaterial);LabId id=id_of(o,o->t.material,material);long found=-1;size_t n=0;
 for(size_t j=0;j<n_of(o,o->t.smaterial);j++)if(gi(y,rec(o,o->t.smaterial,j),"material",0)==id){found=(long)j;n++;}
 if(n!=1)return -1;
 const void *s=rec(o,o->t.smaterial,(size_t)found),*m=rec(o,o->t.material,material);
 if(gu(y,s,"version")!=gu(y,y->defaults,"version")||gu(ty(o,o->t.material),m,"version")!=gu(ty(o,o->t.material),ty(o,o->t.material)->defaults,"version"))return -1;   /* `version` is a field of both */
 return found;
}
static void emit_material(Out *o,size_t i,unsigned indent){
 int t=o->t.material,ts=o->t.smaterial;const Type *y=ty(o,t),*ys=ty(o,ts);const LabMaterial *m=rec(o,t,i);long s=merged(o,i);
 unsigned char implied[sizeof(LabCommand)],implied_s[sizeof(LabCommand)];rd_default_of(o->c,y,m,implied);bool covered[FIELDS]={0},covered_s[FIELDS]={0};
 cover(y,covered,"name");cover(y,covered,"density");
 bool density=!same_double(m->density,gd(y,implied,"density",0));
 if(!density&&s<0&&strcmp(o->f->h[t][i],m->name)){emit_generic(o,t,i,indent);return;}   /* `material "x"` alone is the generic header: its handle must be the name */
 rd_indent(txt(o),indent);rd_put(txt(o),"material ");put_name(o,m->name,sizeof m->name);
 if(density||s>=0)rd_put(txt(o),":");
 if(density){rd_put(txt(o)," density ");put_q(o,LAB_RU_DENSITY,m->density,NULL);}
 if(s>=0){
  const void *r=rec(o,ts,(size_t)s);
  rd_put(txt(o),"%s E ",density?",":"");put_q(o,LAB_RU_MODULUS,gd(ys,r,"young",0),NULL);rd_put(txt(o),", \xCE\xBD ");put_q(o,LAB_RU_NONE,gd(ys,r,"poisson",0),NULL);
  cover(ys,covered_s,"material");cover(ys,covered_s,"young");cover(ys,covered_s,"poisson");rd_default_of(o->c,ys,r,implied_s);
 }
 rd_put_n(txt(o),"\n",1);
 details(o,t,m,implied,covered,indent+INDENT);visit(o,t,i);o->phrased[t][i]=1;
 if(s>=0){details(o,ts,rec(o,ts,(size_t)s),implied_s,covered_s,indent+INDENT);visit(o,ts,(size_t)s);o->phrased[ts][s]=1;}
}
/* ---- static study "name": mesh 20 mm, refine 2 times, 6 modes; its regions, supports, loads and convergence studies inside ---- */
static void emit_region(Out *o,size_t i,unsigned indent);
static void emit_support(Out *o,int t,size_t i,LabId study,unsigned indent);
static void emit_convergence(Out *o,size_t i,unsigned indent);
static void emit_study(Out *o,size_t i,unsigned indent){
 int t=o->t.study;const Type *y=ty(o,t);const LabStructuralStudy *s=rec(o,t,i);
 if(s->type>=COUNT(study_words)){emit_generic(o,t,i,indent);return;}
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,s,implied);const LabStructuralStudy *d=(const LabStructuralStudy*)implied;bool covered[FIELDS]={0};
 cover(y,covered,"type");cover(y,covered,"name");cover(y,covered,"size");cover(y,covered,"refinement");cover(y,covered,"modes");
 rd_indent(txt(o),indent);rd_put(txt(o),"%s study ",study_words[s->type]);put_name(o,s->name,sizeof s->name);
 const char *sep=": ";
 if(s->idealization<=2){cover(y,covered,"idealization");if(s->idealization!=d->idealization){rd_put(txt(o),"%s%s",sep,(const char*[]){"solid","beam","shell"}[s->idealization]);sep=", ";}}
 if(s->element_order<=2){cover(y,covered,"element_order");if(s->element_order!=d->element_order||(!s->idealization&&s->type<=1)){rd_put(txt(o),"%s%s",sep,(const char*[]){"legacy T4","T4","T10"}[s->element_order]);sep=", ";}}
 if(!same_double(s->size,d->size)){rd_put(txt(o),"%smesh ",sep);put_q(o,LAB_RU_LENGTH,s->size,NULL);sep=", ";}
 if(s->refinement!=d->refinement){rd_put(txt(o),"%srefine %u time%s",sep,s->refinement,s->refinement==1?"":"s");sep=", ";}
 if(s->modes!=d->modes){rd_put(txt(o),"%s%u mode%s",sep,s->modes,s->modes==1?"":"s");sep=", ";}
 rd_put_n(txt(o),"\n",1);
 details(o,t,s,implied,covered,indent+INDENT);visit(o,t,i);o->phrased[t][i]=1;
 int kinds[]={o->t.region,o->t.bc,o->t.load};
 for(size_t k=0;k<3;k++){int c=kinds[k];if(!o->nest[c])continue;
  for(size_t j=0;j<n_of(o,c);j++)if(!o->done[c][j]&&gi(ty(o,c),rec(o,c,j),"study",0)==s->id){if(c==o->t.region)emit_region(o,j,indent+INDENT);else emit_support(o,c,j,s->id,indent+INDENT);}}
 if(o->nest[o->t.verification])for(size_t j=0;j<n_of(o,o->t.verification);j++)if(!o->done[o->t.verification][j]&&gi(ty(o,o->t.verification),rec(o,o->t.verification,j),"target",0)==s->id)emit_convergence(o,j,indent+INDENT);
}
/* ---- region "part" in "material" at 20 °C ---- */
static void emit_region(Out *o,size_t i,unsigned indent){
 int t=o->t.region;const Type *y=ty(o,t);const LabStructuralRegion *r=rec(o,t,i);
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,r,implied);bool covered[FIELDS]={0};
 cover(y,covered,"study");cover(y,covered,"part");cover(y,covered,"material");cover(y,covered,"temperature");
 Text saved=piece_begin(o);
 rd_indent(txt(o),indent);rd_put(txt(o),"region ");bool fits=put_entity(o,r->part);rd_put(txt(o)," in ");fits=fits&&put_smaterial(o,r->material);
 if(!same_double(r->temperature,gd(y,implied,"temperature",0))){rd_put(txt(o)," at ");put_q(o,LAB_RU_TEMPERATURE,r->temperature,NULL);}
 rd_put_n(txt(o),"\n",1);
 if(fits){details(o,t,r,implied,covered,indent+INDENT);visit(o,t,i);o->phrased[t][i]=1;}
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}

/* ---- faces: `bottom face of "part"`, `start face of "extrude"`, `side 3 of "extrude"`, `side 1 of circle 2 of "extrude"`, `side faces of "extrude"`,
        `plane x = 100 mm ± 1e-6 mm of "part"`, `point (x, y, z) mm ± r of "part"`, `box (x, y, z) mm ± (hx, hy, hz) mm of "part"`, `whole region of "part"` ---- */
static const PartFaces *faces_of(Out *o,LabId part){
 for(size_t i=0;i<o->pf_count;i++)if(o->pf[i].part==part)return o->pf+i;
 PartFaces *v=realloc(o->pf,(o->pf_count+1)*sizeof *v);if(!v)return NULL;o->pf=v;
 PartFaces *f=o->pf+o->pf_count++;*f=(PartFaces){part,NULL,0,false};
 if(!o->cad_tried){o->cad_tried=true;o->cad=lab_cad_cache_create();if(o->cad)(void)lab_cad_update(o->cad,o->p);}
 if(o->cad)f->ok=!lab_part_faces(o->cad,o->p,part,&f->faces,&f->count).code;
 return f;
}
/* the region of a study the parser finds for a part: the only one with that part */
static long region_of(const Out *o,LabId study,LabId part){
 long found=-1;const Type *y=ty(o,o->t.region);
 for(size_t j=0;j<n_of(o,o->t.region);j++){const void *r=rec(o,o->t.region,j);if(gi(y,r,"study",0)==study&&gi(y,r,"part",0)==part){if(found>=0)return -2;found=(long)j;}}
 return found;
}
/* the features a face can be named on: those of the parts of the regions of the study */
static bool study_feature(const Out *o,int t,size_t i,const void *study){
 LabId part=gi(ty(o,t),rec(o,t,i),"part",0);const Type *y=ty(o,o->t.region);
 for(size_t j=0;j<n_of(o,o->t.region);j++){const void *r=rec(o,o->t.region,j);if(gi(y,r,"study",0)==*(const LabId*)study&&gi(y,r,"part",0)==part)return true;}
 return false;
}
static bool put_face(Out *o,int t,const void *r,LabId study,bool thermal,bool *covered){
 const Type *y=ty(o,t);unsigned selector=gu(y,r,"selector");LabId region=gi(y,r,"region",0);size_t ri;
 if(!find(o,region,o->t.region,&ri)||gi(ty(o,o->t.region),rec(o,o->t.region,ri),"study",0)!=study)return false;
 LabId part=gi(ty(o,o->t.region),rec(o,o->t.region,ri),"part",0);
 if(region_of(o,study,part)!=(long)ri)return false;
 unsigned char def[sizeof(LabCommand)];rd_default_of(o->c,y,r,def);
 cover(y,covered,"selector");cover(y,covered,"region");
 if(selector==0){
  LabId generator=gi(y,r,"generator",0),element=gi(y,r,"element",0);unsigned role=gu(y,r,"role"),side=gu(y,r,"side");size_t gix;
  if(role>2||!find(o,generator,o->t.feature,&gix))return false;
  const LabFeature *g=rec(o,o->t.feature,gix);if(g->part!=part)return false;
  cover(y,covered,"generator");cover(y,covered,"element");cover(y,covered,"role");cover(y,covered,"side");
  bool canonical=role==LAB_SURFACE_SIDE?element!=0:(!element&&!side);
  const PartFaces *f=canonical?faces_of(o,part):NULL;
  if(f&&f->ok){
   int at=lab_face_find(f->faces,f->count,generator,role,element,side);
   if(at>=0&&f->faces[at].orientation>=0&&lab_face_by_orientation(f->faces,f->count,f->faces[at].orientation)==at){
    rd_put(txt(o),"%s face of ",lab_face_orientation_word(f->faces[at].orientation));return put_entity(o,part);
   }
  }
  if(named(o,o->t.feature,g->name,sizeof g->name,study_feature,&study)!=1)return false;
  if(role!=LAB_SURFACE_SIDE){if(element||side)return false;rd_put(txt(o),"%s face of ",role==LAB_SURFACE_START?"start":"end");}
  else if(!element){if(side)return false;rd_put(txt(o),"side faces of ");}
  else{
   /* the face of a sketch element (side N [of circle 2]) or of a corner (side 1 of fillet 2); made by the generator's own sketch, or by the tool of a Boolean
      whose result has this generator: `side 1 of "Hole" in "Plate"` (the tool is the one Extrude or Revolve of the part with that sketch) */
   size_t ei,ci,si;LabId sketch;const LabSketchElement *e=NULL;bool corner=false;
   if(side==UINT_MAX)return false;
   if(find(o,element,o->t.element,&ei)){e=rec(o,o->t.element,ei);sketch=e->sketch;}
   else if(find(o,element,o->t.constraint,&ci)){const LabSketchConstraint *k=rec(o,o->t.constraint,ci);if(!LAB_CONSTRAINT_CORNER(k->type)||side||!o->nest[o->t.constraint])return false;sketch=k->sketch;corner=true;}
   else return false;
   const LabFeature *maker=g;
   if(!g->input||sketch!=g->input){
    maker=NULL;for(size_t j=0;j<n_of(o,o->t.feature);j++){const LabFeature *f=rec(o,o->t.feature,j);if(f->part==g->part&&f->input==sketch&&(f->type==LAB_FEATURE_EXTRUDE||f->type==LAB_FEATURE_REVOLVE)){if(maker)return false;maker=f;}}
    if(!maker||named(o,o->t.feature,maker->name,sizeof maker->name,study_feature,&study)!=1)return false;
   }
   if(!find(o,sketch,o->t.feature,&si)||!o->phrased[o->t.feature][si]||!o->nest[o->t.element])return false;
   rd_put(txt(o),"side %u of ",side+1);
   char label[48];
   if(corner){if(!corner_label(o,sketch,element,label,sizeof label))return false;rd_put(txt(o),"%s of ",label);}
   else{
    size_t profiles=0;for(size_t j=0;j<n_of(o,o->t.element);j++){const void *v=rec(o,o->t.element,j);if(gi(ty(o,o->t.element),v,"sketch",0)==sketch&&profile_element(ty(o,o->t.element),v))profiles++;}
    if(!(profiles==1&&profile_element(ty(o,o->t.element),e))){if(!element_label(o,sketch,element,label,sizeof label))return false;rd_put(txt(o),"%s of ",label);}
   }
   if(maker!=g){put_name(o,maker->name,sizeof maker->name);rd_put(txt(o)," in ");}
  }
  put_name(o,g->name,sizeof g->name);return true;
 }
 double tolerance=gd(y,r,"tolerance",0);bool tolerance_shown=!same_double(tolerance,gd(y,def,"tolerance",0));
 switch(selector){
 case 1:{
  unsigned axis=gu(y,r,"axis");if(axis>2)return false;
  rd_put(txt(o),"plane %c = ","xyz"[axis]);put_q(o,LAB_RU_LENGTH,gd(y,r,"coordinate",0),NULL);
  if(tolerance_shown){rd_put(txt(o)," \xC2\xB1 ");put_q(o,LAB_RU_LENGTH,tolerance,NULL);}
  cover(y,covered,"axis");cover(y,covered,"coordinate");cover(y,covered,"tolerance");break;
 }
 case 2:rd_put(txt(o),thermal?"whole boundary":"whole region");break;
 case 3:case 4:{
  if(thermal)return false;
  double c[3]={gd(y,r,"px",0),gd(y,r,"py",0),gd(y,r,"pz",0)},h[3]={gd(y,r,"hx",0),gd(y,r,"hy",0),gd(y,r,"hz",0)};
  rd_put(txt(o),"%s ",selector==3?"point":"box");rd_put_double(txt(o),LAB_RU_LENGTH,c,3,NULL,true);
  cover(y,covered,"px");cover(y,covered,"py");cover(y,covered,"pz");
  if(selector==3){if(tolerance_shown){rd_put(txt(o)," \xC2\xB1 ");put_q(o,LAB_RU_LENGTH,tolerance,NULL);}cover(y,covered,"tolerance");}
  else{rd_put(txt(o)," \xC2\xB1 ");rd_put_double(txt(o),LAB_RU_LENGTH,h,3,NULL,true);cover(y,covered,"hx");cover(y,covered,"hy");cover(y,covered,"hz");}
  break;
 }
 default:return false;
 }
 rd_put(txt(o)," of ");return put_entity(o,part);
}
/* ---- supports: fixed [x y z rx ry rz] FACE; loads: force 2 kN down at FACE, pressure 3 MPa on FACE, gravity 9.81 m/s² down on FACE, ... ---- */
static void put_vector(Out *o,LabReadableUnit kind,const double v[3]){
 size_t nonzero=0;int axis=-1;
 for(int j=0;j<3;j++)if(!same_double(v[j],0.0)){nonzero++;axis=j;}
 if(nonzero==1&&!isnan(v[axis])&&v[axis]!=0){
  double magnitude=fabs(v[axis]);put_q(o,kind,magnitude,NULL);
  if(axis==2)rd_put(txt(o),v[axis]<0?" down":" up");else rd_put(txt(o)," along %c%c",v[axis]<0?'-':'+',"xy"[axis]);
 }else rd_put_double(txt(o),kind,v,3,NULL,true);
}
static void emit_support(Out *o,int t,size_t i,LabId study,unsigned indent){
 const Type *y=ty(o,t);const void *r=rec(o,t,i);bool load=t==o->t.load;
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,r,implied);bool covered[FIELDS]={0};cover(y,covered,"study");
 Text saved=piece_begin(o);bool fits=o->nest[o->t.region];
 rd_indent(txt(o),indent);
 if(!load){
  unsigned mask=gu(y,r,"mask");rd_put(txt(o),mask==63?"clamped ":"fixed ");cover(y,covered,"mask");
  if(mask!=7&&mask!=63){if(!mask)rd_put(txt(o),"none ");else if(mask>>6)fits=false;else for(unsigned b=0;b<6;b++)if(mask>>b&1)rd_put(txt(o),"%s ",(const char*[]){"x","y","z","rx","ry","rz"}[b]);}
 }else{
  unsigned type=gu(y,r,"type");cover(y,covered,"type");
  if(type>=COUNT(load_words))fits=false;
  else{
   rd_put(txt(o),"%s ",load_words[type]);
   if(type==2){put_q(o,LAB_RU_STRESS,gd(y,r,"pressure",0),NULL);cover(y,covered,"pressure");}
   else{double v[3]={gd(y,r,"x",0),gd(y,r,"y",0),gd(y,r,"z",0)};put_vector(o,rd_unit_of(y,(size_t)fk(y,"x"),r,0),v);cover(y,covered,"x");cover(y,covered,"y");cover(y,covered,"z");}
   rd_put(txt(o),type==2||type==3?" on ":" at ");
  }
 }
 fits=fits&&put_face(o,t,r,study,false,covered);
 rd_put_n(txt(o),"\n",1);
 if(fits){details(o,t,r,implied,covered,indent+INDENT);visit(o,t,i);o->phrased[t][i]=1;}
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- convergence "name": mesh 250 mm, 4 levels, ratio 2, metric 6 (a verification study of the study it is written in) ---- */
static void emit_convergence(Out *o,size_t i,unsigned indent){
 int t=o->t.verification;const Type *y=ty(o,t);const void *v=rec(o,t,i);unsigned kind=gu(y,v,"kind");
 if(kind>=COUNT(convergence_words)){emit_generic(o,t,i,indent);return;}
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,v,implied);bool covered[FIELDS]={0};
 const char *f[]={"target","name","kind","initial","levels","ratio","metric"};for(size_t k=0;k<COUNT(f);k++)cover(y,covered,f[k]);
 rd_indent(txt(o),indent);rd_put(txt(o),"convergence ");put_name(o,gs(y,v,"name",0),gw(y,"name"));rd_put(txt(o),": %s ",convergence_words[kind]);
 put_q(o,convergence_units[kind],gd(y,v,"initial",0),NULL);rd_put(txt(o),", %u levels, ratio ",gu(y,v,"levels"));put_q(o,LAB_RU_NONE,gd(y,v,"ratio",0),NULL);
 rd_put(txt(o),", metric %u\n",gu(y,v,"metric"));
 details(o,t,v,implied,covered,indent+INDENT);visit(o,t,i);o->phrased[t][i]=1;
}
/* ---- ask "name": stress ≤ 235 MPa of "part" from "study" with evidence "convergence" and "study 2" | stress ≤ yield of "steel" / 1.5 ... ---- */
static void emit_ask(Out *o,size_t i,unsigned indent){
 int t=o->t.requirement;const Type *y=ty(o,t);const LabRequirement *q=rec(o,t,i);
 unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,q,implied);bool covered[FIELDS]={0};LabRequirement *d=(LabRequirement*)implied;
 const char *f[]={"quantity","qualifier","sense","limit_source","target","count","study","evidence","name"};for(size_t k=0;k<COUNT(f);k++)cover(y,covered,f[k]);
 bool fits=q->quantity<COUNT(quantity_words)&&q->sense<2&&q->limit_source<2&&q->count<=LAB_REQUIREMENT_CASES;
 if(fits&&q->quantity==LAB_REQ_STRESS)fits=q->qualifier<COUNT(stress_words)&&q->axis<=2;
 else if(fits&&q->quantity==LAB_REQ_DISPLACEMENT)fits=q->qualifier<=3;
 else if(fits)fits=!q->qualifier;
 for(unsigned k=q->count;k<LAB_REQUIREMENT_CASES&&fits;k++)fits=!q->study[k]&&!q->evidence[k];
 Text saved=piece_begin(o);
 if(fits){
  rd_indent(txt(o),indent);rd_put(txt(o),"ask ");put_name(o,q->name,sizeof q->name);rd_put(txt(o),": ");
  if(q->quantity==LAB_REQ_STRESS){rd_put(txt(o),"%s",stress_words[q->qualifier]);if(q->axis)rd_put(txt(o)," along %s",xyz_words[q->axis]);cover(y,covered,"axis");}
  else if(q->quantity==LAB_REQ_DISPLACEMENT){rd_put(txt(o),"displacement");if(q->qualifier)rd_put(txt(o)," along %s",xyz_words[q->qualifier-1]);}
  else rd_put(txt(o),"%s",quantity_words[q->quantity]);
  rd_put(txt(o)," %s ",q->sense==LAB_REQ_AT_MOST?"\xE2\x89\xA4":"\xE2\x89\xA5");
  LabReadableUnit kind=quantity_units[q->quantity];
  if(q->limit_source==LAB_REQ_LIMIT_VALUE){
   int unit=lab_q_display_unit(kind,&q->limit,1,q->unit);put_q(o,kind,q->limit,q->unit);cover(y,covered,"limit");
   requirement_unit(q->quantity,kind,unit,d->unit);   /* the unit the written limit implies; another one follows as a detail */
  }else{
   rd_put(txt(o),"yield of ");fits=put_smaterial(o,q->limit_material);rd_put(txt(o)," / ");put_q(o,LAB_RU_NONE,q->safety_factor,NULL);
   cover(y,covered,"limit_material");cover(y,covered,"safety_factor");d->limit_property=LAB_REQ_PROPERTY_YIELD;memset(d->unit,0,sizeof d->unit);
  }
  if(q->target){rd_put(txt(o)," of ");size_t ti;if(find(o,q->target,o->t.entity,&ti))fits=fits&&put_entity(o,q->target);else if(find(o,q->target,o->t.region,&ti))put_typed(o,o->t.region,ti);else fits=false;}
  for(unsigned k=0;k<q->count&&fits;k++){
   rd_put(txt(o),k?" and ":" from ");fits=put_study(o,q->study[k]);
   if(q->evidence[k]){rd_put(txt(o)," with evidence ");fits=fits&&put_verification(o,q->evidence[k]);}
  }
  rd_put_n(txt(o),"\n",1);
  if(fits)details(o,t,q,implied,covered,indent+INDENT);
 }
 piece_end(o,saved,fits);
 if(fits){visit(o,t,i);o->phrased[t][i]=1;}else emit_generic(o,t,i,indent);
}

/* =====================================================================================================================================================
   step 4b: the phrases of circuits, mechanics, thermal and fluids (records -> text). Same rules: a phrase states its covered fields exactly, the other fields
   that differ from the default follow as detail lines, a record that does not fit keeps its generic block. Records without a name are written by what they
   join (`body of "Arm"`, `revolute joint "Arm" to "Base"`); their handles are their positions, as in the generic layer.
   ===================================================================================================================================================== */
static const char *const device_words[]={"resistor","capacitor","inductor","voltage source","current source","switch","diode","battery","motor","bridge","dac"};
static const char *const pin_words[]={"gpio input","gpio output","adc","pwm","dac"};
static const char *const motion_words[]={"static","dynamic","kinematic"};
static const char *const collider_words[]={"plane","sphere","box","capsule","cylinder"};
static const char *const joint_words[]={"fixed","revolute","prismatic","distance","spherical"};
static const char *const actuator_words[]={"torque","force","velocity","servo"};
static const char *const signal_words[]={"low","high","unknown","high impedance"};
static const char *const sensor_words[]={"angle","speed"};
static const char *const logic_words[]={"not","and","or","delay","comparator"};
static const char *const connection_words[]={"conductance","ideal contact","insulated"};
static const char *const boundary_words[]={"heat source","fixed temperature","convection","radiation"};
static const char *const tstudy_words[]={"steady","transient"};
static const char *const tbc_words[]={"fixed temperature","heat flux","convection"};
static const char *const fnode_words[]={"junction","reservoir","vented tank"};
static const char *const fcomp_words[]={"pipe","minor loss","valve","pump"};
static const char *const flow_words[]={"laminar","SST","ideal gas"};
static const char *const fbc_words[]={"wall","velocity inlet","pressure outlet","slip","periodic"};
static const char *const fface_words[]={"left","right","bottom","top"};
static const char *const settings_words[]={"simulation settings","circuit settings","thermal settings"};
static void clause(Out *o,const char **sep){rd_put(txt(o),"%s",*sep);*sep=", ";}
static bool differs(const Type *y,const void *r,const unsigned char *implied,const char *field){int k=fk(y,field);return k>=0&&!rd_field_equal(y->r->fields+k,r,implied);}
static void put_field_q(Out *o,int t,const void *r,const char *field){const Type *y=ty(o,t);int k=fk(y,field);put_q(o,rd_unit_of(y,(size_t)k,r,0),gd(y,r,field,0),NULL);}
static void put_range(Out *o,int t,const void *r,const char *lo,const char *hi){put_field_q(o,t,r,lo);rd_put(txt(o)," .. ");put_field_q(o,t,r,hi);}
/* a record of one of `types` by its name when the name is non-empty and names it alone among them; a record without a name by its handle when no record of
   them has that handle as its name; else `type "handle"`: the lookups of reference() below. False when the ID is none of those types. */
static bool put_record(Out *o,const int *types,size_t count,LabId id){
 if(!id){rd_put(txt(o),"none");return true;}
 int t=-1;size_t i=0;for(size_t j=0;j<count&&t<0;j++)if(types[j]>=0&&find(o,id,types[j],&i))t=types[j];
 if(t<0)return false;
 bool has_name=ty(o,t)->name_field>=0;const char *key=has_name?name_of(o,t,i):o->f->h[t][i];size_t total=0;
 for(size_t j=0;j<count;j++)if(types[j]>=0&&ty(o,types[j])->name_field>=0)total+=named(o,types[j],key,HANDLE,NULL,NULL);
 if(*key&&strlen(key)<HANDLE&&(has_name?total==1:total==0))put_name(o,key,HANDLE);else put_typed(o,t,i);
 return true;
}
static bool put_one(Out *o,int t,LabId id){return put_record(o,&t,1,id);}
/* a body by the name of its entity, when that name names the entity of one body only */
static const char *body_key(const Out *o,size_t i){size_t e;LabId entity=gi(ty(o,o->t.body),rec(o,o->t.body,i),"entity",0);return entity&&find(o,entity,o->t.entity,&e)?name_of(o,o->t.entity,e):NULL;}
static bool put_body(Out *o,LabId id){
 size_t i;if(!id){rd_put(txt(o),"none");return true;}if(!find(o,id,o->t.body,&i))return false;
 const char *key=body_key(o,i);size_t n=0;
 if(key&&*key)for(size_t j=0;j<n_of(o,o->t.body);j++){const char *other=body_key(o,j);if(other&&!strcmp(other,key))n++;}
 if(key&&*key&&n==1)put_name(o,key,LAB_NAME_CAP);else put_typed(o,o->t.body,i);
 return true;
}
/* a pin by its label in its controller, `pwm 2 of "controller"`, when no other pin of that controller has the same kind and index */
static bool put_pin(Out *o,LabId id){
 size_t i;if(!find(o,id,o->t.pin,&i))return false;
 const Type *y=ty(o,o->t.pin);const void *p=rec(o,o->t.pin,i);unsigned type=gu(y,p,"type"),index=gu(y,p,"index");LabId controller=gi(y,p,"controller",0);size_t n=0,ci;
 for(size_t j=0;j<n_of(o,o->t.pin);j++){const void *q=rec(o,o->t.pin,j);if(gi(y,q,"controller",0)==controller&&gu(y,q,"type")==type&&gu(y,q,"index")==index)n++;}
 if(type>=COUNT(pin_words)||n!=1||!controller||!find(o,controller,o->t.controller,&ci)){put_typed(o,o->t.pin,i);return true;}
 rd_put(txt(o),"%s %u of ",pin_words[type],index);return put_one(o,o->t.controller,controller);
}
/* a terminal by its label, `terminal 2 of "R1"` (ordinal + 1), when it is the only one of its device with that ordinal */
static bool put_terminal(Out *o,LabId id){
 size_t i;if(!find(o,id,o->t.terminal,&i))return false;
 const Type *y=ty(o,o->t.terminal);const void *p=rec(o,o->t.terminal,i);LabId device=gi(y,p,"device",0);unsigned ordinal=gu(y,p,"ordinal");size_t n=0,di;
 for(size_t j=0;j<n_of(o,o->t.terminal);j++){const void *q=rec(o,o->t.terminal,j);if(gi(y,q,"device",0)==device&&gu(y,q,"ordinal")==ordinal)n++;}
 if(n!=1||!device||ordinal==UINT_MAX||!find(o,device,o->t.device,&di)){put_typed(o,o->t.terminal,i);return true;}
 rd_put(txt(o),"terminal %u of ",ordinal+1);return put_one(o,o->t.device,device);
}
/* `KIND "name"` of a named record: false (the generic block) when the name is empty: an empty name has no handle of its own */
static bool head_name(Out *o,unsigned indent,const char *keyword,int t,size_t i){
 const char *name=name_of(o,t,i);if(!*name||strlen(name)>=HANDLE)return false;
 rd_indent(txt(o),indent);rd_put(txt(o),"%s ",keyword);put_name(o,name,HANDLE);return true;
}
static void finish(Out *o,int t,size_t i,const void *r,const unsigned char *implied,const bool *covered,unsigned indent){
 rd_put_n(txt(o),"\n",1);details(o,t,r,implied,covered,indent+INDENT);visit(o,t,i);o->phrased[t][i]=1;
}
#define PHRASE_BEGIN(type) int t=(type);const Type *y=ty(o,t);const void *r=rec(o,t,i);unsigned char implied[sizeof(LabCommand)];rd_default_of(o->c,y,r,implied);bool covered[FIELDS]={0};(void)y
#define COVER(...) do{const char *f_[]={__VA_ARGS__};for(size_t k_=0;k_<COUNT(f_);k_++)cover(y,covered,f_[k_]);}while(0)

/* ---- circuits: net "name": ground ---- */
static void emit_net(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.net);unsigned ground=gu(y,r,"ground");
 if(ground>1||(!ground&&strcmp(o->f->h[t][i],name_of(o,t,i)))){emit_generic(o,t,i,indent);return;}   /* `net "x"` alone is the generic header: its handle must be the name */
 Text saved=piece_begin(o);bool fits=head_name(o,indent,"net",t,i);if(fits&&ground)rd_put(txt(o),": ground");COVER("name","ground");
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- resistor "R1": 4.7 kΩ, of "part", on "joint 1", driven by pwm 2 of "controller", between "VCC" and "OUT" ---- */
static void emit_device(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.device);unsigned type=gu(y,r,"type");
 if(type>=COUNT(device_words)){emit_generic(o,t,i,indent);return;}
 COVER("type","name","parameter","entity","joint","control");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,device_words[type],t,i);const char *sep=": ";
 int kp=fk(y,"parameter");const AgentField *a=y->r->fields+kp;size_t n=a->count;
 while(n&&rd_element_equal(a,(const char*)r+a->offset+(n-1)*a->width,implied+a->offset+(n-1)*a->width))n--;
 if(!n&&lab_device_parameter_info(type,0))n=1;   /* the main value is always said: `capacitor "C1": 1 µF` */
 for(size_t e=0;e<n;e++){clause(o,&sep);put_q(o,rd_unit_of(y,(size_t)kp,r,e),gd(y,r,"parameter",e),NULL);}
 LabId entity=gi(y,r,"entity",0),joint=gi(y,r,"joint",0),control=gi(y,r,"control",0);size_t ci;
 if(entity){clause(o,&sep);rd_put(txt(o),"of ");fits=fits&&put_entity(o,entity);}
 if(joint){clause(o,&sep);rd_put(txt(o),"on ");fits=fits&&put_one(o,o->t.joint,joint);}
 if(control){clause(o,&sep);rd_put(txt(o),"driven by ");if(find(o,control,o->t.pin,&ci))fits=fits&&put_pin(o,control);else{const int types[]={o->t.signal,o->t.pin};fits=fits&&put_record(o,types,2,control);}}
 /* its terminals, in table order, the k-th with ordinal k */
 size_t *own=NULL,count=0;
 if(o->nest[o->t.terminal]){
  const Type *yt=ty(o,o->t.terminal);size_t nt=n_of(o,o->t.terminal);own=malloc((nt?nt:1)*sizeof *own);if(!own){txt(o)->failed=true;fits=false;}
  for(size_t j=0;own&&j<nt;j++)if(gi(yt,rec(o,o->t.terminal,j),"device",0)==id_of(o,t,i))own[count++]=j;
  bool ordered=true;for(size_t k=0;k<count;k++)ordered=ordered&&gu(yt,rec(o,o->t.terminal,own[k]),"ordinal")==k;
  if(!ordered)count=0;
  if(count){clause(o,&sep);rd_put(txt(o),"between ");
   for(size_t k=0;k<count;k++){if(k)rd_put(txt(o),k+1==count?" and ":", ");fits=fits&&put_one(o,o->t.net,gi(yt,rec(o,o->t.terminal,own[k]),"net",0));}}
 }
 if(fits){finish(o,t,i,r,implied,covered,indent);for(size_t k=0;k<count;k++){visit(o,o->t.terminal,own[k]);o->phrased[o->t.terminal][own[k]]=1;}}
 free(own);piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- controller "name": every 1 ms, of "part"; its pins inside: adc 0 reads "Encoder0": -100 V .. 100 V, 20 bits ---- */
static void emit_pin(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.pin);unsigned type=gu(y,r,"type");
 if(type>=COUNT(pin_words)){emit_generic(o,t,i,indent);return;}
 COVER("controller","source","index","type","low","high","frequency","bits");
 Text saved=piece_begin(o);bool fits=true;const char *sep=": ";
 rd_indent(txt(o),indent);rd_put(txt(o),"%s %u",pin_words[type],gu(y,r,"index"));
 LabId source=gi(y,r,"source",0);
 if(source){const int types[]={o->t.net,o->t.sensor,o->t.signal};rd_put(txt(o),type==LAB_PIN_GPIO_IN||type==LAB_PIN_ADC?" reads ":" drives ");fits=put_record(o,types,3,source);}
 if(differs(y,r,implied,"low")||differs(y,r,implied,"high")){clause(o,&sep);put_range(o,t,r,"low","high");}
 if(differs(y,r,implied,"bits")){clause(o,&sep);rd_put(txt(o),"%u bits",gu(y,r,"bits"));}
 if(differs(y,r,implied,"frequency")){clause(o,&sep);put_field_q(o,t,r,"frequency");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
static void emit_controller(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.controller);COVER("name","period","entity");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,"controller",t,i);
 rd_put(txt(o),": every ");put_field_q(o,t,r,"period");   /* always: `controller "x"` alone would be the generic header, and its pins could not be inside it */
 LabId entity=gi(y,r,"entity",0);if(entity){rd_put(txt(o),", of ");fits=fits&&put_entity(o,entity);}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits){emit_generic(o,t,i,indent);return;}
 if(o->nest[o->t.pin])for(size_t j=0;j<n_of(o,o->t.pin);j++)if(!o->done[o->t.pin][j]&&gi(ty(o,o->t.pin),rec(o,o->t.pin,j),"controller",0)==id_of(o,t,i))emit_pin(o,j,indent+INDENT);
}
/* ---- angle sensor "Encoder0": on "joint 1", of "part" ---- */
static void emit_sensor(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.sensor);unsigned type=gu(y,r,"type");
 if(type>=COUNT(sensor_words)){emit_generic(o,t,i,indent);return;}
 COVER("type","name","joint","entity");
 char keyword[32];snprintf(keyword,sizeof keyword,"%s sensor",sensor_words[type]);
 Text saved=piece_begin(o);bool fits=head_name(o,indent,keyword,t,i);const char *sep=": ";
 LabId joint=gi(y,r,"joint",0),entity=gi(y,r,"entity",0);
 if(joint){clause(o,&sep);rd_put(txt(o),"on ");fits=fits&&put_one(o,o->t.joint,joint);}
 if(entity){clause(o,&sep);rd_put(txt(o),"of ");fits=fits&&put_entity(o,entity);}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- signal "name": initially high ---- */
static void emit_signal(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.signal);unsigned initial=gu(y,r,"initial");bool stated=differs(y,r,implied,"initial");
 if(initial>=COUNT(signal_words)||(!stated&&strcmp(o->f->h[t][i],name_of(o,t,i)))){emit_generic(o,t,i,indent);return;}
 COVER("name","initial");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,"signal",t,i);if(stated)rd_put(txt(o),": initially %s",signal_words[initial]);
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- not gate from "enable" to "ready": delay 1 µs | and gate from "a" and "b" to "c" | comparator gate from "net" to "s": threshold 2.5 V ---- */
static void emit_logic(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.logic);unsigned type=gu(y,r,"type");
 if(type>=COUNT(logic_words)){emit_generic(o,t,i,indent);return;}
 COVER("type","input_a","input_b","output","delay","threshold");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"%s gate from ",logic_words[type]);
 const int inputs[]={o->t.signal,o->t.net};bool fits=put_record(o,inputs,2,gi(y,r,"input_a",0));
 LabId second=gi(y,r,"input_b",0);if(second){rd_put(txt(o)," and ");fits=fits&&put_one(o,o->t.signal,second);}
 rd_put(txt(o)," to ");fits=fits&&put_one(o,o->t.signal,gi(y,r,"output",0));const char *sep=": ";
 if(differs(y,r,implied,"delay")){clause(o,&sep);rd_put(txt(o),"delay ");put_field_q(o,t,r,"delay");}
 if(differs(y,r,implied,"threshold")){clause(o,&sep);rd_put(txt(o),"threshold ");put_field_q(o,t,r,"threshold");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- symbol of "device": at (420, 130), rotation 1 ---- */
static void emit_symbol(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.symbol);COVER("device","x","y","rotation");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"symbol of ");bool fits=put_one(o,o->t.device,gi(y,r,"device",0));
 double xy[2]={gd(y,r,"x",0),gd(y,r,"y",0)};rd_put(txt(o),": at ");rd_put_double(txt(o),LAB_RU_NONE,xy,2,NULL,true);
 if(differs(y,r,implied,"rotation"))rd_put(txt(o),", rotation %u",gu(y,r,"rotation"));
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- wire terminal 1 of "R1" to terminal 2 of "R2" ---- */
static void emit_wire(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.wire);COVER("from","to");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"wire ");
 LabId from=gi(y,r,"from",0),to=gi(y,r,"to",0);bool fits=from&&to&&put_terminal(o,from);rd_put(txt(o)," to ");fits=fits&&put_terminal(o,to);
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- simulation settings, circuit settings, thermal settings: the settings of a domain, their fields as details ---- */
static void emit_settings(Out *o,int type,size_t i,unsigned indent,const char *keyword){
 PHRASE_BEGIN(type);rd_indent(txt(o),indent);rd_put(txt(o),"%s",keyword);finish(o,t,i,r,implied,covered,indent);
}

/* ---- mechanics: body of "Arm": dynamic, 1.2 kg, box collider (the body and its one collider) ---- */
static long body_collider(Out *o,size_t body){
 if(!o->nest[o->t.collider])return -1;
 const Type *y=ty(o,o->t.collider);LabId id=id_of(o,o->t.body,body);long found=-1;size_t n=0;
 for(size_t j=0;j<n_of(o,o->t.collider);j++)if(gi(y,rec(o,o->t.collider,j),"body",0)==id){found=(long)j;n++;}
 if(n!=1)return -1;
 const void *c=rec(o,o->t.collider,(size_t)found);
 /* `center` is a field of both: a detail line of the collider's center would be read as the body's */
 if(gu(y,c,"type")>=COUNT(collider_words)||!rd_field_equal(fld(y,"center"),c,y->defaults))return -1;
 return found;
}
static void emit_body(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.body);unsigned motion=gu(y,r,"motion");
 if(motion>=COUNT(motion_words)){emit_generic(o,t,i,indent);return;}
 COVER("entity","motion","mass");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"body of ");bool fits=put_entity(o,gi(y,r,"entity",0));
 rd_put(txt(o),": %s",motion_words[motion]);
 if(differs(y,r,implied,"mass")){rd_put(txt(o),", ");put_field_q(o,t,r,"mass");}
 long c=body_collider(o,i);int tc=o->t.collider;const Type *yc=ty(o,tc);unsigned char implied_c[sizeof(LabCommand)];bool covered_c[FIELDS]={0};
 if(c>=0){const void *v=rec(o,tc,(size_t)c);rd_put(txt(o),", %s collider",collider_words[gu(yc,v,"type")]);cover(yc,covered_c,"body");cover(yc,covered_c,"type");rd_default_of(o->c,yc,v,implied_c);}
 if(fits){finish(o,t,i,r,implied,covered,indent);if(c>=0){details(o,tc,rec(o,tc,(size_t)c),implied_c,covered_c,indent+INDENT);visit(o,tc,(size_t)c);o->phrased[tc][c]=1;}}
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- revolute joint "Arm" to "Base": about (0, 1, 0), limits -40 deg .. 40 deg ---- */
static void emit_joint(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.joint);unsigned type=gu(y,r,"type"),limited=gu(y,r,"limited");
 if(type>=COUNT(joint_words)||limited>1){emit_generic(o,t,i,indent);return;}
 COVER("a","b","type","axis","limited");if(limited)COVER("lower","upper");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"%s joint ",joint_words[type]);
 bool fits=put_body(o,gi(y,r,"a",0));rd_put(txt(o)," to ");fits=fits&&put_body(o,gi(y,r,"b",0));const char *sep=": ";
 if(differs(y,r,implied,"axis")){double v[3]={gd(y,r,"axis",0),gd(y,r,"axis",1),gd(y,r,"axis",2)};clause(o,&sep);rd_put(txt(o),"about ");rd_put_double(txt(o),LAB_RU_NONE,v,3,NULL,true);}
 if(limited){clause(o,&sep);rd_put(txt(o),"limits ");put_range(o,t,r,"lower","upper");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- servo actuator on "joint 1": target 0.3, max 2, gain 1 (SI numbers: their unit follows the joint) ---- */
static void emit_actuator(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.actuator);unsigned type=gu(y,r,"type");
 if(type>=COUNT(actuator_words)){emit_generic(o,t,i,indent);return;}
 COVER("joint","type","target","maximum","gain");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"%s actuator on ",actuator_words[type]);bool fits=put_one(o,o->t.joint,gi(y,r,"joint",0));const char *sep=": ";
 static const char *const f[]={"target","maximum","gain"},*const w[]={"target","max","gain"};
 for(size_t k=0;k<3;k++)if(differs(y,r,implied,f[k])){clause(o,&sep);rd_put(txt(o),"%s ",w[k]);put_field_q(o,t,r,f[k]);}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- friction "steel" on "rubber": static 0.7, dynamic 0.5, restitution 0.2 (material_pair) ---- */
static void emit_friction(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.material_pair);COVER("a","b","static_friction","dynamic_friction","restitution");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"friction ");bool fits=put_one(o,o->t.material,gi(y,r,"a",0));rd_put(txt(o)," on ");fits=fits&&put_one(o,o->t.material,gi(y,r,"b",0));
 rd_put(txt(o),": static ");put_field_q(o,t,r,"static_friction");rd_put(txt(o),", dynamic ");put_field_q(o,t,r,"dynamic_friction");
 if(differs(y,r,implied,"restitution")){rd_put(txt(o),", restitution ");put_field_q(o,t,r,"restitution");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- link "Arm" to "steel" (material_link: the material a part is made of) ---- */
static void emit_link(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.material_link);COVER("entity","material");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"link ");bool fits=put_entity(o,gi(y,r,"entity",0));rd_put(txt(o)," to ");fits=fits&&put_one(o,o->t.material,gi(y,r,"material",0));
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}

/* ---- thermal: thermal properties of "material": conductivity 0.2 W/(m·K), specific heat 1500 J/(kg·K), emissivity 0.9 ---- */
static void emit_tmaterial(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.tmaterial);COVER("material","conductivity","specific_heat","emissivity");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"thermal properties of ");bool fits=put_one(o,o->t.material,gi(y,r,"material",0));const char *sep=": ";
 static const char *const f[]={"conductivity","specific_heat","emissivity"},*const w[]={"conductivity","specific heat","emissivity"};
 for(size_t k=0;k<3;k++)if(differs(y,r,implied,f[k])){clause(o,&sep);rd_put(txt(o),"%s ",w[k]);put_field_q(o,t,r,f[k]);}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- phase change of "wax": 50 °C .. 55 °C, latent heat 200 kJ/kg ---- */
static void emit_phase(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.phase);COVER("material","solidus","liquidus","latent_heat");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"phase change of ");bool fits=put_one(o,o->t.material,gi(y,r,"material",0));
 rd_put(txt(o),": ");put_range(o,t,r,"solidus","liquidus");rd_put(txt(o),", latent heat ");put_field_q(o,t,r,"latent_heat");
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- thermal node "Motor": 0.25 J/K, from part mass, of "Arm", at 20 °C, max 100 °C ---- */
static void emit_tnode(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.tnode);unsigned policy=gu(y,r,"policy");
 if(policy>1){emit_generic(o,t,i,indent);return;}
 COVER("name","capacity","policy","entity","initial_temperature","maximum_temperature");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,"thermal node",t,i);
 rd_put(txt(o),": ");put_field_q(o,t,r,"capacity");if(policy)rd_put(txt(o),", from part mass");
 LabId entity=gi(y,r,"entity",0);if(entity){rd_put(txt(o),", of ");fits=fits&&put_entity(o,entity);}
 if(differs(y,r,implied,"initial_temperature")){rd_put(txt(o),", at ");put_field_q(o,t,r,"initial_temperature");}
 if(differs(y,r,implied,"maximum_temperature")){rd_put(txt(o),", max ");put_field_q(o,t,r,"maximum_temperature");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- conductance "Motor" to "Case": 2 W/K | ideal contact "a" to "b" | insulated "a" to "b" ---- */
static void emit_tconn(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.tconn);unsigned type=gu(y,r,"type");
 if(type>=COUNT(connection_words)){emit_generic(o,t,i,indent);return;}
 COVER("a","b","type");if(!type)COVER("conductance");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"%s ",connection_words[type]);bool fits=put_one(o,o->t.tnode,gi(y,r,"a",0));rd_put(txt(o)," to ");fits=fits&&put_one(o,o->t.tnode,gi(y,r,"b",0));
 if(!type){rd_put(txt(o),": ");put_field_q(o,t,r,"conductance");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- heat source on "Motor": 5 W | fixed temperature on "n": 80 °C | convection on "Case": 10 W/(m²·K) over 0.01 m² at 20 °C |
        radiation on "Case": 0.9 over 0.01 m² to 20 °C ---- */
static void emit_tbound(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.tbound);unsigned type=gu(y,r,"type");
 if(type>=COUNT(boundary_words)){emit_generic(o,t,i,indent);return;}
 COVER("node","type");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"%s on ",boundary_words[type]);bool fits=put_one(o,o->t.tnode,gi(y,r,"node",0));rd_put(txt(o),": ");
 if(type==0){put_field_q(o,t,r,"power");COVER("power");}
 else if(type==1){put_field_q(o,t,r,"temperature");COVER("temperature");}
 else{put_field_q(o,t,r,"coefficient");rd_put(txt(o)," over ");put_field_q(o,t,r,"area");rd_put(txt(o),type==2?" at ":" to ");put_field_q(o,t,r,"temperature");COVER("coefficient","area","temperature");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- coupling "Motor0" to "Motor winding": alpha 0.0039 1/K, reference 20 °C, min -20 °C, max 180 °C (a device's heat into a node) ---- */
static void emit_coupling(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.coupling);COVER("node","device","alpha","reference_temperature","minimum_temperature","maximum_temperature");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"coupling ");bool fits=put_one(o,o->t.device,gi(y,r,"device",0));rd_put(txt(o)," to ");fits=fits&&put_one(o,o->t.tnode,gi(y,r,"node",0));
 const char *sep=": ";static const char *const f[]={"alpha","reference_temperature","minimum_temperature","maximum_temperature"},*const w[]={"alpha","reference","min","max"};
 for(size_t k=0;k<4;k++)if(differs(y,r,implied,f[k])){clause(o,&sep);rd_put(txt(o),"%s ",w[k]);put_field_q(o,t,r,f[k]);}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- steady thermal study "name": mesh of "structural study"; its conditions inside: fixed temperature 80 °C at FACE, heat flux 2 kW/m² on FACE,
        convection 10 W/(m²·K) at 20 °C on FACE ---- */
static bool put_face(Out *o,int t,const void *r,LabId study,bool thermal,bool *covered);
static void emit_tbc(Out *o,size_t i,LabId mesh,unsigned indent){
 PHRASE_BEGIN(o->t.tbc);unsigned type=gu(y,r,"type");
 if(type>=COUNT(tbc_words)){emit_generic(o,t,i,indent);return;}
 COVER("study","type");
 Text saved=piece_begin(o);rd_indent(txt(o),indent);rd_put(txt(o),"%s ",tbc_words[type]);
 if(type==0){put_field_q(o,t,r,"temperature");rd_put(txt(o)," at ");COVER("temperature");}
 else if(type==1){put_field_q(o,t,r,"flux");rd_put(txt(o)," on ");COVER("flux");}
 else{put_field_q(o,t,r,"coefficient");rd_put(txt(o)," at ");put_field_q(o,t,r,"temperature");rd_put(txt(o)," on ");COVER("coefficient","temperature");}
 bool fits=put_face(o,t,r,mesh,true,covered);
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
static void emit_tstudy(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.tstudy);unsigned type=gu(y,r,"type");
 if(type>=COUNT(tstudy_words)){emit_generic(o,t,i,indent);return;}
 COVER("type","name","mesh_study");
 char keyword[40];snprintf(keyword,sizeof keyword,"%s thermal study",tstudy_words[type]);
 Text saved=piece_begin(o);bool fits=head_name(o,indent,keyword,t,i);LabId mesh=gi(y,r,"mesh_study",0);
 rd_put(txt(o),": mesh of ");fits=fits&&put_one(o,o->t.study,mesh);
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits){emit_generic(o,t,i,indent);return;}
 /* the faces of its conditions are named on the regions of its mesh study, which must be written as phrases inside it */
 size_t mi;bool faces=mesh&&o->nest[o->t.region]&&find(o,mesh,o->t.study,&mi)&&o->phrased[o->t.study][mi];
 if(o->nest[o->t.tbc])for(size_t j=0;j<n_of(o,o->t.tbc);j++)if(!o->done[o->t.tbc][j]&&gi(ty(o,o->t.tbc),rec(o,o->t.tbc,j),"study",0)==id_of(o,t,i)){
  if(faces)emit_tbc(o,j,mesh,indent+INDENT);else emit_generic(o,o->t.tbc,j,indent+INDENT);}
}

/* ---- fluids: fluid "water": density 1000 kg/m³, viscosity 0.001 Pa·s, specific heat 4000 J/(kg·K), conductivity 0.6 W/(m·K), at 20 °C; its nodes inside:
        reservoir "Tank", junction "J", vented tank "T" ---- */
static void emit_fnode(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.fnode);unsigned type=gu(y,r,"type");
 if(type>=COUNT(fnode_words)){emit_generic(o,t,i,indent);return;}
 COVER("medium","type","name");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,fnode_words[type],t,i);
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
static void emit_medium(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.medium);COVER("name","density","viscosity","specific_heat","conductivity","temperature");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,"fluid",t,i);
 rd_put(txt(o),": density ");put_field_q(o,t,r,"density");rd_put(txt(o),", viscosity ");put_field_q(o,t,r,"viscosity");
 static const char *const f[]={"specific_heat","conductivity"},*const w[]={"specific heat","conductivity"};
 for(size_t k=0;k<2;k++)if(differs(y,r,implied,f[k])){rd_put(txt(o),", %s ",w[k]);put_field_q(o,t,r,f[k]);}
 if(differs(y,r,implied,"temperature")){rd_put(txt(o),", at ");put_field_q(o,t,r,"temperature");}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits){emit_generic(o,t,i,indent);return;}
 if(o->nest[o->t.fnode])for(size_t j=0;j<n_of(o,o->t.fnode);j++)if(!o->done[o->t.fnode][j]&&gi(ty(o,o->t.fnode),rec(o,o->t.fnode,j),"medium",0)==id_of(o,t,i))emit_fnode(o,j,indent+INDENT);
}
/* ---- pipe "P1" from "Tank" to "Pump": length 2 m, diameter 25 mm (also minor loss, valve, pump) ---- */
static void emit_fcomp(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.fcomp);unsigned type=gu(y,r,"type");
 if(type>=COUNT(fcomp_words)){emit_generic(o,t,i,indent);return;}
 COVER("a","b","type","name","length","diameter");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,fcomp_words[type],t,i);
 rd_put(txt(o)," from ");fits=fits&&put_one(o,o->t.fnode,gi(y,r,"a",0));rd_put(txt(o)," to ");fits=fits&&put_one(o,o->t.fnode,gi(y,r,"b",0));const char *sep=": ";
 static const char *const f[]={"length","diameter"};
 for(size_t k=0;k<2;k++)if(differs(y,r,implied,f[k])){clause(o,&sep);rd_put(txt(o),"%s ",f[k]);put_field_q(o,t,r,f[k]);}
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits)emit_generic(o,t,i,indent);
}
/* ---- flow study "Channel" of "water": laminar, 64 × 16 cells; its boundaries inside: wall at bottom, velocity inlet 0.1 m/s at left,
        pressure outlet 0 Pa at right, slip at top, periodic at left ---- */
static void emit_fbc(Out *o,size_t i,bool gas,unsigned indent){
 PHRASE_BEGIN(o->t.fbc);unsigned type=gu(y,r,"type"),face=gu(y,r,"face");
 if(type>=COUNT(fbc_words)||face==UINT_MAX){emit_generic(o,t,i,indent);return;}
 COVER("study","type","face");
 rd_indent(txt(o),indent);rd_put(txt(o),"%s ",fbc_words[type]);
 if(type==1){put_q(o,gas?LAB_RU_SI:LAB_RU_VELOCITY,gd(y,r,"u",0),NULL);rd_put(txt(o)," ");COVER("u");}   /* an X velocity; the X direction of a gas inlet */
 if(type==2){put_field_q(o,t,r,"pressure");rd_put(txt(o)," ");COVER("pressure");}
 if(face<COUNT(fface_words))rd_put(txt(o),"at %s",fface_words[face]);else rd_put(txt(o),"at face %u",face);
 finish(o,t,i,r,implied,covered,indent);
}
static void emit_fstudy(Out *o,size_t i,unsigned indent){
 PHRASE_BEGIN(o->t.fstudy);unsigned model=gu(y,r,"flow_model");
 if(model>=COUNT(flow_words)){emit_generic(o,t,i,indent);return;}
 COVER("name","medium","flow_model","nx","ny","nz");
 Text saved=piece_begin(o);bool fits=head_name(o,indent,"flow study",t,i);
 rd_put(txt(o)," of ");fits=fits&&put_one(o,o->t.medium,gi(y,r,"medium",0));
 rd_put(txt(o),": %s, %u \xC3\x97 %u",flow_words[model],gu(y,r,"nx"),gu(y,r,"ny"));if(gu(y,r,"nz"))rd_put(txt(o)," \xC3\x97 %u",gu(y,r,"nz"));rd_put(txt(o)," cells");
 if(fits)finish(o,t,i,r,implied,covered,indent);
 piece_end(o,saved,fits);if(!fits){emit_generic(o,t,i,indent);return;}
 if(o->nest[o->t.fbc])for(size_t j=0;j<n_of(o,o->t.fbc);j++)if(!o->done[o->t.fbc][j]&&gi(ty(o,o->t.fbc),rec(o,o->t.fbc,j),"study",0)==id_of(o,t,i))emit_fbc(o,j,model==2,indent+INDENT);
}

static void emit(Out *o,int t,size_t i,unsigned indent){
 if(t==o->t.entity)emit_entity(o,i,indent);
 else if(t==o->t.material)emit_material(o,i,indent);
 else if(t==o->t.study)emit_study(o,i,indent);
 else if(t==o->t.requirement)emit_ask(o,i,indent);
 else if(t==o->t.net)emit_net(o,i,indent);
 else if(t==o->t.device)emit_device(o,i,indent);
 else if(t==o->t.controller)emit_controller(o,i,indent);
 else if(t==o->t.sensor)emit_sensor(o,i,indent);
 else if(t==o->t.signal)emit_signal(o,i,indent);
 else if(t==o->t.logic)emit_logic(o,i,indent);
 else if(t==o->t.symbol)emit_symbol(o,i,indent);
 else if(t==o->t.wire)emit_wire(o,i,indent);
 else if(t==o->t.settings)emit_settings(o,t,i,indent,settings_words[0]);
 else if(t==o->t.esettings)emit_settings(o,t,i,indent,settings_words[1]);
 else if(t==o->t.tsettings)emit_settings(o,t,i,indent,settings_words[2]);
 else if(t==o->t.body)emit_body(o,i,indent);
 else if(t==o->t.joint)emit_joint(o,i,indent);
 else if(t==o->t.actuator)emit_actuator(o,i,indent);
 else if(t==o->t.material_pair)emit_friction(o,i,indent);
 else if(t==o->t.material_link)emit_link(o,i,indent);
 else if(t==o->t.tmaterial)emit_tmaterial(o,i,indent);
 else if(t==o->t.phase)emit_phase(o,i,indent);
 else if(t==o->t.tnode)emit_tnode(o,i,indent);
 else if(t==o->t.tconn)emit_tconn(o,i,indent);
 else if(t==o->t.tbound)emit_tbound(o,i,indent);
 else if(t==o->t.coupling)emit_coupling(o,i,indent);
 else if(t==o->t.tstudy)emit_tstudy(o,i,indent);
 else if(t==o->t.medium)emit_medium(o,i,indent);
 else if(t==o->t.fcomp)emit_fcomp(o,i,indent);
 else if(t==o->t.fstudy)emit_fstudy(o,i,indent);
 else emit_generic(o,t,i,indent);
}
static void emit_all(Out *o){
 const char *group=NULL;
 for(size_t t=0;t<o->c->count;t++)for(size_t i=0;i<n_of(o,(int)t);i++){
  if(o->done[t][i])continue;
  const char *g=o->c->type[t].group;
  if(!group||strcmp(group,g)){if(group)rd_put_n(txt(o),"\n",1);rd_put(txt(o),"# %s\n",g);group=g;}
  emit(o,(int)t,i,0);
 }
}
bool rd_phrase_format(Format *f,LabReadableDepth shown){
 Out o={.f=f,.c=f->c,.p=f->p,.shown=shown,.t=index_of(f->c)};bool ok=true;
 for(size_t t=0;t<o.c->count&&ok;t++){size_t n=n_of(&o,(int)t);ok=(o.done[t]=calloc(n?n:1,1))&&(o.phrased[t]=calloc(n?n:1,1));}
 int nested[]={o.t.parameter,o.t.feature,o.t.element,o.t.constraint,o.t.smaterial,o.t.region,o.t.bc,o.t.load,o.t.verification,o.t.terminal,o.t.pin,o.t.collider,o.t.tbc,o.t.fnode,o.t.fbc};
 for(size_t k=0;k<COUNT(nested);k++)if(nested[k]>=0)o.nest[nested[k]]=true;
 /* a kind of record whose nested order is not the order of its table is written in its generic blocks, at the place of its kind, and so are the records
    nested in it; the text is written again until no order is broken */
 for(unsigned attempt=0;ok&&attempt<=COUNT(nested);attempt++){
  for(size_t t=0;t<o.c->count;t++){size_t n=n_of(&o,(int)t);memset(o.done[t],0,n?n:1);memset(o.phrased[t],0,n?n:1);o.last[t]=-1;o.violated[t]=false;}
  free(f->out.data);f->out=(Text){0};
  emit_all(&o);
  bool again=false;
  for(size_t t=0;t<o.c->count;t++)if(o.violated[t]&&o.nest[t]){o.nest[t]=false;again=true;}
  if(!o.nest[o.t.feature])o.nest[o.t.element]=o.nest[o.t.constraint]=false;
  if(!again)break;
 }
 for(size_t t=0;t<o.c->count;t++){free(o.done[t]);free(o.phrased[t]);}
 for(size_t i=0;i<o.pf_count;i++)free(o.pf[i].faces);
 free(o.pf);if(o.cad)lab_cad_cache_destroy(o.cad);
 return ok&&!f->out.failed;
}

/* =====================================================================================================================================================
   text -> records
   ===================================================================================================================================================== */
/* ---- a cursor over one phrase ---- */
typedef struct {Parse *x;const char *s;size_t n,i;unsigned line,column;bool report;} Cur;   /* column: of s[0] */
static void ws(Cur *c){while(c->i<c->n&&isspace((unsigned char)c->s[c->i]))c->i++;}
static bool done_(Cur *c){ws(c);return c->i>=c->n;}
static unsigned col(const Cur *c){return c->column+(unsigned)c->i;}
static bool fail_at(Cur *c,unsigned column,const char *format,...){
 if(c->report){char m[192];va_list a;va_start(a,format);vsnprintf(m,sizeof m,format,a);va_end(a);rd_diagnose(c->x->report,c->line,column,"%s",m);}
 return false;
}
#define FAIL(c,...) fail_at(c,col(c),__VA_ARGS__)
static bool word_char(char ch){return isalnum((unsigned char)ch)||ch=='_'||(unsigned char)ch>=0x80;}
/* a keyword (several words separated by single spaces), case-insensitive, ending at a word boundary; consumed when it matches */
static bool kw(Cur *c,const char *w){
 ws(c);size_t i=c->i;
 for(const char *p=w;*p;){
  const char *space=strchr(p,' ');size_t n=space?(size_t)(space-p):strlen(p);
  if(i+n>c->n||!rd_same_word(c->s+i,n,p,n)||(i+n<c->n&&word_char(c->s[i+n])&&word_char(p[n?n-1:0])))return false;
  i+=n;if(!space)break;
  if(i>=c->n||!isspace((unsigned char)c->s[i]))return false;
  while(i<c->n&&isspace((unsigned char)c->s[i]))i++;
  p=space+1;
 }
 c->i=i;return true;
}
static bool peek(Cur *c,const char *w){size_t i=c->i;bool r=kw(c,w);c->i=i;return r;}
static bool sym(Cur *c,const char *w){ws(c);size_t n=strlen(w);if(c->i+n>c->n||memcmp(c->s+c->i,w,n))return false;c->i+=n;return true;}
static int one_of(Cur *c,const char *const *words,size_t count){
 /* the longest match first: "line load" before "line" */
 int best=-1;size_t best_n=0,i=c->i;
 for(size_t k=0;k<count;k++){c->i=i;if(kw(c,words[k])&&c->i-i>best_n){best=(int)k;best_n=c->i-i;}}
 c->i=best>=0?i+best_n:i;return best;
}
static Span span_of(const Cur *c,size_t from,size_t to){return (Span){c->s+from,to-from,c->line,c->column+(unsigned)from};}
static bool quoted(Cur *c,char *out,size_t capacity){
 ws(c);size_t used;const char *error;
 if(c->i>=c->n||c->s[c->i]!='"')return FAIL(c,"expected a quoted \"name\"");
 if(!rd_unquote(c->s+c->i,c->n-c->i,out,capacity,&used,&error))return FAIL(c,"%s",error);
 c->i+=used;return true;
}
/* the text up to the next character of `stops` outside quotes and parentheses (not consumed), trimmed */
static Span until(Cur *c,const char *stops){
 ws(c);size_t from=c->i,depth=0;bool q=false;
 for(;c->i<c->n;c->i++){
  char ch=c->s[c->i];
  if(q){if(ch=='\\'&&c->i+1<c->n)c->i++;else if(ch=='"')q=false;continue;}
  if(ch=='"'){q=true;continue;}
  if(ch=='(')depth++;else if(ch==')'&&depth)depth--;else if(!depth&&strchr(stops,ch))break;
 }
 size_t to=c->i;while(to>from&&isspace((unsigned char)c->s[to-1]))to--;
 return span_of(c,from,to);
}
/* the text up to the next of `words` (whole words outside quotes and parentheses; not consumed), trimmed */
static Span until_word(Cur *c,const char *const *words,size_t count){
 ws(c);size_t from=c->i,depth=0;bool q=false;
 for(;c->i<c->n;c->i++){
  char ch=c->s[c->i];
  if(q){if(ch=='\\'&&c->i+1<c->n)c->i++;else if(ch=='"')q=false;continue;}
  if(ch=='"'){q=true;continue;}
  if(ch=='('){depth++;continue;}if(ch==')'){if(depth)depth--;continue;}
  if(depth||(c->i>from&&!isspace((unsigned char)c->s[c->i-1])))continue;
  bool hit=false;for(size_t k=0;k<count&&!hit;k++){size_t i=c->i;hit=kw(c,words[k]);c->i=i;}
  if(hit)break;
 }
 size_t to=c->i;while(to>from&&isspace((unsigned char)c->s[to-1]))to--;
 return span_of(c,from,to);
}
static Span tuple(Cur *c){
 ws(c);size_t from=c->i,depth=0;bool q=false;
 if(c->i>=c->n||c->s[c->i]!='(')return span_of(c,from,from);
 for(;c->i<c->n;c->i++){
  char ch=c->s[c->i];
  if(q){if(ch=='\\'&&c->i+1<c->n)c->i++;else if(ch=='"')q=false;continue;}
  if(ch=='"'){q=true;continue;}
  if(ch=='(')depth++;else if(ch==')'&&!--depth){c->i++;break;}
 }
 return span_of(c,from,c->i);
}
static Span rest(Cur *c){ws(c);size_t to=c->n;while(to>c->i&&isspace((unsigned char)c->s[to-1]))to--;Span s=span_of(c,c->i,to);c->i=c->n;return s;}
static bool number(Cur *c,unsigned *out){
 ws(c);size_t i=c->i;while(i<c->n&&isdigit((unsigned char)c->s[i]))i++;
 if(i==c->i||!rd_parse_unsigned(c->s+c->i,i-c->i,out))return FAIL(c,"expected a whole number");
 c->i=i;return true;
}

/* ---- presets: the fields a phrase states ---- */
static bool prepare(Parse *x,Block *b){
 if(b->preset)return true;const Type *y=x->c->type+b->type;
 b->preset=malloc(y->r->size);b->preset_ref=calloc(y->ref_slots?y->ref_slots:1,sizeof *b->preset_ref);
 if(!b->preset||!b->preset_ref){rd_diagnose(x->report,b->line,1,"out of memory");return false;}
 rd_default_of(x->c,y,NULL,b->preset);for(size_t s=0;s<y->ref_slots;s++)b->preset_ref[s]=(Ref){-1,0};
 return true;
}
static int field_of(Parse *x,Block *b,const char *f){return rd_field_index(x->c->type+b->type,f,strlen(f));}
static void set(Parse *x,Block *b,const char *f,size_t e,const void *v,size_t size){
 int k=field_of(x,b,f);if(k<0||!prepare(x,b))return;const AgentField *a=x->c->type[b->type].r->fields+k;
 if(a->type==AF_STRING){memset(b->preset+a->offset+e*a->width,0,a->width);memcpy(b->preset+a->offset+e*a->width,v,size<a->width?size:a->width-1);}
 else memcpy(b->preset+a->offset+e*a->width,v,size);
 if(b->preset_given[k]!=1)b->preset_given[k]=1;
}
static void set_u(Parse *x,Block *b,const char *f,unsigned v){set(x,b,f,0,&v,sizeof v);}
static void set_d(Parse *x,Block *b,const char *f,size_t e,double v){set(x,b,f,e,&v,sizeof v);}
static void set_b(Parse *x,Block *b,const char *f,bool v){set(x,b,f,0,&v,sizeof v);}
static void set_s(Parse *x,Block *b,const char *f,size_t e,const char *v){set(x,b,f,e,v,strlen(v));}
static void set_ref(Parse *x,Block *b,const char *f,size_t e,int block){
 int k=field_of(x,b,f);if(k<0||!prepare(x,b))return;b->preset_ref[x->c->type[b->type].ref_base[k]+e]=(Ref){block,0};b->preset_given[k]=1;
}
static void state(Parse *x,Block *b,const char *f){int k=field_of(x,b,f);if(k>=0&&prepare(x,b))b->preset_given[k]=1;}   /* stated; the value is set later */
static void soft_s(Parse *x,Block *b,const char *f,const char *v){
 /* a value the phrase derives (the unit of a limit): the default of the field at the shown depth, overridden by a detail line, kept when deeper */
 int k=field_of(x,b,f);if(k<0||!prepare(x,b))return;const AgentField *a=x->c->type[b->type].r->fields+k;
 memset(b->preset+a->offset,0,a->width);memcpy(b->preset+a->offset,v,strlen(v)<a->width?strlen(v):a->width-1);
 if(x->c->type[b->type].meta[k]->depth<=x->shown)b->preset_given[k]=1;
}
/* a reference resolved after rd_parse_block: written into the block unless a detail line gave it */
static void put_ref(Parse *x,Block *b,const char *f,size_t e,Ref r){int k=field_of(x,b,f);if(k<0||b->given[k])return;b->ref[x->c->type[b->type].ref_base[k]+e]=r;}

/* ---- the context of one phrase ---- */
enum {VALUES,REFERENCES};
typedef struct {Parse *x;int bi;int stage;Cur c;Ix t;} Ctx;
static Block *blk(Ctx *k){return k->x->block+k->bi;}
static bool syntax(Ctx *k){return k->stage==VALUES;}
static const char *block_name(Parse *x,int b){const Type *y=x->c->type+x->block[b].type;return y->name_field>=0&&x->block[b].data?(const char*)x->block[b].data+y->r->fields[y->name_field].offset:x->block[b].name;}
static Ref ref_of(Parse *x,const Block *b,const char *f,size_t e){int k=rd_field_index(x->c->type+b->type,f,strlen(f));return k<0?(Ref){-1,0}:b->ref[x->c->type[b->type].ref_base[k]+e];}

/* A reference written in a phrase: `none`, `type "handle"` (the generic form), or `"name"`: the one block of type t with that name that `keep` accepts;
   when no block has that name, the block whose handle it is. -1 for none; false with a diagnostic. */
typedef bool (*Accept)(Parse*,int,const void*);
static int lookup(Parse *x,int t,const char *key,Accept keep,const void *arg,int *found){
 int n=0;*found=-1;if(t<0||x->c->type[t].name_field<0)return 0;
 for(size_t i=0;i<x->blocks;i++)if((int)x->block[i].type==t&&!strcmp(block_name(x,(int)i),key)&&(!keep||keep(x,(int)i,arg))){n++;*found=(int)i;}
 return n;
}
static bool reference(Ctx *k,const int *types,size_t count,Accept keep,const void *arg,const char *what,int *block){
 Cur *c=&k->c;ws(c);unsigned at=col(c);
 if(kw(c,"none")){*block=-1;return true;}
 if(c->i<c->n&&c->s[c->i]!='"'){
  /* type "handle" */
  size_t from=c->i;while(c->i<c->n&&!isspace((unsigned char)c->s[c->i])&&c->s[c->i]!='"')c->i++;
  ws(c);char handle[HANDLE];if(!quoted(c,handle,sizeof handle))return false;
  if(!syntax(k)){
   char targets[256]="";for(size_t j=0;j<count;j++)if(types[j]>=0){size_t n=strlen(targets);snprintf(targets+n,sizeof targets-n,"%s%s",n?"|":"",k->x->c->type[types[j]].r->name);}
   size_t to=c->i;while(to>from&&isspace((unsigned char)c->s[to-1]))to--;
   return rd_typed_reference(k->x,span_of(c,from,to),targets,block);
  }
  *block=-1;return true;
 }
 char key[HANDLE];if(!quoted(c,key,sizeof key))return false;
 if(syntax(k)){*block=-1;return true;}
 int total=0,found=-1;
 for(size_t j=0;j<count;j++){int f;total+=lookup(k->x,types[j],key,keep,arg,&f);if(f>=0)found=f;}
 if(total==1){*block=found;return true;}
 if(total>1)return fail_at(c,at,"\"%s\" names %d %s: write the type and the handle (%s \"handle\")",key,total,what,k->x->c->type[types[0]].r->name);
 for(size_t j=0;j<count;j++)if(types[j]>=0&&(found=rd_find_block(k->x,(unsigned)types[j],key))>=0){*block=found;return true;}
 return fail_at(c,at,"\"%s\" is not a %s",key,what);
}
/* scopes of the names */
static bool child_of(Parse *x,int b,const void *parent){return x->block[b].parent==*(const int*)parent;}
static bool smaterial_named(Parse *x,int b,const void *key){
 Ref m=ref_of(x,x->block+b,"material",0);return m.block>=0&&!strcmp(block_name(x,m.block),(const char*)key);
}
typedef struct {int study;Ix t;} StudyScope;
static bool study_part(Parse *x,int part,const StudyScope *s){
 for(size_t i=0;i<x->blocks;i++)if((int)x->block[i].type==s->t.region&&x->block[i].parent==s->study&&ref_of(x,x->block+i,"part",0).block==part)return true;
 return false;
}
static bool feature_in_study(Parse *x,int b,const void *scope){Ref part=ref_of(x,x->block+b,"part",0);return part.block>=0&&study_part(x,part.block,scope);}

/* ---- values: a CAD expression (raw or quoted), a quantity, a tuple of quantities ---- */
static bool expression(Ctx *k,Span s,char *out,size_t capacity,bool *free_value){
 const char *p=s.text;size_t n=s.length;rd_trim(&p,&n);unsigned column=s.column+(unsigned)(p-s.text);
 if(free_value){*free_value=false;if(n&&*p=='~'){*free_value=true;p++;n--;column++;rd_trim(&p,&n);}}
 if(n&&*p=='"'){size_t used;const char *error;if(!rd_unquote(p,n,out,capacity,&used,&error))return fail_at(&k->c,column,"%s",error);if(used!=n)return fail_at(&k->c,column+(unsigned)used,"unexpected text after the closing quote");return true;}
 if(!n&&!(free_value&&*free_value))return fail_at(&k->c,column,"a value is missing");
 if(n>=capacity)return fail_at(&k->c,column,"expression longer than %zu bytes",capacity-1);
 memcpy(out,p,n);out[n]=0;return true;
}
static bool quantity(Ctx *k,Span s,LabReadableUnit kind,double *v){
 char message[192];if(!s.length)return fail_at(&k->c,s.column,"a value is missing");
 if(!lab_q_parse(s.text,s.length,kind,-1,k->x->live,v,message,sizeof message))return fail_at(&k->c,s.column,"%s",message);
 return true;
}
static bool quantities(Ctx *k,Span s,LabReadableUnit kind,double *v,size_t count){
 Span part[8],after;size_t n;if(!rd_split_tuple(k->x,s,part,count,&n,&after))return false;
 if(n!=count)return fail_at(&k->c,s.column,"expected %zu values",count);
 int unit=-1;const char *u=after.text;size_t un=after.length;rd_trim(&u,&un);
 if(un&&(unit=lab_q_find_unit(kind,u,un))<0)return fail_at(&k->c,after.column,"\"%.*s\" is not a unit of %s",(int)un,u,lab_unit_kind_name(kind));
 for(size_t j=0;j<count;j++){char message[192];if(!lab_q_parse(part[j].text,part[j].length,kind,unit,k->x->live,v+j,message,sizeof message))return fail_at(&k->c,part[j].column,"%s",message);}
 return true;
}
/* `(a, b, c) unit` or `q down|up|along ±x|±y|±z` */
static bool vector(Ctx *k,LabReadableUnit kind,double v[3],const char *const *stops,size_t stop_count){
 Cur *c=&k->c;v[0]=v[1]=v[2]=0;ws(c);
 if(c->i<c->n&&c->s[c->i]=='('){Span t=tuple(c);Span u=until_word(c,stops,stop_count);Span all={t.text,(size_t)(u.text+u.length-t.text),t.line,t.column};return quantities(k,all,kind,v,3);}
 static const char *const directions[]={"down","up","along"};
 Span q=until_word(c,directions,3);double m;if(!quantity(k,q,kind,&m))return false;
 if(kw(c,"down")){v[2]=-m;return true;}
 if(kw(c,"up")){v[2]=m;return true;}
 if(!kw(c,"along"))return FAIL(c,"expected down, up, along +x/-x/+y/-y/+z/-z, or a vector (x, y, z) after the value");
 ws(c);double sign=1;if(sym(c,"+"))sign=1;else if(sym(c,"-"))sign=-1;
 static const char *const axes[]={"x","y","z"};int axis=one_of(c,axes,3);if(axis<0)return FAIL(c,"expected x, y or z");
 v[axis]=sign*m;return true;
}

/* ---- part "name" | assembly "name" ---- */
static bool phrase_entity(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);bool part=kw(c,"part");if(!part)kw(c,"assembly");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 if(!done_(c))return FAIL(c,"unexpected text after the name");
 if(syntax(k)){set_u(k->x,b,"type",part?LAB_PART:LAB_ASSEMBLY);set_s(k->x,b,"name",0,name);}
 return true;
}
/* ---- [number|length|angle] name = expression ---- */
static bool phrase_parameter(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);char name[HANDLE];int kind=-1;
 for(int round=0;round<2;round++){
  ws(c);
  if(c->i<c->n&&c->s[c->i]=='"'){if(!quoted(c,name,sizeof name))return false;}
  else{size_t from=c->i;while(c->i<c->n&&(isalnum((unsigned char)c->s[c->i])||c->s[c->i]=='_'))c->i++;if(c->i==from)return FAIL(c,"expected a parameter name");if(c->i-from>=sizeof name)return FAIL(c,"name too long");memcpy(name,c->s+from,c->i-from);name[c->i-from]=0;}
  if(sym(c,"="))break;
  if(round)return FAIL(c,"expected = after the parameter name");
  for(int w=0;w<3;w++)if(!strcmp(name,kind_words[w]))kind=w;
  if(!strcmp(name,"dimensionless"))kind=0;
  if(kind<0)return FAIL(c,"expected = after the parameter name, or a kind (number, length, angle) before it");
 }
 char e[LAB_EXPR_CAP];Span s=rest(c);if(!expression(k,s,e,sizeof e,NULL))return false;
 if(syntax(k)){set_ref(k->x,b,"part",0,b->parent);set_u(k->x,b,"kind",kind>=0?(unsigned)kind:implied_kind(e));set_s(k->x,b,"name",0,name);set_s(k->x,b,"expression",0,e);}
 return true;
}
/* ---- features ---- */
static bool phrase_feature(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);int type=one_of(c,feature_words,COUNT(feature_words));char name[HANDLE];
 if(type<0)return FAIL(c,"expected a feature");
 if(!quoted(c,name,sizeof name))return false;
 Parse *x=k->x;int scope=b->parent;
 const int features[]={k->t.feature};
 char slot[4][LAB_EXPR_CAP]={"","","",""};unsigned axis=0,plane=0;bool symmetric=false,has_reference=false;
 for(bool first=true;!done_(c);first=false){
  if(!first&&!sym(c,","))return FAIL(c,"expected a comma between the clauses");
  for(bool more=true;more&&!done_(c)&&!(ws(c),c->s[c->i]==',');){
   if(type==LAB_FEATURE_SKETCH&&kw(c,"on")){
    ws(c);static const char *const planes[]={"XY","XZ","YZ"};int p=one_of(c,planes,3);
    if(p>=0)plane=(unsigned)p;
    else{int r;if(!reference(k,features,1,child_of,&scope,"feature in this part",&r))return false;has_reference=true;if(!syntax(k))put_ref(x,b,"reference",0,(Ref){r,0});}
   }else if((type==LAB_FEATURE_EXTRUDE||type==LAB_FEATURE_REVOLVE)&&kw(c,"from")){int r;if(!reference(k,features,1,child_of,&scope,"feature in this part",&r))return false;if(!syntax(k))put_ref(x,b,"input",0,(Ref){r,0});}
   else if(((type>=LAB_FEATURE_LINEAR&&type<=LAB_FEATURE_MIRROR)||LAB_FEATURE_BOOLEAN(type))&&kw(c,"of")){int r;if(!reference(k,features,1,child_of,&scope,"feature in this part",&r))return false;if(!syntax(k))put_ref(x,b,"input",0,(Ref){r,0});}
   else if(LAB_FEATURE_BOOLEAN(type)&&kw(c,"with")){int r;if(!reference(k,features,1,child_of,&scope,"feature in this part",&r))return false;has_reference=true;if(!syntax(k))put_ref(x,b,"reference",0,(Ref){r,0});}
   else if((type==LAB_FEATURE_EXTRUDE||type==LAB_FEATURE_REVOLVE)&&kw(c,"by")){if(!expression(k,until(c,","),slot[0],LAB_EXPR_CAP,NULL))return false;more=false;}
   else if((type==LAB_FEATURE_LINEAR||type==LAB_FEATURE_RADIAL)&&kw(c,"count")){if(!expression(k,until(c,","),slot[0],LAB_EXPR_CAP,NULL))return false;more=false;}
   else if((type==LAB_FEATURE_LINEAR&&kw(c,"spacing"))||(type==LAB_FEATURE_RADIAL&&kw(c,"step"))){if(!expression(k,until(c,","),slot[1],LAB_EXPR_CAP,NULL))return false;more=false;}
   else if((type==LAB_FEATURE_MIRROR||type==LAB_FEATURE_PLANE)&&kw(c,"offset")){if(!expression(k,until(c,","),slot[0],LAB_EXPR_CAP,NULL))return false;more=false;}
   else if((type==LAB_FEATURE_REVOLVE||type==LAB_FEATURE_RADIAL)&&kw(c,"about")){static const char *const a[]={"X","Y","Z"};int v=one_of(c,a,3);if(v<0)return FAIL(c,"expected X, Y or Z");axis=(unsigned)v;}
   else if(type==LAB_FEATURE_LINEAR&&kw(c,"along")){static const char *const a[]={"X","Y","Z"};int v=one_of(c,a,3);if(v<0)return FAIL(c,"expected X, Y or Z");axis=(unsigned)v;}
   else if((type==LAB_FEATURE_MIRROR&&kw(c,"across"))||(type==LAB_FEATURE_PLANE&&kw(c,"on"))){static const char *const p[]={"XY","XZ","YZ"};int v=one_of(c,p,3);if(v<0)return FAIL(c,"expected XY, XZ or YZ");plane=(unsigned)v;}
   else if(type==LAB_FEATURE_EXTRUDE&&kw(c,"symmetric"))symmetric=true;
   else return FAIL(c,"unexpected \"%.*s\" in %s",(int)(c->n-c->i<24?c->n-c->i:24),c->s+c->i,feature_words[type]);
  }
 }
 if(syntax(k)){
  set_ref(x,b,"part",0,scope);set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);
  if(type==LAB_FEATURE_SKETCH){state(x,b,"reference");if(!has_reference)set_u(x,b,"plane",plane);}
  else{for(size_t s=0;s<4;s++)set_s(x,b,"expression",s,slot[s]);}
  if(type==LAB_FEATURE_EXTRUDE||type==LAB_FEATURE_REVOLVE||(type>=LAB_FEATURE_LINEAR&&type<=LAB_FEATURE_MIRROR)||LAB_FEATURE_BOOLEAN(type))state(x,b,"input");
  if(LAB_FEATURE_BOOLEAN(type)){if(!has_reference)return FAIL(c,"expected with \"feature\": %s \"name\" of \"A\" with \"B\"",feature_words[type]);state(x,b,"reference");}
  if(type==LAB_FEATURE_EXTRUDE)set_b(x,b,"symmetric",symmetric);
  if(type==LAB_FEATURE_REVOLVE||type==LAB_FEATURE_LINEAR||type==LAB_FEATURE_RADIAL)set_u(x,b,"axis",axis);
  if(type==LAB_FEATURE_MIRROR||type==LAB_FEATURE_PLANE)set_u(x,b,"plane",plane);
 }
 return true;
}
/* ---- elements and the inline points of a polygon ---- */
static bool pair(Ctx *k,unsigned v,unsigned *mask,char value[][LAB_EXPR_CAP]){
 Cur *c=&k->c;Span part[2],after;size_t n;Span t=tuple(c);
 if(!t.length)return FAIL(c,"expected (x, y)");
 if(!rd_split_tuple(k->x,t,part,2,&n,&after))return false;
 {const char *u=after.text;size_t un=after.length;rd_trim(&u,&un);if(n!=2||un)return fail_at(c,t.column,"expected two values in parentheses");}
 for(unsigned j=0;j<2;j++){bool free_value;if(!expression(k,part[j],value[v+j],LAB_EXPR_CAP,&free_value))return false;if(!free_value)*mask|=1u<<(v+j);}
 return true;
}
static bool single(Ctx *k,unsigned v,unsigned *mask,char value[][LAB_EXPR_CAP]){
 bool free_value;if(!expression(k,until(&k->c,","),value[v],LAB_EXPR_CAP,&free_value))return false;if(!free_value)*mask|=1u<<v;return true;
}
static bool element_values(Ctx *k,unsigned type,unsigned *mask,char value[][LAB_EXPR_CAP]){
 Cur *c=&k->c;
 if(!pair(k,0,mask,value))return false;
 if(type==LAB_SKETCH_LINE||type==LAB_SKETCH_RECTANGLE){if(!kw(c,type==LAB_SKETCH_LINE?"to":"size"))return FAIL(c,"expected %s",type==LAB_SKETCH_LINE?"to":"size");return pair(k,2,mask,value);}
 if(type==LAB_SKETCH_CIRCLE||type==LAB_SKETCH_ARC){
  if(!kw(c,"radius"))return FAIL(c,"expected radius");if(!single(k,2,mask,value))return false;
  if(type==LAB_SKETCH_ARC){
   if(!sym(c,",")||!kw(c,"start"))return FAIL(c,"expected , start");if(!single(k,3,mask,value))return false;
   if(!sym(c,",")||!kw(c,"sweep"))return FAIL(c,"expected , sweep");if(!single(k,4,mask,value))return false;
  }
 }
 return true;
}
static bool phrase_point(Ctx *k){
 Block *b=blk(k);Span part[2],after;size_t n;char value[2][LAB_EXPR_CAP];unsigned mask=0;
 if(!syntax(k))return true;
 if(!rd_split_tuple(k->x,b->text,part,2,&n,&after))return false;
 if(n!=2)return fail_at(&k->c,b->text.column,"expected two values in parentheses");
 for(unsigned j=0;j<2;j++){bool free_value;if(!expression(k,part[j],value[j],LAB_EXPR_CAP,&free_value))return false;if(!free_value)mask|=1u<<j;}
 Parse *x=k->x;set_ref(x,b,"sketch",0,b->parent);set_u(x,b,"type",LAB_SKETCH_POINT);set_b(x,b,"construction",false);set_u(x,b,"fixed_mask",mask);
 for(unsigned s=0;s<LAB_ELEMENT_VALUES;s++)set_s(x,b,"expression",s,s<2?value[s]:"");
 set_u(x,b,"point_count",0);for(unsigned j=0;j<LAB_POLYGON_POINTS;j++)set_ref(x,b,"points",j,-1);
 return true;
}
/* `circle 2 [end]` or `element "handle"`: an element of the sketch `sketch` (a block), by its label */
static bool element_reference(Ctx *k,int sketch,int *block,unsigned *end){
 Cur *c=&k->c;ws(c);unsigned at=col(c);*block=-1;if(end)*end=0;
 size_t i=c->i;bool typed=false;
 if(kw(c,"element")){ws(c);typed=c->i<c->n&&c->s[c->i]=='"';}
 c->i=i;
 if(typed){const int types[]={k->t.element};int s=sketch;if(!reference(k,types,1,child_of,&s,"element of this sketch",block))return false;}
 else{
  int type=one_of(c,element_words,COUNT(element_words));if(type<0)return FAIL(c,"expected an element: point 1, line 2, circle 1, ...");
  unsigned ordinal;if(!number(c,&ordinal))return false;
  if(!syntax(k)){
   unsigned seen=0;
   for(size_t j=0;j<k->x->blocks&&*block<0;j++){const Block *e=k->x->block+j;if((int)e->type!=k->t.element||e->parent!=sketch||!e->data)continue;if(rd_get_uint(k->x->c->type[e->type].r,e->data,"type")==(unsigned)type&&++seen==ordinal)*block=(int)j;}
   if(*block<0)return fail_at(c,at,"this sketch has no %s %u",element_words[type],ordinal);
  }
 }
 if(end){if(kw(c,"end"))*end=1;else if(kw(c,"start"))*end=0;}
 return true;
}
static bool phrase_element(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;bool construction=kw(c,"construction");
 int type=one_of(c,element_words,COUNT(element_words));if(type<0)return FAIL(c,"expected an element");
 unsigned mask=0;char value[LAB_ELEMENT_VALUES][LAB_EXPR_CAP];memset(value,0,sizeof value);int points[LAB_POLYGON_POINTS];unsigned point_count=0;
 if(type==LAB_SKETCH_POLYGON){
  ws(c);
  if(c->i<c->n&&c->s[c->i]=='('){
   /* inline points: their blocks were made when the line was read, just before this one */
   while(!done_(c)){Span t=tuple(c);if(!t.length)return FAIL(c,"expected (x, y)");if(point_count<LAB_POLYGON_POINTS){points[point_count]=b->aux+(int)point_count;}point_count++;}
   if(point_count>LAB_POLYGON_POINTS)return fail_at(c,c->column,"a polygon has at most %d points",LAB_POLYGON_POINTS);
  }else{
   for(bool first=true;!done_(c);first=false){
    if(!first&&!sym(c,","))return FAIL(c,"expected a comma between the points");
    int p;if(!element_reference(k,b->parent,&p,NULL))return false;
    if(point_count>=LAB_POLYGON_POINTS)return FAIL(c,"a polygon has at most %d points",LAB_POLYGON_POINTS);
    points[point_count++]=p;
   }
  }
 }else{
  if(!element_values(k,(unsigned)type,&mask,value))return false;
  if(!done_(c))return FAIL(c,"unexpected text after the %s",element_words[type]);
 }
 if(syntax(k)){
  set_ref(x,b,"sketch",0,b->parent);set_u(x,b,"type",(unsigned)type);set_b(x,b,"construction",construction);set_u(x,b,"fixed_mask",mask);
  for(unsigned s=0;s<LAB_ELEMENT_VALUES;s++)set_s(x,b,"expression",s,value[s]);
  set_u(x,b,"point_count",type==LAB_SKETCH_POLYGON?point_count:0);
  for(unsigned j=0;j<LAB_POLYGON_POINTS;j++)set_ref(x,b,"points",j,type==LAB_SKETCH_POLYGON&&j<point_count&&b->aux>=0?points[j]:-1);
 }else if(type==LAB_SKETCH_POLYGON&&b->aux<0)for(unsigned j=0;j<point_count;j++)put_ref(x,b,"points",j,(Ref){points[j],0});
 return true;
}
/* ---- constraints ---- */
static bool phrase_constraint(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,constraint_words,COUNT(constraint_words));
 if(type<0)return FAIL(c,"expected a constraint");
 int element[2]={-1,-1};unsigned end[2]={0,0},count=0;char e[LAB_EXPR_CAP]="";
 for(;;){
  if(count==2)return FAIL(c,"a constraint names at most two elements");
  if(!element_reference(k,b->parent,element+count,end+count))return false;
  if(kw(c,"corner")){   /* fillet rectangle 1 corner 3: the corner a_point 0..3 of a rectangle */
   unsigned n;if(!LAB_CONSTRAINT_CORNER(type)||count)return FAIL(c,"a corner is named in a fillet or chamfer only");
   if(!number(c,&n))return false;if(n<1||n>4)return FAIL(c,"a rectangle has corners 1 to 4");end[count]=n-1;
  }
  count++;
  if(!sym(c,","))break;
 }
 if(sym(c,"=")){if(!expression(k,rest(c),e,sizeof e,NULL))return false;}
 if(!done_(c))return FAIL(c,"unexpected text in the constraint");
 if(syntax(k)){
  set_ref(x,b,"sketch",0,b->parent);set_u(x,b,"type",(unsigned)type);set_u(x,b,"a_point",end[0]);set_u(x,b,"b_point",end[1]);set_s(x,b,"expression",0,e);
  state(x,b,"a");state(x,b,"b");
 }else{put_ref(x,b,"a",0,(Ref){element[0],0});put_ref(x,b,"b",0,(Ref){count>1?element[1]:-1,0});}
 return true;
}
/* ---- material "name": density q, E q, ν n ---- */
static bool phrase_material(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"material");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 const Type *y=x->c->type+b->type;double density=gd(y,y->defaults,"density",0);
 Block *s=b->partner>=0?x->block+b->partner:NULL;const Type *ys=s?x->c->type+s->type:NULL;double young=ys?gd(ys,ys->defaults,"young",0):0,poisson=ys?gd(ys,ys->defaults,"poisson",0):0;
 if(sym(c,":"))for(bool first=true;!done_(c);first=false){
  if(!first&&!sym(c,","))return FAIL(c,"expected a comma between the properties");
  if(kw(c,"density")){if(!quantity(k,until(c,","),LAB_RU_DENSITY,&density))return false;}
  else if(kw(c,"E")){if(!quantity(k,until(c,","),LAB_RU_MODULUS,&young))return false;}
  else if(sym(c,"\xCE\xBD")||kw(c,"nu")||kw(c,"poisson")){if(!quantity(k,until(c,","),LAB_RU_NONE,&poisson))return false;}
  else return FAIL(c,"expected density, E or \xCE\xBD");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the material");
 if(syntax(k)){
  set_s(x,b,"name",0,name);set_d(x,b,"density",0,density);
  if(s){set_ref(x,s,"material",0,k->bi);set_d(x,s,"young",0,young);set_d(x,s,"poisson",0,poisson);}
 }
 return true;
}
/* ---- static study "name": mesh q, refine n times, n modes ---- */
static bool phrase_study(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,study_words,COUNT(study_words));
 if(type<0||!kw(c,"study"))return FAIL(c,"expected static, modal, nonlinear, buckling or transient study");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 LabStructuralStudy d=lab_structural_defaults();double size=d.size;unsigned refinement=d.refinement,modes=d.modes,idealization=d.idealization,order=d.element_order;bool legacy=false;
 if(sym(c,":"))for(bool first=true;!done_(c);first=false){
  if(!first&&!sym(c,","))return FAIL(c,"expected a comma between the settings");
  if(kw(c,"solid"))idealization=0;else if(kw(c,"beam"))idealization=1;else if(kw(c,"shell"))idealization=2;
  else if(kw(c,"legacy")){if(!kw(c,"T4"))return FAIL(c,"expected T4 after legacy");order=0;legacy=true;}
  else if(kw(c,"T4"))order=1;else if(kw(c,"T10"))order=2;
  else if(kw(c,"mesh")){if(!quantity(k,until(c,","),LAB_RU_LENGTH,&size))return false;}
  else if(kw(c,"refine")){if(!number(c,&refinement)||!(kw(c,"times")||kw(c,"time")))return FAIL(c,"expected refine N times");}
  else{ws(c);if(c->i<c->n&&isdigit((unsigned char)c->s[c->i])){if(!number(c,&modes))return false;if(!(kw(c,"modes")||kw(c,"mode")))return FAIL(c,"expected modes");}else return FAIL(c,"expected solid, beam, shell, T4, T10, mesh, refine N times or N modes");}
 }
 if(!done_(c))return FAIL(c,"unexpected text after the study");
 /* Preserve the original order-zero records on export. New static/modal solids use quadratic elements. */
 if(!order&&!legacy&&!idealization&&type<=1)order=2;
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);set_d(x,b,"size",0,size);set_u(x,b,"refinement",refinement);set_u(x,b,"modes",modes);set_u(x,b,"idealization",idealization);set_u(x,b,"element_order",order);}
 return true;
}
/* ---- region "part" in "material" at q ---- */
static bool phrase_region(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"region");
 const int entities[]={k->t.entity},smaterials[]={k->t.smaterial};int part,material;
 if(!reference(k,entities,1,NULL,NULL,"part",&part))return false;
 if(!kw(c,"in"))return FAIL(c,"expected in \"material\"");
 ws(c);unsigned at=col(c);
 if(c->i<c->n&&c->s[c->i]=='"'&&!syntax(k)){
  char key[HANDLE];if(!quoted(c,key,sizeof key))return false;
  int total=0,found=-1;for(size_t i=0;i<x->blocks;i++)if((int)x->block[i].type==k->t.smaterial&&smaterial_named(x,(int)i,key)){total++;found=(int)i;}
  if(total>1)return fail_at(c,at,"\"%s\" names %d structural materials: write structural.material \"handle\"",key,total);
  if(!total)found=rd_find_block(x,(unsigned)k->t.smaterial,key);
  if(found<0)return fail_at(c,at,"there is no material \"%s\" with structural constants (E, \xCE\xBD)",key);
  material=found;
 }else if(!reference(k,smaterials,1,NULL,NULL,"structural material",&material))return false;
 double temperature=gd(x->c->type+b->type,x->c->type[b->type].defaults,"temperature",0);
 if(kw(c,"at")){if(!quantity(k,rest(c),LAB_RU_TEMPERATURE,&temperature))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the region");
 if(syntax(k)){set_ref(x,b,"study",0,b->parent);state(x,b,"part");state(x,b,"material");set_d(x,b,"temperature",0,temperature);}
 else{put_ref(x,b,"part",0,(Ref){part,0});put_ref(x,b,"material",0,(Ref){material,0});}
 return true;
}
/* ---- FACE of a support or a load ---- */
/* `study`: the structural study whose regions the faces are named on (the study a support or a load is written in; the mesh study of a thermal study), a block
   known at the stage of the references; `thermal`: the selectors of a thermal condition (surface, plane, whole boundary) */
static bool face(Ctx *k,int study,bool thermal){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;StudyScope scope={study,k->t};const int entities[]={k->t.entity},features[]={k->t.feature};
 ws(c);unsigned at=col(c);
 int orientation=-1;{size_t i=c->i;while(i<c->n&&isalpha((unsigned char)c->s[i]))i++;orientation=lab_face_orientation_named(c->s+c->i,i-c->i);if(orientation>=0){c->i=i;if(!kw(c,"face"))return FAIL(c,"expected face after %s",lab_face_orientation_word(orientation));}}
 int part=-1;
 if(orientation>=0){
  if(!kw(c,"of"))return FAIL(c,"expected of \"part\"");
  if(!reference(k,entities,1,NULL,NULL,"part",&part))return false;
  if(syntax(k)){set_u(x,b,"selector",0);state(x,b,"generator");state(x,b,"element");state(x,b,"role");state(x,b,"side");b->face=1+orientation;b->face_span=(Span){c->s+(at-c->column),c->i-(at-c->column),c->line,at};}
  else b->face_part=part;
 }else if(peek(c,"start face")||peek(c,"end face")||peek(c,"side")){
  unsigned role=kw(c,"start face")?LAB_SURFACE_START:kw(c,"end face")?LAB_SURFACE_END:(kw(c,"side"),LAB_SURFACE_SIDE);unsigned side=0;bool all=false;int element=-1;
  Cur label={0};bool has_label=false;
  if(role==LAB_SURFACE_SIDE){
   if(kw(c,"faces"))all=true;
   else{if(!number(c,&side))return FAIL(c,"expected side N or side faces");if(!side)return FAIL(c,"sides are counted from 1");side--;}
  }
  if(!kw(c,"of"))return FAIL(c,"expected of");
  /* side N of circle 2 of "feature": the label is read once the feature (and so its sketch) is known */
  int corner=-1;unsigned corner_ordinal=0;
  if(role==LAB_SURFACE_SIDE&&!all){ws(c);if(c->i<c->n&&c->s[c->i]!='"'&&!peek(c,"feature")){label=*c;has_label=true;int type=one_of(c,element_words,COUNT(element_words));unsigned ordinal;
   if(type<0)corner=one_of(c,corner_words,COUNT(corner_words));
   if(type<0&&corner<0)return FAIL(c,"expected an element (circle 2), a corner (fillet 1) or a quoted feature name");if(!number(c,&ordinal))return false;corner_ordinal=ordinal;if(!kw(c,"of"))return FAIL(c,"expected of \"feature\"");}}
  /* side N of "Hole" in "Plate": the face the tool "Hole" made in the body whose generator is "Plate" */
  int generator,maker;if(!reference(k,features,1,feature_in_study,&scope,"feature of a part of this study",&generator))return false;
  maker=generator;if(role==LAB_SURFACE_SIDE&&!all&&kw(c,"in")){if(!reference(k,features,1,feature_in_study,&scope,"feature of a part of this study",&generator))return false;}
  if(syntax(k)){set_u(x,b,"selector",0);set_u(x,b,"role",role);set_u(x,b,"side",side);state(x,b,"generator");state(x,b,"element");}
  else{
   if(generator<0)return fail_at(c,at,"a face needs a feature");
   put_ref(x,b,"generator",0,(Ref){generator,0});
   Ref gp=ref_of(x,x->block+generator,"part",0);part=gp.block;
   if(role==LAB_SURFACE_SIDE&&!all){
    if(maker<0)return fail_at(c,at,"a face needs a feature");
    Ref input=ref_of(x,x->block+maker,"input",0);int sketch=input.block;
    if(sketch<0)return fail_at(c,at,"\"%s\" has no sketch: its sides cannot be named",block_name(x,maker));
    if(has_label&&corner>=0){
     /* the corner-th fillet or chamfer of the sketch, in text order */
     unsigned seen=0;
     for(size_t i=0;i<x->blocks&&element<0;i++){const Block *v=x->block+i;if((int)v->type!=k->t.constraint||v->parent!=sketch||!v->data)continue;if(rd_get_uint(x->c->type[v->type].r,v->data,"type")==(unsigned)(LAB_FILLET+corner)&&++seen==corner_ordinal)element=(int)i;}
     if(element<0)return fail_at(c,at,"the sketch of \"%s\" has no %s %u",block_name(x,maker),corner_words[corner],corner_ordinal);
     if(side)return fail_at(c,at,"a %s makes one face: side 1 of %s %u",corner_words[corner],corner_words[corner],corner_ordinal);
    }
    else if(has_label){Ctx l=*k;l.c=label;if(!element_reference(&l,sketch,&element,NULL))return false;}
    else{
     int n=0;
     for(size_t i=0;i<x->blocks;i++){const Block *e=x->block+i;if((int)e->type!=k->t.element||e->parent!=sketch||!e->data)continue;const Type *ye=x->c->type+e->type;unsigned t=gu(ye,e->data,"type");if(t>=1&&t<=5&&!gb(ye,e->data,"construction")){n++;element=(int)i;}}
     if(n!=1)return fail_at(c,at,"the sketch of \"%s\" has %d profile elements: name one (side %u of circle 2 of \"%s\")",block_name(x,maker),n,side+1,block_name(x,maker));
    }
   }
   put_ref(x,b,"element",0,(Ref){element,0});
  }
 }else{
  static const char *const of[]={"of"};
  if(kw(c,"plane")){
   static const char *const a[]={"x","y","z"};int axis=one_of(c,a,3);if(axis<0)return FAIL(c,"expected x, y or z");
   if(!sym(c,"="))return FAIL(c,"expected =");
   double coordinate=0,tolerance=gd(x->c->type+b->type,x->c->type[b->type].defaults,"tolerance",0);
   Span q=until_word(c,of,1);
   /* split "100 mm ± 1e-6 mm" */
   const char *pm=NULL;size_t pm_n=0;for(size_t i=0;i<q.length;i++){if(!strncmp(q.text+i,"\xC2\xB1",2)){pm=q.text+i;pm_n=2;break;}if(!strncmp(q.text+i,"+/-",3)){pm=q.text+i;pm_n=3;break;}if(!strncmp(q.text+i,"+-",2)){pm=q.text+i;pm_n=2;break;}}
   Span value=pm?(Span){q.text,(size_t)(pm-q.text),q.line,q.column}:q;
   if(!quantity(k,value,LAB_RU_LENGTH,&coordinate))return false;
   if(pm){Span t={pm+pm_n,q.length-(size_t)(pm+pm_n-q.text),q.line,q.column+(unsigned)(pm+pm_n-q.text)};const char *p=t.text;size_t n=t.length;rd_trim(&p,&n);t=(Span){p,n,t.line,t.column+(unsigned)(p-t.text)};if(!quantity(k,t,LAB_RU_LENGTH,&tolerance))return false;}
   if(syntax(k)){set_u(x,b,"selector",1);set_u(x,b,"axis",(unsigned)axis);set_d(x,b,"coordinate",0,coordinate);set_d(x,b,"tolerance",0,tolerance);}
  }else if(kw(c,thermal?"whole boundary":"whole region")){if(syntax(k))set_u(x,b,"selector",2);}
  else if(!thermal&&(peek(c,"point")||peek(c,"box"))){
   bool box=kw(c,"box");if(!box)kw(c,"point");
   Span q=until_word(c,of,1);const char *pm=NULL;size_t pm_n=0;int depth=0;
   for(size_t i=0;i<q.length;i++){char ch=q.text[i];if(ch=='(')depth++;else if(ch==')')depth--;else if(!depth){if(!strncmp(q.text+i,"\xC2\xB1",2)){pm=q.text+i;pm_n=2;break;}if(!strncmp(q.text+i,"+/-",3)){pm=q.text+i;pm_n=3;break;}if(!strncmp(q.text+i,"+-",2)){pm=q.text+i;pm_n=2;break;}}}
   Span centre=pm?(Span){q.text,(size_t)(pm-q.text),q.line,q.column}:q;double v[3],h[3],tolerance=gd(x->c->type+b->type,x->c->type[b->type].defaults,"tolerance",0);
   if(!quantities(k,centre,LAB_RU_LENGTH,v,3))return false;
   Span after=pm?(Span){pm+pm_n,q.length-(size_t)(pm+pm_n-q.text),q.line,q.column+(unsigned)(pm+pm_n-q.text)}:(Span){q.text+q.length,0,q.line,q.column+(unsigned)q.length};
   {const char *p=after.text;size_t n=after.length;rd_trim(&p,&n);after=(Span){p,n,after.line,after.column+(unsigned)(p-after.text)};}
   if(box){if(!pm)return fail_at(c,q.column,"a box is (x, y, z) \xC2\xB1 (hx, hy, hz)");if(!quantities(k,after,LAB_RU_LENGTH,h,3))return false;}
   else if(pm&&!quantity(k,after,LAB_RU_LENGTH,&tolerance))return false;
   if(syntax(k)){set_u(x,b,"selector",box?4:3);set_d(x,b,"px",0,v[0]);set_d(x,b,"py",0,v[1]);set_d(x,b,"pz",0,v[2]);
    if(box){set_d(x,b,"hx",0,h[0]);set_d(x,b,"hy",0,h[1]);set_d(x,b,"hz",0,h[2]);}else set_d(x,b,"tolerance",0,tolerance);}
  }else return thermal?FAIL(c,"expected a face: bottom face of \"part\", start face of \"feature\", side 2 of \"feature\", plane x = ..., whole boundary of \"part\""):
   FAIL(c,"expected a face: bottom face of \"part\", start face of \"feature\", side 2 of \"feature\", plane x = ..., point (...), box (...), whole region of \"part\"");
  if(!kw(c,"of"))return FAIL(c,"expected of \"part\"");
  if(!reference(k,entities,1,NULL,NULL,"part",&part))return false;
 }
 if(!done_(c))return FAIL(c,"unexpected text after the face");
 if(syntax(k)){set_ref(x,b,"study",0,b->parent);state(x,b,"region");return true;}
 /* the region: the only one of this study with that part */
 if(part<0)return fail_at(c,at,"a face needs a part");
 int region=-1,n=0;
 for(size_t i=0;i<x->blocks;i++)if((int)x->block[i].type==k->t.region&&study>=0&&x->block[i].parent==study&&ref_of(x,x->block+i,"part",0).block==part){n++;region=(int)i;}
 if(n!=1)return fail_at(c,at,n?"\"%s\" has %d regions in this study: write the record in its generic form":thermal?"\"%s\" has no region in the mesh study (region \"%s\" in ...)":"\"%s\" has no region in this study (region \"%s\" in ...)",block_name(x,part),n,block_name(x,part));
 put_ref(x,b,"region",0,(Ref){region,0});
 return true;
}
static bool phrase_support(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;unsigned mask=0;bool listed=false;
 if(kw(c,"clamped")){if(syntax(k))set_u(x,b,"mask",63);return face(k,b->parent,false);}
 kw(c,"fixed");
 static const char *const flags[]={"x","y","z","rx","ry","rz"};
 for(;;){int f=one_of(c,flags,6);if(f>=0){mask|=1u<<f;listed=true;continue;}if(kw(c,"none")){listed=true;continue;}break;}
 if(syntax(k))set_u(x,b,"mask",listed?mask:7);
 return face(k,b->parent,false);
}
static bool phrase_load(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,load_words,COUNT(load_words));
 if(type<0)return FAIL(c,"expected a load");
 static const char *const stops[]={"at","on"};double v[3]={0,0,0},pressure=0;
 if(type==2){if(!quantity(k,until_word(c,stops,2),LAB_RU_STRESS,&pressure))return false;}
 else{
  LabReadableUnit kind=type==0||type==6?LAB_RU_FORCE:type==1?LAB_RU_STRESS:type==3?LAB_RU_ACCELERATION:type==4?LAB_RU_MOMENT:LAB_RU_LINE_LOAD;
  if(!vector(k,kind,v,stops,2))return false;
 }
 if(!kw(c,"at")&&!kw(c,"on"))return FAIL(c,"expected at (or on) and a face");
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);if(type==2)set_d(x,b,"pressure",0,pressure);else{set_d(x,b,"x",0,v[0]);set_d(x,b,"y",0,v[1]);set_d(x,b,"z",0,v[2]);}}
 return face(k,b->parent,false);
}
/* ---- convergence "name": mesh q, n levels, ratio r, metric m ---- */
static bool phrase_convergence(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"convergence");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 const Type *y=x->c->type+b->type;unsigned kind=gu(y,y->defaults,"kind"),levels=gu(y,y->defaults,"levels"),metric=gu(y,y->defaults,"metric");double initial=gd(y,y->defaults,"initial",0),ratio=gd(y,y->defaults,"ratio",0);
 if(sym(c,":"))for(bool first=true;!done_(c);first=false){
  if(!first&&!sym(c,","))return FAIL(c,"expected a comma between the settings");
  int w=one_of(c,convergence_words,COUNT(convergence_words));
  if(w>=0){kind=(unsigned)w;if(!quantity(k,until(c,","),convergence_units[w],&initial))return false;}
  else if(kw(c,"ratio")){if(!quantity(k,until(c,","),LAB_RU_NONE,&ratio))return false;}
  else if(kw(c,"metric")){if(!number(c,&metric))return false;}
  else{ws(c);if(c->i<c->n&&isdigit((unsigned char)c->s[c->i])){if(!number(c,&levels))return false;if(!(kw(c,"levels")||kw(c,"level")))return FAIL(c,"expected levels");}else return FAIL(c,"expected mesh, time, tolerance, coupling or load step, N levels, ratio or metric");}
 }
 if(!done_(c))return FAIL(c,"unexpected text after the convergence study");
 if(syntax(k)){set_ref(x,b,"target",0,b->parent);set_s(x,b,"name",0,name);set_u(x,b,"kind",kind);set_d(x,b,"initial",0,initial);set_u(x,b,"levels",levels);set_d(x,b,"ratio",0,ratio);set_u(x,b,"metric",metric);}
 return true;
}
/* ---- ask "name": QUANTITY ≤|≥ LIMIT [of TARGET] [from STUDY [with evidence V] {and STUDY [with evidence V]}] ---- */
static bool phrase_ask(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"ask");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 if(!sym(c,":"))return FAIL(c,"expected : and the question");
 unsigned quantity_=0,qualifier=0,axis=0,sense=0,source=0;
 static const char *const along[]={"X","Y","Z"};
 if(kw(c,"von Mises stress")){qualifier=2;}else if(kw(c,"linearized stress")){qualifier=1;}else if(kw(c,"stress")){}
 else if(kw(c,"displacement"))quantity_=1;else if(kw(c,"buckling factor"))quantity_=2;else if(kw(c,"natural frequency")||kw(c,"frequency"))quantity_=3;
 else if(kw(c,"maximum temperature")||kw(c,"temperature"))quantity_=4;else if(kw(c,"mass"))quantity_=5;else if(kw(c,"collapse factor"))quantity_=6;
 else return FAIL(c,"expected stress, displacement, buckling factor, frequency, temperature, mass or collapse factor");
 if((quantity_==0||quantity_==1)&&kw(c,"along")){int a=one_of(c,along,3);if(a<0)return FAIL(c,"expected X, Y or Z");if(quantity_==0)axis=(unsigned)a;else qualifier=(unsigned)a+1;}
 if(sym(c,"\xE2\x89\xA4")||sym(c,"<=")||sym(c,"<")||kw(c,"at most"))sense=0;
 else if(sym(c,"\xE2\x89\xA5")||sym(c,">=")||sym(c,">")||kw(c,"at least"))sense=1;
 else return FAIL(c,"expected \xE2\x89\xA4 (<=, at most) or \xE2\x89\xA5 (>=, at least)");
 LabReadableUnit kind=quantity_units[quantity_];double limit=0,factor=0;char unit[16]="";int material=-1;
 static const char *const clauses[]={"of","from"};
 const int smaterials[]={k->t.smaterial};
 if(kw(c,"yield")){
  source=1;if(!kw(c,"of"))return FAIL(c,"expected yield of \"material\"");
  ws(c);unsigned at=col(c);
  if(c->i<c->n&&c->s[c->i]=='"'&&!syntax(k)){
   char key[HANDLE];if(!quoted(c,key,sizeof key))return false;int total=0;
   for(size_t i=0;i<x->blocks;i++)if((int)x->block[i].type==k->t.smaterial&&smaterial_named(x,(int)i,key)){total++;material=(int)i;}
   if(total>1)return fail_at(c,at,"\"%s\" names %d structural materials: write structural.material \"handle\"",key,total);
   if(!total)material=rd_find_block(x,(unsigned)k->t.smaterial,key);
   if(material<0)return fail_at(c,at,"there is no material \"%s\" with structural constants (E, \xCE\xBD)",key);
  }else if(!reference(k,smaterials,1,NULL,NULL,"structural material",&material))return false;
  if(!sym(c,"/"))return FAIL(c,"expected / and the safety factor");
  if(!quantity(k,until_word(c,clauses,2),LAB_RU_NONE,&factor))return false;
 }else{
  Span s=until_word(c,clauses,2);if(!quantity(k,s,kind,&limit))return false;
  /* the unit written is the unit kept with the limit */
  size_t i=0;if(i<s.length&&(s.text[i]=='+'||s.text[i]=='-'))i++;while(i<s.length&&(isdigit((unsigned char)s.text[i])||s.text[i]=='.'))i++;
  if(i<s.length&&(s.text[i]=='e'||s.text[i]=='E')){size_t j=i+1;if(j<s.length&&(s.text[j]=='+'||s.text[j]=='-'))j++;if(j<s.length&&isdigit((unsigned char)s.text[j])){while(j<s.length&&isdigit((unsigned char)s.text[j]))j++;i=j;}}
  const char *u=s.text+i;size_t un=s.length-i;rd_trim(&u,&un);
  int index=un?lab_q_find_unit(kind,u,un):0;if(index>=0)requirement_unit(quantity_,kind,index,unit);
 }
 int target=-1;const int targets[]={k->t.entity,k->t.region};
 if(kw(c,"of")&&!reference(k,targets,2,NULL,NULL,"part",&target))return false;
 int study[LAB_REQUIREMENT_CASES],evidence[LAB_REQUIREMENT_CASES];unsigned count=0;
 const int studies[]={k->t.study,k->t.thermal_study},verifications[]={k->t.verification};
 if(kw(c,"from"))for(;;){
  if(count==LAB_REQUIREMENT_CASES)return FAIL(c,"at most %d studies",LAB_REQUIREMENT_CASES);
  if(!reference(k,studies,2,NULL,NULL,"study",study+count))return false;
  evidence[count]=-1;
  if(kw(c,"with evidence")&&!reference(k,verifications,1,NULL,NULL,"convergence study",evidence+count))return false;
  count++;
  if(!kw(c,"and"))break;
 }
 if(!done_(c))return FAIL(c,"unexpected text after the question");
 if(syntax(k)){
  set_s(x,b,"name",0,name);set_u(x,b,"quantity",quantity_);set_u(x,b,"qualifier",qualifier);set_u(x,b,"sense",sense);set_u(x,b,"limit_source",source);
  if(quantity_==0)set_u(x,b,"axis",axis);
  if(source==0){set_d(x,b,"limit",0,limit);soft_s(x,b,"unit",unit);}
  else{state(x,b,"limit_material");set_d(x,b,"safety_factor",0,factor);soft_s(x,b,"unit","");
   int lp=field_of(x,b,"limit_property");if(lp>=0){unsigned v=LAB_REQ_PROPERTY_YIELD;const AgentField *a=x->c->type[b->type].r->fields+lp;memcpy(b->preset+a->offset,&v,sizeof v);if(x->c->type[b->type].meta[lp]->depth<=x->shown)b->preset_given[lp]=1;}}
  state(x,b,"target");set_u(x,b,"count",count);state(x,b,"study");state(x,b,"evidence");
 }else{
  if(source==1)put_ref(x,b,"limit_material",0,(Ref){material,0});
  put_ref(x,b,"target",0,(Ref){target,0});
  for(unsigned j=0;j<LAB_REQUIREMENT_CASES;j++){put_ref(x,b,"study",j,(Ref){j<count?study[j]:-1,0});put_ref(x,b,"evidence",j,(Ref){j<count?evidence[j]:-1,0});}
 }
 return true;
}

/* =====================================================================================================================================================
   step 4b: circuits, mechanics, thermal, fluids (text -> records)
   ===================================================================================================================================================== */
#define CLAUSES(c) if(sym(c,":"))for(bool first_=true;!done_(c);first_=false)
#define NEXT_CLAUSE(c) do{if(!first_&&!sym(c,","))return FAIL(c,"expected a comma between the clauses");}while(0)
static int fk_(Parse *x,const Block *b,const char *f){return rd_field_index(x->c->type+b->type,f,strlen(f));}
static double dflt(Parse *x,const Block *b,const char *f){const Type *y=x->c->type+b->type;return gd(y,y->defaults,f,0);}
static unsigned dflt_u(Parse *x,const Block *b,const char *f){const Type *y=x->c->type+b->type;return gu(y,y->defaults,f);}
static LabReadableUnit unit_of_field(Parse *x,const Block *b,const char *f,const void *like){const Type *y=x->c->type+b->type;int k=fk_(x,b,f);return k<0?LAB_RU_SI:rd_unit_of(y,(size_t)k,like?like:y->defaults,0);}
/* the span s cut at the first ".." outside quotes and parentheses: `-100 V .. 100 V` */
static bool split_range(Ctx *k,Span s,Span *lo,Span *hi){
 int depth=0;bool q=false;
 for(size_t i=0;i+1<s.length;i++){char ch=s.text[i];if(q){if(ch=='\\')i++;else if(ch=='"')q=false;continue;}if(ch=='"'){q=true;continue;}if(ch=='(')depth++;else if(ch==')')depth--;
  else if(!depth&&ch=='.'&&s.text[i+1]=='.'){
   const char *p=s.text;size_t n=i;rd_trim(&p,&n);*lo=(Span){p,n,s.line,s.column+(unsigned)(p-s.text)};
   p=s.text+i+2;n=s.length-i-2;const char *start=p;rd_trim(&p,&n);*hi=(Span){p,n,s.line,s.column+(unsigned)(p-s.text)};(void)start;return true;}}
 return fail_at(&k->c,s.column,"expected a range: low .. high");
}
static bool range_values(Ctx *k,Span s,LabReadableUnit lo_kind,LabReadableUnit hi_kind,double *lo,double *hi){Span a,b;return split_range(k,s,&a,&b)&&quantity(k,a,lo_kind,lo)&&quantity(k,b,hi_kind,hi);}
static bool has_range(Span s){bool q=false;for(size_t i=0;i+1<s.length;i++){if(s.text[i]=='"')q=!q;if(!q&&s.text[i]=='.'&&s.text[i+1]=='.')return true;}return false;}
/* a body by the name of its entity (`"Arm"`), by its handle, or `body "handle"` */
static bool body_reference(Ctx *k,int *block){
 Cur *c=&k->c;ws(c);unsigned at=col(c);const int bodies[]={k->t.body};
 if(c->i>=c->n||c->s[c->i]!='"')return reference(k,bodies,1,NULL,NULL,"body",block);   /* none, body "handle" */
 char key[HANDLE];if(!quoted(c,key,sizeof key))return false;
 if(syntax(k)){*block=-1;return true;}
 Parse *x=k->x;int n=0,found=-1;
 for(size_t i=0;i<x->blocks;i++){if((int)x->block[i].type!=k->t.body)continue;Ref e=ref_of(x,x->block+i,"entity",0);if(e.block>=0&&!strcmp(block_name(x,e.block),key)){n++;found=(int)i;}}
 if(n==1){*block=found;return true;}
 if(n>1)return fail_at(c,at,"\"%s\" names the part of %d bodies: write body \"handle\"",key,n);
 if((found=rd_find_block(x,(unsigned)k->t.body,key))>=0){*block=found;return true;}
 return fail_at(c,at,"no body is the body of \"%s\"",key);
}
/* `pwm 2 of "controller"`: a pin of a controller by its kind and index; or a signal, or `pin "handle"` */
static bool pin_label(Ctx *k,int *block){
 Cur *c=&k->c;ws(c);unsigned at=col(c);int type=one_of(c,pin_words,COUNT(pin_words));unsigned index;
 if(type<0||!number(c,&index))return FAIL(c,"expected a pin: adc 0 of \"controller\"");
 if(!kw(c,"of"))return FAIL(c,"expected of \"controller\"");
 const int controllers[]={k->t.controller};int controller;if(!reference(k,controllers,1,NULL,NULL,"controller",&controller))return false;
 if(syntax(k)){*block=-1;return true;}
 Parse *x=k->x;int n=0;*block=-1;
 for(size_t i=0;i<x->blocks;i++){const Block *p=x->block+i;if((int)p->type!=k->t.pin||!p->data)continue;const AgentRecord *r=x->c->type[p->type].r;
  if(ref_of(x,p,"controller",0).block==controller&&rd_get_uint(r,p->data,"type")==(unsigned)type&&rd_get_uint(r,p->data,"index")==index){n++;*block=(int)i;}}
 if(n!=1)return fail_at(c,at,n?"%s %u of \"%s\" names %d pins: write pin \"handle\"":"\"%3$s\" has no %1$s %2$u",pin_words[type],index,controller>=0?block_name(x,controller):"none",n);
 return true;
}
static bool control_reference(Ctx *k,int *block){
 Cur *c=&k->c;ws(c);size_t i=c->i;bool label=one_of(c,pin_words,COUNT(pin_words))>=0&&(ws(c),c->i<c->n&&isdigit((unsigned char)c->s[c->i]));c->i=i;
 if(label)return pin_label(k,block);
 const int types[]={k->t.signal,k->t.pin};return reference(k,types,2,NULL,NULL,"signal or pin",block);
}
/* `terminal 2 of "R1"` (ordinal 1), or `terminal "handle"` */
static bool terminal_label(Ctx *k,int *block){
 Cur *c=&k->c;ws(c);unsigned at=col(c);size_t i=c->i;const int terminals[]={k->t.terminal};
 if(!kw(c,"terminal"))return FAIL(c,"expected terminal N of \"device\"");
 ws(c);if(c->i>=c->n||!isdigit((unsigned char)c->s[c->i])){c->i=i;return reference(k,terminals,1,NULL,NULL,"terminal",block);}
 unsigned ordinal;if(!number(c,&ordinal))return false;if(!ordinal)return FAIL(c,"terminals are counted from 1");
 if(!kw(c,"of"))return FAIL(c,"expected of \"device\"");
 const int devices[]={k->t.device};int device;if(!reference(k,devices,1,NULL,NULL,"device",&device))return false;
 if(syntax(k)){*block=-1;return true;}
 Parse *x=k->x;int n=0;*block=-1;
 for(size_t j=0;j<x->blocks;j++){const Block *p=x->block+j;if((int)p->type!=k->t.terminal||!p->data)continue;
  if(ref_of(x,p,"device",0).block==device&&rd_get_uint(x->c->type[p->type].r,p->data,"ordinal")==ordinal-1){n++;*block=(int)j;}}
 if(n!=1)return fail_at(c,at,"\"%s\" has %s terminal %u",device>=0?block_name(x,device):"none",n?"more than one":"no",ordinal);
 return true;
}

/* ---- circuits ---- */
static bool phrase_net(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);kw(c,"net");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;unsigned ground=0;
 CLAUSES(c){NEXT_CLAUSE(c);if(kw(c,"ground"))ground=1;else return FAIL(c,"expected ground");}
 if(!done_(c))return FAIL(c,"unexpected text after the net");
 if(syntax(k)){set_s(k->x,b,"name",0,name);set_u(k->x,b,"ground",ground);}
 return true;
}
static bool phrase_device(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,device_words,COUNT(device_words));if(type<0)return FAIL(c,"expected a device");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 const Type *y=x->c->type+b->type;unsigned char d[sizeof(LabCommand)];rd_base_default(x->c,y->r,(unsigned)type,d);{unsigned u=(unsigned)type;memcpy(d+fld(y,"type")->offset,&u,sizeof u);}
 int kp=fk(y,"parameter");const AgentField *a=y->r->fields+kp;double value[64];size_t count=0;int entity=-1,joint=-1,control=-1;
 const int entities[]={k->t.entity},joints[]={k->t.joint};
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"of")){if(!reference(k,entities,1,NULL,NULL,"part",&entity))return false;}
  else if(kw(c,"on")){if(!reference(k,joints,1,NULL,NULL,"joint",&joint))return false;}
  else if(kw(c,"driven by")){if(!control_reference(k,&control))return false;}
  else if(kw(c,"between")){c->i=c->n;break;}   /* the terminals: their blocks were made when the line was read */
  else{if(count>=a->count)return FAIL(c,"a %s has at most %zu values",device_words[type],a->count);if(!quantity(k,until(c,","),rd_unit_of(y,(size_t)kp,d,count),value+count))return false;count++;}
 }
 if(!done_(c))return FAIL(c,"unexpected text after the device");
 if(syntax(k)){
  set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);for(size_t e=0;e<a->count;e++)set_d(x,b,"parameter",e,e<count?value[e]:gd(y,d,"parameter",e));
  state(x,b,"entity");state(x,b,"joint");state(x,b,"control");
 }else{put_ref(x,b,"entity",0,(Ref){entity,0});put_ref(x,b,"joint",0,(Ref){joint,0});put_ref(x,b,"control",0,(Ref){control,0});}
 return true;
}
static bool phrase_terminal(Ctx *k){   /* one net of `between`: the terminal of the device with this ordinal */
 Block *b=blk(k);Parse *x=k->x;
 if(syntax(k)){set_ref(x,b,"device",0,b->parent);set_u(x,b,"ordinal",(unsigned)b->aux);state(x,b,"net");return true;}
 const int nets[]={k->t.net};int net;if(!reference(k,nets,1,NULL,NULL,"net",&net))return false;
 put_ref(x,b,"net",0,(Ref){net,0});return true;
}
static bool phrase_controller(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"controller");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 double period=dflt(x,b,"period");int entity=-1;const int entities[]={k->t.entity};
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"every")){if(!quantity(k,until(c,","),LAB_RU_TIME,&period))return false;}
  else if(kw(c,"of")){if(!reference(k,entities,1,NULL,NULL,"part",&entity))return false;}
  else return FAIL(c,"expected every or of");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the controller");
 if(syntax(k)){set_s(x,b,"name",0,name);set_d(x,b,"period",0,period);state(x,b,"entity");}else put_ref(x,b,"entity",0,(Ref){entity,0});
 return true;
}
static bool phrase_pin(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,pin_words,COUNT(pin_words));unsigned index;
 if(type<0)return FAIL(c,"expected a pin: gpio input, gpio output, adc, pwm or dac");
 if(!number(c,&index))return false;
 int source=-1;const int sources[]={k->t.net,k->t.sensor,k->t.signal};
 if(kw(c,"reads")||kw(c,"drives")||kw(c,"on")){if(!reference(k,sources,3,NULL,NULL,"net, sensor or signal",&source))return false;}
 double low=dflt(x,b,"low"),high=dflt(x,b,"high"),frequency=dflt(x,b,"frequency");unsigned bits=dflt_u(x,b,"bits");
 CLAUSES(c){NEXT_CLAUSE(c);
  Span s=until(c,",");
  if(has_range(s)){if(!range_values(k,s,LAB_RU_VOLTAGE,LAB_RU_VOLTAGE,&low,&high))return false;}
  else if(s.length>4&&rd_same_word(s.text+s.length-4,4,"bits",4)&&isspace((unsigned char)s.text[s.length-5])){const char *p=s.text;size_t n=s.length-4;rd_trim(&p,&n);if(!rd_parse_unsigned(p,n,&bits))return fail_at(c,s.column,"expected N bits");}
  else if(!quantity(k,s,LAB_RU_FREQUENCY,&frequency))return false;
 }
 if(!done_(c))return FAIL(c,"unexpected text after the pin");
 if(syntax(k)){set_ref(x,b,"controller",0,b->parent);set_u(x,b,"type",(unsigned)type);set_u(x,b,"index",index);state(x,b,"source");set_d(x,b,"low",0,low);set_d(x,b,"high",0,high);set_d(x,b,"frequency",0,frequency);set_u(x,b,"bits",bits);}
 else put_ref(x,b,"source",0,(Ref){source,0});
 return true;
}
static bool phrase_sensor(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,sensor_words,COUNT(sensor_words));if(type<0||!kw(c,"sensor"))return FAIL(c,"expected angle sensor or speed sensor");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;int joint=-1,entity=-1;const int joints[]={k->t.joint},entities[]={k->t.entity};
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"on")){if(!reference(k,joints,1,NULL,NULL,"joint",&joint))return false;}
  else if(kw(c,"of")){if(!reference(k,entities,1,NULL,NULL,"part",&entity))return false;}
  else return FAIL(c,"expected on \"joint\" or of \"part\"");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the sensor");
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);state(x,b,"joint");state(x,b,"entity");}
 else{put_ref(x,b,"joint",0,(Ref){joint,0});put_ref(x,b,"entity",0,(Ref){entity,0});}
 return true;
}
static bool phrase_signal(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);kw(c,"signal");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;unsigned initial=dflt_u(k->x,b,"initial");
 CLAUSES(c){NEXT_CLAUSE(c);if(!kw(c,"initially"))return FAIL(c,"expected initially low, high, unknown or high impedance");int v=one_of(c,signal_words,COUNT(signal_words));if(v<0)return FAIL(c,"expected low, high, unknown or high impedance");initial=(unsigned)v;}
 if(!done_(c))return FAIL(c,"unexpected text after the signal");
 if(syntax(k)){set_s(k->x,b,"name",0,name);set_u(k->x,b,"initial",initial);}
 return true;
}
static bool phrase_logic(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,logic_words,COUNT(logic_words));if(type<0||!kw(c,"gate"))return FAIL(c,"expected not, and, or, delay or comparator gate");
 if(!kw(c,"from"))return FAIL(c,"expected from \"input\"");
 const int inputs[]={k->t.signal,k->t.net},signals[]={k->t.signal};int a,second=-1,output;
 if(!reference(k,inputs,2,NULL,NULL,"signal or net",&a))return false;
 if(kw(c,"and")&&!reference(k,signals,1,NULL,NULL,"signal",&second))return false;
 if(!kw(c,"to"))return FAIL(c,"expected to \"signal\"");if(!reference(k,signals,1,NULL,NULL,"signal",&output))return false;
 double delay=dflt(x,b,"delay"),threshold=dflt(x,b,"threshold");
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"delay")){if(!quantity(k,until(c,","),LAB_RU_TIME,&delay))return false;}
  else if(kw(c,"threshold")){if(!quantity(k,until(c,","),LAB_RU_VOLTAGE,&threshold))return false;}
  else return FAIL(c,"expected delay or threshold");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the gate");
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);state(x,b,"input_a");state(x,b,"input_b");state(x,b,"output");set_d(x,b,"delay",0,delay);set_d(x,b,"threshold",0,threshold);}
 else{put_ref(x,b,"input_a",0,(Ref){a,0});put_ref(x,b,"input_b",0,(Ref){second,0});put_ref(x,b,"output",0,(Ref){output,0});}
 return true;
}
static bool phrase_symbol(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"symbol");if(!kw(c,"of"))return FAIL(c,"expected symbol of \"device\"");
 const int devices[]={k->t.device};int device;if(!reference(k,devices,1,NULL,NULL,"device",&device))return false;
 double xy[2]={dflt(x,b,"x"),dflt(x,b,"y")};unsigned rotation=dflt_u(x,b,"rotation");
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"at")){Span t=tuple(c);if(!t.length)return FAIL(c,"expected (x, y)");if(!quantities(k,t,LAB_RU_NONE,xy,2))return false;}
  else if(kw(c,"rotation")){if(!number(c,&rotation))return false;}
  else return FAIL(c,"expected at (x, y) or rotation N");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the symbol");
 if(syntax(k)){state(x,b,"device");set_d(x,b,"x",0,xy[0]);set_d(x,b,"y",0,xy[1]);set_u(x,b,"rotation",rotation);}else put_ref(x,b,"device",0,(Ref){device,0});
 return true;
}
static bool phrase_wire(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"wire");int from,to;
 if(!terminal_label(k,&from))return false;if(!kw(c,"to"))return FAIL(c,"expected to");if(!terminal_label(k,&to))return false;
 if(!done_(c))return FAIL(c,"unexpected text after the wire");
 if(syntax(k)){state(x,b,"from");state(x,b,"to");}else{put_ref(x,b,"from",0,(Ref){from,0});put_ref(x,b,"to",0,(Ref){to,0});}
 return true;
}
static bool phrase_settings(Ctx *k){Cur *c=&k->c;if(one_of(c,settings_words,COUNT(settings_words))<0||!done_(c))return FAIL(c,"expected simulation settings, circuit settings or thermal settings alone on the line");return true;}

/* ---- mechanics ---- */
static bool phrase_body(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"body");if(!kw(c,"of"))return FAIL(c,"expected body of \"part\"");
 const int entities[]={k->t.entity};int entity;if(!reference(k,entities,1,NULL,NULL,"part",&entity))return false;
 unsigned motion=dflt_u(x,b,"motion");double mass=dflt(x,b,"mass");int collider=-1;
 CLAUSES(c){NEXT_CLAUSE(c);
  int m=one_of(c,motion_words,COUNT(motion_words));if(m>=0){motion=(unsigned)m;continue;}
  int w=one_of(c,collider_words,COUNT(collider_words));if(w>=0){if(!kw(c,"collider"))return FAIL(c,"expected collider after %s",collider_words[w]);collider=w;continue;}
  if(!quantity(k,until(c,","),LAB_RU_MASS,&mass))return false;
 }
 if(!done_(c))return FAIL(c,"unexpected text after the body");
 if(syntax(k)){
  state(x,b,"entity");set_u(x,b,"motion",motion);set_d(x,b,"mass",0,mass);
  if(collider>=0&&b->partner>=0){Block *s=x->block+b->partner;set_ref(x,s,"body",0,k->bi);set_u(x,s,"type",(unsigned)collider);}
 }else put_ref(x,b,"entity",0,(Ref){entity,0});
 return true;
}
static bool phrase_joint(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,joint_words,COUNT(joint_words));if(type<0||!kw(c,"joint"))return FAIL(c,"expected fixed, revolute, prismatic, distance or spherical joint");
 int a,bb;if(!body_reference(k,&a))return false;if(!kw(c,"to"))return FAIL(c,"expected to \"part\"");if(!body_reference(k,&bb))return false;
 const Type *y=x->c->type+b->type;double axis[3]={gd(y,y->defaults,"axis",0),gd(y,y->defaults,"axis",1),gd(y,y->defaults,"axis",2)},lower=0,upper=0;bool limited=false;
 unsigned char like[sizeof(LabCommand)];memcpy(like,y->defaults,y->r->size);{unsigned u=(unsigned)type;memcpy(like+fld(y,"type")->offset,&u,sizeof u);}
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"about")){Span t=tuple(c);if(!t.length)return FAIL(c,"expected (x, y, z)");if(!quantities(k,t,LAB_RU_NONE,axis,3))return false;}
  else if(kw(c,"limits")){limited=true;if(!range_values(k,until(c,","),unit_of_field(x,b,"lower",like),unit_of_field(x,b,"upper",like),&lower,&upper))return false;}
  else return FAIL(c,"expected about (x, y, z) or limits low .. high");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the joint");
 if(syntax(k)){
  set_u(x,b,"type",(unsigned)type);state(x,b,"a");state(x,b,"b");for(size_t e=0;e<3;e++)set_d(x,b,"axis",e,axis[e]);set_u(x,b,"limited",limited);
  if(limited){set_d(x,b,"lower",0,lower);set_d(x,b,"upper",0,upper);}
 }else{put_ref(x,b,"a",0,(Ref){a,0});put_ref(x,b,"b",0,(Ref){bb,0});}
 return true;
}
static bool phrase_actuator(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,actuator_words,COUNT(actuator_words));if(type<0||!kw(c,"actuator"))return FAIL(c,"expected torque, force, velocity or servo actuator");
 if(!kw(c,"on"))return FAIL(c,"expected on \"joint\"");const int joints[]={k->t.joint};int joint;if(!reference(k,joints,1,NULL,NULL,"joint",&joint))return false;
 double v[3]={dflt(x,b,"target"),dflt(x,b,"maximum"),dflt(x,b,"gain")};static const char *const w[]={"target","max","gain"},*const f[]={"target","maximum","gain"};
 CLAUSES(c){NEXT_CLAUSE(c);int m=one_of(c,w,3);if(m<0)return FAIL(c,"expected target, max or gain");if(!quantity(k,until(c,","),unit_of_field(x,b,f[m],NULL),v+m))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the actuator");
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);state(x,b,"joint");for(int m=0;m<3;m++)set_d(x,b,f[m],0,v[m]);}else put_ref(x,b,"joint",0,(Ref){joint,0});
 return true;
}
static bool phrase_friction(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"friction");const int materials[]={k->t.material};int a,bb;
 if(!reference(k,materials,1,NULL,NULL,"material",&a))return false;if(!kw(c,"on"))return FAIL(c,"expected on \"material\"");if(!reference(k,materials,1,NULL,NULL,"material",&bb))return false;
 static const char *const w[]={"static","dynamic","restitution"},*const f[]={"static_friction","dynamic_friction","restitution"};double v[3]={dflt(x,b,f[0]),dflt(x,b,f[1]),dflt(x,b,f[2])};
 CLAUSES(c){NEXT_CLAUSE(c);int m=one_of(c,w,3);if(m<0)return FAIL(c,"expected static, dynamic or restitution");if(!quantity(k,until(c,","),LAB_RU_NONE,v+m))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the friction");
 if(syntax(k)){state(x,b,"a");state(x,b,"b");for(int m=0;m<3;m++)set_d(x,b,f[m],0,v[m]);}else{put_ref(x,b,"a",0,(Ref){a,0});put_ref(x,b,"b",0,(Ref){bb,0});}
 return true;
}
static bool phrase_link(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"link");const int entities[]={k->t.entity},materials[]={k->t.material};int e,m;
 if(!reference(k,entities,1,NULL,NULL,"part",&e))return false;if(!kw(c,"to"))return FAIL(c,"expected to \"material\"");if(!reference(k,materials,1,NULL,NULL,"material",&m))return false;
 if(!done_(c))return FAIL(c,"unexpected text after the link");
 if(syntax(k)){state(x,b,"entity");state(x,b,"material");}else{put_ref(x,b,"entity",0,(Ref){e,0});put_ref(x,b,"material",0,(Ref){m,0});}
 return true;
}

/* ---- thermal ---- */
static bool phrase_tmaterial(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"thermal properties");if(!kw(c,"of"))return FAIL(c,"expected thermal properties of \"material\"");
 const int materials[]={k->t.material};int m;if(!reference(k,materials,1,NULL,NULL,"material",&m))return false;
 static const char *const w[]={"conductivity","specific heat","emissivity"},*const f[]={"conductivity","specific_heat","emissivity"};double v[3]={dflt(x,b,f[0]),dflt(x,b,f[1]),dflt(x,b,f[2])};
 CLAUSES(c){NEXT_CLAUSE(c);int j=one_of(c,w,3);if(j<0)return FAIL(c,"expected conductivity, specific heat or emissivity");if(!quantity(k,until(c,","),unit_of_field(x,b,f[j],NULL),v+j))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the thermal properties");
 if(syntax(k)){state(x,b,"material");for(int j=0;j<3;j++)set_d(x,b,f[j],0,v[j]);}else put_ref(x,b,"material",0,(Ref){m,0});
 return true;
}
static bool phrase_phase(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"phase change");if(!kw(c,"of"))return FAIL(c,"expected phase change of \"material\"");
 const int materials[]={k->t.material};int m;if(!reference(k,materials,1,NULL,NULL,"material",&m))return false;
 double solidus=dflt(x,b,"solidus"),liquidus=dflt(x,b,"liquidus"),latent=dflt(x,b,"latent_heat");
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"latent heat")){if(!quantity(k,until(c,","),LAB_RU_SPECIFIC_ENERGY,&latent))return false;}
  else if(!range_values(k,until(c,","),LAB_RU_TEMPERATURE,LAB_RU_TEMPERATURE,&solidus,&liquidus))return false;
 }
 if(!done_(c))return FAIL(c,"unexpected text after the phase change");
 if(syntax(k)){state(x,b,"material");set_d(x,b,"solidus",0,solidus);set_d(x,b,"liquidus",0,liquidus);set_d(x,b,"latent_heat",0,latent);}else put_ref(x,b,"material",0,(Ref){m,0});
 return true;
}
static bool phrase_tnode(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"thermal node");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 double capacity=dflt(x,b,"capacity"),initial=dflt(x,b,"initial_temperature"),maximum=dflt(x,b,"maximum_temperature");unsigned policy=0;int entity=-1;const int entities[]={k->t.entity};
 CLAUSES(c){NEXT_CLAUSE(c);
  if(kw(c,"from part mass"))policy=1;
  else if(kw(c,"of")){if(!reference(k,entities,1,NULL,NULL,"part",&entity))return false;}
  else if(kw(c,"at")){if(!quantity(k,until(c,","),LAB_RU_TEMPERATURE,&initial))return false;}
  else if(kw(c,"max")){if(!quantity(k,until(c,","),LAB_RU_TEMPERATURE,&maximum))return false;}
  else if(!quantity(k,until(c,","),LAB_RU_HEAT_CAPACITY,&capacity))return false;
 }
 if(!done_(c))return FAIL(c,"unexpected text after the thermal node");
 if(syntax(k)){set_s(x,b,"name",0,name);set_d(x,b,"capacity",0,capacity);set_u(x,b,"policy",policy);state(x,b,"entity");set_d(x,b,"initial_temperature",0,initial);set_d(x,b,"maximum_temperature",0,maximum);}
 else put_ref(x,b,"entity",0,(Ref){entity,0});
 return true;
}
static bool phrase_tconn(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,connection_words,COUNT(connection_words));if(type<0)return FAIL(c,"expected conductance, ideal contact or insulated");
 const int nodes[]={k->t.tnode};int a,bb;if(!reference(k,nodes,1,NULL,NULL,"thermal node",&a))return false;if(!kw(c,"to"))return FAIL(c,"expected to \"node\"");if(!reference(k,nodes,1,NULL,NULL,"thermal node",&bb))return false;
 double conductance=dflt(x,b,"conductance");bool given=false;
 if(sym(c,":")){if(type)return FAIL(c,"only a conductance has a value");if(!quantity(k,rest(c),LAB_RU_THERMAL_CONDUCTANCE,&conductance))return false;given=true;}
 if(!done_(c))return FAIL(c,"unexpected text after the connection");
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);state(x,b,"a");state(x,b,"b");if(!type)set_d(x,b,"conductance",0,conductance);(void)given;}
 else{put_ref(x,b,"a",0,(Ref){a,0});put_ref(x,b,"b",0,(Ref){bb,0});}
 return true;
}
static bool phrase_tbound(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,boundary_words,COUNT(boundary_words));if(type<0||!kw(c,"on"))return FAIL(c,"expected heat source, fixed temperature, convection or radiation on \"node\"");
 const int nodes[]={k->t.tnode};int node;if(!reference(k,nodes,1,NULL,NULL,"thermal node",&node))return false;
 double power=dflt(x,b,"power"),temperature=dflt(x,b,"temperature"),coefficient=dflt(x,b,"coefficient"),area=dflt(x,b,"area");
 if(sym(c,":")){
  if(type==0){if(!quantity(k,rest(c),LAB_RU_POWER,&power))return false;}
  else if(type==1){if(!quantity(k,rest(c),LAB_RU_TEMPERATURE,&temperature))return false;}
  else{
   static const char *const over[]={"over"},*const at[]={"at","to"};
   if(!quantity(k,until_word(c,over,1),type==3?LAB_RU_NONE:LAB_RU_FILM,&coefficient))return false;
   if(kw(c,"over")&&!quantity(k,until_word(c,at,2),LAB_RU_AREA,&area))return false;
   if((kw(c,"at")||kw(c,"to"))&&!quantity(k,rest(c),LAB_RU_TEMPERATURE,&temperature))return false;
  }
 }
 if(!done_(c))return FAIL(c,"unexpected text after the %s",boundary_words[type]);
 if(syntax(k)){
  set_u(x,b,"type",(unsigned)type);state(x,b,"node");
  if(type==0)set_d(x,b,"power",0,power);else if(type==1)set_d(x,b,"temperature",0,temperature);else{set_d(x,b,"coefficient",0,coefficient);set_d(x,b,"area",0,area);set_d(x,b,"temperature",0,temperature);}
 }else put_ref(x,b,"node",0,(Ref){node,0});
 return true;
}
static bool phrase_coupling(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"coupling");const int devices[]={k->t.device},nodes[]={k->t.tnode};int device,node;
 if(!reference(k,devices,1,NULL,NULL,"device",&device))return false;if(!kw(c,"to"))return FAIL(c,"expected to \"node\"");if(!reference(k,nodes,1,NULL,NULL,"thermal node",&node))return false;
 static const char *const w[]={"alpha","reference","min","max"},*const f[]={"alpha","reference_temperature","minimum_temperature","maximum_temperature"};
 double v[4];for(int j=0;j<4;j++)v[j]=dflt(x,b,f[j]);
 CLAUSES(c){NEXT_CLAUSE(c);int j=one_of(c,w,4);if(j<0)return FAIL(c,"expected alpha, reference, min or max");if(!quantity(k,until(c,","),j?LAB_RU_TEMPERATURE:LAB_RU_PER_KELVIN,v+j))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the coupling");
 if(syntax(k)){state(x,b,"device");state(x,b,"node");for(int j=0;j<4;j++)set_d(x,b,f[j],0,v[j]);}else{put_ref(x,b,"device",0,(Ref){device,0});put_ref(x,b,"node",0,(Ref){node,0});}
 return true;
}
static bool phrase_tstudy(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,tstudy_words,COUNT(tstudy_words));if(type<0||!kw(c,"thermal study"))return FAIL(c,"expected steady or transient thermal study");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;int mesh=-1;const int studies[]={k->t.study};
 CLAUSES(c){NEXT_CLAUSE(c);if(!kw(c,"mesh of"))return FAIL(c,"expected mesh of \"structural study\"");if(!reference(k,studies,1,NULL,NULL,"structural study",&mesh))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the thermal study");
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);state(x,b,"mesh_study");}else put_ref(x,b,"mesh_study",0,(Ref){mesh,0});
 return true;
}
static bool face(Ctx *k,int study,bool thermal);
static bool phrase_tbc(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,tbc_words,COUNT(tbc_words));if(type<0)return FAIL(c,"expected fixed temperature, heat flux or convection");
 double temperature=dflt(x,b,"temperature"),flux=dflt(x,b,"flux"),coefficient=dflt(x,b,"coefficient");
 static const char *const at[]={"at"},*const on[]={"on"};
 if(type==0){if(!quantity(k,until_word(c,at,1),LAB_RU_TEMPERATURE,&temperature))return false;if(!kw(c,"at"))return FAIL(c,"expected at and a face");}
 else if(type==1){if(!quantity(k,until_word(c,on,1),LAB_RU_HEAT_FLUX,&flux))return false;if(!kw(c,"on"))return FAIL(c,"expected on and a face");}
 else{if(!quantity(k,until_word(c,at,1),LAB_RU_FILM,&coefficient))return false;if(!kw(c,"at"))return FAIL(c,"expected at and the temperature outside");
  if(!quantity(k,until_word(c,on,1),LAB_RU_TEMPERATURE,&temperature))return false;if(!kw(c,"on"))return FAIL(c,"expected on and a face");}
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);if(type==0)set_d(x,b,"temperature",0,temperature);else if(type==1)set_d(x,b,"flux",0,flux);else{set_d(x,b,"coefficient",0,coefficient);set_d(x,b,"temperature",0,temperature);}}
 int mesh=syntax(k)||b->parent<0?-1:ref_of(x,x->block+b->parent,"mesh_study",0).block;
 if(!syntax(k)&&mesh<0)return FAIL(c,"its thermal study has no mesh study: name the faces in the generic form");
 return face(k,mesh,true);
}

/* ---- fluids ---- */
static bool phrase_medium(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"fluid");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 static const char *const w[]={"density","viscosity","specific heat","conductivity","at"},*const f[]={"density","viscosity","specific_heat","conductivity","temperature"};
 static const LabReadableUnit u[]={LAB_RU_DENSITY,LAB_RU_VISCOSITY,LAB_RU_SPECIFIC_HEAT,LAB_RU_CONDUCTIVITY,LAB_RU_TEMPERATURE};double v[5];for(int j=0;j<5;j++)v[j]=dflt(x,b,f[j]);
 CLAUSES(c){NEXT_CLAUSE(c);int j=one_of(c,w,5);if(j<0)return FAIL(c,"expected density, viscosity, specific heat, conductivity or at");if(!quantity(k,until(c,","),u[j],v+j))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the fluid");
 if(syntax(k)){set_s(x,b,"name",0,name);for(int j=0;j<5;j++)set_d(x,b,f[j],0,v[j]);}
 return true;
}
static bool phrase_fnode(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,fnode_words,COUNT(fnode_words));if(type<0)return FAIL(c,"expected junction, reservoir or vented tank");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;if(!done_(c))return FAIL(c,"unexpected text after the %s",fnode_words[type]);
 if(syntax(k)){set_ref(x,b,"medium",0,b->parent);set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);}
 return true;
}
static bool phrase_fcomp(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,fcomp_words,COUNT(fcomp_words));if(type<0)return FAIL(c,"expected pipe, minor loss, valve or pump");
 char name[HANDLE];if(!quoted(c,name,sizeof name))return false;const int nodes[]={k->t.fnode};int a,bb;
 if(!kw(c,"from"))return FAIL(c,"expected from \"node\"");if(!reference(k,nodes,1,NULL,NULL,"fluid node",&a))return false;if(!kw(c,"to"))return FAIL(c,"expected to \"node\"");if(!reference(k,nodes,1,NULL,NULL,"fluid node",&bb))return false;
 static const char *const f[]={"length","diameter"};double v[2]={dflt(x,b,f[0]),dflt(x,b,f[1])};
 CLAUSES(c){NEXT_CLAUSE(c);int j=one_of(c,f,2);if(j<0)return FAIL(c,"expected length or diameter");if(!quantity(k,until(c,","),LAB_RU_LENGTH,v+j))return false;}
 if(!done_(c))return FAIL(c,"unexpected text after the %s",fcomp_words[type]);
 if(syntax(k)){set_u(x,b,"type",(unsigned)type);set_s(x,b,"name",0,name);state(x,b,"a");state(x,b,"b");set_d(x,b,"length",0,v[0]);set_d(x,b,"diameter",0,v[1]);}
 else{put_ref(x,b,"a",0,(Ref){a,0});put_ref(x,b,"b",0,(Ref){bb,0});}
 return true;
}
static bool phrase_fstudy(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;kw(c,"flow study");char name[HANDLE];if(!quoted(c,name,sizeof name))return false;
 const int media[]={k->t.medium};int medium=-1;if(kw(c,"of")&&!reference(k,media,1,NULL,NULL,"fluid",&medium))return false;
 unsigned model=dflt_u(x,b,"flow_model"),n[3]={dflt_u(x,b,"nx"),dflt_u(x,b,"ny"),dflt_u(x,b,"nz")};
 CLAUSES(c){NEXT_CLAUSE(c);
  int m=one_of(c,flow_words,COUNT(flow_words));if(m>=0){model=(unsigned)m;continue;}
  unsigned count=0;n[2]=0;
  for(;;){if(!number(c,n+count))return false;count++;if(count==3||!(sym(c,"\xC3\x97")||kw(c,"x")))break;}
  if(count<2||!kw(c,"cells"))return FAIL(c,"expected laminar, SST, ideal gas or NX \xC3\x97 NY cells");
 }
 if(!done_(c))return FAIL(c,"unexpected text after the flow study");
 if(syntax(k)){set_s(x,b,"name",0,name);state(x,b,"medium");set_u(x,b,"flow_model",model);set_u(x,b,"nx",n[0]);set_u(x,b,"ny",n[1]);set_u(x,b,"nz",n[2]);}
 else put_ref(x,b,"medium",0,(Ref){medium,0});
 return true;
}
static bool phrase_fbc(Ctx *k){
 Cur *c=&k->c;Block *b=blk(k);Parse *x=k->x;int type=one_of(c,fbc_words,COUNT(fbc_words));if(type<0)return FAIL(c,"expected wall, velocity inlet, pressure outlet, slip or periodic");
 static const char *const at[]={"at"};double u=dflt(x,b,"u"),pressure=dflt(x,b,"pressure");
 if(type==1){
  /* the X velocity (m/s), or the bare X direction of a gas inlet */
  Span s=until_word(c,at,1);const char *p=s.text;size_t n=s.length;bool unit=false;for(size_t i=0;i<n;i++)if(isalpha((unsigned char)p[i])&&!(p[i]=='e'||p[i]=='E'))unit=true;
  if(!quantity(k,s,unit?LAB_RU_VELOCITY:LAB_RU_SI,&u))return false;
 }else if(type==2){if(!quantity(k,until_word(c,at,1),LAB_RU_PRESSURE,&pressure))return false;}
 if(!kw(c,"at"))return FAIL(c,"expected at left, right, bottom, top or face N");
 unsigned face;int w=one_of(c,fface_words,COUNT(fface_words));if(w>=0)face=(unsigned)w;else if(!kw(c,"face")||!number(c,&face))return FAIL(c,"expected left, right, bottom, top or face N");
 if(!done_(c))return FAIL(c,"unexpected text after the face");
 if(syntax(k)){set_ref(x,b,"study",0,b->parent);set_u(x,b,"type",(unsigned)type);set_u(x,b,"face",face);if(type==1)set_d(x,b,"u",0,u);if(type==2)set_d(x,b,"pressure",0,pressure);}
 return true;
}

static bool interpret(Parse *x,int bi,int stage){
 Block *b=x->block+bi;Ctx k={x,bi,stage,{x,b->text.text,b->text.length,0,b->text.line,b->text.column,true},index_of(x->c)};
 switch(b->phrase){
 case P_PART:case P_ASSEMBLY:return phrase_entity(&k);
 case P_PARAMETER:return phrase_parameter(&k);
 case P_SKETCH:case P_FEATURE:return phrase_feature(&k);
 case P_ELEMENT:return phrase_element(&k);
 case P_POINT:return phrase_point(&k);
 case P_CONSTRAINT:return phrase_constraint(&k);
 case P_MATERIAL:return phrase_material(&k);
 case P_SMATERIAL:return true;   /* stated by its material */
 case P_STUDY:return phrase_study(&k);
 case P_REGION:return phrase_region(&k);
 case P_SUPPORT:return phrase_support(&k);
 case P_LOAD:return phrase_load(&k);
 case P_CONVERGENCE:return phrase_convergence(&k);
 case P_ASK:return phrase_ask(&k);
 case P_NET:return phrase_net(&k);
 case P_DEVICE:return phrase_device(&k);
 case P_TERMINAL:return phrase_terminal(&k);
 case P_CONTROLLER:return phrase_controller(&k);
 case P_PIN:return phrase_pin(&k);
 case P_SENSOR:return phrase_sensor(&k);
 case P_SIGNAL:return phrase_signal(&k);
 case P_LOGIC:return phrase_logic(&k);
 case P_SYMBOL:return phrase_symbol(&k);
 case P_WIRE:return phrase_wire(&k);
 case P_SETTINGS:return phrase_settings(&k);
 case P_BODY:return phrase_body(&k);
 case P_COLLIDER:return true;   /* stated by its body */
 case P_JOINT:return phrase_joint(&k);
 case P_ACTUATOR:return phrase_actuator(&k);
 case P_FRICTION:return phrase_friction(&k);
 case P_LINK:return phrase_link(&k);
 case P_TMATERIAL:return phrase_tmaterial(&k);
 case P_PHASE:return phrase_phase(&k);
 case P_TNODE:return phrase_tnode(&k);
 case P_TCONN:return phrase_tconn(&k);
 case P_TBOUND:return phrase_tbound(&k);
 case P_COUPLING:return phrase_coupling(&k);
 case P_TSTUDY:return phrase_tstudy(&k);
 case P_TBC:return phrase_tbc(&k);
 case P_MEDIUM:return phrase_medium(&k);
 case P_FNODE:return phrase_fnode(&k);
 case P_FCOMP:return phrase_fcomp(&k);
 case P_FSTUDY:return phrase_fstudy(&k);
 case P_FBC:return phrase_fbc(&k);
 }
 return true;
}
bool rd_phrase_values(Parse *x){
 bool ok=true;
 for(size_t i=0;i<x->blocks;i++)if(x->block[i].kind==BLOCK_PHRASE)ok=interpret(x,(int)i,VALUES)&&ok;
 return ok;
}
/* bodies first: a joint names a body by the name of its part; supports, loads and thermal conditions last: their faces read the parts of the regions and the
   sketches of the features (and the mesh study of a thermal study) */
static int rank(const Block *b){return b->phrase==P_BODY?0:b->phrase==P_SUPPORT||b->phrase==P_LOAD||b->phrase==P_TBC?2:1;}
bool rd_phrase_references(Parse *x){
 bool ok=true;
 for(int pass=0;pass<3;pass++)for(size_t i=0;i<x->blocks;i++){
  const Block *b=x->block+i;if(b->kind!=BLOCK_PHRASE||rank(b)!=pass)continue;
  ok=interpret(x,(int)i,REFERENCES)&&ok;
 }
 return ok;
}

/* ---- reading: the blocks of a phrase line ---- */
static int make(Parse *x,int type,int phrase,int parent,Span text,unsigned line,const char *name){
 if(type<0)return -2;
 Block *b=rd_new_block(x,(unsigned)type,line,BLOCK_PHRASE,parent);if(!b)return -2;
 b->phrase=phrase;b->text=text;snprintf(b->name,sizeof b->name,"%s",name);return (int)(b-x->block);
}
static int child_kind(Parse *x,int parent){return parent>=0&&x->block[parent].kind==BLOCK_PHRASE?x->block[parent].phrase:0;}
/* a top-level line of the step 4b phrases: the blocks it makes (a device and its terminals, a body and its collider); -3 when it is none of them */
static int domain_line(Parse *x,Cur *cur,Span all,unsigned line){
 Ix t=index_of(x->c);Cur c=*cur;char name[HANDLE]="";size_t i=c.i;
#define NAMED(type,phrase) do{if(!quoted(&c,name,sizeof name))return -2;return make(x,(type),(phrase),-1,all,line,name);}while(0)
 if(kw(&c,"net"))NAMED(t.net,P_NET);
 if(kw(&c,"controller"))NAMED(t.controller,P_CONTROLLER);
 if(kw(&c,"signal"))NAMED(t.signal,P_SIGNAL);
 if(kw(&c,"thermal node"))NAMED(t.tnode,P_TNODE);
 if(kw(&c,"fluid"))NAMED(t.medium,P_MEDIUM);
 if(kw(&c,"flow study"))NAMED(t.fstudy,P_FSTUDY);
 if(one_of(&c,sensor_words,COUNT(sensor_words))>=0&&kw(&c,"sensor"))NAMED(t.sensor,P_SENSOR);
 c.i=i;if(one_of(&c,tstudy_words,COUNT(tstudy_words))>=0&&kw(&c,"thermal study"))NAMED(t.tstudy,P_TSTUDY);
 c.i=i;if(one_of(&c,fcomp_words,COUNT(fcomp_words))>=0){ws(&c);if(c.i<c.n&&c.s[c.i]=='"')NAMED(t.fcomp,P_FCOMP);}
 c.i=i;
 if(one_of(&c,device_words,COUNT(device_words))>=0){
  ws(&c);
  if(c.i<c.n&&c.s[c.i]=='"'){
   if(!quoted(&c,name,sizeof name))return -2;
   int b=make(x,t.device,P_DEVICE,-1,all,line,name);if(b<0)return b;
   /* `between "A" and "B"`, the last clause: a terminal block per net, made now so that the device and its terminals are in text order */
   if(sym(&c,":"))while(!done_(&c)){
    if(kw(&c,"between")){
     for(int ordinal=0;;ordinal++){
      ws(&c);size_t from=c.i;
      if(c.i<c.n&&c.s[c.i]=='"'){if(!quoted(&c,name,sizeof name))return -2;}
      else{while(c.i<c.n&&!isspace((unsigned char)c.s[c.i])&&c.s[c.i]!=','&&c.s[c.i]!='"')c.i++;if(c.i==from){rd_diagnose(x->report,line,col(&c),"expected a net: \"name\", net \"handle\" or none");return -2;}
       size_t word=c.i;ws(&c);if(!rd_same_word(c.s+from,word-from,"none",4)){if(!quoted(&c,name,sizeof name))return -2;}else c.i=word;}
      int q=make(x,t.terminal,P_TERMINAL,b,span_of(&c,from,c.i),line,"");if(q<0)return q;x->block[q].aux=ordinal;
      if(sym(&c,",")||kw(&c,"and"))continue;
      if(!done_(&c)){rd_diagnose(x->report,line,col(&c),"expected , or and between the nets, and nothing after them");return -2;}
      break;
     }
     break;
    }
    until(&c,",");if(!sym(&c,","))break;
   }
   return b;
  }
 }
 c.i=i;
 if(peek(&c,"symbol of")){kw(&c,"symbol");return make(x,t.symbol,P_SYMBOL,-1,all,line,"");}
 if(peek(&c,"wire"))return make(x,t.wire,P_WIRE,-1,all,line,"");
 {int s=one_of(&c,settings_words,COUNT(settings_words));if(s>=0)return make(x,s==0?t.settings:s==1?t.esettings:t.tsettings,P_SETTINGS,-1,all,line,"");}
 if(peek(&c,"body of")){
  int b=make(x,t.body,P_BODY,-1,all,line,"");if(b<0)return b;
  /* `, box collider`: the body's one collider, written on the same line */
  bool collider=false;Cur d=c;until(&d,":");
  if(sym(&d,":"))while(!done_(&d)){Span s=until(&d,",");if(s.length>=8&&rd_same_word(s.text+s.length-8,8,"collider",8))collider=true;if(!sym(&d,","))break;}
  if(collider){int s=make(x,t.collider,P_COLLIDER,-1,all,line,"");if(s<0)return s;x->block[b].partner=s;x->block[s].partner=b;}
  return b;
 }
 if(one_of(&c,joint_words,COUNT(joint_words))>=0&&kw(&c,"joint"))return make(x,t.joint,P_JOINT,-1,all,line,"");
 c.i=i;if(one_of(&c,actuator_words,COUNT(actuator_words))>=0&&kw(&c,"actuator"))return make(x,t.actuator,P_ACTUATOR,-1,all,line,"");
 c.i=i;if(one_of(&c,logic_words,COUNT(logic_words))>=0&&kw(&c,"gate"))return make(x,t.logic,P_LOGIC,-1,all,line,"");
 c.i=i;
 if(peek(&c,"friction"))return make(x,t.material_pair,P_FRICTION,-1,all,line,"");
 if(peek(&c,"link"))return make(x,t.material_link,P_LINK,-1,all,line,"");
 if(peek(&c,"thermal properties"))return make(x,t.tmaterial,P_TMATERIAL,-1,all,line,"");
 if(peek(&c,"phase change"))return make(x,t.phase,P_PHASE,-1,all,line,"");
 if(peek(&c,"coupling"))return make(x,t.coupling,P_COUPLING,-1,all,line,"");
 if(one_of(&c,boundary_words,COUNT(boundary_words))>=0&&kw(&c,"on"))return make(x,t.tbound,P_TBOUND,-1,all,line,"");
 c.i=i;if(one_of(&c,connection_words,COUNT(connection_words))>=0)return make(x,t.tconn,P_TCONN,-1,all,line,"");
#undef NAMED
 return -3;
}
int rd_phrase_line(Parse *x,int parent,const char *s,const char *p,size_t m,unsigned line){
 Ix t=index_of(x->c);int pk=child_kind(x,parent);
 Cur c={x,p,m,0,line,(unsigned)(p-s)+1,true};Span all=span_of(&c,0,m);char name[HANDLE]="";
 if(parent>=0&&!pk){rd_diagnose(x->report,line,c.column,"a phrase cannot be written inside a generic block");return -2;}
 if(parent<0){
  if(peek(&c,"part")||peek(&c,"assembly")){bool part=kw(&c,"part");if(!part)kw(&c,"assembly");if(!quoted(&c,name,sizeof name))return -2;return make(x,t.entity,part?P_PART:P_ASSEMBLY,-1,all,line,name);}
  if(kw(&c,"material")){
   if(!quoted(&c,name,sizeof name))return -2;
   int b=make(x,t.material,P_MATERIAL,-1,all,line,name);if(b<0)return b;
   /* E or ν: the material's structural constants, a structural.material written on the same line */
   bool structural=false;
   if(sym(&c,":"))while(!done_(&c)){if(kw(&c,"E")||sym(&c,"\xCE\xBD")||kw(&c,"nu")||kw(&c,"poisson"))structural=true;until(&c,",");if(!sym(&c,","))break;}
   if(structural){int s=make(x,t.smaterial,P_SMATERIAL,-1,all,line,"");if(s<0)return s;x->block[b].partner=s;x->block[s].partner=b;}
   return b;
  }
  {size_t i=c.i;if(one_of(&c,study_words,COUNT(study_words))>=0&&kw(&c,"study")){if(!quoted(&c,name,sizeof name))return -2;return make(x,t.study,P_STUDY,-1,all,line,name);}c.i=i;}
  if(kw(&c,"ask")){if(!quoted(&c,name,sizeof name))return -2;return make(x,t.requirement,P_ASK,-1,all,line,name);}
  int b=domain_line(x,&c,all,line);if(b!=-3)return b;
  size_t w=0;while(w<m&&!isspace((unsigned char)p[w]))w++;
  rd_diagnose(x->report,line,c.column,"unknown record type or phrase \"%.*s\" (a record: type \"handle\"; a phrase: part, material, static study, ask, net, resistor, ..., body of, revolute joint, thermal node, fluid, pipe, flow study, ...)",(int)w,p);
  return -2;
 }
 if(pk==P_PART){
  /* a parameter: [kind] name = expression */
  {Cur d=c;d.report=false;bool parameter=false;
   for(int round=0;round<2&&!parameter;round++){
    ws(&d);
    if(d.i<d.n&&d.s[d.i]=='"'){if(!quoted(&d,name,sizeof name))break;}
    else{size_t from=d.i;while(d.i<d.n&&(isalnum((unsigned char)d.s[d.i])||d.s[d.i]=='_'))d.i++;if(d.i==from||d.i-from>=sizeof name)break;snprintf(name,sizeof name,"%.*s",(int)(d.i-from),d.s+from);}
    parameter=sym(&d,"=");
   }
   if(parameter)return make(x,t.parameter,P_PARAMETER,parent,all,line,name);}
  int type=one_of(&c,feature_words,COUNT(feature_words));
  if(type<0){size_t w=0;while(w<m&&!isspace((unsigned char)p[w]))w++;rd_diagnose(x->report,line,c.column,"\"%.*s\" cannot be written in a part: expected name = expression, sketch, extrude, revolve, linear pattern, radial pattern, mirror, plane, union, cut or intersect",(int)w,p);return -2;}
  if(!quoted(&c,name,sizeof name))return -2;
  if(type!=LAB_FEATURE_SKETCH)return make(x,t.feature,P_FEATURE,parent,all,line,name);
  /* sketch "name" on XY: <one element or constraint> */
  Span head=until(&c,":");int b=make(x,t.feature,P_SKETCH,parent,(Span){p,(size_t)(head.text+head.length-p),line,all.column},line,name);
  if(b<0)return b;
  if(sym(&c,":")){ws(&c);if(done_(&c)){rd_diagnose(x->report,line,col(&c),"expected an element or a constraint after the colon");return -2;}if(rd_phrase_line(x,b,s,c.s+c.i,c.n-c.i,line)==-2)return -2;}
  return b;
 }
 if(pk==P_SKETCH){
  size_t i=c.i;kw(&c,"construction");int type=one_of(&c,element_words,COUNT(element_words));
  if(type>=0){
   if(type==LAB_SKETCH_POLYGON){ws(&c);if(c.i<c.n&&c.s[c.i]=='('){
    int first=-1;
    while(!done_(&c)){Span tp=tuple(&c);if(!tp.length){rd_diagnose(x->report,line,col(&c),"expected (x, y)");return -2;}int q=make(x,t.element,P_POINT,parent,tp,line,"");if(q<0)return q;if(first<0)first=q;}
    int b=make(x,t.element,P_ELEMENT,parent,all,line,"");if(b>=0)x->block[b].aux=first;return b;
   }}
   return make(x,t.element,P_ELEMENT,parent,all,line,"");
  }
  c.i=i;if(one_of(&c,constraint_words,COUNT(constraint_words))>=0)return make(x,t.constraint,P_CONSTRAINT,parent,all,line,"");
  size_t w=0;while(w<m&&!isspace((unsigned char)p[w]))w++;
  rd_diagnose(x->report,line,c.column,"\"%.*s\" cannot be written in a sketch: expected an element (point, line, rectangle, circle, arc, polygon) or a constraint",(int)w,p);return -2;
 }
 if(pk==P_STUDY){
  if(peek(&c,"region"))return make(x,t.region,P_REGION,parent,all,line,"");
  if(peek(&c,"fixed")||peek(&c,"clamped"))return make(x,t.bc,P_SUPPORT,parent,all,line,"");
  if(peek(&c,"convergence")){kw(&c,"convergence");if(!quoted(&c,name,sizeof name))return -2;return make(x,t.verification,P_CONVERGENCE,parent,all,line,name);}
  {size_t i=c.i;if(one_of(&c,load_words,COUNT(load_words))>=0){c.i=i;return make(x,t.load,P_LOAD,parent,all,line,"");}}
  size_t w=0;while(w<m&&!isspace((unsigned char)p[w]))w++;
  rd_diagnose(x->report,line,c.column,"\"%.*s\" cannot be written in a study: expected region, fixed, clamped, force, traction, pressure, gravity, moment, line load, resultant force or convergence",(int)w,p);return -2;
 }
 if(pk==P_CONTROLLER||pk==P_TSTUDY||pk==P_MEDIUM||pk==P_FSTUDY){
  const char *const *words=pk==P_CONTROLLER?pin_words:pk==P_TSTUDY?tbc_words:pk==P_MEDIUM?fnode_words:fbc_words;
  size_t count=pk==P_CONTROLLER?COUNT(pin_words):pk==P_TSTUDY?COUNT(tbc_words):pk==P_MEDIUM?COUNT(fnode_words):COUNT(fbc_words);
  size_t i=c.i;int word=one_of(&c,words,count);
  if(word>=0){
   if(pk==P_MEDIUM){if(!quoted(&c,name,sizeof name))return -2;return make(x,t.fnode,P_FNODE,parent,all,line,name);}
   c.i=i;return make(x,pk==P_CONTROLLER?t.pin:pk==P_TSTUDY?t.tbc:t.fbc,pk==P_CONTROLLER?P_PIN:pk==P_TSTUDY?P_TBC:P_FBC,parent,all,line,"");
  }
  size_t w=0;while(w<m&&!isspace((unsigned char)p[w]))w++;
  static const char *const expected[]={"a pin: gpio input, gpio output, adc, pwm or dac N","fixed temperature, heat flux or convection","junction, reservoir or vented tank","wall, velocity inlet, pressure outlet, slip or periodic"};
  rd_diagnose(x->report,line,c.column,"\"%.*s\" cannot be written in a %s: expected %s",(int)w,p,x->c->type[x->block[parent].type].short_name,expected[pk==P_CONTROLLER?0:pk==P_TSTUDY?1:pk==P_MEDIUM?2:3]);return -2;
 }
 size_t w=0;while(w<m&&!isspace((unsigned char)p[w]))w++;
 rd_diagnose(x->report,line,c.column,"\"%.*s\" is not a field of this %s and nothing can be written inside it",(int)w,p,x->c->type[x->block[parent].type].short_name);
 return -2;
}
int rd_phrase_detail(Parse *x,int b,const char *word,size_t n){
 const Block *B=x->block+b;
 if(B->phrase==P_PARAMETER||B->phrase==P_POINT||B->phrase==P_TERMINAL)return -1;
 if(rd_field_index(x->c->type+B->type,word,n)>=0)return b;
 if(!strcmp(x->c->type[B->type].r->name,"entity")){static const char *const c[]={"position","rotation","scale","size","color","visible"};for(size_t i=0;i<6;i++)if(strlen(c[i])==n&&!memcmp(c[i],word,n))return b;}
 if(B->partner>=0&&rd_field_index(x->c->type+x->block[B->partner].type,word,n)>=0)return B->partner;
 return -1;
}
void rd_phrase_handles(Parse *x){
 /* the handle of a phrase is derived from the names exactly as the formatter derives the handles of the records: per type, in text order */
 for(size_t t=0;t<x->c->count;t++){
  const Type *y=x->c->type+t;size_t n=0;for(size_t i=0;i<x->blocks;i++)if(x->block[i].type==t)n++;
  if(!n)continue;
  bool phrase=false;for(size_t i=0;i<x->blocks&&!phrase;i++)phrase=x->block[i].type==t&&x->block[i].kind==BLOCK_PHRASE;
  if(!phrase)continue;
  const char **name=calloc(n,sizeof *name);Handle *h=calloc(n,sizeof *h);char (*given)[HANDLE]=calloc(n,HANDLE);
  if(!name||!h||!given){free(name);free(h);free(given);rd_diagnose(x->report,0,0,"out of memory");return;}
  size_t j=0;
  for(size_t i=0;i<x->blocks;i++){
   Block *b=x->block+i;if(b->type!=t)continue;
   if(y->name_field<0)name[j]="";
   else if(b->kind==BLOCK_GENERIC&&b->given[y->name_field]){
    /* a generic block with a name line: the name it states */
    const char *p=b->value[y->name_field].text;size_t m=b->value[y->name_field].length,used;const char *error;rd_trim(&p,&m);
    name[j]=rd_unquote(p,m,given[j],HANDLE,&used,&error)?given[j]:b->handle;
   }else name[j]=b->name;
   j++;
  }
  rd_handles_of_names(y,name,n,h);
  j=0;for(size_t i=0;i<x->blocks;i++){Block *b=x->block+i;if(b->type!=t)continue;if(b->kind==BLOCK_PHRASE)strcpy(b->handle,h[j]);j++;}
  free(name);free(h);free(given);
 }
}

/* ---- face names by orientation, on the geometry of the draft ---- */
/* The key of a phrase of a record without a name that its owner gives it: a terminal of `between` (its device, its ordinal), the collider of a body (its body),
   a pin of a controller (its controller, its index). */
static bool owner_key(Parse *x,const Block *b,int *owner,const char **field,const char **second,unsigned *value){
 *second=NULL;*value=0;
 if(b->phrase==P_TERMINAL){*owner=b->parent;*field="device";*second="ordinal";*value=(unsigned)b->aux;return true;}
 if(b->phrase==P_COLLIDER){*owner=b->partner;*field="body";return true;}
 if(b->phrase==P_PIN){*owner=b->parent;*field="controller";*second="index";int k=field_of(x,(Block*)b,"index");if(k<0||!b->preset)return false;memcpy(value,b->preset+x->c->type[b->type].r->fields[k].offset,sizeof *value);return true;}
 return false;
}
void rd_phrase_match(Parse *x){
 /* such a phrase is the live record of its owner with its key, whatever handle its position gives it: a device, a body or a pin written before the others
    does not shift the terminals, colliders and pins of the others onto other records. A phrase whose key no live record has keeps the record of its
    position when that one is of the same owner and no other phrase took it (a pin whose index is edited stays the same pin). */
 long *was=malloc((x->blocks?x->blocks:1)*sizeof *was);if(!was)return;
 for(size_t i=0;i<x->blocks;i++){
  Block *b=x->block+i;int owner;const char *field,*second;unsigned value;was[i]=-1;if(b->kind!=BLOCK_PHRASE||b->live<0||!owner_key(x,b,&owner,&field,&second,&value))continue;
  was[i]=b->live;if(x->live_block[b->type][b->live]==(long)i)x->live_block[b->type][b->live]=-1;b->live=-1;b->id=0;
 }
 for(size_t i=0;i<x->blocks;i++){
  Block *b=x->block+i;int owner;const char *field,*second;unsigned value;if(b->kind!=BLOCK_PHRASE||!owner_key(x,b,&owner,&field,&second,&value)||owner<0||x->block[owner].live<0)continue;
  const Type *y=x->c->type+b->type;size_t n=y->r->count(x->live);LabId id=x->block[owner].id;
  for(size_t j=0;j<n;j++){const void *v=y->r->at(x->live,j);if(x->live_block[b->type][j]>=0||gi(y,v,field,0)!=id||(second&&gu(y,v,second)!=value))continue;
   x->live_block[b->type][j]=(long)i;b->live=(long)j;b->id=*(const LabId*)v;break;}
 }
 for(size_t i=0;i<x->blocks;i++){
  Block *b=x->block+i;int owner;const char *field,*second;unsigned value;if(was[i]<0||b->live>=0||x->live_block[b->type][was[i]]>=0||!owner_key(x,b,&owner,&field,&second,&value)||owner<0||x->block[owner].live<0)continue;
  const Type *y=x->c->type+b->type;const void *v=y->r->at(x->live,(size_t)was[i]);if(gi(y,v,field,0)!=x->block[owner].id)continue;
  x->live_block[b->type][was[i]]=(long)i;b->live=was[i];b->id=*(const LabId*)v;
 }
 free(was);
}
bool rd_phrase_keyword(const char *record){
 static const char *const words[]={"material","net","body","controller","signal","symbol","wire"};
 for(size_t i=0;i<COUNT(words);i++)if(!strcmp(record,words[i]))return true;
 return false;
}
bool rd_phrase_faces(Parse *x,LabEditor *draft){
 LabCadCache *cad=lab_cad_cache_create();if(!cad){rd_diagnose(x->report,0,0,"out of memory");return false;}
 (void)lab_cad_update(cad,lab_project(draft));bool ok=true;
 for(size_t i=0;i<x->blocks;i++){
  Block *b=x->block+i;if(!b->face||b->state!=PENDING_FACE)continue;
  int o=b->face-1;LabId part=b->face_part>=0?x->block[b->face_part].id:0;LabNamedFace *faces=NULL;size_t count=0;
  LabResult r=part?lab_part_faces(cad,lab_project(draft),part,&faces,&count):(LabResult){.code=LAB_NOT_FOUND};
  const char *who=b->face_part>=0?block_name(x,b->face_part):"?";
  if(r.code){rd_diagnose(x->report,b->line,b->face_span.column,"the faces of \"%s\" are not known: %s",who,r.message);ok=false;continue;}
  int at=lab_face_by_orientation(faces,count,o);
  if(at<0){
   char list[200]="";size_t n=0;
   if(at==-2)for(size_t f=0;f<count&&n+40<sizeof list;f++)if(faces[f].orientation==o){
    const char *g="?";int gb_=-1;for(size_t j=0;j<x->blocks;j++)if((int)x->block[j].type==T(x->c,"feature")&&x->block[j].id==faces[f].generator){g=block_name(x,(int)j);gb_=(int)j;}
    /* a wall a Boolean's tool made: `side N of "Tool" in "Body"` (the tool: the feature whose sketch owns the element) */
    char side[120];snprintf(side,sizeof side,"side %u",faces[f].side+1);bool tool=false;
    if(faces[f].role==LAB_SURFACE_SIDE&&gb_>=0)for(size_t j=0;j<x->blocks;j++)if(x->block[j].id==faces[f].element&&x->block[j].parent>=0&&x->block[j].parent!=ref_of(x,x->block+gb_,"input",0).block){
     int sketch=x->block[j].parent;for(size_t q=0;q<x->blocks;q++)if((int)x->block[q].type==T(x->c,"feature")&&ref_of(x,x->block+q,"input",0).block==sketch){snprintf(side,sizeof side,"side %u of \"%s\"",faces[f].side+1,block_name(x,(int)q));tool=true;break;}
     break;}
    n+=(size_t)snprintf(list+n,sizeof list-n,"%s%s %s \"%s\"",n?", ":"",faces[f].role==LAB_SURFACE_START?"start face":faces[f].role==LAB_SURFACE_END?"end face":side,tool?"in":"of",g);
   }
   if(at==-2)rd_diagnose(x->report,b->line,b->face_span.column,"%s face of \"%s\" is ambiguous: several faces point %s (%s); name one by its feature",lab_face_orientation_word(o),who,lab_face_orientation_axis(o),list);
   else rd_diagnose(x->report,b->line,b->face_span.column,"\"%s\" has no flat face pointing %s (%s face)",who,lab_face_orientation_axis(o),lab_face_orientation_word(o));
   ok=false;free(faces);continue;
  }
  const Type *y=x->c->type+b->type;const LabNamedFace *f=faces+at;
  int k=fk(y,"role");if(k>=0&&!b->given[k])memcpy(b->data+y->r->fields[k].offset,&f->role,sizeof f->role);
  k=fk(y,"side");if(k>=0&&!b->given[k])memcpy(b->data+y->r->fields[k].offset,&f->side,sizeof f->side);
  put_ref(x,b,"generator",0,(Ref){-2,f->generator});put_ref(x,b,"element",0,f->element?(Ref){-2,f->element}:(Ref){-1,0});
  free(faces);
 }
 lab_cad_cache_destroy(cad);return ok;
}
