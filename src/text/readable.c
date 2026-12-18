/* Phase UI-4 (docs/READABLE_MODEL.md): the generic layer of the readable model, and the driver of both layers.
   records -> text: one block per record of the AgentRecord catalog, `type "handle"` and an indented `field value` line per field that differs from the
   default record of its type; with phrasing on (phrase.c) the common records are written as phrases nested in their owners, and a record that does not fit
   a phrase exactly keeps its generic block. text -> records: the blocks (generic or phrased, at any nesting) are matched to the live records by handle, the
   difference (create, edit, delete) is applied to a fork of the live editor and returned for one publication. The catalog is the only description of the
   records; field_meta.inc adds units, enum labels, reference targets and depth.
   Default records are never written by hand: the create branch of the Engineering API (lab_agent_record_initial), overlaid where the API leaves a record
   that could not be created (version 0 or zero numerical controls) by the domain's own default constructor that the editors and labscript use
   (structural and CFD studies, nonlinear and dynamic settings), and a model version still 0 is the version the catalog description states ("model version
   1"). Entities also carry their components (transform, box, display), which the catalog does not list; their defaults are read from an entity created in a
   scratch editor. */
#include "readable_internal.h"
#include "lab/cad.h"
#include "lab/electrical.h"
#include "lab/fluid.h"
#include "lab/mechanics.h"
#include "lab/structural.h"
#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const LabFieldMeta meta_table[]={
#include "field_meta.inc"
};
size_t lab_field_meta_count(void){return sizeof meta_table/sizeof *meta_table;}
const LabFieldMeta *lab_field_meta_at(size_t i){return i<lab_field_meta_count()?meta_table+i:NULL;}
const LabFieldMeta *lab_field_meta(const char *record,const char *field){
 for(size_t i=0;i<lab_field_meta_count();i++)if(!strcmp(meta_table[i].record,record)&&!strcmp(meta_table[i].field,field))return meta_table+i;
 return NULL;
}

static const LabFieldMeta fallback_meta={"","",LAB_RU_SI,LAB_DEPTH_DETAIL,NULL,NULL};
static const char *const component_name[COMPONENTS]={"position","rotation","scale","size","color","visible"};

const char *rd_group_of(const char *record){
 if(!strncmp(record,"thermal_fem.",12))return "thermal FEM";
 if(!strncmp(record,"thermal.",8))return "thermal";
 if(!strncmp(record,"structural.",11))return "structural";
 if(!strncmp(record,"fluid.",6))return "fluid";
 if(!strncmp(record,"verification.",13))return "verification";
 if(!strcmp(record,"requirement")||!strcmp(record,"variant"))return "requirements";
 static const char *const cad[]={"entity","parameter","feature","element","constraint"},*const mechanics[]={"material","material_pair","material_link","body","collider","joint","actuator","settings"};
 for(size_t i=0;i<sizeof cad/sizeof *cad;i++)if(!strcmp(record,cad[i]))return "CAD";
 for(size_t i=0;i<sizeof mechanics/sizeof *mechanics;i++)if(!strcmp(record,mechanics[i]))return "mechanics";
 return "electrical";
}
unsigned rd_get_uint(const AgentRecord *r,const void *v,const char *name){
 for(size_t k=0;k<r->field_count;k++)if(r->fields[k].type==AF_UINT&&!strcmp(r->fields[k].name,name)){unsigned u;memcpy(&u,(const char*)v+r->fields[k].offset,sizeof u);return u;}
 return 0;
}
void rd_base_default(const Catalog *c,const AgentRecord *r,unsigned device_type,void *out){
 lab_agent_record_initial(r,device_type>LAB_E_DAC?0:device_type,out);
 if(!strcmp(r->name,"structural.study")){LabStructuralStudy v=lab_structural_defaults();memcpy(out,&v,sizeof v);}
 if(!strcmp(r->name,"fluid.study")){LabFluidStudy v=lab_fluid_defaults();memcpy(out,&v,sizeof v);}
 if(!strcmp(r->name,"structural.nonlinear")){LabStructuralNonlinear v=lab_structural_nonlinear_defaults(0);memcpy(out,&v,sizeof v);}
 if(!strcmp(r->name,"structural.dynamic"))memcpy(out,&c->dynamic,sizeof c->dynamic);
 for(size_t k=0;k<r->field_count;k++){
  const AgentField *f=r->fields+k;size_t n=strlen(f->name);
  if(f->type!=AF_UINT||!(!strcmp(f->name,"version")||(n>8&&!strcmp(f->name+n-8,"_version"))))continue;
  unsigned value;memcpy(&value,(char*)out+f->offset,sizeof value);const char *v=strstr(f->description,"version ");
  if(!value&&v&&isdigit((unsigned char)v[8])){value=(unsigned)atoi(v+8);memcpy((char*)out+f->offset,&value,sizeof value);}
 }
}
void rd_catalog_free(Catalog *c){for(size_t i=0;i<c->count;i++)free(c->type[i].defaults);c->count=0;}
bool rd_catalog_init(Catalog *c){
 memset(c,0,sizeof *c);
 LabEditor *scratch=lab_editor_create();if(!scratch)return false;
 LabCommand create={.kind=LAB_CREATE_PART};strcpy(create.name,"scratch");LabResult made=lab_apply(scratch,&create);
 const LabComponent *t=made.code?NULL:lab_component(lab_project(scratch),made.id,LAB_TRANSFORM),*d=made.code?NULL:lab_component(lab_project(scratch),made.id,LAB_DISPLAY);
 c->transform=t?t->value.transform:lab_transform_identity();if(d)c->display=d->value.display;
 c->dynamic=lab_structural_dynamic_for(lab_project(scratch),0);lab_editor_destroy(scratch);
 if(!t||!d)return false;
 size_t cursor=0;
 for(size_t i=0;i<lab_agent_record_count()&&i<TYPES;i++){
  Type *y=c->type+i;y->r=lab_agent_record_at(i);y->name_field=y->type_field=-1;y->group=rd_group_of(y->r->name);c->count=i+1;
  const char *dot=strrchr(y->r->name,'.');snprintf(y->short_name,sizeof y->short_name,"%s",dot?dot+1:y->r->name);
  for(char *s=y->short_name;*s;s++)if(*s=='_')*s=' ';
  for(size_t k=0;k<y->r->field_count&&k<FIELDS;k++){
   const AgentField *f=y->r->fields+k;const LabFieldMeta *m=NULL;
   if(cursor<lab_field_meta_count()&&!strcmp(meta_table[cursor].record,y->r->name)&&!strcmp(meta_table[cursor].field,f->name))m=meta_table+cursor++;
   else m=lab_field_meta(y->r->name,f->name);
   y->meta[k]=m?m:&fallback_meta;
   if(f->type==AF_STRING&&f->count==1&&!strcmp(f->name,"name"))y->name_field=(int)k;
   if(f->type==AF_UINT&&!strcmp(f->name,"type"))y->type_field=(int)k;
   y->ref_base[k]=y->ref_slots;if(f->type==AF_ID)y->ref_slots+=f->count;
  }
  y->defaults=malloc(y->r->size);if(!y->defaults){rd_catalog_free(c);return false;}
  rd_base_default(c,y->r,0,y->defaults);
 }
 return true;
}
void rd_default_of(const Catalog *c,const Type *y,const void *like,unsigned char *out){
 if(like&&!strcmp(y->r->name,"device"))rd_base_default(c,y->r,rd_get_uint(y->r,like,"type"),out);
 else memcpy(out,y->defaults,y->r->size);
}
int rd_type_index(const Catalog *c,const char *name,size_t n){for(size_t t=0;t<c->count;t++)if(strlen(c->type[t].r->name)==n&&!memcmp(c->type[t].r->name,name,n))return (int)t;return -1;}
int rd_field_index(const Type *y,const char *name,size_t n){for(size_t k=0;k<y->r->field_count;k++)if(strlen(y->r->fields[k].name)==n&&!memcmp(y->r->fields[k].name,name,n))return (int)k;return -1;}
bool lab_readable_default(const char *record,const void *like,void *out){
 Catalog c;if(!rd_catalog_init(&c))return false;bool found=false;
 for(size_t i=0;i<c.count;i++)if(!strcmp(c.type[i].r->name,record)){rd_default_of(&c,c.type+i,like,out);found=true;}
 rd_catalog_free(&c);return found;
}

/* ---- small containers: text, a string map, an ID map ---- */
void rd_put_n(Text *t,const char *s,size_t n){
 if(t->failed)return;
 if(t->size+n+1>t->capacity){size_t c=t->capacity?t->capacity:4096;while(c<t->size+n+1)c*=2;char *d=realloc(t->data,c);if(!d){t->failed=true;return;}t->data=d;t->capacity=c;}
 memcpy(t->data+t->size,s,n);t->size+=n;t->data[t->size]=0;
}
void rd_put(Text *t,const char *format,...){
 char buffer[512];va_list a;va_start(a,format);int n=vsnprintf(buffer,sizeof buffer,format,a);va_end(a);
 if(n<0){t->failed=true;return;}
 if((size_t)n<sizeof buffer){rd_put_n(t,buffer,(size_t)n);return;}
 char *big=malloc((size_t)n+1);if(!big){t->failed=true;return;}
 va_start(a,format);vsnprintf(big,(size_t)n+1,format,a);va_end(a);rd_put_n(t,big,(size_t)n);free(big);
}
void rd_indent(Text *t,unsigned spaces){static const char blank[]="                                                                ";while(spaces){unsigned n=spaces<64?spaces:64;rd_put_n(t,blank,n);spaces-=n;}}
static uint64_t hash_text(const char *s){uint64_t h=UINT64_C(1469598103934665603);for(;*s;s++){h^=(unsigned char)*s;h*=UINT64_C(1099511628211);}return h;}
bool rd_names_init(Names *m,size_t n){m->capacity=16;while(m->capacity<2*n+2)m->capacity*=2;m->key=calloc(m->capacity,sizeof *m->key);m->value=calloc(m->capacity,sizeof *m->value);return m->key&&m->value;}
void rd_names_free(Names *m){free(m->key);free(m->value);m->key=NULL;m->value=NULL;}
size_t *rd_names_find(Names *m,const char *key,bool insert){
 for(size_t i=(size_t)hash_text(key)&(m->capacity-1);;i=(i+1)&(m->capacity-1)){
  if(!m->key[i]){if(!insert)return NULL;m->key[i]=key;m->value[i]=0;return m->value+i;}
  if(!strcmp(m->key[i],key))return m->value+i;
 }
}
static size_t hash_id(LabId id){id^=id>>30;id*=UINT64_C(0xbf58476d1ce4e5b9);id^=id>>27;id*=UINT64_C(0x94d049bb133111eb);id^=id>>31;return (size_t)id;}
const IdSlot *rd_id_find(const IdMap *m,LabId id){
 if(!id||!m->capacity)return NULL;
 for(size_t i=hash_id(id)&(m->capacity-1);m->slot[i].id;i=(i+1)&(m->capacity-1))if(m->slot[i].id==id)return m->slot+i;
 return NULL;
}
bool rd_id_build(IdMap *m,const Catalog *c,const LabProject *p){
 size_t n=0;for(size_t t=0;t<c->count;t++)n+=c->type[t].r->count(p);
 m->capacity=16;while(m->capacity<2*n+2)m->capacity*=2;m->slot=calloc(m->capacity,sizeof *m->slot);if(!m->slot)return false;
 for(size_t t=0;t<c->count;t++)for(size_t i=0;i<c->type[t].r->count(p);i++){
  LabId id=*(const LabId*)c->type[t].r->at(p,i);if(!id||rd_id_find(m,id))continue;
  size_t s=hash_id(id)&(m->capacity-1);while(m->slot[s].id)s=(s+1)&(m->capacity-1);
  m->slot[s]=(IdSlot){id,(unsigned)t,i};
 }
 return true;
}

/* ---- handles: the record's name when it is unique within its type, else "<short type name> <position>" (a suffix .2, .3 ... avoids a name).
   The parser derives the handles of phrased records with the same function, from the names written in the text. ---- */
void rd_handles_of_names(const Type *y,const char *const *name,size_t n,Handle *h){
 Names count,used;memset(h,0,(n?n:1)*sizeof *h);
 if(!rd_names_init(&count,n)||!rd_names_init(&used,n)){rd_names_free(&count);for(size_t i=0;i<n;i++)snprintf(h[i],HANDLE,"%s %zu",y->short_name,i+1);return;}
 for(size_t i=0;i<n;i++)if(*name[i])(*rd_names_find(&count,name[i],true))++;
 for(size_t i=0;i<n;i++)if(*name[i]&&*rd_names_find(&count,name[i],false)==1&&strlen(name[i])<HANDLE){strcpy(h[i],name[i]);*rd_names_find(&used,h[i],true)=1;}
 for(size_t i=0;i<n;i++)if(!h[i][0]){
  snprintf(h[i],HANDLE,"%s %zu",y->short_name,i+1);
  for(unsigned j=2;rd_names_find(&used,h[i],false);j++)snprintf(h[i],HANDLE,"%s %zu.%u",y->short_name,i+1,j);
  *rd_names_find(&used,h[i],true)=1;
 }
 rd_names_free(&count);rd_names_free(&used);
}
Handle *rd_make_handles(const Type *y,const LabProject *p){
 size_t n=y->r->count(p);Handle *h=calloc(n?n:1,sizeof *h);const char **name=calloc(n?n:1,sizeof *name);
 if(!h||!name){free(h);free(name);return NULL;}
 const AgentField *f=y->name_field>=0?y->r->fields+y->name_field:NULL;
 for(size_t i=0;i<n;i++)name[i]=f?(const char*)y->r->at(p,i)+f->offset:"";
 rd_handles_of_names(y,name,n,h);free(name);return h;
}
bool lab_readable_handle(const LabProject *p,const char *record,size_t index,char *out,size_t capacity){
 Catalog c;if(!rd_catalog_init(&c))return false;bool ok=false;
 for(size_t t=0;t<c.count;t++)if(!strcmp(c.type[t].r->name,record)&&index<c.type[t].r->count(p)){Handle *h=rd_make_handles(c.type+t,p);if(h&&strlen(h[index])<capacity){strcpy(out,h[index]);ok=true;}free(h);}
 rd_catalog_free(&c);return ok;
}

/* ---- units that follow another field of the record ---- */
LabReadableUnit rd_unit_of(const Type *y,size_t k,const void *v,size_t element){
 const LabFieldMeta *m=y->meta[k];if(m->unit!=LAB_RU_VARIES)return (LabReadableUnit)m->unit;
 const char *r=y->r->name,*f=y->r->fields[k].name;
 if(!strcmp(r,"structural.load")){switch(rd_get_uint(y->r,v,"type")){case 0:case 6:return LAB_RU_FORCE;case 1:case 2:return LAB_RU_STRESS;case 3:return LAB_RU_ACCELERATION;case 4:return LAB_RU_MOMENT;case 5:return LAB_RU_LINE_LOAD;default:return LAB_RU_SI;}}
 if(!strcmp(r,"joint")){unsigned t=rd_get_uint(y->r,v,"type");return t==LAB_JOINT_REVOLUTE?LAB_RU_ANGLE:t==LAB_JOINT_PRISMATIC?LAB_RU_LENGTH:LAB_RU_SI;}
 if(!strcmp(r,"thermal.boundary"))return rd_get_uint(y->r,v,"type")==3?LAB_RU_NONE:LAB_RU_FILM;
 if(!strcmp(r,"structural.property")){switch(rd_get_uint(y->r,v,"property")){case 0:return LAB_RU_MODULUS;case 1:return LAB_RU_STRESS;case 2:return LAB_RU_PER_KELVIN;case 3:return LAB_RU_NONE;default:return LAB_RU_SI;}}
 if(!strcmp(r,"requirement")){static const LabReadableUnit q[]={LAB_RU_STRESS,LAB_RU_LENGTH,LAB_RU_NONE,LAB_RU_FREQUENCY,LAB_RU_TEMPERATURE,LAB_RU_MASS,LAB_RU_NONE};unsigned t=rd_get_uint(y->r,v,"quantity");return t<sizeof q/sizeof *q?q[t]:LAB_RU_SI;}
 if(!strcmp(r,"device")&&!strcmp(f,"parameter")){
  const LabDeviceParameterInfo *info=lab_device_parameter_info(rd_get_uint(y->r,v,"type"),(unsigned)element);if(!info)return LAB_RU_SI;
  static const struct {const char *symbol;LabReadableUnit unit;} map[]={{"",LAB_RU_NONE},{"Ω",LAB_RU_RESISTANCE},{"F",LAB_RU_CAPACITANCE},{"H",LAB_RU_INDUCTANCE},{"V",LAB_RU_VOLTAGE},{"A",LAB_RU_CURRENT},{"S",LAB_RU_CONDUCTANCE},{"C",LAB_RU_CHARGE},{"Nm/A",LAB_RU_TORQUE_CONSTANT},{"V s/rad",LAB_RU_BACK_EMF}};
  for(size_t i=0;i<sizeof map/sizeof *map;i++)if(!strcmp(info->unit,map[i].symbol))return map[i].unit;
  return LAB_RU_SI;
 }
 return LAB_RU_SI;
}
bool rd_per_element_unit(const Type *y,size_t k){return y->meta[k]->unit==LAB_RU_VARIES&&!strcmp(y->r->name,"device");}
const char *rd_preferred_unit(const Type *y,size_t k,const void *v){
 if(strcmp(y->r->name,"requirement")||strcmp(y->r->fields[k].name,"limit"))return NULL;
 for(size_t j=0;j<y->r->field_count;j++)if(!strcmp(y->r->fields[j].name,"unit"))return (const char*)v+y->r->fields[j].offset;
 return NULL;
}

/* ---- labels: "0 static|1 dynamic"; "flags x|y|z" ---- */
bool rd_label_of(const char *labels,unsigned value,char *out,size_t capacity){
 if(!labels||!strncmp(labels,"flags ",6))return false;
 for(const char *s=labels;*s;){
  char *end;unsigned long v=strtoul(s,&end,10);const char *bar=strchr(end,'|');size_t n=bar?(size_t)(bar-end-1):strlen(end+1);
  if(v==value&&n<capacity){memcpy(out,end+1,n);out[n]=0;return true;}
  if(!bar)break;s=bar+1;
 }
 return false;
}
bool rd_same_word(const char *a,size_t n,const char *b,size_t m){if(n!=m)return false;for(size_t i=0;i<n;i++)if(tolower((unsigned char)a[i])!=tolower((unsigned char)b[i]))return false;return true;}
bool rd_value_of_label(const char *labels,const char *s,size_t n,unsigned *out){
 if(!labels||!strncmp(labels,"flags ",6))return false;
 for(const char *p=labels;*p;){
  char *end;unsigned long v=strtoul(p,&end,10);const char *bar=strchr(end,'|');size_t m=bar?(size_t)(bar-end-1):strlen(end+1);
  if(rd_same_word(s,n,end+1,m)){*out=(unsigned)v;return true;}
  if(!bar)break;p=bar+1;
 }
 return false;
}
static unsigned flag_count(const char *labels){unsigned n=1;for(const char *s=labels+6;*s;s++)n+=*s=='|';return n;}
static bool flag_name(const char *labels,unsigned bit,const char **name,size_t *length){
 const char *s=labels+6;for(unsigned i=0;i<bit;i++){s=strchr(s,'|');if(!s)return false;s++;}
 const char *bar=strchr(s,'|');*name=s;*length=bar?(size_t)(bar-s):strlen(s);return true;
}

/* ---- formatting ---- */
void rd_put_string(Text *t,const char *s,size_t width){
 rd_put_n(t,"\"",1);
 for(size_t i=0;i<width&&s[i];i++){
  unsigned char c=(unsigned char)s[i];
  if(c=='"'||c=='\\'){char e[2]={'\\',(char)c};rd_put_n(t,e,2);}
  else if(c=='\n')rd_put_n(t,"\\n",2);else if(c=='\t')rd_put_n(t,"\\t",2);else if(c=='\r')rd_put_n(t,"\\r",2);
  else if(c<0x20||c==0x7f)rd_put(t,"\\x%02x",c);
  else rd_put_n(t,s+i,1);
 }
 rd_put_n(t,"\"",1);
}
/* targets "a+b": a reference to `a` is written bare, to `b` with its type (the element of a face: a sketch element, or the fillet or chamfer
   constraint whose corner made the face); "a|b": every one with its type; "*": any record, with its type */
static size_t default_target(const char *targets){const char *plus=strchr(targets,'+');return plus?(size_t)(plus-targets):strlen(targets);}
static bool bare_target(const char *targets,const char *type){return targets&&!strchr(targets,'|')&&strcmp(targets,"*")&&default_target(targets)==strlen(type)&&!strncmp(targets,type,strlen(type));}
void rd_put_reference(Format *f,const LabFieldMeta *m,LabId id){
 if(!id){rd_put(&f->out,"none");return;}
 const IdSlot *s=rd_id_find(&f->ids,id);
 if(!s){rd_put(&f->out,"deleted");return;}
 const char *type=f->c->type[s->type].r->name;
 if(!bare_target(m->targets,type))rd_put(&f->out,"%s ",type);
 rd_put_string(&f->out,f->h[s->type][s->index],HANDLE);
}
void rd_put_uint(Text *t,const LabFieldMeta *m,unsigned v){
 char label[96];
 if(rd_label_of(m->labels,v,label,sizeof label)){rd_put(t,"%s",label);return;}
 if(m->labels&&!strncmp(m->labels,"flags ",6)&&v>>flag_count(m->labels)==0){
  if(!v){rd_put(t,"none");return;}
  bool first=true;
  for(unsigned b=0;b<flag_count(m->labels);b++)if(v>>b&1){const char *name;size_t n;flag_name(m->labels,b,&name,&n);if(!first)rd_put_n(t," ",1);rd_put_n(t,name,n);first=false;}
  return;
 }
 rd_put(t,"%u",v);
}
void rd_put_double(Text *t,LabReadableUnit kind,const double *values,size_t count,const char *preferred,bool tuple){
 int unit=lab_q_display_unit(kind,values,count,preferred);char number[64];
 if(tuple)rd_put_n(t,"(",1);
 for(size_t i=0;i<count;i++){if(i)rd_put_n(t,", ",2);if(!lab_q_number(values[i],kind,unit,number,sizeof number))snprintf(number,sizeof number,"%.17g",values[i]);rd_put(t,"%s",number);}
 if(tuple)rd_put_n(t,")",1);
 const char *symbol=lab_q_symbol(kind,unit);if(*symbol)rd_put(t," %s",symbol);
}
static void put_atom(Format *f,const Type *y,size_t k,const void *rec,size_t element){
 const AgentField *a=y->r->fields+k;const char *p=(const char*)rec+a->offset+element*a->width;
 switch(a->type){
 case AF_STRING:rd_put_string(&f->out,p,a->width);break;
 case AF_BOOL:rd_put(&f->out,*(const bool*)p?"yes":"no");break;
 case AF_UINT:{unsigned v;memcpy(&v,p,sizeof v);rd_put_uint(&f->out,y->meta[k],v);break;}
 case AF_ID:{LabId v;memcpy(&v,p,sizeof v);rd_put_reference(f,y->meta[k],v);break;}
 case AF_DOUBLE:{double v;memcpy(&v,p,sizeof v);rd_put_double(&f->out,rd_unit_of(y,k,rec,element),&v,1,rd_preferred_unit(y,k,rec),false);break;}
 }
}
bool rd_element_equal(const AgentField *a,const void *x,const void *y){return a->type==AF_STRING?!strncmp(x,y,a->width):!memcmp(x,y,a->width);}
bool rd_field_equal(const AgentField *a,const void *x,const void *y){
 for(size_t e=0;e<a->count;e++)if(!rd_element_equal(a,(const char*)x+a->offset+e*a->width,(const char*)y+a->offset+e*a->width))return false;
 return true;
}
void rd_put_field(Format *f,const Type *y,size_t k,const void *rec,const void *def,unsigned indent){
 const AgentField *a=y->r->fields+k;
 rd_indent(&f->out,indent);rd_put(&f->out,"%s ",a->name);
 if(a->count==1){put_atom(f,y,k,rec,0);rd_put_n(&f->out,"\n",1);return;}
 size_t last=a->count-1;
 if(!(a->type==AF_DOUBLE&&a->count<=6))while(last>0&&rd_element_equal(a,(const char*)rec+a->offset+last*a->width,(const char*)def+a->offset+last*a->width))last--;
 if(a->type==AF_DOUBLE&&!rd_per_element_unit(y,k)){
  double v[64];memcpy(v,(const char*)rec+a->offset,(last+1)*sizeof *v);
  rd_put_double(&f->out,rd_unit_of(y,k,rec,0),v,last+1,rd_preferred_unit(y,k,rec),true);
 }else{
  rd_put_n(&f->out,"(",1);
  for(size_t e=0;e<=last;e++){if(e)rd_put_n(&f->out,", ",2);put_atom(f,y,k,rec,e);}
  rd_put_n(&f->out,")",1);
 }
 rd_put_n(&f->out,"\n",1);
}
static bool vector_equal(const double *a,const double *b,size_t n){return !memcmp(a,b,n*sizeof *a);}
void rd_put_components(Format *f,LabId id,LabReadableDepth shown,unsigned indent){
 if(shown<LAB_DEPTH_DETAIL)return;
 const LabComponent *t=lab_component(f->p,id,LAB_TRANSFORM),*g=lab_component(f->p,id,LAB_GEOMETRY),*d=lab_component(f->p,id,LAB_DISPLAY);
 const LabTransform *dt=&f->c->transform;const LabDisplay *dd=&f->c->display;Text *o=&f->out;
 if(t&&!vector_equal(t->value.transform.position,dt->position,3)){rd_indent(o,indent);rd_put(o,"position ");rd_put_double(o,LAB_RU_LENGTH,t->value.transform.position,3,NULL,true);rd_put_n(o,"\n",1);}
 if(t&&!vector_equal(t->value.transform.rotation,dt->rotation,3)){rd_indent(o,indent);rd_put(o,"rotation ");rd_put_double(o,LAB_RU_ANGLE,t->value.transform.rotation,3,NULL,true);rd_put_n(o,"\n",1);}
 if(t&&!vector_equal(t->value.transform.scale,dt->scale,3)){rd_indent(o,indent);rd_put(o,"scale ");rd_put_double(o,LAB_RU_NONE,t->value.transform.scale,3,NULL,true);rd_put_n(o,"\n",1);}
 if(g){rd_indent(o,indent);rd_put(o,"size ");rd_put_double(o,LAB_RU_LENGTH,g->value.box.size,3,NULL,true);rd_put_n(o,"\n",1);}
 if(d&&!vector_equal(d->value.display.color,dd->color,3)){rd_indent(o,indent);rd_put(o,"color ");rd_put_double(o,LAB_RU_NONE,d->value.display.color,3,NULL,true);rd_put_n(o,"\n",1);}
 if(d&&d->value.display.visible!=dd->visible){rd_indent(o,indent);rd_put(o,"visible %s\n",d->value.display.visible?"yes":"no");}
}
/* v0.1: a literal a parameter drives. A section whose width_parameter (height, web, flange) or an idealization whose length_parameter names a parameter takes that
   dimension from the parameter (structural/section.c, idealization.c): the literal stored beside it is not read, and it goes stale as soon as the parameter changes
   (the strut of the demo said `width 20 mm` / `height 3.5 mm` while b and t were 4.23 mm). The text people read (LINE and DETAIL) does not write a driven literal:
   the line of its parameter says what the dimension is. The parser keeps the live literal when it is not written and its parameter still drives it, so the round
   trip stays exact; a person who deletes the parameter line gets the literal the parameter gave (the dimension the solver used), not a stale or default number.
   Every field (LAB_DEPTH_ALL) still writes the literal: it is the record as stored, and an empty project rebuilt from that text has the same records. */
static const struct {const char *record,*field,*driver;} driven_table[]={
 {"structural.section","width","width_parameter"},{"structural.section","height","height_parameter"},{"structural.section","web","web_parameter"},
 {"structural.section","flange","flange_parameter"},{"structural.idealization","length","length_parameter"}};
static int driver_of(const Type *y,size_t k){
 for(size_t i=0;i<sizeof driven_table/sizeof *driven_table;i++)if(!strcmp(y->r->name,driven_table[i].record)&&!strcmp(y->r->fields[k].name,driven_table[i].field))
  return rd_field_index(y,driven_table[i].driver,strlen(driven_table[i].driver));
 return -1;
}
static bool driven_hidden(const Type *y,size_t k,const void *rec,LabReadableDepth shown){
 if(shown>=LAB_DEPTH_ALL)return false;int d=driver_of(y,k);if(d<0||y->r->fields[d].type!=AF_ID)return false;
 LabId id;memcpy(&id,(const unsigned char*)rec+y->r->fields[d].offset,sizeof id);return id!=0;
}
void rd_put_details(Format *f,size_t t,const void *rec,const void *implied,const bool *covered,LabReadableDepth shown,unsigned indent){
 const Type *y=f->c->type+t;
 for(size_t k=0;k<y->r->field_count;k++){
  const AgentField *a=y->r->fields+k;
  if(!strcmp(a->name,"id")||(covered&&covered[k])||y->meta[k]->depth>shown||rd_field_equal(a,rec,implied)||driven_hidden(y,k,rec,shown))continue;
  rd_put_field(f,y,k,rec,implied,indent);
 }
}
void rd_put_block(Format *f,size_t t,size_t i,LabReadableDepth shown,unsigned indent){
 const Type *y=f->c->type+t;const void *rec=y->r->at(f->p,i);
 unsigned char def[sizeof(LabCommand)];
 rd_indent(&f->out,indent);rd_put(&f->out,"%s ",y->r->name);rd_put_string(&f->out,f->h[t][i],HANDLE);rd_put_n(&f->out,"\n",1);
 rd_default_of(f->c,y,rec,def);
 /* a device is compared with the default of its own type, except the type itself (written whenever it is not the default type) */
 if(y->type_field>=0&&!strcmp(y->r->name,"device")){const AgentField *a=y->r->fields+y->type_field;memcpy(def+a->offset,y->defaults+a->offset,a->width);}
 for(size_t k=0;k<y->r->field_count;k++){
  const AgentField *a=y->r->fields+k;
  if(!strcmp(a->name,"id")||y->meta[k]->depth>shown||rd_field_equal(a,rec,def)||driven_hidden(y,k,rec,shown))continue;
  if((int)k==y->name_field&&!strncmp((const char*)rec+a->offset,f->h[t][i],a->width))continue;
  rd_put_field(f,y,k,rec,def,indent+INDENT);
 }
 if(!strcmp(y->r->name,"entity"))rd_put_components(f,*(const LabId*)rec,shown,indent+INDENT);
}
typedef struct {locale_t c,old;} Locale;
static Locale c_numeric(void){Locale l={0};l.c=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);if(l.c)l.old=uselocale(l.c);return l;}
static void restore_locale(Locale l){if(l.c){uselocale(l.old);freelocale(l.c);}}
char *lab_readable_format_style(const LabProject *p,LabReadableDepth shown,LabReadableStyle style){
 Catalog c;if(!p||!rd_catalog_init(&c))return NULL;
 Locale l=c_numeric();Format f={.c=&c,.p=p};bool ok=rd_id_build(&f.ids,&c,p);
 for(size_t t=0;t<c.count&&ok;t++)ok=(f.h[t]=rd_make_handles(c.type+t,p))!=NULL;
 if(ok&&style==LAB_READABLE_PHRASED)ok=rd_phrase_format(&f,shown);
 else if(ok){
  const char *group=NULL;
  for(size_t t=0;t<c.count;t++){
   const Type *y=c.type+t;
   for(size_t i=0;i<y->r->count(p);i++){
    if(!group||strcmp(group,y->group)){if(group)rd_put_n(&f.out,"\n",1);rd_put(&f.out,"# %s\n",y->group);group=y->group;}
    rd_put_block(&f,t,i,shown,0);
   }
  }
 }
 if(!f.out.data&&!f.out.failed)rd_put_n(&f.out,"",0);
 free(f.ids.slot);for(size_t t=0;t<c.count;t++)free(f.h[t]);
 rd_catalog_free(&c);restore_locale(l);
 if(!ok||f.out.failed){free(f.out.data);return NULL;}
 return f.out.data;
}
char *lab_readable_format(const LabProject *p,LabReadableDepth shown){return lab_readable_format_style(p,shown,LAB_READABLE_PHRASED);}

/* ---- parsing ---- */
void rd_diagnose(LabReadableReport *r,unsigned line,unsigned column,const char *format,...){
 if(r->diagnostic_count<LAB_READABLE_DIAGNOSTICS){LabReadableDiagnostic *d=r->diagnostic+r->diagnostic_count;d->line=line;d->column=column;va_list a;va_start(a,format);vsnprintf(d->message,sizeof d->message,format,a);va_end(a);}
 r->diagnostic_count++;
}
void rd_trim(const char **s,size_t *n){while(*n&&isspace((unsigned char)**s)){(*s)++;(*n)--;}while(*n&&isspace((unsigned char)(*s)[*n-1]))(*n)--;}
/* a quoted string at s; *used = bytes consumed including the quotes; false with a message when malformed */
bool rd_unquote(const char *s,size_t n,char *out,size_t capacity,size_t *used,const char **error){
 if(!n||*s!='"'){*error="expected a quoted \"text\"";return false;}
 size_t k=0;
 for(size_t i=1;i<n;i++){
  char c=s[i];
  if(c=='"'){out[k]=0;*used=i+1;return true;}
  if(c=='\\'){
   if(++i>=n)break;c=s[i];
   if(c=='n')c='\n';else if(c=='t')c='\t';else if(c=='r')c='\r';
   else if(c=='x'&&i+2<n&&isxdigit((unsigned char)s[i+1])&&isxdigit((unsigned char)s[i+2])){char hex[3]={s[i+1],s[i+2],0};c=(char)strtol(hex,NULL,16);i+=2;}
   else if(c!='"'&&c!='\\'){*error="unknown escape in quoted text (use \\\" \\\\ \\n \\t \\r \\xHH)";return false;}
  }
  if(k+1>=capacity){*error="text too long for this field";return false;}
  out[k++]=c;
 }
 *error="missing closing quote";return false;
}
int rd_find_block(Parse *x,unsigned type,const char *handle){if(!x->handle_block[type].key)return -1;size_t *v=rd_names_find(&x->handle_block[type],handle,false);return v?(int)*v-1:-1;}
static bool parse_reference(Parse *x,Block *b,const Type *y,size_t k,size_t element,Span s,const unsigned char *base){
 const char *p=s.text;size_t n=s.length;rd_trim(&p,&n);
 Ref *ref=b->ref+y->ref_base[k]+element;const LabFieldMeta *m=y->meta[k];
 if(rd_same_word(p,n,"none",4)){*ref=(Ref){-1,0};return true;}
 if(rd_same_word(p,n,"deleted",7)){
  LabId old;memcpy(&old,base+y->r->fields[k].offset+element*sizeof old,sizeof old);
  if(b->live>=0&&old&&!rd_id_find(&x->live_ids,old)){*ref=(Ref){-2,old};return true;}
  rd_diagnose(x->report,s.line,s.column,"\"deleted\" keeps a reference to a record that no longer exists, and this one has none");return false;
 }
 int target;if(!rd_typed_reference(x,(Span){p,n,s.line,s.column+(unsigned)(p-s.text)},m->targets,&target))return false;
 *ref=(Ref){target,0};return true;
}
bool rd_typed_reference(Parse *x,Span s,const char *targets,int *block){
 const char *p=s.text;size_t n=s.length;rd_trim(&p,&n);
 if(rd_same_word(p,n,"none",4)){*block=-1;return true;}
 int type=-1;
 if(n&&*p!='"'){
  size_t t=0;while(t<n&&!isspace((unsigned char)p[t])&&p[t]!='"')t++;
  type=rd_type_index(x->c,p,t);
  if(type<0){rd_diagnose(x->report,s.line,s.column,"expected none, \"handle\" or type \"handle\", not %.*s",(int)t,p);return false;}
  p+=t;n-=t;rd_trim(&p,&n);
 }else if(targets&&!strchr(targets,'|')&&strcmp(targets,"*"))type=rd_type_index(x->c,targets,default_target(targets));
 if(type<0){rd_diagnose(x->report,s.line,s.column,"this reference can name %s: write the type before the handle",targets?targets:"several types");return false;}
 char handle[HANDLE];size_t used;const char *error;
 if(!rd_unquote(p,n,handle,sizeof handle,&used,&error)){rd_diagnose(x->report,s.line,s.column,"%s",error);return false;}
 if(used!=n){rd_diagnose(x->report,s.line,s.column,"unexpected text after the handle");return false;}
 if(targets&&strcmp(targets,"*")){
  const char *name=x->c->type[type].r->name;bool allowed=false;size_t l=strlen(name);
  for(const char *t=targets;*t;){const char *bar=strpbrk(t,"|+");size_t tl=bar?(size_t)(bar-t):strlen(t);if(tl==l&&!memcmp(t,name,l))allowed=true;if(!bar)break;t=bar+1;}
  if(!allowed){rd_diagnose(x->report,s.line,s.column,"this reference names %s, not %s",targets,name);return false;}
 }
 int target=rd_find_block(x,(unsigned)type,handle);
 if(target<0){rd_diagnose(x->report,s.line,s.column,"there is no %s \"%s\" in the text",x->c->type[type].r->name,handle);return false;}
 *block=target;return true;
}
bool rd_parse_unsigned(const char *p,size_t n,unsigned *out){
 if(!n||n>10)return false;unsigned long long v=0;
 for(size_t i=0;i<n;i++){if(!isdigit((unsigned char)p[i]))return false;v=v*10+(unsigned)(p[i]-'0');}
 if(v>UINT_MAX)return false;*out=(unsigned)v;return true;
}
static bool parse_atom(Parse *x,Block *b,const Type *y,size_t k,size_t element,Span s,int unit,const unsigned char *base){
 const AgentField *a=y->r->fields+k;char *dst=(char*)b->data+a->offset+element*a->width;
 const char *p=s.text;size_t n=s.length;rd_trim(&p,&n);
 switch(a->type){
 case AF_STRING:{
  size_t used;const char *error;char buffer[1024];
  if(!rd_unquote(p,n,buffer,a->width<sizeof buffer?a->width:sizeof buffer,&used,&error)){rd_diagnose(x->report,s.line,s.column,"%s",error);return false;}
  if(used!=n){rd_diagnose(x->report,s.line,s.column,"unexpected text after the closing quote");return false;}
  memset(dst,0,a->width);strcpy(dst,buffer);return true;
 }
 case AF_BOOL:{
  bool v;if(rd_same_word(p,n,"yes",3)||rd_same_word(p,n,"true",4)||rd_same_word(p,n,"1",1))v=true;else if(rd_same_word(p,n,"no",2)||rd_same_word(p,n,"false",5)||rd_same_word(p,n,"0",1))v=false;
  else{rd_diagnose(x->report,s.line,s.column,"expected yes or no");return false;}
  memcpy(dst,&v,sizeof v);return true;
 }
 case AF_UINT:{
  const LabFieldMeta *m=y->meta[k];unsigned v=0;
  if(rd_value_of_label(m->labels,p,n,&v)||rd_parse_unsigned(p,n,&v)){memcpy(dst,&v,sizeof v);return true;}
  if(m->labels&&!strncmp(m->labels,"flags ",6)){
   bool ok=n>0;v=0;
   if(rd_same_word(p,n,"none",4))ok=true;
   else for(size_t i=0;i<n&&ok;){
    while(i<n&&(isspace((unsigned char)p[i])||p[i]=='+'||p[i]==','))i++;
    size_t j=i;while(j<n&&!isspace((unsigned char)p[j])&&p[j]!='+'&&p[j]!=',')j++;
    if(j==i)break;bool found=false;
    for(unsigned bit=0;bit<flag_count(m->labels);bit++){const char *name;size_t l;flag_name(m->labels,bit,&name,&l);if(rd_same_word(p+i,j-i,name,l)){v|=1u<<bit;found=true;}}
    ok=found;i=j;
   }
   if(ok){memcpy(dst,&v,sizeof v);return true;}
   rd_diagnose(x->report,s.line,s.column,"expected none, a whole number or flags among %s",m->labels+6);return false;
  }
  if(m->labels)rd_diagnose(x->report,s.line,s.column,"expected one of %s, or a whole number",m->labels);
  else rd_diagnose(x->report,s.line,s.column,"expected a whole number from 0 to %u",UINT_MAX);
  return false;
 }
 case AF_DOUBLE:{
  double v;char message[192];
  if(!lab_q_parse(p,n,rd_unit_of(y,k,b->data,element),unit,x->live,&v,message,sizeof message)){rd_diagnose(x->report,s.line,s.column,"%s",message);return false;}
  memcpy(dst,&v,sizeof v);return true;
 }
 case AF_ID:return parse_reference(x,b,y,k,element,s,base);
 }
 return false;
}
/* "(a, b, c) unit": the parts and the text after the closing parenthesis */
bool rd_split_tuple(Parse *x,Span s,Span *part,size_t capacity,size_t *count,Span *after){
 const char *p=s.text;size_t n=s.length;rd_trim(&p,&n);unsigned column=s.column+(unsigned)(p-s.text);
 if(!n||*p!='('){rd_diagnose(x->report,s.line,column,"expected a list in parentheses: (a, b, c)");return false;}
 size_t start=1,depth=0;bool quote=false;*count=0;
 for(size_t i=1;i<n;i++){
  char c=p[i];
  if(quote){if(c=='\\')i++;else if(c=='"')quote=false;continue;}
  if(c=='"'){quote=true;continue;}
  if(c=='('){depth++;continue;}
  if((c==','&&!depth)||(c==')'&&!depth)){
   if(*count>=capacity){rd_diagnose(x->report,s.line,column,"too many values: at most %zu",capacity);return false;}
   part[(*count)++]=(Span){p+start,i-start,s.line,column+(unsigned)start};start=i+1;
   if(c==')'){*after=(Span){p+i+1,n-i-1,s.line,column+(unsigned)i+1};return true;}
   continue;
  }
  if(c==')')depth--;
 }
 rd_diagnose(x->report,s.line,column,"missing closing parenthesis");return false;
}
static bool parse_field(Parse *x,Block *b,const Type *y,size_t k,const unsigned char *def,const unsigned char *base){
 const AgentField *a=y->r->fields+k;Span s=b->value[k];
 if(a->count==1)return parse_atom(x,b,y,k,0,s,-1,base);
 Span part[64],after;size_t count;
 if(!rd_split_tuple(x,s,part,a->count,&count,&after))return false;
 int unit=-1;const char *u=after.text;size_t un=after.length;rd_trim(&u,&un);
 if(un){
  if(a->type!=AF_DOUBLE||rd_per_element_unit(y,k)){rd_diagnose(x->report,after.line,after.column,"unexpected text after the list");return false;}
  unit=lab_q_find_unit(rd_unit_of(y,k,b->data,0),u,un);
  if(unit<0){rd_diagnose(x->report,after.line,after.column,"\"%.*s\" is not a unit of %s",(int)un,u,lab_unit_kind_name(rd_unit_of(y,k,b->data,0)));return false;}
 }
 bool ok=true;
 for(size_t e=0;e<a->count;e++){
  if(e<count)ok=parse_atom(x,b,y,k,e,part[e],unit,base)&&ok;
  else{memcpy(b->data+a->offset+e*a->width,def+a->offset+e*a->width,a->width);if(a->type==AF_ID)b->ref[y->ref_base[k]+e]=(Ref){-1,0};}
 }
 return ok;
}
/* the reference slots of a record taken from the live project: each ID to the block of its target, or kept when the target has no block */
static void refs_from(Parse *x,Block *b,const Type *y,const unsigned char *rec,size_t k){
 const AgentField *a=y->r->fields+k;
 for(size_t e=0;e<a->count;e++){
  LabId id;memcpy(&id,rec+a->offset+e*sizeof id,sizeof id);Ref *ref=b->ref+y->ref_base[k]+e;
  if(!id){*ref=(Ref){-1,0};continue;}
  const IdSlot *s=rd_id_find(&x->live_ids,id);long target=s?x->live_block[s->type][s->index]:-1;
  *ref=target>=0?(Ref){(int)target,0}:(Ref){-2,id};
 }
}
static bool parse_components(Parse *x,Block *b){
 bool ok=true;double v[3];LabReadableUnit unit[3]={LAB_RU_LENGTH,LAB_RU_ANGLE,LAB_RU_NONE};
 for(unsigned c=0;c<COMPONENTS;c++){
  if(!b->component_given[c]){
   if(x->shown<LAB_DEPTH_DETAIL)continue;   /* hidden at this depth: keep */
   if(c<3){double *d=c==0?b->transform.position:c==1?b->transform.rotation:b->transform.scale;const double *src=c==0?x->c->transform.position:c==1?x->c->transform.rotation:x->c->transform.scale;memcpy(d,src,3*sizeof *d);}
   else if(c==3)b->has_box=false;else if(c==4)memcpy(b->display.color,x->c->display.color,sizeof b->display.color);else b->display.visible=x->c->display.visible;
   continue;
  }
  Span s=b->component[c];
  if(c==5){const char *p=s.text;size_t n=s.length;rd_trim(&p,&n);
   if(rd_same_word(p,n,"yes",3)||rd_same_word(p,n,"true",4))b->display.visible=true;else if(rd_same_word(p,n,"no",2)||rd_same_word(p,n,"false",5))b->display.visible=false;
   else{rd_diagnose(x->report,s.line,s.column,"expected yes or no");ok=false;}continue;}
  LabReadableUnit kind=c==3?LAB_RU_LENGTH:c==4?LAB_RU_NONE:unit[c];
  Span part[3],after;size_t count;if(!rd_split_tuple(x,s,part,3,&count,&after)){ok=false;continue;}
  if(count!=3){rd_diagnose(x->report,s.line,s.column,"%s needs three values",component_name[c]);ok=false;continue;}
  int fallback=-1;const char *u=after.text;size_t un=after.length;rd_trim(&u,&un);
  if(un&&(fallback=lab_q_find_unit(kind,u,un))<0){rd_diagnose(x->report,after.line,after.column,"\"%.*s\" is not a unit of %s",(int)un,u,lab_unit_kind_name(kind));ok=false;continue;}
  bool good=true;
  for(int e=0;e<3;e++){char message[192];if(!lab_q_parse(part[e].text,part[e].length,kind,fallback,x->live,v+e,message,sizeof message)){rd_diagnose(x->report,part[e].line,part[e].column,"%s",message);good=false;}}
  if(!good){ok=false;continue;}
  if(c==0)memcpy(b->transform.position,v,sizeof v);else if(c==1)memcpy(b->transform.rotation,v,sizeof v);else if(c==2)memcpy(b->transform.scale,v,sizeof v);
  else if(c==3){memcpy(b->box.size,v,sizeof v);b->has_box=true;}else memcpy(b->display.color,v,sizeof v);
 }
 return ok;
}
static bool parse_block(Parse *x,Block *b){
 const Type *y=x->c->type+b->type;const AgentRecord *r=y->r;bool ok=true;
 unsigned char *def=malloc(r->size),*base=malloc(r->size);b->data=malloc(r->size);b->ref=calloc(y->ref_slots?y->ref_slots:1,sizeof *b->ref);
 if(!def||!base||!b->data||!b->ref){free(def);free(base);rd_diagnose(x->report,b->line,1,"out of memory");return false;}
 const void *live=b->live>=0?r->at(x->live,(size_t)b->live):NULL;
 /* the default follows the device type of the block: written, else the default type when the type is shown, else the live one */
 unsigned device_type=0;
 if(y->type_field>=0&&!strcmp(r->name,"device")){
  size_t k=(size_t)y->type_field;
  if(b->given[k]){const char *p=b->value[k].text;size_t n=b->value[k].length;rd_trim(&p,&n);if(!rd_value_of_label(y->meta[k]->labels,p,n,&device_type)&&!rd_parse_unsigned(p,n,&device_type))device_type=0;}
  else if(b->preset&&b->preset_given[k])device_type=rd_get_uint(r,b->preset,"type");   /* a device phrase states its type */
  else if(y->meta[k]->depth>x->shown&&live)device_type=rd_get_uint(r,live,"type");
 }
 rd_base_default(x->c,r,device_type,def);
 /* Shorthand input has no place for these required controls. Keep them
    visible in Detail and preserve explicit overrides, including invalid ones. */
 if(b->preset){
  if(!strcmp(r->name,"structural.material")){
   LabStructuralMaterial *m=(void *)def;
   m->reference_temperature=293.15;
   strcpy(m->provenance,"Typed values (unverified)");
  }else if(!strcmp(r->name,"structural.bc"))((LabStructuralBC *)(void *)def)->tolerance=1e-6;
  else if(!strcmp(r->name,"structural.load"))((LabStructuralLoad *)(void *)def)->tolerance=1e-6;
  else if(!strcmp(r->name,"verification.study")){
   LabVerificationDefinition *v=(void *)def;
   v->duration=1;v->absolute_tolerance=1e-9;v->relative_tolerance=.03;
  }
 }
 memcpy(base,live?live:def,r->size);memcpy(b->data,base,r->size);
 for(size_t k=0;k<r->field_count;k++)if(r->fields[k].type==AF_ID)refs_from(x,b,y,base,k);
 /* the fields a phrase states; a detail line written under it overrides them */
 if(b->preset)for(size_t k=0;k<r->field_count;k++)if(b->preset_given[k]){
  const AgentField *a=r->fields+k;memcpy(b->data+a->offset,b->preset+a->offset,a->count*a->width);
  if(a->type==AF_ID)memcpy(b->ref+y->ref_base[k],b->preset_ref+y->ref_base[k],a->count*sizeof *b->ref);
 }
 for(int pass=0;pass<2;pass++)for(size_t k=0;k<r->field_count;k++){
  const AgentField *a=r->fields+k;if(!strcmp(a->name,"id")||(pass==0)==(y->meta[k]->unit==LAB_RU_VARIES&&a->type==AF_DOUBLE))continue;
  if(b->given[k])ok=parse_field(x,b,y,k,def,base)&&ok;
  else if(b->preset&&b->preset_given[k])continue;
  else if(y->meta[k]->depth<=x->shown){memcpy(b->data+a->offset,def+a->offset,a->count*a->width);if(a->type==AF_ID)refs_from(x,b,y,def,k);}
 }
 /* a literal a parameter drives (driver_of): not written in a text below every field, it keeps the live literal while its parameter still drives it, and takes the
    value the parameter gave when the text dropped the parameter line */
 if(x->shown<LAB_DEPTH_ALL)for(size_t k=0;k<r->field_count;k++){
  int d=driver_of(y,k);const AgentField *a=r->fields+k;if(d<0||b->given[k]||(b->preset&&b->preset_given[k])||y->meta[k]->depth>x->shown||a->type!=AF_DOUBLE||a->count!=1)continue;
  const Ref *ref=b->ref+y->ref_base[d];bool drives=ref->block>=0||(ref->block==-2&&ref->keep);
  LabId was=0;if(live)memcpy(&was,(const unsigned char*)live+r->fields[d].offset,sizeof was);
  if(drives)memcpy(b->data+a->offset,base+a->offset,a->width);
  else if(was){LabQuantity q;double v;memcpy(&v,base+a->offset,sizeof v);if(!lab_parameter_value(x->live,was,&q).code&&isfinite(q.value))v=q.value;memcpy(b->data+a->offset,&v,sizeof v);}
 }
 if(y->name_field>=0&&!b->given[y->name_field]&&!(b->preset&&b->preset_given[y->name_field])){
  const AgentField *a=r->fields+y->name_field;
  if(strlen(b->handle)>=a->width){rd_diagnose(x->report,b->line,1,"the handle is the %s's name and is longer than %zu bytes",y->short_name,a->width-1);ok=false;}
  else{memset(b->data+a->offset,0,a->width);strcpy((char*)b->data+a->offset,b->handle);}
 }
 if(!strcmp(r->name,"entity")){
  LabId id=live?((const LabEntity*)live)->id:0;
  const LabComponent *t=id?lab_component(x->live,id,LAB_TRANSFORM):NULL,*g=id?lab_component(x->live,id,LAB_GEOMETRY):NULL,*d=id?lab_component(x->live,id,LAB_DISPLAY):NULL;
  b->transform=t?t->value.transform:x->c->transform;b->display=d?d->value.display:x->c->display;b->has_box=g!=NULL;if(g)b->box=g->value.box;
  ok=parse_components(x,b)&&ok;
 }
 free(def);free(base);return ok;
}

/* ---- the text: blocks and lines, nested by indentation ---- */
Block *rd_new_block(Parse *x,unsigned type,unsigned line,int kind,int parent){
 if(x->blocks==x->block_capacity){size_t c=x->block_capacity?2*x->block_capacity:64;Block *b=realloc(x->block,c*sizeof *b);if(!b){rd_diagnose(x->report,line,1,"out of memory");return NULL;}x->block=b;x->block_capacity=c;}
 Block *b=x->block+x->blocks++;memset(b,0,sizeof *b);b->type=type;b->line=line;b->live=-1;b->kind=kind;b->parent=parent;b->partner=-1;b->aux=-1;b->face_part=-1;
 return b;
}
bool rd_field_line(Parse *x,Block *b,const char *s,const char *p,size_t m,unsigned line){
 unsigned column=(unsigned)(p-s)+1;
 size_t t=0;while(t<m&&(isalnum((unsigned char)p[t])||p[t]=='_'))t++;
 if(!t){rd_diagnose(x->report,line,column,"expected a field name");return false;}
 const Type *y=x->c->type+b->type;const char *v=p+t;size_t vn=m-t;
 if(vn&&!isspace((unsigned char)*v)){rd_diagnose(x->report,line,column+(unsigned)t,"expected a space after the field name");return false;}
 rd_trim(&v,&vn);
 if(!vn){rd_diagnose(x->report,line,column+(unsigned)t,"the value of %.*s is missing",(int)t,p);return false;}
 Span span={v,vn,line,(unsigned)(v-s)+1};int field=rd_field_index(y,p,t);
 if(field>=0&&!strcmp(y->r->fields[field].name,"id")){rd_diagnose(x->report,line,column,"IDs are not written in the text: a record is named by its handle");return false;}
 if(field>=0){
  if(b->given[field]){rd_diagnose(x->report,line,column,"%.*s is written twice",(int)t,p);return false;}
  b->given[field]=true;b->value[field]=span;return true;
 }
 int component=-1;if(!strcmp(y->r->name,"entity"))for(unsigned c=0;c<COMPONENTS;c++)if(strlen(component_name[c])==t&&!memcmp(component_name[c],p,t))component=(int)c;
 if(component>=0){if(b->component_given[component]){rd_diagnose(x->report,line,column,"%.*s is written twice",(int)t,p);return false;}b->component_given[component]=true;b->component[component]=span;return true;}
 rd_diagnose(x->report,line,column,"%s has no field \"%.*s\"",y->r->name,(int)t,p);return false;
}
/* a generic header `type "handle"`: the type, or -1 when the line is not one (a phrase); *bad when it is a malformed header (reported) */
static int header(Parse *x,const char *s,const char *p,size_t m,unsigned line,char *handle,bool *bad){
 *bad=false;size_t t=0;while(t<m&&!isspace((unsigned char)p[t]))t++;
 int type=rd_type_index(x->c,p,t);if(type<0)return -1;
 const char *h=p+t;size_t hn=m-t;rd_trim(&h,&hn);size_t used;const char *error;
 bool phrase_keyword=rd_phrase_keyword(x->c->type[type].r->name);   /* `material "steel": ...`, `body of "Arm"` are phrases */
 if(!rd_unquote(h,hn,handle,HANDLE,&used,&error)){if(phrase_keyword)return -1;rd_diagnose(x->report,line,(unsigned)(h-s)+1,"%s",error);*bad=true;return type;}
 if(used!=hn){if(phrase_keyword)return -1;rd_diagnose(x->report,line,(unsigned)(h-s+used)+1,"unexpected text after the handle");*bad=true;return type;}
 if(!*handle){rd_diagnose(x->report,line,(unsigned)(h-s)+1,"a handle cannot be empty");*bad=true;return type;}
 return type;
}
typedef struct {unsigned indent;int block;bool generic;} Level;
static bool read_text(Parse *x,const char *text){
 unsigned line=0;bool ok=true,skipping=false;unsigned skip_indent=0;Level stack[64];size_t depth=0;
 for(const char *s=text;*s;){
  const char *end=strchr(s,'\n');size_t n=end?(size_t)(end-s):strlen(s);const char *next=end?end+1:s+n;line++;
  if(n&&s[n-1]=='\r')n--;
  const char *p=s;size_t m=n;rd_trim(&p,&m);
  LabReadableLine *kind=x->lines&&line-1<x->line_capacity?x->lines+line-1:NULL;
  if(kind)*kind=(LabReadableLine){.kind=!m?LAB_LINE_BLANK:*p=='#'?LAB_LINE_COMMENT:LAB_LINE_OTHER,.owner=-1,.live=-1};
  if(!m||*p=='#'){s=next;continue;}
  unsigned indent=(unsigned)(p-s);
  if(skipping){if(indent>skip_indent){s=next;continue;}skipping=false;}   /* the lines under a line already reported */
  while(depth&&stack[depth-1].indent>=indent)depth--;
  if(depth&&stack[depth-1].generic){
   const Block *owner=x->block+stack[depth-1].block;
   if(kind){size_t t=0;while(t<m&&(isalnum((unsigned char)p[t])||p[t]=='_'))t++;const Type *y=x->c->type+owner->type;int k=rd_field_index(y,p,t);
    kind->kind=k>=0&&y->meta[k]&&y->meta[k]->depth==LAB_DEPTH_LINE?LAB_LINE_FIELD:LAB_LINE_DETAIL;kind->owner=(int)owner->line-1;}
   ok=rd_field_line(x,x->block+stack[depth-1].block,s,p,m,line)&&ok;s=next;continue;}
  int parent=depth?stack[depth-1].block:-1;
  if(parent>=0&&x->block[parent].kind==BLOCK_PHRASE){
   /* a detail line of the phrase: `field value`, a field of its record (a line `name = ...` is a parameter) */
   size_t t=0;while(t<m&&(isalnum((unsigned char)p[t])||p[t]=='_'))t++;
   const char *after=p+t;size_t an=m-t;rd_trim(&after,&an);
   int target=t&&!(an&&*after=='=')?rd_phrase_detail(x,parent,p,t):-1;
   if(target>=0){if(kind){kind->kind=LAB_LINE_DETAIL;kind->owner=(int)x->block[parent].line-1;}ok=rd_field_line(x,x->block+target,s,p,m,line)&&ok;s=next;continue;}
  }
  size_t before=x->blocks;
  char handle[HANDLE];bool bad;int type=header(x,s,p,m,line,handle,&bad);
  if(bad){ok=false;skipping=true;skip_indent=indent;s=next;continue;}
  if(type>=0){
   Block *b=rd_new_block(x,(unsigned)type,line,BLOCK_GENERIC,parent);if(!b)return false;
   strcpy(b->handle,handle);strcpy(b->name,handle);
   if(depth<sizeof stack/sizeof *stack)stack[depth++]=(Level){indent,(int)(b-x->block),true};
   if(kind){kind->kind=LAB_LINE_RECORD;kind->record=x->c->type[type].r->name;}
   s=next;continue;
  }
  int b=rd_phrase_line(x,parent,s,p,m,line);
  if(b==-2){ok=false;skipping=true;skip_indent=indent;}
  else if(b>=0&&depth<sizeof stack/sizeof *stack)stack[depth++]=(Level){indent,b,false};
  if(kind)for(size_t i=before;i<x->blocks;i++)if(x->block[i].line==line){kind->kind=LAB_LINE_RECORD;kind->record=x->c->type[x->block[i].type].r->name;break;}   /* the first record the line makes */
  s=next;
 }
 return ok;
}

/* ---- applying the difference to a draft ---- */
static LabCommandKind delete_kind(const char *r){
 static const struct {const char *record;LabCommandKind kind;} kinds[]={{"entity",LAB_DELETE},{"parameter",LAB_DELETE_PARAMETER},{"feature",LAB_DELETE_FEATURE},{"element",LAB_DELETE_ELEMENT},
  {"constraint",LAB_DELETE_CONSTRAINT},{"joint",LAB_DELETE_JOINT},{"verification.study",LAB_DELETE_VERIFICATION},{"requirement",LAB_DELETE_REQUIREMENT},{"variant",LAB_DELETE_VARIANT}};
 for(size_t i=0;i<sizeof kinds/sizeof *kinds;i++)if(!strcmp(r,kinds[i].record))return kinds[i].kind;
 const char *g=rd_group_of(r);
 return !strcmp(g,"mechanics")?LAB_DELETE_MECHANICS:!strcmp(g,"electrical")?LAB_DELETE_ELECTRICAL:!strcmp(g,"thermal")?LAB_DELETE_THERMAL:!strcmp(g,"structural")?LAB_DELETE_STRUCTURAL:
        !strcmp(g,"fluid")?LAB_DELETE_FLUID:LAB_DELETE_THERMAL_FEM;
}
/* the record of a block with its references as IDs; *ready is false when a referenced block has no ID yet (its slot is written 0) */
static void resolve(const Parse *x,const Block *b,unsigned char *out,bool *ready){
 const Type *y=x->c->type+b->type;memcpy(out,b->data,y->r->size);*ready=true;
 for(size_t k=0;k<y->r->field_count;k++){
  const AgentField *a=y->r->fields+k;if(a->type!=AF_ID)continue;
  if(!strcmp(a->name,"id")){memcpy(out+a->offset,&b->id,sizeof b->id);continue;}
  for(size_t e=0;e<a->count;e++){
   const Ref *ref=b->ref+y->ref_base[k]+e;LabId id=ref->block>=0?x->block[ref->block].id:ref->block==-2?ref->keep:0;
   if(ref->block>=0&&!id)*ready=false;
   memcpy(out+a->offset+e*sizeof id,&id,sizeof id);
  }
 }
}
static const void *draft_record(const LabEditor *draft,const Type *y,LabId id,size_t *index){
 const LabProject *p=lab_project(draft);
 for(size_t i=0;i<y->r->count(p);i++){const void *v=y->r->at(p,i);if(*(const LabId*)v==id){if(index)*index=i;return v;}}
 return NULL;
}
static LabResult entity_commands(LabEditor *draft,const Block *b,const LabEntity *want,bool fresh){
 const LabProject *p=lab_project(draft);const LabEntity *have=lab_entity(p,b->id);
 if(!have)return (LabResult){.code=LAB_NOT_FOUND,.id=b->id,.message="entity missing"};
 LabResult r={.code=LAB_OK};
 if(have->type!=want->type){r.code=LAB_CONFLICT;snprintf(r.message,sizeof r.message,"the type of an entity cannot change: delete it and add a new one");return r;}
 if(!fresh&&strcmp(have->name,want->name)){LabCommand c={.kind=LAB_RENAME,.id=b->id};memcpy(c.name,want->name,sizeof c.name);r=lab_apply(draft,&c);if(r.code)return r;}
 have=lab_entity(lab_project(draft),b->id);
 if(have->parent!=want->parent){LabCommand c={.kind=LAB_REPARENT,.id=b->id,.parent=want->parent};r=lab_apply(draft,&c);if(r.code)return r;}
 const LabComponent *t=lab_component(lab_project(draft),b->id,LAB_TRANSFORM);
 if(!t||memcmp(&t->value.transform,&b->transform,sizeof b->transform)){LabCommand c={.kind=LAB_SET_TRANSFORM,.id=b->id,.transform=b->transform};r=lab_apply(draft,&c);if(r.code)return r;}
 const LabComponent *g=lab_component(lab_project(draft),b->id,LAB_GEOMETRY);
 if(g&&!b->has_box){r.code=LAB_CONFLICT;snprintf(r.message,sizeof r.message,"the size (box geometry) of an entity cannot be removed");return r;}
 if(b->has_box&&(!g||memcmp(g->value.box.size,b->box.size,sizeof b->box.size))){LabCommand c={.kind=LAB_SET_BOX,.id=b->id,.box=b->box};r=lab_apply(draft,&c);if(r.code)return r;}
 const LabComponent *d=lab_component(lab_project(draft),b->id,LAB_DISPLAY);
 if(!d||memcmp(d->value.display.color,b->display.color,sizeof b->display.color)||d->value.display.visible!=b->display.visible){LabCommand c={.kind=LAB_SET_DISPLAY,.id=b->id,.display=b->display};r=lab_apply(draft,&c);if(r.code)return r;}
 return r;
}
static LabResult create(Parse *x,LabEditor *draft,Block *b,const unsigned char *rec){
 const Type *y=x->c->type+b->type;const AgentRecord *r=y->r;
 if(!strcmp(r->name,"entity")){
  const LabEntity *e=(const LabEntity*)rec;LabCommand c={.kind=e->type==LAB_PART&&!b->has_box?LAB_CREATE_PART:LAB_CREATE,.parent=e->parent,.entity_type=e->type};
  memcpy(c.name,e->name,sizeof c.name);if(b->has_box&&e->type==LAB_PART)c.box=b->box;
  LabResult made=lab_apply(draft,&c);if(made.code)return made;b->id=made.id;
  LabResult more=entity_commands(draft,b,e,true);return more.code?more:made;
 }
 if(!strcmp(r->name,"terminal")){
  /* a device creates its own terminals: the block takes the one of its device and ordinal that no other block has taken */
  const LabElectricalTerminal *want=(const LabElectricalTerminal*)rec;const LabProject *p=lab_project(draft);
  for(size_t i=0;i<lab_terminal_count(p);i++){
   const LabElectricalTerminal *t=lab_terminal_at(p,i);if(t->device!=want->device||t->ordinal!=want->ordinal)continue;
   bool taken=false;for(size_t j=0;j<x->blocks&&!taken;j++)taken=x->block[j].type==b->type&&x->block[j].id==t->id;
   if(taken)continue;
   b->id=t->id;LabCommand c={.kind=r->edit,.id=t->id};memcpy((char*)&c+r->offset,rec,r->size);memcpy((char*)&c+r->offset,&t->id,sizeof t->id);
   LabResult edited=lab_apply(draft,&c);if(edited.code)b->id=0;return edited;
  }
 }
 LabCommand c={.kind=r->create};memcpy((char*)&c+r->offset,rec,r->size);LabId zero=0;memcpy((char*)&c+r->offset,&zero,sizeof zero);
 LabResult made=lab_apply(draft,&c);if(!made.code)b->id=made.id;return made;
}
static LabResult edit(Parse *x,LabEditor *draft,Block *b,const unsigned char *rec){
 const AgentRecord *r=x->c->type[b->type].r;
 if(!strcmp(r->name,"entity"))return entity_commands(draft,b,(const LabEntity*)rec,false);
 LabCommand c={.kind=r->edit,.id=b->id};memcpy((char*)&c+r->offset,rec,r->size);return lab_apply(draft,&c);
}
/* does block b differ from its live record? (references to blocks that are new always differ) */
static bool changed(const Parse *x,const Block *b){
 const Type *y=x->c->type+b->type;const unsigned char *live=y->r->at(x->live,(size_t)b->live);
 unsigned char *rec=malloc(y->r->size);if(!rec)return true;bool ready;resolve(x,b,rec,&ready);
 bool differ=!ready;
 for(size_t k=0;k<y->r->field_count&&!differ;k++)differ=!rd_field_equal(y->r->fields+k,rec,live);
 free(rec);
 if(!differ&&!strcmp(y->r->name,"entity")){
  const LabComponent *t=lab_component(x->live,b->id,LAB_TRANSFORM),*g=lab_component(x->live,b->id,LAB_GEOMETRY),*d=lab_component(x->live,b->id,LAB_DISPLAY);
  differ=!t||memcmp(&t->value.transform,&b->transform,sizeof b->transform)||(g!=NULL)!=b->has_box||(g&&memcmp(g->value.box.size,b->box.size,sizeof b->box.size))
       ||!d||memcmp(d->value.display.color,b->display.color,sizeof b->display.color)||d->value.display.visible!=b->display.visible;
 }
 return differ;
}
static int state_of(const Parse *x,const Block *b){return b->live<0?PENDING_CREATE:changed(x,b)?PENDING_EDIT:PENDING_NONE;}
typedef struct {unsigned type;size_t index;LabId id;bool done;LabResult error;} Removal;
static LabEditor *apply_difference(Parse *x,const LabEditor *live){
 LabReadableReport *report=x->report;LabEditor *draft=lab_editor_fork(live);
 if(!draft){rd_diagnose(report,0,0,"the live project could not be forked (allocation, or a transaction is open)");return NULL;}
 size_t live_total=0;for(size_t t=0;t<x->c->count;t++)live_total+=x->c->type[t].r->count(x->live);
 Removal *removal=calloc(live_total?live_total:1,sizeof *removal);size_t removals=0;unsigned char *rec=malloc(sizeof(LabCommand));
 if(!removal||!rec){free(removal);free(rec);lab_editor_destroy(draft);rd_diagnose(report,0,0,"out of memory");return NULL;}
 for(size_t t=0;t<x->c->count;t++)for(size_t i=0;i<x->c->type[t].r->count(x->live);i++)
  if(x->live_block[t][i]<0)removal[removals++]=(Removal){(unsigned)t,i,*(const LabId*)x->c->type[t].r->at(x->live,i),false,{0}};
 size_t pending=removals,faces=0;
 for(size_t i=0;i<x->blocks;i++){Block *b=x->block+i;b->state=b->face?PENDING_FACE:state_of(x,b);if(b->state!=PENDING_NONE)pending++;if(b->face)faces++;}
 size_t created=0,edited=0,deleted=0;bool failed=false;
 for(bool progress=true;pending&&(progress||faces);){
  progress=false;
  /* creations in text order; a forward reference is written 0 first and set by a later edit, which keeps the order of each table. A kind of record with
     a face still to be named on the draft is held whole, so that its records are created in text order once the faces are known */
  bool hold[TYPES]={false};
  for(size_t i=0;i<x->blocks;i++)if(x->block[i].state==PENDING_FACE)hold[x->block[i].type]=true;
  for(size_t i=0;i<x->blocks;i++){
   Block *b=x->block+i;if(b->state!=PENDING_CREATE||hold[b->type])continue;
   bool ready;resolve(x,b,rec,&ready);LabResult r=create(x,draft,b,rec);
   if(r.code&&!b->id){b->error=r;continue;}
   /* an entity made but not yet fully set (a component) is finished by the edit, like a forward reference */
   if(r.code){b->error=r;ready=false;}
   b->state=ready?DONE:PENDING_PATCH;created++;progress=true;if(ready)pending--;
  }
  for(size_t i=0;i<x->blocks;i++){
   Block *b=x->block+i;if(b->state!=PENDING_EDIT&&b->state!=PENDING_PATCH)continue;
   bool ready;resolve(x,b,rec,&ready);if(!ready)continue;
   LabResult r=edit(x,draft,b,rec);if(r.code){b->error=r;continue;}
   if(b->state==PENDING_EDIT)edited++;b->state=DONE;pending--;progress=true;
  }
  /* removals last, dependants first: catalog order backwards, each table backwards; a record already removed with its owner is done */
  for(size_t i=removals;i-->0;){
   Removal *d=removal+i;if(d->done)continue;const Type *y=x->c->type+d->type;
   if(draft_record(draft,y,d->id,NULL)){LabCommand c={.kind=delete_kind(y->r->name),.id=d->id};LabResult r=lab_apply(draft,&c);if(r.code){d->error=r;continue;}}
   d->done=true;deleted++;pending--;progress=true;
  }
  /* face names by orientation: on the geometry of the draft, once nothing else can progress (what still waits may wait for these supports and loads,
     never the other way round: a CAD record references no support or load) */
  if(!progress&&faces){
   faces=0;if(!rd_phrase_faces(x,draft)){failed=true;break;}
   for(size_t i=0;i<x->blocks;i++){Block *b=x->block+i;if(b->state!=PENDING_FACE)continue;b->state=state_of(x,b);if(b->state==PENDING_NONE)pending--;}
   progress=true;
  }
 }
 free(rec);
 if(failed||pending){
  /* a face that could not be named was reported by rd_phrase_faces; the records that could not be added often explain why */
  for(size_t i=0;i<x->blocks;i++){
   const Block *b=x->block+i;const char *name=x->c->type[b->type].r->name;
   if(b->state==PENDING_CREATE)rd_diagnose(report,b->line,1,"%s \"%s\" cannot be added: %s",name,b->handle,b->error.code?b->error.message:"it references a record that cannot be added first");
   else if(b->state==PENDING_EDIT||b->state==PENDING_PATCH)rd_diagnose(report,b->line,1,"%s \"%s\" cannot be changed: %s",name,b->handle,b->error.code?b->error.message:"it references a record that cannot be added");
   else if(b->state==PENDING_FACE&&!failed)rd_diagnose(report,b->line,1,"%s \"%s\" cannot be changed: its face is not resolved",name,b->handle);
  }
  for(size_t i=0;i<removals;i++)if(!removal[i].done)rd_diagnose(report,0,0,"%s \"%s\" cannot be removed: %s",x->c->type[removal[i].type].r->name,x->live_handle[removal[i].type][removal[i].index],removal[i].error.message);
  free(removal);lab_editor_destroy(draft);return NULL;
 }
 free(removal);report->created=created;report->edited=edited;report->deleted=deleted;
 return draft;
}
/* A phrase is named by its record's name, so a renamed phrase has a handle no live record has. When it is the only new phrase of its kind and exactly one
   live record of that kind has no block, with the same type and the same owner, it is that record renamed: it keeps its ID. Otherwise nothing is guessed
   (a new record, and the unmatched one is deleted). */
static bool same_preset(const Parse *x,const Block *b,const void *live,const char *field){
 const Type *y=x->c->type+b->type;int k=rd_field_index(y,field,strlen(field));if(k<0)return true;
 const AgentField *a=y->r->fields+k;if(!b->preset||!b->preset_given[k])return false;
 if(a->type!=AF_ID)return !memcmp(b->preset+a->offset,(const char*)live+a->offset,a->width);
 LabId id;memcpy(&id,(const char*)live+a->offset,sizeof id);const Ref *r=b->preset_ref+y->ref_base[k];
 return r->block>=0&&x->block[r->block].id==id;
}
static void rename_pairs(Parse *x){
 for(size_t t=0;t<x->c->count;t++){
  const Type *y=x->c->type+t;if(y->name_field<0)continue;
  int block=-1,blocks=0;long record=-1;size_t records=0;
  for(size_t i=0;i<x->blocks;i++)if(x->block[i].type==t&&x->block[i].live<0&&x->block[i].kind==BLOCK_PHRASE){block=(int)i;blocks++;}
  for(size_t i=0;i<y->r->count(x->live);i++)if(x->live_block[t][i]<0){record=(long)i;records++;}
  if(blocks!=1||records!=1)continue;
  Block *b=x->block+block;const void *v=y->r->at(x->live,(size_t)record);
  if(!same_preset(x,b,v,"type")||!same_preset(x,b,v,"part")||!same_preset(x,b,v,"sketch")||!same_preset(x,b,v,"study"))continue;
  b->live=record;b->id=*(const LabId*)v;x->live_block[t][record]=block;
 }
}
LabEditor *lab_readable_apply(const LabEditor *live,const char *text,LabReadableDepth shown,LabReadableReport *report){
 LabReadableReport scratch;if(!report)report=&scratch;memset(report,0,sizeof *report);
 if(!live||!text){rd_diagnose(report,0,0,"no project or no text");return NULL;}
 Catalog c;if(!rd_catalog_init(&c)){rd_diagnose(report,0,0,"out of memory");return NULL;}
 Locale l=c_numeric();
 Parse x={.c=&c,.live=lab_project(live),.report=report,.shown=shown};LabEditor *draft=NULL;
 bool ok=read_text(&x,text);
 /* handles: given in a generic header, derived from the names for the phrases; unique per type; matched to the live records by the same handles the
    formatter writes */
 rd_phrase_handles(&x);
 for(size_t t=0;t<c.count;t++)if(!rd_names_init(&x.handle_block[t],x.blocks)){ok=false;rd_diagnose(report,0,0,"out of memory");}
 for(size_t i=0;i<x.blocks&&ok;i++){
  size_t *v=rd_names_find(&x.handle_block[x.block[i].type],x.block[i].handle,true);
  if(*v){rd_diagnose(report,x.block[i].line,1,"%s \"%s\" is written twice (line %u)",c.type[x.block[i].type].r->name,x.block[i].handle,x.block[*v-1].line);ok=false;}
  else *v=i+1;
 }
 if(ok)ok=rd_id_build(&x.live_ids,&c,x.live);
 for(size_t t=0;t<c.count&&ok;t++){
  size_t n=c.type[t].r->count(x.live);x.live_handle[t]=rd_make_handles(c.type+t,x.live);x.live_block[t]=malloc((n?n:1)*sizeof(long));
  if(!x.live_handle[t]||!x.live_block[t]){ok=false;rd_diagnose(report,0,0,"out of memory");break;}
  for(size_t i=0;i<n;i++){int bi=rd_find_block(&x,(unsigned)t,x.live_handle[t][i]);x.live_block[t][i]=bi;if(bi>=0){x.block[bi].live=(long)i;x.block[bi].id=*(const LabId*)c.type[t].r->at(x.live,i);}}
 }
 if(ok)ok=rd_phrase_values(&x);
 if(ok)rename_pairs(&x);
 if(ok)rd_phrase_match(&x);
 if(ok)for(size_t i=0;i<x.blocks;i++)ok=parse_block(&x,x.block+i)&&ok;   /* every block, so that every problem is reported at once */
 if(ok)ok=rd_phrase_references(&x);
 if(ok&&!report->diagnostic_count)draft=apply_difference(&x,live);
 for(size_t i=0;i<x.blocks;i++){free(x.block[i].data);free(x.block[i].ref);free(x.block[i].preset);free(x.block[i].preset_ref);}
 free(x.block);free(x.live_ids.slot);
 for(size_t t=0;t<c.count;t++){rd_names_free(&x.handle_block[t]);free(x.live_handle[t]);free(x.live_block[t]);}
 rd_catalog_free(&c);restore_locale(l);
 return draft;
}

/* ---- the structure of a text, for the view (folding, the scene's selection) ---- */
size_t lab_readable_lines(const LabProject *live,const char *text,LabReadableLine *out,size_t capacity){
 size_t lines=1;if(!text)return 0;for(const char *s=text;*s;s++)lines+=*s=='\n';
 for(size_t i=0;i<capacity&&i<lines;i++)out[i]=(LabReadableLine){.kind=LAB_LINE_OTHER,.owner=-1,.live=-1};
 if(!live)return lines;
 Catalog c;if(!rd_catalog_init(&c))return lines;
 Locale l=c_numeric();LabReadableReport report;memset(&report,0,sizeof report);
 Parse x={.c=&c,.live=live,.report=&report,.shown=LAB_DEPTH_ALL,.lines=out,.line_capacity=capacity};
 (void)read_text(&x,text);
 /* the live record of every block, by the handles the formatter writes (lab_readable_apply) */
 rd_phrase_handles(&x);bool ok=true;
 for(size_t t=0;t<c.count;t++)if(!rd_names_init(&x.handle_block[t],x.blocks))ok=false;
 for(size_t i=0;i<x.blocks&&ok;i++){size_t *v=rd_names_find(&x.handle_block[x.block[i].type],x.block[i].handle,true);if(v&&!*v)*v=i+1;}
 for(size_t t=0;t<c.count&&ok;t++){
  size_t n=c.type[t].r->count(live);Handle *h=rd_make_handles(c.type+t,live);if(!h){ok=false;break;}
  for(size_t i=0;i<n;i++){int bi=rd_find_block(&x,(unsigned)t,h[i]);if(bi>=0)x.block[bi].live=(long)i;}
  free(h);
 }
 for(size_t i=0;i<x.blocks;i++){const Block *b=x.block+i;if(!b->line||b->line-1>=capacity)continue;LabReadableLine *k=out+b->line-1;
  if(k->kind==LAB_LINE_RECORD&&k->record==c.type[b->type].r->name&&k->live<0)k->live=b->live;}
 for(size_t i=0;i<x.blocks;i++){free(x.block[i].data);free(x.block[i].ref);free(x.block[i].preset);free(x.block[i].preset_ref);}
 free(x.block);for(size_t t=0;t<c.count;t++)rd_names_free(&x.handle_block[t]);
 rd_catalog_free(&c);restore_locale(l);
 return lines;
}
