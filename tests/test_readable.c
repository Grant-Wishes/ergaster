/* Phase UI-4, steps 1 and 2 (docs/READABLE_MODEL.md): the readable model.
   1. every catalog field has a metadata entry, and the entries are well formed;
   2. the default records: where the Engineering API can create a record with no fields, the stored record is the default the text omits;
   3. exact quantities: shortest decimals that read back to the same binary64, units, offsets, expressions, errors;
   4. every example and demo project (examples/ *.lab, tests/fixtures projects, examples/ *.labscript run in process), in BOTH styles (phrased, generic):
      (a) format -> parse in apply mode against the same project is an EMPTY difference, at every depth;
      (b) format -> parse into an empty project -> format gives the same bytes, and the records equal the originals field by field modulo the IDs;
      the phrased text of the examples that only use phrased kinds has no generic block of those kinds;
   5. generic edits (a load magnitude, a rename, a deletion, an addition) give exactly the expected records; invalid text changes nothing;
   6. every phrase: a text written by hand with each phrase builds the expected records, alternative spellings build the same records, the text formatted
      from them is a fixpoint and parses to the records of the generic text;
   7. face names: the orientation names of the L bracket, ambiguous names, a name made ambiguous by an edit in the text (a diagnostic) and by an edit
      through the API (the formatter falls back to the semantic form);
   8. edits in phrased form: a dimension, a load magnitude, a support face, a requirement limit (and its unit);
   9. step 4b, the phrases of circuits, mechanics, thermal and fluids: a text with every one builds the expected records, other spellings the same records,
      the formatted text is a fixpoint, diagnostics, and phrased edits per domain (a battery voltage, a terminal's net, a joint limit, a pin, a node capacity,
      a convection coefficient, a pipe diameter, an outlet pressure, a resistor value). */
#include "lab/readable.h"
#include "lab/cad.h"
#include "lab/json.h"
#include "lab/structural.h"
#include "lab/electrical.h"
#include "lab/thermal.h"
#include "lab/mechanics.h"
#include "../src/agent/records.h"
#include "../src/text/faces.h"
#include "lab/evaluate.h"
#include "lab/requirement.h"
#include "lab/verification.h"
#include "lab/reduced_structural.h"
#include <dirent.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"test_readable:%d: %s\n",__LINE__,#x);exit(1);}}while(0)

static unsigned failures;
static void fail(const char *project,const char *what){fprintf(stderr,"FAIL %s: %s\n",project,what);failures++;}
static void print_diagnostics(const LabReadableReport *r){for(size_t i=0;i<r->diagnostic_count&&i<LAB_READABLE_DIAGNOSTICS;i++)fprintf(stderr,"  line %u col %u: %s\n",r->diagnostic[i].line,r->diagnostic[i].column,r->diagnostic[i].message);}

/* ---- 1. metadata ---- */
static void test_metadata(void){
 size_t fields=0;
 for(size_t i=0;i<lab_agent_record_count();i++){
  const AgentRecord *r=lab_agent_record_at(i);
  for(size_t k=0;k<r->field_count;k++){
   const AgentField *f=r->fields+k;const LabFieldMeta *m=lab_field_meta(r->name,f->name);fields++;
   if(!m){fprintf(stderr,"no metadata entry for %s.%s: run tools/generate_field_meta.py\n",r->name,f->name);exit(1);}
   CHECK(m->unit<LAB_RU_KINDS&&m->depth<=LAB_DEPTH_HIDDEN);
   if(f->type!=AF_DOUBLE)CHECK(m->unit==LAB_RU_NONE);
   if(f->type==AF_ID&&strcmp(f->name,"id")){
    CHECK(m->targets);
    if(strcmp(m->targets,"*"))for(const char *t=m->targets;*t;){const char *bar=strpbrk(t,"|+");   /* "a|b" or "a+b" (a bare, b typed) */char name[64];size_t n=bar?(size_t)(bar-t):strlen(t);CHECK(n<sizeof name);memcpy(name,t,n);name[n]=0;CHECK(lab_agent_record(name));if(!bar)break;t=bar+1;}
   }else CHECK(!m->targets);
   if(m->labels){CHECK(f->type==AF_UINT);if(strncmp(m->labels,"flags ",6))for(const char *t=m->labels;*t;){char *end;strtoul(t,&end,10);CHECK(end>t&&*end==' ');const char *bar=strchr(end,'|');if(!bar)break;t=bar+1;}}
   if(!strcmp(f->name,"id")||!strcmp(f->name,"version"))CHECK(m->depth==LAB_DEPTH_HIDDEN);
  }
 }
 CHECK(lab_field_meta_count()==fields);
 printf("metadata: %zu record types, %zu fields, every one with an entry\n",lab_agent_record_count(),fields);
}

/* ---- 2. defaults against the Engineering API create path ---- */
static bool fields_equal_except_id(const AgentRecord *r,const void *a,const void *b){
 for(size_t k=0;k<r->field_count;k++){
  const AgentField *f=r->fields+k;if(!strcmp(f->name,"id"))continue;
  for(size_t e=0;e<f->count;e++){const char *x=(const char*)a+f->offset+e*f->width,*y=(const char*)b+f->offset+e*f->width;if(f->type==AF_STRING?strncmp(x,y,f->width):memcmp(x,y,f->width))return false;}
 }
 return true;
}
static void test_defaults(void){
 size_t api=0,derived=0;char seen[2048]="";
 for(size_t i=0;i<lab_agent_record_count();i++){
  const AgentRecord *r=lab_agent_record_at(i);unsigned types=!strcmp(r->name,"device")?LAB_E_DAC+1:1;bool all=true;
  for(unsigned t=0;t<types;t++){
   LabEditor *e=lab_editor_create();CHECK(e);char args[64];snprintf(args,sizeof args,types>1?"{\"type\":%u}":"{}",t);LabJson j;CHECK(lab_json_parse(&j,args));
   LabResult made=lab_agent_record_apply(e,r,&j,1);lab_json_free(&j);
   if(made.code){all=false;lab_editor_destroy(e);break;}
   const void *rec=NULL;for(size_t k=0;k<r->count(lab_project(e));k++){const void *v=r->at(lab_project(e),k);if(*(const LabId*)v==made.id)rec=v;}
   CHECK(rec);unsigned char def[sizeof(LabCommand)];CHECK(lab_readable_default(r->name,rec,def));
   if(!fields_equal_except_id(r,rec,def)){fprintf(stderr,"the default of %s differs from what the API creates\n",r->name);exit(1);}
   lab_editor_destroy(e);
  }
  if(all)api++;else{derived++;size_t n=strlen(seen);snprintf(seen+n,sizeof seen-n,"%s%s",n?", ":"",r->name);}
 }
 printf("defaults: %zu types equal to what the API creates from no fields; %zu types the API cannot create from no fields (references or numerical controls required): %s\n",api,derived,seen);
 /* how each default is derived from the create branch of the API (lab_agent_record_initial) */
 size_t same_branch=0,versions=0,domain=0;char overlay[512]="",versioned[1024]="";
 for(size_t i=0;i<lab_agent_record_count();i++){
  const AgentRecord *r=lab_agent_record_at(i);unsigned char initial[sizeof(LabCommand)],def[sizeof(LabCommand)];
  lab_agent_record_initial(r,0,initial);CHECK(lab_readable_default(r->name,NULL,def));
  bool only_versions=true,equal=true;
  for(size_t k=0;k<r->field_count;k++){
   const AgentField *f=r->fields+k;if(!memcmp(initial+f->offset,def+f->offset,f->count*f->width))continue;
   equal=false;size_t n=strlen(f->name);unsigned zero;memcpy(&zero,initial+f->offset,sizeof zero);
   if(!(f->type==AF_UINT&&!zero&&(!strcmp(f->name,"version")||(n>8&&!strcmp(f->name+n-8,"_version")))))only_versions=false;
  }
  if(equal)same_branch++;
  else if(only_versions){versions++;size_t n=strlen(versioned);snprintf(versioned+n,sizeof versioned-n,"%s%s",n?", ":"",r->name);}
  else{domain++;size_t n=strlen(overlay);snprintf(overlay+n,sizeof overlay-n,"%s%s",n?", ":"",r->name);}
 }
 CHECK(!strcmp(overlay,"structural.study, structural.nonlinear, structural.dynamic, fluid.study"));
 printf("defaults: %zu types are the API create branch as is; %zu its record with the model version the catalog description states (%s); %zu the domain's own default constructor (%s)\n",same_branch,versions,versioned,domain,overlay);
}

/* ---- 3. exact quantities ---- */
static bool same(double a,double b){return !memcmp(&a,&b,sizeof a);}
static void expect_parse(const char *text,LabReadableUnit u,double want){
 double v=0;char message[192]="";
 if(!lab_quantity_parse(text,u,NULL,&v,message,sizeof message)||!same(v,want)){fprintf(stderr,"parse \"%s\" as %s: got %.17g (%s), want %.17g\n",text,lab_unit_kind_name(u),v,message,want);exit(1);}
}
static void expect_format(double v,LabReadableUnit u,const char *want){
 char text[96];CHECK(lab_quantity_format(v,u,NULL,text,sizeof text));
 if(strcmp(text,want)){fprintf(stderr,"format %.17g as %s: \"%s\", want \"%s\"\n",v,lab_unit_kind_name(u),text,want);exit(1);}
}
static void expect_error(const char *text,LabReadableUnit u){double v;char message[192];if(lab_quantity_parse(text,u,NULL,&v,message,sizeof message)){fprintf(stderr,"\"%s\" as %s should fail\n",text,lab_unit_kind_name(u));exit(1);}}
static unsigned long long state=88172645463325252ULL;
static uint64_t next(void){state^=state<<13;state^=state>>7;state^=state<<17;return state;}
static void test_quantities(void){
 expect_parse("8 mm",LAB_RU_LENGTH,0.008);expect_parse("0.1 mm",LAB_RU_LENGTH,1e-4);expect_parse("2 kN",LAB_RU_FORCE,2000);
 expect_parse("200 GPa",LAB_RU_STRESS,2e11);expect_parse("20 °C",LAB_RU_TEMPERATURE,293.15);expect_parse("20 C",LAB_RU_TEMPERATURE,293.15);
 expect_parse("293.15 K",LAB_RU_TEMPERATURE,293.15);expect_parse("1e-9",LAB_RU_NONE,1e-9);expect_parse("-0 mm",LAB_RU_LENGTH,-0.0);
 expect_parse("0",LAB_RU_LENGTH,0);expect_parse("1 in",LAB_RU_LENGTH,0.0254);expect_parse("90 deg",LAB_RU_ANGLE,90*(LAB_PI/180));
 expect_parse("1.5e3 N·m",LAB_RU_MOMENT,1500);expect_parse("1.5e3 Nm",LAB_RU_MOMENT,1500);expect_parse("4.7 kΩ",LAB_RU_RESISTANCE,4700);expect_parse("4.7 kohm",LAB_RU_RESISTANCE,4700);
 expect_parse("10 W/(m² K)",LAB_RU_FILM,10);expect_parse("10 W/m2K",LAB_RU_FILM,10);expect_parse("7850 kg/m3",LAB_RU_DENSITY,7850);expect_parse("2 mm + 3 mm",LAB_RU_LENGTH,0.002+0.003);
 expect_format(0.008,LAB_RU_LENGTH,"8 mm");expect_format(1e-4,LAB_RU_LENGTH,"0.1 mm");expect_format(2000,LAB_RU_FORCE,"2 kN");expect_format(250,LAB_RU_FORCE,"250 N");
 expect_format(2e11,LAB_RU_STRESS,"200000 MPa");expect_format(2e11,LAB_RU_MODULUS,"200 GPa");expect_format(6.9e10,LAB_RU_MODULUS,"69 GPa");expect_format(8e8,LAB_RU_MODULUS,"800 MPa");expect_parse("210 GPa",LAB_RU_MODULUS,2.1e11);expect_format(293.15,LAB_RU_TEMPERATURE,"20 °C");expect_format(1e-9,LAB_RU_NONE,"1e-9");
 expect_format(-0.0,LAB_RU_LENGTH,"-0 mm");expect_format(1.0/3,LAB_RU_NONE,"0.3333333333333333");expect_format(1e-300,LAB_RU_LENGTH,"1e-297 mm");
 expect_format(1e-4,LAB_RU_TIME,"100 µs");expect_format(4700,LAB_RU_RESISTANCE,"4.7 kΩ");expect_format(1e-6,LAB_RU_CAPACITANCE,"1 µF");expect_format(0.5,LAB_RU_MASS,"500 g");
 expect_format(101325,LAB_RU_PRESSURE,"101.325 kPa");expect_format(90*(LAB_PI/180),LAB_RU_ANGLE,"90 deg");expect_format(-0.7,LAB_RU_ANGLE,"-0.7 rad");expect_format(300,LAB_RU_TEMPERATURE,"26.85 °C");expect_format(250,LAB_RU_TEMPERATURE,"250 K");expect_format(373.15,LAB_RU_TEMPERATURE,"100 °C");expect_format(1.7976931348623157e308,LAB_RU_LENGTH,"1.7976931348623157e311 mm");
 {char t[64];CHECK(lab_quantity_format(293.15,LAB_RU_TEMPERATURE,"C",t,sizeof t)&&!strcmp(t,"20 °C"));CHECK(lab_quantity_format(2.35e8,LAB_RU_STRESS,"ksi",t,sizeof t));CHECK(lab_quantity_format(0.0254,LAB_RU_LENGTH,"in",t,sizeof t)&&!strcmp(t,"1 in"));}
 expect_error("8",LAB_RU_LENGTH);expect_error("8 kN",LAB_RU_LENGTH);expect_error("0",LAB_RU_TEMPERATURE);expect_error("8 mm",LAB_RU_NONE);expect_error("0x10",LAB_RU_NONE);expect_error("",LAB_RU_LENGTH);
 expect_error("1e999 mm",LAB_RU_LENGTH);
 /* a CAD expression with a parameter of the project */
 LabEditor *e=lab_editor_create();CHECK(e);LabCommand c={.kind=LAB_CREATE_PART};strcpy(c.name,"Plate");LabResult part=lab_apply(e,&c);CHECK(!part.code);
 c=(LabCommand){.kind=LAB_SET_PARAMETER,.parameter={.part=part.id,.kind=LAB_LENGTH}};strcpy(c.parameter.name,"thickness");strcpy(c.parameter.expression,"8 mm");CHECK(!lab_apply(e,&c).code);
 double v;char message[192];CHECK(lab_quantity_parse("thickness + 2 mm",LAB_RU_LENGTH,lab_project(e),&v,message,sizeof message));CHECK(fabs(v-0.01)<1e-15);
 CHECK(!lab_quantity_parse("thickness + 2 deg",LAB_RU_LENGTH,lab_project(e),&v,message,sizeof message));lab_editor_destroy(e);
 /* every kind: format -> parse is the same binary64, for tricky and random values */
 const double tricky[]={0,-0.0,0.1,0.1/1000,1.0/3,2.0/3,1e-300,5e-324,-5e-324,2.2250738585072014e-308,1.7976931348623157e308,-1.7976931348623157e308,9007199254740993.0,
  293.15,273.15,-273.15,1,1000,999.9999999999999,0.001,123456.789,1e21,1e-7,6.02214076e23,3.14159265358979,LAB_PI/180,1e15,1e16,1e-5,1e-6};
 size_t checked=0,fallback=0;
 for(unsigned u=0;u<LAB_RU_KINDS;u++){
  if(u==LAB_RU_VARIES)continue;
  for(size_t i=0;i<sizeof tricky/sizeof *tricky+20000;i++){
   double x;if(i<sizeof tricky/sizeof *tricky)x=tricky[i];else{uint64_t bits=next();if(i%3==0)bits=(bits&0x800FFFFFFFFFFFFFULL)|((uint64_t)(1023+(int)(next()%40)-20)<<52);memcpy(&x,&bits,sizeof x);if(!isfinite(x))continue;}
   char text[96];CHECK(lab_quantity_format(x,(LabReadableUnit)u,NULL,text,sizeof text));
   double back=0;char m[192]="";
   if(!lab_quantity_parse(text,(LabReadableUnit)u,NULL,&back,m,sizeof m)||!same(back,x)){fprintf(stderr,"%s: %.17g -> \"%s\" -> %.17g (%s)\n",lab_unit_kind_name((LabReadableUnit)u),x,text,back,m);exit(1);}
   if((u==LAB_RU_TEMPERATURE&&!strstr(text,"°C"))||(u==LAB_RU_ANGLE&&!strstr(text,"deg")))fallback++;
   checked++;
  }
 }
 printf("quantities: %zu values over %u kinds format -> parse to the same binary64 (%zu angles or temperatures written in SI: no exact decimal of <= 17 digits in deg or degC, or one more than 3 digits shorter in SI)\n",checked,(unsigned)LAB_RU_KINDS-1,fallback);
}

/* ---- 4. projects ---- */
static bool equal_project(const char *name,const LabProject *a,const LabProject *b){
 /* the records of a and b in the same order, equal field by field; IDs compared through the handle of the record they reference */
 bool ok=true;
 for(size_t t=0;t<lab_agent_record_count();t++){
  const AgentRecord *r=lab_agent_record_at(t);size_t n=r->count(a);
  if(n!=r->count(b)){fprintf(stderr,"%s: %zu %s records, %zu after the round trip\n",name,n,r->name,r->count(b));ok=false;continue;}
  for(size_t i=0;i<n;i++){
   const void *x=r->at(a,i),*y=r->at(b,i);char hx[160],hy[160];
   CHECK(lab_readable_handle(a,r->name,i,hx,sizeof hx)&&lab_readable_handle(b,r->name,i,hy,sizeof hy));
   if(strcmp(hx,hy)){fprintf(stderr,"%s: %s %zu is \"%s\", then \"%s\"\n",name,r->name,i,hx,hy);ok=false;}
   for(size_t k=0;k<r->field_count;k++){
    const AgentField *f=r->fields+k;if(!strcmp(f->name,"id"))continue;
    for(size_t e=0;e<f->count;e++){
     const char *px=(const char*)x+f->offset+e*f->width,*py=(const char*)y+f->offset+e*f->width;bool eq;
     if(f->type==AF_ID){
      LabId ix,iy;memcpy(&ix,px,sizeof ix);memcpy(&iy,py,sizeof iy);
      if(!ix||!iy)eq=ix==iy;
      else{ /* the handle and type of the referenced record */
       eq=false;
       for(size_t s=0;s<lab_agent_record_count()&&!eq;s++){const AgentRecord *q=lab_agent_record_at(s);
        for(size_t j=0;j<q->count(a)&&j<q->count(b);j++)if(*(const LabId*)q->at(a,j)==ix){eq=*(const LabId*)q->at(b,j)==iy;break;}}
      }
     }else eq=f->type==AF_STRING?!strncmp(px,py,f->width):!memcmp(px,py,f->width);
     if(!eq){fprintf(stderr,"%s: %s \"%s\" field %s[%zu] differs after the round trip\n",name,r->name,hx,f->name,e);ok=false;}
    }
   }
   if(!strcmp(r->name,"entity")){
    LabId ia=*(const LabId*)x,ib=*(const LabId*)y;
    for(int c=LAB_TRANSFORM;c<=LAB_DISPLAY;c++){const LabComponent *ca=lab_component(a,ia,(LabComponentType)c),*cb=lab_component(b,ib,(LabComponentType)c);
     if(!ca!=!cb||(ca&&memcmp(&ca->value,&cb->value,c==LAB_TRANSFORM?sizeof(LabTransform):c==LAB_GEOMETRY?sizeof(LabBox):sizeof(LabDisplay)))){
      if(c==LAB_DISPLAY&&ca&&cb&&!memcmp(ca->value.display.color,cb->value.display.color,sizeof ca->value.display.color)&&ca->value.display.visible==cb->value.display.visible)continue;   /* padding after the bool */
      fprintf(stderr,"%s: entity \"%s\" component %d differs\n",name,hx,c);ok=false;}}
   }
  }
 }
 return ok;
}
static size_t types_seen[64],records_total,projects_total,phrased_total;
/* the generic headers `type "handle"` of a text (at any indentation): the records not written as phrases */
static size_t generic_headers(const char *text,const char *const *only){
 size_t n=0;long header=-1;   /* the indentation of the last header: the lines deeper than it are its fields */
 for(const char *s=text;*s;){
  const char *end=strchr(s,'\n');size_t length=end?(size_t)(end-s):strlen(s);long indent=0;while(length&&*s==' '){s++;length--;indent++;}
  if(length&&*s!='#'&&!(header>=0&&indent>header)){
   header=-1;
   for(size_t t=0;t<lab_agent_record_count();t++){
    const char *type=lab_agent_record_at(t)->name;size_t k=strlen(type);
    if(length>k+2&&!strncmp(s,type,k)&&s[k]==' '&&s[k+1]=='"'&&s[length-1]=='"'&&!memchr(s+k+2,':',length-k-2)){
     bool counted=!only;for(size_t j=0;only&&only[j];j++)counted|=!strcmp(only[j],type);
     if(counted)n++;header=indent;break;
    }
   }
  }
  s=end?end+1:s+length;
 }
 return n;
}
static const char *const phrased_kinds[]={"entity","parameter","feature","element","constraint","material","structural.material","structural.study","structural.region","structural.bc","structural.load","verification.study","requirement",
 /* step 4b */
 "net","device","terminal","symbol","wire","controller","pin","signal","logic","sensor","electrical_settings","material_pair","material_link","body","collider","joint","actuator","settings",
 "thermal.material","thermal.phase","thermal.node","thermal.connection","thermal.boundary","thermal.coupling","thermal.settings","thermal_fem.study","thermal_fem.bc",
 "fluid.medium","fluid.node","fluid.component","fluid.study","fluid.bc",NULL};
/* the step 4b kinds a generic block can be told from: `net "x"` and `signal "x"` with nothing to state are the same line in both forms */
static const char *const domain_kinds[]={"device","terminal","symbol","wire","controller","pin","logic","sensor","electrical_settings","material_pair","material_link","body","collider","joint","actuator","settings",
 "thermal.material","thermal.phase","thermal.node","thermal.connection","thermal.boundary","thermal.coupling","thermal.settings","thermal_fem.study","thermal_fem.bc",
 "fluid.medium","fluid.node","fluid.component","fluid.study","fluid.bc",NULL};
static size_t round_trip_style(const char *name,LabEditor *e,LabReadableStyle style,size_t *bytes){
 const LabProject *p=lab_project(e);size_t phrased=0;
 /* (a) the same project: an empty difference, at every depth */
 for(int depth=LAB_DEPTH_LINE;depth<=LAB_DEPTH_ALL;depth++){
  char *text=lab_readable_format_style(p,(LabReadableDepth)depth,style);CHECK(text);LabReadableReport report;
  LabEditor *draft=lab_readable_apply(e,text,(LabReadableDepth)depth,&report);
  if(!draft){fail(name,"the formatted text does not parse against its own project");print_diagnostics(&report);free(text);continue;}
  if(report.created||report.edited||report.deleted){char m[160];snprintf(m,sizeof m,"depth %d: the difference to itself is not empty: %zu created, %zu edited, %zu deleted",depth,report.created,report.edited,report.deleted);fail(name,m);}
  lab_editor_destroy(draft);free(text);
 }
 /* (b) into an empty project: the same text, the same records */
 char *text=lab_readable_format_style(p,LAB_DEPTH_ALL,style);CHECK(text);
 LabEditor *fresh=lab_editor_create();CHECK(fresh);LabReadableReport report;
 LabEditor *draft=lab_readable_apply(fresh,text,LAB_DEPTH_ALL,&report);
 if(!draft){fail(name,"the text does not build an empty project");print_diagnostics(&report);}
 else{
  LabResult published=lab_editor_publish(fresh,draft,lab_project_revision(lab_project(fresh)));CHECK(!published.code);lab_editor_destroy(draft);
  char *again=lab_readable_format_style(lab_project(fresh),LAB_DEPTH_ALL,style);CHECK(again);
  if(strcmp(text,again)){
   fail(name,"the text of the rebuilt project differs");
   const char *a=text,*b=again;unsigned line=1;while(*a&&*a==*b){if(*a=='\n')line++;a++;b++;}
   fprintf(stderr,"  first difference at line %u:\n  original: %.120s\n  rebuilt:  %.120s\n",line,a,b);
  }
  if(!equal_project(name,p,lab_project(fresh)))fail(name,"the rebuilt records differ");
  free(again);
 }
 lab_editor_destroy(fresh);
 size_t records=0;for(size_t t=0;t<lab_agent_record_count();t++)records+=lab_agent_record_at(t)->count(p);
 phrased=records-generic_headers(text,NULL);*bytes=strlen(text);
 free(text);return phrased;
}
static void round_trip(const char *name,LabEditor *e){
 const LabProject *p=lab_project(e);projects_total++;size_t records=0;unsigned failed=failures;
 for(size_t t=0;t<lab_agent_record_count();t++){size_t n=lab_agent_record_at(t)->count(p);types_seen[t]+=n;records+=n;}
 records_total+=records;
 const char *show=getenv("LAB_READABLE_SHOW");if(show&&*show&&strstr(name,show)){char *t=lab_readable_format(p,LAB_DEPTH_DETAIL);if(t)fprintf(stderr,"%s\n",t);free(t);}   /* development: the text of a project */
 size_t phrased_bytes,generic_bytes,phrased=round_trip_style(name,e,LAB_READABLE_PHRASED,&phrased_bytes);round_trip_style(name,e,LAB_READABLE_GENERIC,&generic_bytes);
 phrased_total+=phrased;
 printf("  %-40s %5zu records (%4zu in phrases), %6zu bytes phrased, %6zu generic: round trip %s\n",name,records,phrased,phrased_bytes,generic_bytes,failures>failed?"FAILED":"exact");
}
static LabEditor *run_script(const char *path){
 FILE *f=fopen(path,"r");if(!f)return NULL;LabEditor *e=lab_editor_create();char line[2048],output[65536];bool ok=true;
 while(ok&&fgets(line,sizeof line,f)){
  if(line[0]=='#'||line[0]=='\n')continue;
  if(!strncmp(line,"save",4))break;   /* the model ends where the script saves it; what follows runs solvers */
  LabResult r=lab_console(e,line,output,sizeof output);if(r.code){fprintf(stderr,"%s: %s: %s",path,r.message,line);ok=false;}
 }
 fclose(f);if(lab_in_transaction(e))(void)lab_commit(e);
 if(!ok){lab_editor_destroy(e);return NULL;}
 return e;
}
static int by_name(const void *a,const void *b){return strcmp(*(char*const*)a,*(char*const*)b);}
static void test_projects(void){
 const char *directories[]={"examples/cfd-wall-transfer.lab","examples/nonlinear-arc-length-demo.lab","examples/nonlinear-arc-length-demo-25a.lab","tests/fixtures/portable/arm.lab","tests/fixtures/task/strip.lab"};
 printf("projects:\n");
 for(size_t i=0;i<sizeof directories/sizeof *directories;i++){
  LabEditor *e=lab_editor_create();CHECK(e);LabResult r=lab_load(e,directories[i]);
  if(r.code){fprintf(stderr,"%s: %s\n",directories[i],r.message);fail(directories[i],"cannot load");lab_editor_destroy(e);continue;}
  round_trip(directories[i],e);lab_editor_destroy(e);
 }
 DIR *d=opendir("examples");CHECK(d);char *scripts[64];size_t count=0;struct dirent *entry;
 while((entry=readdir(d))&&count<64){size_t n=strlen(entry->d_name);if(n>10&&!strcmp(entry->d_name+n-10,".labscript")){scripts[count]=malloc(n+10);snprintf(scripts[count++],n+10,"examples/%s",entry->d_name);}}
 closedir(d);qsort(scripts,count,sizeof *scripts,by_name);
 for(size_t i=0;i<count;i++){LabEditor *e=run_script(scripts[i]);if(!e)fail(scripts[i],"the script does not run");else{round_trip(scripts[i],e);lab_editor_destroy(e);}free(scripts[i]);}
 /* the examples whose records are all of phrased kinds are written without one generic block of those kinds */
 const char *whole[]={"examples/structural-l-bracket.labscript","examples/structural-bracket.labscript","examples/motor-mount.labscript","examples/pattern-part.labscript",
  "examples/revolved-wheel.labscript","examples/parametric-bracket.labscript","tests/fixtures/task/strip.lab",
  "examples/cfd-cavity.labscript","examples/cfd-channel.labscript","examples/cfd-obstacle.labscript","examples/cfd-sst-channel.labscript","examples/cfd-subsonic-duct.labscript"};
 for(size_t i=0;i<sizeof whole/sizeof *whole;i++){
  LabEditor *e=strstr(whole[i],".lab/")||!strcmp(whole[i]+strlen(whole[i])-4,".lab")?lab_editor_create():run_script(whole[i]);CHECK(e);
  if(!strcmp(whole[i]+strlen(whole[i])-4,".lab"))CHECK(!lab_load(e,whole[i]).code);
  char *text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text);size_t n=generic_headers(text,phrased_kinds);
  if(n){fail(whole[i],"a record of a phrased kind is written in its generic block");fprintf(stderr,"%s\n",text);}
  free(text);lab_editor_destroy(e);
 }
 printf("  %zu examples are written with phrases only (CAD, materials, studies, supports, loads, questions, fluids)\n",sizeof whole/sizeof *whole);
 /* step 4b: the examples with circuits, mechanics, thermal and fluids write every record of those domains as a phrase (a generic entity such as "Ground", a fluid
    interface or a logic gate keeps its generic block: they have no phrase) */
 const char *domain[]={"examples/controlled-arm.labscript","examples/motorized-arm.labscript","examples/thermal-motor.labscript","examples/fluid-motor.labscript",
  "examples/two-wheel-assembly.labscript","examples/two-wheel-rover.labscript","examples/cfd-wall-transfer.lab","tests/fixtures/portable/arm.lab"};
 for(size_t i=0;i<sizeof domain/sizeof *domain;i++){
  bool lab=!strcmp(domain[i]+strlen(domain[i])-4,".lab");LabEditor *e=lab?lab_editor_create():run_script(domain[i]);CHECK(e);if(lab)CHECK(!lab_load(e,domain[i]).code);
  char *text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text);size_t n=generic_headers(text,domain_kinds);
  if(n){fail(domain[i],"a record of circuits, mechanics, thermal or fluids is written in its generic block");fprintf(stderr,"%s\n",text);}
  free(text);lab_editor_destroy(e);
 }
 printf("  %zu examples write every record of their circuits, mechanics, thermal and fluids as a phrase\n",sizeof domain/sizeof *domain);
}

static char *replace_line(const char *text,const char *from,const char *to);
/* ---- the record types no example has, added to copies of examples so that every type of the catalog goes through the round trip ---- */
static size_t synthesized;
static LabId add(LabEditor *e,const char *what,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"  could not add %s: %s\n",what,r.message);return 0;}synthesized++;return r.id;}
static void test_synthetic(void){
 printf("record types no example has, added to copies of examples:\n");
 LabEditor *e=run_script("examples/structural-bracket.labscript");CHECK(e);const LabProject *p=lab_project(e);
 LabStructuralStudy base=*lab_structural_study_at(p,0);LabStructuralRegion region=*lab_structural_region_at(p,0);LabId load=lab_structural_load_at(p,0)->id;
 LabStructuralStudy s=base;s.type=4;strcpy(s.name,"Transient");LabId transient=add(e,"a type-4 study",(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 if(transient)add(e,"structural.dynamic",(LabCommand){.kind=LAB_SET_STRUCTURAL_DYNAMIC,.structural_dynamic={.study=transient,.version=1,.steps=10,.function=1,.dt=1e-4,.duration=5e-4,.mass_damping=0.5}});
 add(e,"structural.boundary",(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=load,.kind=0,.zone=.01,.provenance="Uniform end load"}});
 s=base;s.idealization=2;s.idealization_rule=1;strcpy(s.name,"Global shell");LabId global=add(e,"a shell study",(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 s=base;s.element_order=2;strcpy(s.name,"Local T10");LabId local=add(e,"a T10 study",(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 LabStructuralRegion r=region;r.study=global;LabId global_region=global?add(e,"a shell region",(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region=r}):0;
 r.study=local;LabId local_region=local?add(e,"a T10 region",(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region=r}):0;
 if(global_region&&local_region)add(e,"structural.submodel",(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel={.study=local,.global_study=global,.region=local_region,.global_region=global_region,.begin=.4,.end=.6,.mapping_tolerance=1e-8,.name="Central span"}});
 round_trip("structural-bracket + dynamic, boundary, submodel",e);lab_editor_destroy(e);
 e=run_script("examples/nonlinear-bar.labscript");CHECK(e);p=lab_project(e);
 /* a temperature table needs every region of its material in a nonlinear solid study: the bar */
 LabId bar_material=lab_structural_region_at(p,0)->material;
 add(e,"structural.property",(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=bar_material,.property=0,.temperature=293.15,.value=200e9}});
 add(e,"structural.property",(LabCommand){.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=bar_material,.property=0,.temperature=493.15,.value=180e9}});
 round_trip("nonlinear-bar + property",e);lab_editor_destroy(e);
 /* contact is validated for an elastic material only: the bar without its plastic record */
 e=run_script("examples/nonlinear-bar.labscript");CHECK(e);p=lab_project(e);
 CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=lab_structural_plastic_at(p,0)->id}).code);p=lab_project(e);
 add(e,"structural.contact",(LabCommand){.kind=LAB_SET_STRUCTURAL_CONTACT,.structural_contact={.study=lab_structural_study_at(p,0)->id,.region=lab_structural_region_at(p,0)->id,.selector=1,.axis=0,.coordinate=.04,.tolerance=1e-9,.nx=-1,.offset=-.04001,.penalty=2e14}});
 round_trip("nonlinear-bar - plastic + contact",e);lab_editor_destroy(e);
 e=run_script("examples/controlled-arm.labscript");CHECK(e);
 LabCommand c={.kind=LAB_SET_SIGNAL};strcpy(c.signal.name,"enable");LabId enable=add(e,"signal",c);strcpy(c.signal.name,"enable inverted");c.signal.initial=1;LabId inverted=add(e,"signal",c);
 if(enable&&inverted)add(e,"logic",(LabCommand){.kind=LAB_SET_LOGIC,.logic={.input_a=enable,.output=inverted,.type=0,.delay=1e-6}});
 p=lab_project(e);LabId from=0,to=0;
 for(size_t i=0;i<lab_terminal_count(p)&&!to;i++)for(size_t j=i+1;j<lab_terminal_count(p)&&!to;j++)if(lab_terminal_at(p,i)->net&&lab_terminal_at(p,i)->net==lab_terminal_at(p,j)->net){from=lab_terminal_at(p,i)->id;to=lab_terminal_at(p,j)->id;}
 if(to)add(e,"wire",(LabCommand){.kind=LAB_SET_WIRE,.wire={.from=from,.to=to,.bend_x=12.5,.bend_y=-3}});else fprintf(stderr,"  could not add wire: no two terminals share a net\n");
 round_trip("controlled-arm + signal, logic, wire",e);
 /* a reference to a record that no longer exists (a joint keeps its construction reference; the model allows it): written "deleted", kept by an edit */
 p=lab_project(e);LabId arm=0;for(size_t i=0;i<lab_entity_count(p);i++)if(!strcmp(lab_entity_at(p,i)->name,"Arm"))arm=lab_entity_at(p,i)->id;
 LabCommand datum={.kind=LAB_CREATE_FEATURE,.feature={.part=arm,.type=LAB_FEATURE_SKETCH,.version=1,.plane=LAB_XY}};strcpy(datum.feature.name,"Datum");
 LabResult made=lab_apply(e,&datum);CHECK(!made.code);LabJointDefinition joint=*lab_joint_at(lab_project(e),0);joint.reference_a=made.id;
 CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_JOINT,.id=joint.id,.joint=joint}).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=made.id}).code);
 char *text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text&&strstr(text,"  reference_a deleted\n"));   /* a detail line of the joint's phrase */
 LabReadableReport report;LabEditor *draft=lab_readable_apply(e,text,LAB_DEPTH_DETAIL,&report);CHECK(draft&&!report.created&&!report.edited&&!report.deleted);lab_editor_destroy(draft);
 char *edited=replace_line(text,", limits -0.7 rad .. 0.7 rad\n","\n");draft=lab_readable_apply(e,edited,LAB_DEPTH_DETAIL,&report);CHECK(draft&&report.edited==1);
 CHECK(lab_joint_at(lab_project(draft),0)->reference_a==made.id&&!lab_joint_at(lab_project(draft),0)->limited);lab_editor_destroy(draft);free(edited);
 LabEditor *fresh=lab_editor_create();CHECK(!lab_readable_apply(fresh,text,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1);   /* a new project has nothing to keep */
 printf("  a reference to a deleted record is written \"deleted\" and kept by edits; into a new project: line %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].message);
 lab_editor_destroy(fresh);free(text);lab_editor_destroy(e);
 e=run_script("examples/thermal-motor.labscript");CHECK(e);p=lab_project(e);
 if(lab_thermal_material_count(p))add(e,"thermal.phase",(LabCommand){.kind=LAB_SET_THERMAL_PHASE,.thermal_phase={.version=1,.material=lab_thermal_material_at(p,0)->material,.solidus=300,.liquidus=300.02,.latent_heat=100}});
 else fprintf(stderr,"  could not add thermal.phase: no thermal material\n");
 round_trip("thermal-motor + phase",e);lab_editor_destroy(e);
 /* step 4b: what a phrase of mechanics cannot state keeps its generic block (a collider with its own centre, a field of the body too: its body is
    written without it), a joint not limited with limits set keeps them as details, a joint to the world says `to none` */
 e=run_script("examples/controlled-arm.labscript");CHECK(e);p=lab_project(e);
 LabColliderDefinition centred=*lab_collider_at(p,0);centred.center[2]=0.01;CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_COLLIDER,.id=centred.id,.collider=centred}).code);
 LabJointDefinition loose=*lab_joint_at(lab_project(e),0);loose.limited=0;CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_JOINT,.id=loose.id,.joint=loose}).code);
 LabJointDefinition world=loose;world.id=0;world.b=0;world.type=LAB_JOINT_SPHERICAL;add(e,"a joint to the world",(LabCommand){.kind=LAB_SET_JOINT,.joint=world});
 text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);if(getenv("LAB_READABLE_SHOW"))fputs(text,stderr);CHECK(text&&strstr(text,"collider \"collider 1\"\n")&&strstr(text,"body of \"Base\": static\n")&&strstr(text,"revolute joint \"Arm\" to \"Base\": about (0, 1, 0)\n  anchor_b (0, 0, 250) mm\n  lower -0.7 rad\n  upper 0.7 rad\n")&&strstr(text,"spherical joint \"Arm\" to none"));free(text);
 round_trip("controlled-arm + collider centre, loose joint, world joint",e);lab_editor_destroy(e);
}

/* ---- 5. edits in the text ---- */
static char *replace_line(const char *text,const char *from,const char *to){
 const char *at=strstr(text,from);CHECK(at);size_t n=strlen(text)-strlen(from)+strlen(to)+1;char *out=malloc(n);CHECK(out);
 memcpy(out,text,(size_t)(at-text));strcpy(out+(at-text),to);strcat(out,at+strlen(from));return out;
}
static char *replace_all(const char *text,const char *from,const char *to){
 size_t n=strlen(text)+1,count=0;for(const char *a=strstr(text,from);a;a=strstr(a+strlen(from),from))count++;
 char *out=malloc(n+count*strlen(to));CHECK(out);size_t k=0;const char *s=text;
 for(const char *a=strstr(s,from);a;s=a+strlen(from),a=strstr(s,from)){memcpy(out+k,s,(size_t)(a-s));k+=(size_t)(a-s);memcpy(out+k,to,strlen(to));k+=strlen(to);}
 strcpy(out+k,s);return out;
}
/* the whole text after an edit is the text before with exactly the expected change: nothing else moved */
static LabReadableStyle expected_style=LAB_READABLE_GENERIC;
static void expect_text(const LabEditor *e,const char *want){
 char *now=lab_readable_format_style(lab_project(e),LAB_DEPTH_ALL,expected_style);CHECK(now);
 if(strcmp(now,want)){fprintf(stderr,"the project after the edit is not the expected one:\n%s\n--- expected\n%s\n",now,want);exit(1);}
 free(now);
}
static const LabStructuralLoad *only_load(const LabProject *p){CHECK(lab_structural_load_count(p)==1);return lab_structural_load_at(p,0);}
static void publish(LabEditor *live,LabEditor *draft){CHECK(draft);CHECK(!lab_editor_publish(live,draft,lab_project_revision(lab_project(live))).code);lab_editor_destroy(draft);}
static void test_edits(void){
 LabEditor *e=run_script("examples/structural-bracket.labscript");CHECK(e);
 const LabProject *p=lab_project(e);LabStructuralLoad before=*only_load(p);LabId study=lab_structural_study_at(p,0)->id;
 char *text=lab_readable_format_style(p,LAB_DEPTH_DETAIL,LAB_READABLE_GENERIC);CHECK(text);char *all=lab_readable_format_style(p,LAB_DEPTH_ALL,LAB_READABLE_GENERIC);CHECK(all);char *want;
 printf("generic edits on examples/structural-bracket.labscript; the structural part of its generic text at the detail depth:\n%s\n",strstr(text,"# structural"));
 LabReadableReport report;
 /* a load magnitude */
 char *changed=replace_line(text,"  z -1.5 N\n","  z -2 kN\n");
 LabEditor *draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&report.edited==1&&!report.created&&!report.deleted);publish(e,draft);
 LabStructuralLoad after=*only_load(lab_project(e));CHECK(after.z==-2000&&after.id==before.id);after.z=before.z;CHECK(!memcmp(&after,&before,sizeof after));
 want=replace_line(all,"  z -1.5 N\n","  z -2 kN\n");expect_text(e,want);free(want);
 CHECK(lab_undo(e).code==LAB_OK&&only_load(lab_project(e))->z==-1.5);   /* one undo step */
 free(changed);
 /* a rename through the name line keeps the record and its ID */
 changed=replace_line(text,"structural.study \"Bracket bending\"\n","structural.study \"Bracket bending\"\n  name \"Bracket v2\"\n");
 draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&report.edited==1&&!report.created&&!report.deleted);publish(e,draft);
 CHECK(lab_structural_study_at(lab_project(e),0)->id==study&&!strcmp(lab_structural_study_at(lab_project(e),0)->name,"Bracket v2"));
 want=replace_all(all,"\"Bracket bending\"","\"Bracket v2\"");expect_text(e,want);free(want);   /* the header and every reference follow the new name */
 CHECK(!lab_undo(e).code);free(changed);
 /* a deletion */
 const char *block=strstr(text,"structural.load \"load 1\"\n");CHECK(block);const char *end=strstr(block+1,"\nstructural.");
 const char *stop=end?end+1:block+strlen(block);
 changed=malloc(strlen(text)+1);memcpy(changed,text,(size_t)(block-text));strcpy(changed+(block-text),stop);
 draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&report.deleted==1&&!report.created&&!report.edited);publish(e,draft);CHECK(lab_structural_load_count(lab_project(e))==0);
 {const char *b=strstr(all,"structural.load \"load 1\"\n"),*x=strstr(b+1,"\nstructural.");const char *after_block=x?x+1:b+strlen(b);
  want=malloc(strlen(all)+1);memcpy(want,all,(size_t)(b-all));strcpy(want+(b-all),after_block);expect_text(e,want);free(want);}
 CHECK(!lab_undo(e).code&&lab_structural_load_count(lab_project(e))==1);free(changed);
 /* an addition: references by handle, units written out */
 size_t n=strlen(text)+512;changed=malloc(n);
 snprintf(changed,n,"%sstructural.load \"tip pull\"\n  study \"Bracket bending\"\n  region \"region 1\"\n  selector region\n  tolerance 0.001 mm\n  x 250 N\n",text);
 draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&report.created==1&&!report.edited&&!report.deleted);publish(e,draft);
 p=lab_project(e);CHECK(lab_structural_load_count(p)==2);const LabStructuralLoad *added=lab_structural_load_at(p,1);
 CHECK(added->study==study&&added->region==lab_structural_region_at(p,0)->id&&added->selector==2&&added->x==250&&added->y==0&&added->type==0&&added->tolerance==1e-6);
 {const char *b=strstr(all,"structural.load \"load 1\"\n"),*x=strstr(b+1,"\nstructural.");size_t at=x?(size_t)(x+1-all):strlen(all);
  const char *block="structural.load \"load 2\"\n  study \"Bracket bending\"\n  region \"region 1\"\n  selector region\n  tolerance 0.001 mm\n  x 250 N\n";
  want=malloc(strlen(all)+strlen(block)+1);memcpy(want,all,at);strcpy(want+at,block);strcat(want,all+at);expect_text(e,want);free(want);}
 char *shown=lab_readable_format_style(p,LAB_DEPTH_DETAIL,LAB_READABLE_GENERIC);CHECK(shown&&strstr(shown,"structural.load \"load 2\"\n  study \"Bracket bending\"\n  region \"region 1\"\n  selector region\n  tolerance 0.001 mm\n  x 250 N\n"));free(shown);
 CHECK(!lab_undo(e).code);free(changed);
 /* invalid text never reaches the model: a parse error and an error of the model (modes 1..12) */
 uint64_t revision=lab_project_revision(lab_project(e));
 changed=replace_line(text,"  z -1.5 N\n","  z -2 kQ\n");
 CHECK(!lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1);
 printf("an invalid unit: line %u col %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);free(changed);
 changed=replace_line(text,"  z -1.5 N\n","  z -2 kN\n  pressure 3 MPa\n  frobnicate 2\n");
 CHECK(!lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1&&strstr(report.diagnostic[0].message,"frobnicate"));free(changed);
 changed=replace_line(text,"structural.study \"Bracket bending\"\n","structural.study \"Bracket bending\"\n  modes 99\n");
 changed=replace_line(changed,"  z -1.5 N\n","  z -2 kN\n");
 CHECK(!lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count>=1);
 printf("a model error: line %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].message);
 CHECK(lab_project_revision(lab_project(e))==revision&&only_load(lab_project(e))->z==-1.5);free(changed);
 /* a misspelt record type is one diagnostic, its field lines are not reported again; a handle written twice is reported at its second header */
 changed=replace_line(text,"structural.load \"load 1\"\n","structural.lod \"load 1\"\n");
 CHECK(!lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1&&report.diagnostic[0].column==1);
 printf("a misspelt type: line %u col %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);free(changed);
 n=strlen(text)+64;changed=malloc(n);snprintf(changed,n,"%sstructural.study \"Bracket bending\"\n  modes 4\n",text);
 CHECK(!lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1&&strstr(report.diagnostic[0].message,"written twice"));free(changed);
 /* a reference to a record that is not in the text */
 changed=replace_line(text,"  region \"region 1\"\n","  region \"region 7\"\n");
 CHECK(!lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count>=1);printf("an unknown handle: line %u col %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);free(changed);
 /* the detail depth hides the model version: the hidden field keeps its live value */
 CHECK(!strstr(text,"  version "));
 free(text);free(all);lab_editor_destroy(e);
 printf("generic edits: a load magnitude, a rename, a deletion and an addition give exactly the expected records; invalid text changes nothing\n");
}

/* ---- 6. every phrase ---- */
static const char every_phrase[]=
  "# every phrase of step 2\n"
  "part \"Plate\"\n"
  "  width = 100 mm\n"
  "  height = 50 mm\n"
  "  number holes = 2\n"
  "  angle tilt = 0 deg\n"
  "  \"wall_thickness\" = 8 mm\n"
  "  sketch \"Plate profile\" on XY\n"
  "    rectangle (0, 0) size (width, height)\n"
  "    circle (width / 4, height / 2) radius ~2.5 mm\n"
  "    diameter circle 1 = 5 mm\n"
  "  extrude \"Plate body\" from \"Plate profile\" by wall_thickness\n"
  "part \"Fixture\"\n"
  "  plane \"Datum\" on XZ, offset 20 mm\n"
  "  sketch \"Lines\" on \"Datum\"\n"
  "    point (0, 0)\n"
  "    point (10 mm, ~0)\n"
  "    point (10 mm, 10 mm)\n"
  "    line (0, 0) to (~20 mm, ~0)\n"
  "    construction line (0, 0) to (0, 30 mm)\n"
  "    arc (0, 0) radius 5 mm, start 0 deg, sweep 90 deg\n"
  "    polygon point 1, point 2, point 3\n"
  "    horizontal line 1\n"
  "    coincident point 1, line 1\n"
  "    distance line 1 = 20 mm\n"
  "    angle line 2 = 90 deg\n"
  "    perpendicular line 1, line 2\n"
  "    coincident point 2, line 1 end\n"
  "  sketch \"Block profile\" on XY: polygon (0, 0) (10 mm, 0) (10 mm, 10 mm)\n"
  "  extrude \"Block\" from \"Block profile\" by 4 mm, symmetric\n"
  "  linear pattern \"Row\" of \"Block\" along X, count 3, spacing 30 mm\n"
  "  radial pattern \"Ring\" of \"Row\" about Z, count 4, step 90 deg\n"
  "  mirror \"Both\" of \"Ring\" across YZ, offset 0\n"
  "  sketch \"Disc profile\" on XZ: rectangle (5 mm, 0) size (10 mm, 2 mm)\n"
  "  revolve \"Disc\" from \"Disc profile\" by 180 deg, about Z\n"
  "assembly \"Group\"\n"
  "material \"steel\": density 7850 kg/m³, E 210 GPa, ν 0.3\n"
  "  color (0.6, 0.6, 0.6)\n"
  "  reference_temperature 20 °C\n"
  "  provenance \"Synthetic test constants\"\n"
  "material \"foam\": density 30 kg/m³\n"
  "material \"glass\"\n"
  "material \"strength\": E 70 GPa, nu 0.33\n"
  "  reference_temperature 20 °C\n"
  "  provenance \"Strength reference only\"\n"
  "structural.plastic \"plastic 1\"\n"
  "  material \"material 2\"\n"
  "  yield 235 MPa\n"
  "  plastic_limit 0.05\n"
  "static study \"Plate static\": mesh 5 mm, refine 1 time\n"
  "  region \"Plate\" in \"steel\" at 20 °C\n"
  "  fixed left face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  fixed x z start face of \"Plate body\"\n"
  "    tolerance 1e-6 mm\n"
  "  fixed x y side 3 of rectangle 1 of \"Plate body\"\n"
  "    tolerance 1e-6 mm\n"
  "  fixed z side 1 of circle 1 of \"Plate body\"\n"
  "    tolerance 1e-6 mm\n"
  "  fixed side faces of \"Plate body\"\n"
  "    tolerance 1e-6 mm\n"
  "  fixed plane x = 0 mm ± 0.01 mm of \"Plate\"\n"
  "  fixed point (0, 0, 0) mm ± 1 mm of \"Plate\"\n"
  "  fixed box (50, 25, 8) mm ± (1, 1, 1) mm of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  force 2 kN down at top face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  force (1, 2, 3) N at end face of \"Plate body\"\n"
  "    tolerance 1e-6 mm\n"
  "  traction 1 MPa along +x at right face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  pressure 3 MPa on top face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  gravity 9.81 m/s² down on whole region of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  resultant force 10 N up at front face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  convergence \"Plate ladder\": mesh 10 mm, 4 levels, ratio 2, metric 1\n"
  "    duration 1 s\n"
  "    absolute_tolerance 1e-9\n"
  "    relative_tolerance 0.03\n"
  "static study \"Plate shell\": shell\n"
  "  region \"Plate\" in \"steel\" at 20 °C\n"
  "  clamped left face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  moment 5 N·m along -y at right face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  line load (0, 0, -2) N/mm at right face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "modal study \"Plate modes\": 6 modes\n"
  "  region \"Plate\" in \"steel\" at 20 °C\n"
  "  fixed left face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "# requirements\n"
  "ask \"Holds\": von Mises stress ≤ 235 MPa of \"Plate\" from \"Plate static\" with evidence \"Plate ladder\"\n"
  "ask \"Holds with margin\": stress along Y ≤ yield of \"strength\" / 1.5 of \"Plate\" from \"Plate static\"\n"
  "  region box\n"
  "  x0 0 mm\n"
  "  y0 0 mm\n"
  "  z0 0 mm\n"
  "  x1 10 mm\n"
  "  y1 10 mm\n"
  "  z1 8 mm\n"
  "ask \"Stiff\": displacement along Z <= 0.5 mm from \"Plate static\"\n"
  "  region box\n"
  "  x0 0 mm\n"
  "  y0 0 mm\n"
  "  z0 0 mm\n"
  "  x1 10 mm\n"
  "  y1 10 mm\n"
  "  z1 8 mm\n"
  "ask \"Light\": mass at most 900 g of \"Plate\"\n"
  "ask \"Not resonant\": frequency ≥ 100 Hz from \"Plate modes\"\n";
/* the same model with other spellings the parser accepts: a kind word where it is implied, <= and at least, nu, +-, up, along +z, a vector, the
   semantic form of a face the formatter names by its orientation, a two-line sketch, typed references, a generic block among the phrases */
static LabEditor *build(const char *text,const char *what){
 LabEditor *e=lab_editor_create();CHECK(e);LabReadableReport report;LabEditor *draft=lab_readable_apply(e,text,LAB_DEPTH_DETAIL,&report);
 if(!draft){fprintf(stderr,"%s does not build:\n",what);print_diagnostics(&report);exit(1);}
 publish(e,draft);return e;
}
static size_t index_named(const LabProject *p,const char *record,const char *name){
 const AgentRecord *r=lab_agent_record(record);CHECK(r);
 for(size_t i=0;i<r->count(p);i++){char h[160];CHECK(lab_readable_handle(p,record,i,h,sizeof h));if(!strcmp(h,name))return i;}
 fprintf(stderr,"no %s \"%s\"\n",record,name);exit(1);
}
static LabId id_named(const LabProject *p,const char *record,const char *name){return *(const LabId*)lab_agent_record(record)->at(p,index_named(p,record,name));}
static void test_phrases(void){
 LabEditor *e=build(every_phrase,"the text with every phrase");const LabProject *p=lab_project(e);
 /* parameters: the kind a word states or the expression implies */
 CHECK(lab_parameter_at(p,index_named(p,"parameter","holes"))->kind==LAB_SCALAR&&lab_parameter_at(p,index_named(p,"parameter","tilt"))->kind==LAB_ANGLE);
 CHECK(lab_parameter_at(p,index_named(p,"parameter","wall_thickness"))->kind==LAB_LENGTH&&!strcmp(lab_parameter_at(p,index_named(p,"parameter","width"))->expression,"100 mm"));
 /* sketches, elements, constraints */
 LabId plate_profile=id_named(p,"feature","Plate profile"),lines=id_named(p,"feature","Lines"),datum=id_named(p,"feature","Datum"),block=id_named(p,"feature","Block profile");
 const LabFeature *f=lab_feature(p,datum);CHECK(f->type==LAB_FEATURE_PLANE&&f->plane==LAB_XZ&&!strcmp(f->expression[0],"20 mm"));
 f=lab_feature(p,lines);CHECK(f->type==LAB_FEATURE_SKETCH&&f->reference==datum);
 const LabSketchElement *rect=NULL,*circle=NULL,*line[2]={0},*arc=NULL,*poly[2]={0},*point[6]={0};size_t points=0,polys=0,line_count=0;
 for(size_t i=0;i<lab_element_count(p);i++){
  const LabSketchElement *v=lab_element_at(p,i);
  if(v->sketch==plate_profile&&v->type==LAB_SKETCH_RECTANGLE)rect=v;
  if(v->sketch==plate_profile&&v->type==LAB_SKETCH_CIRCLE)circle=v;
  if(v->sketch==lines&&v->type==LAB_SKETCH_LINE&&line_count<2)line[line_count++]=v;
  if(v->sketch==lines&&v->type==LAB_SKETCH_ARC)arc=v;
  if(v->type==LAB_SKETCH_POLYGON&&polys<2)poly[polys++]=v;
  if(v->type==LAB_SKETCH_POINT&&points<6)point[points++]=v;
 }
 CHECK(rect&&rect->fixed_mask==15&&!strcmp(rect->expression[2],"width")&&!strcmp(rect->expression[3],"height"));
 CHECK(circle&&circle->fixed_mask==3&&!strcmp(circle->expression[2],"2.5 mm"));   /* `radius ~2.5 mm`: the radius is solved, from 2.5 mm */
 CHECK(line_count==2&&line[0]->fixed_mask==3&&!line[0]->construction&&line[1]->construction&&line[1]->fixed_mask==15);
 CHECK(arc&&arc->fixed_mask==31&&!strcmp(arc->expression[4],"90 deg"));
 CHECK(points==6&&point[1]->fixed_mask==1&&polys==2&&poly[0]->point_count==3&&poly[0]->points[0]==point[0]->id&&poly[0]->points[2]==point[2]->id);
 CHECK(poly[1]->sketch==block&&poly[1]->points[0]==point[3]->id&&poly[1]->points[2]==point[5]->id&&point[3]->sketch==block);   /* inline points, then their polygon */
 size_t constraints=0;const LabSketchConstraint *end_point=NULL;
 for(size_t i=0;i<lab_constraint_count(p);i++){const LabSketchConstraint *c=lab_constraint_at(p,i);if(c->sketch==lines)constraints++;if(c->b_point)end_point=c;}
 CHECK(constraints==6&&end_point&&end_point->type==LAB_COINCIDENT&&end_point->a==point[1]->id&&end_point->b==line[0]->id);
 /* features */
 f=lab_feature(p,id_named(p,"feature","Block"));CHECK(f->type==LAB_FEATURE_EXTRUDE&&f->symmetric&&f->input==block&&!strcmp(f->expression[0],"4 mm"));
 f=lab_feature(p,id_named(p,"feature","Row"));CHECK(f->type==LAB_FEATURE_LINEAR&&f->axis==LAB_AXIS_X&&!strcmp(f->expression[0],"3")&&!strcmp(f->expression[1],"30 mm"));
 f=lab_feature(p,id_named(p,"feature","Ring"));CHECK(f->type==LAB_FEATURE_RADIAL&&f->axis==LAB_AXIS_Z&&!strcmp(f->expression[1],"90 deg"));
 f=lab_feature(p,id_named(p,"feature","Both"));CHECK(f->type==LAB_FEATURE_MIRROR&&f->plane==LAB_YZ&&!strcmp(f->expression[0],"0"));
 f=lab_feature(p,id_named(p,"feature","Disc"));CHECK(f->type==LAB_FEATURE_REVOLVE&&f->axis==LAB_AXIS_Z&&!strcmp(f->expression[0],"180 deg"));
 CHECK(lab_entity_at(p,index_named(p,"entity","Group"))->type==LAB_ASSEMBLY);
 /* materials: steel with its structural constants on its line, foam without, glass a bare header */
 CHECK(lab_material_at(p,index_named(p,"material","steel"))->density==7850&&lab_material_at(p,index_named(p,"material","foam"))->density==30&&lab_material_at(p,index_named(p,"material","glass"))->density==1000);
 CHECK(lab_structural_material_count(p)==2);const LabStructuralMaterial *steel=lab_structural_material_at(p,0);
 CHECK(steel->material==id_named(p,"material","steel")&&steel->young==210e9&&steel->poisson==0.3&&steel->reference_temperature==293.15);
 /* the study, its supports and loads: every selector, every load type */
 const LabStructuralStudy *study=lab_structural_study_at(p,0);CHECK(study->type==0&&study->size==0.005&&study->refinement==1);
 CHECK(lab_structural_study_at(p,1)->idealization==2&&lab_structural_study_at(p,2)->type==1&&lab_structural_study_at(p,2)->modes==6);
 LabId body=id_named(p,"feature","Plate body");
 const LabStructuralBC *bc=lab_structural_bc_at(p,0);CHECK(bc->selector==0&&bc->generator==body&&bc->role==2&&bc->element==rect->id&&bc->side==3&&bc->mask==7&&bc->tolerance==1e-9);   /* left face: side 4 of the rectangle */
 bc=lab_structural_bc_at(p,1);CHECK(bc->role==0&&!bc->element&&!bc->side&&bc->mask==5);                       /* fixed x z start face */
 bc=lab_structural_bc_at(p,2);CHECK(bc->role==2&&bc->element==rect->id&&bc->side==2&&bc->mask==3);             /* side 3 of rectangle 1 */
 bc=lab_structural_bc_at(p,3);CHECK(bc->role==2&&bc->element==circle->id&&bc->side==0&&bc->mask==4);           /* side 1 of circle 1 */
 bc=lab_structural_bc_at(p,4);CHECK(bc->role==2&&!bc->element&&!bc->side);                                     /* side faces */
 bc=lab_structural_bc_at(p,5);CHECK(bc->selector==1&&bc->axis==0&&bc->coordinate==0&&bc->tolerance==1e-5);
 bc=lab_structural_bc_at(p,6);CHECK(bc->selector==3&&bc->px==0&&bc->tolerance==1e-3);
 bc=lab_structural_bc_at(p,7);CHECK(bc->selector==4&&bc->px==0.05&&bc->py==0.025&&bc->pz==0.008&&bc->hx==0.001&&bc->hz==0.001);
 CHECK(lab_structural_bc_at(p,8)->mask==63);                                                                    /* clamped */
 const LabStructuralLoad *load=lab_structural_load_at(p,0);CHECK(load->type==0&&load->z==-2000&&load->x==0&&load->role==1&&load->generator==body);
 load=lab_structural_load_at(p,1);CHECK(load->x==1&&load->y==2&&load->z==3&&load->role==1);
 load=lab_structural_load_at(p,2);CHECK(load->type==1&&load->x==1e6&&load->role==2&&load->side==1);            /* right face: side 2 of the rectangle */
 load=lab_structural_load_at(p,3);CHECK(load->type==2&&load->pressure==3e6);
 load=lab_structural_load_at(p,4);CHECK(load->type==3&&load->selector==2&&load->z==-9.81);
 load=lab_structural_load_at(p,5);CHECK(load->type==6&&load->z==10&&load->role==2&&load->side==0);            /* front face: side 1 */
 load=lab_structural_load_at(p,6);CHECK(load->type==4&&load->y==-5);load=lab_structural_load_at(p,7);CHECK(load->type==5&&load->z==-2000);
 const LabVerificationDefinition *ladder=NULL;for(size_t i=0;i<lab_verification_study_count(p);i++)ladder=lab_verification_study_at(p,i);
 CHECK(ladder&&ladder->target==study->id&&ladder->kind==0&&ladder->initial==0.01&&ladder->levels==4&&ladder->ratio==2&&ladder->metric==1);
 /* questions */
 const LabRequirement *q=lab_requirement_at(p,0);CHECK(q->quantity==0&&q->qualifier==2&&q->limit==235e6&&!strcmp(q->unit,"MPa")&&q->count==1&&q->study[0]==study->id&&q->evidence[0]==ladder->id);
 q=lab_requirement_at(p,1);CHECK(q->qualifier==0&&q->axis==1&&q->limit_source==1&&q->limit_material==lab_structural_material_at(p,1)->id&&q->limit_property==1&&q->safety_factor==1.5&&!q->unit[0]&&q->region==1&&q->x1==0.01);
 q=lab_requirement_at(p,2);CHECK(q->quantity==1&&q->qualifier==3&&q->limit==5e-4&&!strcmp(q->unit,"mm"));
 q=lab_requirement_at(p,3);CHECK(q->quantity==5&&q->limit==0.9&&!strcmp(q->unit,"g")&&q->target==id_named(p,"entity","Plate")&&!q->count);
 q=lab_requirement_at(p,4);CHECK(q->quantity==3&&q->sense==1&&q->limit==100&&!strcmp(q->unit,"Hz"));
 /* the text the formatter writes of it: a fixpoint, an empty difference, and the same records as its generic text (both styles round trip) */
 char *canonical=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(canonical);LabReadableReport report;LabEditor *draft=lab_readable_apply(e,canonical,LAB_DEPTH_DETAIL,&report);
 CHECK(draft&&!report.created&&!report.edited&&!report.deleted);lab_editor_destroy(draft);
 LabEditor *again=build(canonical,"the formatted text");char *twice=lab_readable_format(lab_project(again),LAB_DEPTH_DETAIL);CHECK(twice&&!strcmp(canonical,twice));
 CHECK(equal_project("every phrase",p,lab_project(again)));free(twice);lab_editor_destroy(again);
 printf("phrases: a text with every phrase builds the expected records; the formatter writes it canonically (excerpt):\n%.*s",(int)(strstr(canonical,"  convergence")-strstr(canonical,"static study \"Plate static\"")),strstr(canonical,"static study \"Plate static\""));
 round_trip("every phrase",e);
 /* other spellings, the same records */
 char *other=replace_all(every_phrase,"  holes = 2\n","  number holes = 2\n");char *step;
#define SWAP(a,b) do{step=replace_line(other,a,b);free(other);other=step;}while(0)
 SWAP("  fixed left face of \"Plate\"\n","  fixed x y z side 4 of rectangle 1 of \"Plate body\"\n");
 SWAP("  force 2 kN down at top face of \"Plate\"\n","  force (0, 0, -2) kN on end face of \"Plate body\"\n");
 SWAP("  traction 1 MPa along +x at right face of \"Plate\"\n","  traction 1000 kPa along x at side 2 of rectangle 1 of \"Plate body\"\n");
 SWAP("  resultant force 10 N up at front face of \"Plate\"\n","  resultant force 10 N along +z at front face of entity \"Plate\"\n");
 SWAP("  fixed plane x = 0 mm \xC2\xB1 0.01 mm of \"Plate\"\n","  fixed plane x = 0 m +- 10 \xC2\xB5m of \"Plate\"\n");
 SWAP("material \"strength\": E 70 GPa, nu 0.33\n","material \"strength\": E 70000 MPa, \xCE\xBD 0.33\n");
 SWAP("  sketch \"Disc profile\" on XZ: rectangle (5 mm, 0) size (10 mm, 2 mm)\n","  sketch \"Disc profile\" on XZ\n    rectangle (5 mm, 0) size (10 mm, 2 mm)\n");
 SWAP("ask \"Not resonant\": frequency \xE2\x89\xA5 100 Hz from \"Plate modes\"\n","ask \"Not resonant\": natural frequency at least 0.1 kHz from structural.study \"Plate modes\"\n  unit \"Hz\"\n");
 SWAP("ask \"Light\": mass at most 900 g of \"Plate\"\n","ask \"Light\": mass <= 0.9 kg of \"Plate\"\n  unit \"g\"\n");
 SWAP("  region \"Plate\" in \"steel\" at 20 \xC2\xB0""C\n","  structural.region \"region 1\"\n    study \"Plate static\"\n    part \"Plate\"\n    material \"material 1\"\n    temperature 293.15 K\n");
#undef SWAP
 LabEditor *spelled=build(other,"the text with other spellings");
 CHECK(equal_project("other spellings",p,lab_project(spelled)));
 char *respelled=lab_readable_format(lab_project(spelled),LAB_DEPTH_DETAIL);CHECK(respelled&&!strcmp(respelled,canonical));
 printf("phrases: other spellings (kind words, vectors, <=, at least, +-, nu, units, the semantic form of a face, a two-line sketch, typed references, a generic region among the phrases) build the same records and the same text\n");
 free(respelled);free(other);lab_editor_destroy(spelled);
 /* diagnostics of phrases: where, and nothing applied */
 static const struct {const char *from,*to,*says;} wrong[]={
  {"  force 2 kN down at top face of \"Plate\"\n","  force 2 kQ down at top face of \"Plate\"\n","not a unit of force"},
  {"  fixed side faces of \"Plate body\"\n","  fixed side faces of \"Plate profil\"\n","is not a feature"},
  {"    diameter circle 1 = 5 mm\n","    diameter circle 3 = 5 mm\n","no circle 3"},
  {"  extrude \"Plate body\" from \"Plate profile\" by wall_thickness\n","  extrude \"Plate body\" frm \"Plate profile\" by wall_thickness\n","unexpected"},
  {"static study \"Plate static\": T10, mesh 5 mm, refine 1 time\n","static studdy \"Plate static\": T10, mesh 5 mm, refine 1 time\n","unknown record type or phrase"},
 };
 for(size_t i=0;i<sizeof wrong/sizeof *wrong;i++){
  char *bad=replace_line(canonical,wrong[i].from,wrong[i].to);uint64_t revision=lab_project_revision(p);
  CHECK(!lab_readable_apply(e,bad,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count>=1&&strstr(report.diagnostic[0].message,wrong[i].says)&&lab_project_revision(p)==revision);
  const char *shown=wrong[i].to+strspn(wrong[i].to," ");printf("  `%.*s`: line %u col %u: %s\n",(int)strcspn(shown,"\n"),shown,report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);
  free(bad);
 }
 free(canonical);lab_editor_destroy(e);
}

/* ---- 7. face names ---- */
static void support_on(LabEditor *e,const char *text,const char *face,const char *want_line,LabSurfaceRole role,LabId element,unsigned side){
 char line[200];snprintf(line,sizeof line,"  fixed %s\n    tolerance 1e-6 mm\n",face);
 char *changed=replace_line(text,"  fixed plane y = 50 mm \xC2\xB1 1e-6 mm of \"L mounting bracket\"\n",line);LabReadableReport report;
 LabEditor *draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.edited==1);
 const LabStructuralBC *bc=lab_structural_bc_at(lab_project(draft),0);const LabProject *p=lab_project(draft);
 CHECK(bc->selector==0&&bc->generator==id_named(p,"feature","Bracket thickness")&&bc->role==role&&bc->element==element&&bc->side==side);
 char *now=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(now);snprintf(line,sizeof line,"  fixed %s\n",want_line);
 if(!strstr(now,line)){fprintf(stderr,"after `%s` the text should have `%s`:\n%s\n",face,want_line,now);exit(1);}
 free(now);lab_editor_destroy(draft);free(changed);
}
static void test_faces(void){
 LabEditor *e=run_script("examples/structural-l-bracket.labscript");CHECK(e);const LabProject *p=lab_project(e);
 char *text=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(text);LabId polygon=0;
 for(size_t i=0;i<lab_element_count(p);i++)if(lab_element_at(p,i)->type==LAB_SKETCH_POLYGON)polygon=lab_element_at(p,i)->id;
 /* the L profile on XY extruded along +z: bottom (start), top (end), front (side 1, y = 0) and left (side 6, x = 0) are unique; right (sides 2 and 4)
    and back (sides 3 and 5) are not */
 support_on(e,text,"bottom face of \"L mounting bracket\"","bottom face of \"L mounting bracket\"",LAB_SURFACE_START,0,0);
 support_on(e,text,"top face of \"L mounting bracket\"","top face of \"L mounting bracket\"",LAB_SURFACE_END,0,0);
 support_on(e,text,"front face of \"L mounting bracket\"","front face of \"L mounting bracket\"",LAB_SURFACE_SIDE,polygon,0);
 support_on(e,text,"left face of \"L mounting bracket\"","left face of \"L mounting bracket\"",LAB_SURFACE_SIDE,polygon,5);
 support_on(e,text,"start face of \"Bracket thickness\"","bottom face of \"L mounting bracket\"",LAB_SURFACE_START,0,0);   /* the semantic form, written back by its name */
 support_on(e,text,"side 2 of \"Bracket thickness\"","side 2 of \"Bracket thickness\"",LAB_SURFACE_SIDE,polygon,1);         /* a right face: no name of its own */
 support_on(e,text,"side 5 of polygon 1 of \"Bracket thickness\"","side 5 of \"Bracket thickness\"",LAB_SURFACE_SIDE,polygon,4);
 LabReadableReport report;uint64_t revision=lab_project_revision(p);
 char *ambiguous=replace_line(text,"  fixed plane y = 50 mm \xC2\xB1 1e-6 mm of \"L mounting bracket\"\n","  fixed right face of \"L mounting bracket\"\n    tolerance 1e-6 mm\n");
 CHECK(!lab_readable_apply(e,ambiguous,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1&&strstr(report.diagnostic[0].message,"ambiguous")&&lab_project_revision(p)==revision);
 printf("faces: L bracket: bottom, top, front, left named; `right face`: line %u col %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);
 free(ambiguous);free(text);lab_editor_destroy(e);
 /* a name the text makes ambiguous: a second extrude of the same section in the same edit; nothing is applied */
 e=run_script("examples/structural-bracket.labscript");CHECK(e);p=lab_project(e);text=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(text&&strstr(text,"  fixed left face of \"Load bracket\"\n")&&strstr(text,"  force 1.5 N down at right face of \"Load bracket\"\n"));
 char *stub=replace_line(text,"  extrude \"Bracket arm\" from \"Bracket section\" by 150 mm\n","  extrude \"Bracket arm\" from \"Bracket section\" by 150 mm\n  extrude \"Stub\" from \"Bracket section\" by 20 mm\n");revision=lab_project_revision(p);
 CHECK(!lab_readable_apply(e,stub,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==2&&strstr(report.diagnostic[0].message,"ambiguous")&&lab_project_revision(p)==revision);
 printf("faces: a second extrude in the same edit: line %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].message);
 /* written in the semantic form, the same edit applies */
 char *semantic=replace_line(stub,"  fixed left face of \"Load bracket\"\n","  fixed start face of \"Bracket arm\"\n");char *both=replace_line(semantic,"  force 1.5 N down at right face of \"Load bracket\"\n","  force 1.5 N down at end face of \"Bracket arm\"\n");
 LabEditor *draft=lab_readable_apply(e,both,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.created==1&&!report.edited&&!report.deleted);lab_editor_destroy(draft);
 free(semantic);free(both);free(stub);
 /* the same change made through the API: the formatter no longer finds one left face and writes the semantic form, which round-trips */
 LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=id_named(p,"entity","Load bracket"),.input=id_named(p,"feature","Bracket section"),.type=LAB_FEATURE_EXTRUDE,.version=1}};
 strcpy(c.feature.name,"Stub");strcpy(c.feature.expression[0],"20 mm");CHECK(!lab_apply(e,&c).code);free(text);
 text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text&&strstr(text,"  fixed start face of \"Bracket arm\"\n")&&strstr(text,"  force 1.5 N down at end face of \"Bracket arm\"\n")&&!strstr(text,"left face"));
 printf("faces: the same extrude added through the API: the text says `fixed start face of \"Bracket arm\"`\n");
 round_trip("structural-bracket + a second extrude",e);free(text);lab_editor_destroy(e);
 /* a rotated part: the wheels of the rover turn their flat sides to the back and the front of the world */
 e=run_script("examples/two-wheel-rover.labscript");CHECK(e);p=lab_project(e);
 LabCadCache *cache=lab_cad_cache_create();CHECK(cache&&!lab_cad_update(cache,p).code);LabNamedFace *faces;size_t count;
 CHECK(!lab_part_faces(cache,p,id_named(p,"entity","LeftWheel"),&faces,&count).code&&count==3);
 CHECK(lab_face_by_orientation(faces,count,LAB_FACE_BACK)>=0&&lab_face_by_orientation(faces,count,LAB_FACE_FRONT)>=0&&lab_face_by_orientation(faces,count,LAB_FACE_TOP)==-1);
 free(faces);lab_cad_cache_destroy(cache);lab_editor_destroy(e);
 printf("faces: the rotated wheels of the rover: their flat sides are named back and front in the world frame\n");
}

/* ---- 7b. v0.1 corners and Booleans: fillet/chamfer constraints (a rectangle corner, a polygon point, two line ends) and union/cut/intersect;
   a support on a fillet face and on a hole wall a cut made (their element is the fillet constraint, the hole's circle) ---- */
static const char corner_phrases[]=
  "part \"Plate\"\n"
  "  sketch \"Plate profile\" on XY\n"
  "    rectangle (0, 0) size (100 mm, 50 mm)\n"
  "    fillet rectangle 1 corner 3 = 5 mm\n"
  "    chamfer rectangle 1 corner 1 = 2 mm\n"
  "  extrude \"Plate\" from \"Plate profile\" by 10 mm\n"
  "  sketch \"Hole profile\" on XY: circle (50 mm, 25 mm) radius 5 mm\n"
  "  extrude \"Hole\" from \"Hole profile\" by 10 mm\n"
  "  cut \"Drilled plate\" of \"Plate\" with \"Hole\"\n"
  "part \"Bracket\"\n"
  "  sketch \"L profile\" on XY\n"
  "    polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)\n"
  "    fillet point 4 = 5 mm\n"
  "    chamfer point 2 = 2 mm\n"
  "  extrude \"L\" from \"L profile\" by 5 mm\n"
  "  sketch \"Foot\" on XY: rectangle (80 mm, 0) size (40 mm, 30 mm)\n"
  "  extrude \"Foot block\" from \"Foot\" by 5 mm\n"
  "  union \"L with foot\" of \"L\" with \"Foot block\"\n"
  "part \"Wedge\"\n"
  "  sketch \"Lines\" on XY\n"
  "    line (0, 0) to (40 mm, 0)\n"
  "    line (40 mm, 0) to (0, 30 mm)\n"
  "    line (0, 30 mm) to (0, 0)\n"
  "    fillet line 1 end, line 2 = 3 mm\n"
  "  extrude \"Wedge body\" from \"Lines\" by 4 mm\n"
  "  sketch \"Window\" on XY: rectangle (10 mm, 0) size (40 mm, 10 mm)\n"
  "  extrude \"Window block\" from \"Window\" by 4 mm\n"
  "  intersect \"Wedge foot\" of \"Wedge body\" with \"Window block\"\n"
  "material \"steel\": density 7850 kg/m³, E 210 GPa, ν 0.3\n"
  "  reference_temperature 20 °C\n"
  "  provenance \"Synthetic test constants\"\n"
  "static study \"Plate pull\": mesh 10 mm\n"
  "  region \"Plate\" in \"steel\" at 20 °C\n"
  "  fixed left face of \"Plate\"\n"
  "    tolerance 1e-6 mm\n"
  "  force 1 kN along +x at side 2 of \"Plate\"\n"
  "    tolerance 1e-6 mm\n";
static void test_corners_and_booleans(void){
 LabEditor *e=build(corner_phrases,"the text with corners and Booleans");const LabProject *p=lab_project(e);
 LabId plate_profile=id_named(p,"feature","Plate profile"),l_profile=id_named(p,"feature","L profile"),lines=id_named(p,"feature","Lines");
 const LabSketchConstraint *fillet=NULL,*chamfer=NULL,*l_fillet=NULL,*l_chamfer=NULL,*two=NULL;
 for(size_t i=0;i<lab_constraint_count(p);i++){const LabSketchConstraint *c=lab_constraint_at(p,i);
  if(c->sketch==plate_profile)*(c->type==LAB_FILLET?&fillet:&chamfer)=c;if(c->sketch==l_profile)*(c->type==LAB_FILLET?&l_fillet:&l_chamfer)=c;if(c->sketch==lines)two=c;}
 CHECK(fillet&&fillet->a_point==2&&!fillet->b&&!strcmp(fillet->expression,"5 mm")&&lab_element(p,fillet->a)->type==LAB_SKETCH_RECTANGLE);
 CHECK(chamfer&&chamfer->type==LAB_CHAMFER&&chamfer->a_point==0&&!strcmp(chamfer->expression,"2 mm"));
 CHECK(l_fillet&&lab_element(p,l_fillet->a)->type==LAB_SKETCH_POINT&&!strcmp(lab_element(p,l_fillet->a)->expression[0],"10 mm")&&l_chamfer&&!strcmp(lab_element(p,l_chamfer->a)->expression[0],"100 mm"));
 CHECK(two&&two->type==LAB_FILLET&&two->a_point==1&&two->b&&two->b_point==0&&lab_element(p,two->b)->type==LAB_SKETCH_LINE);
 const LabFeature *cut=lab_feature(p,id_named(p,"feature","Drilled plate")),*uni=lab_feature(p,id_named(p,"feature","L with foot")),*inter=lab_feature(p,id_named(p,"feature","Wedge foot"));
 CHECK(cut->type==LAB_FEATURE_CUT&&cut->input==id_named(p,"feature","Plate")&&cut->reference==id_named(p,"feature","Hole"));
 CHECK(uni->type==LAB_FEATURE_UNION&&uni->input==id_named(p,"feature","L")&&uni->reference==id_named(p,"feature","Foot block"));
 CHECK(inter->type==LAB_FEATURE_INTERSECT&&inter->input==id_named(p,"feature","Wedge body")&&inter->reference==id_named(p,"feature","Window block"));
 LabCadCache *cache=lab_cad_cache_create();CHECK(cache&&!lab_cad_update(cache,p).code);
 for(const LabFeature *const *f=(const LabFeature*const[]){cut,uni,inter,NULL};*f;f++){const LabEvaluatedFeature *v=lab_cad_feature(cache,(*f)->id);if(v->status.code)fprintf(stderr,"%s: %s\n",(*f)->name,v->status.message);CHECK(!v->status.code&&v->body_count==1);}
 /* the support stays on the plate's left face and the load on its side 2 after the cut (generator: the extrude "Plate") */
 const LabStructuralBC *bc=lab_structural_bc_at(p,0);CHECK(bc->generator==cut->input&&bc->role==LAB_SURFACE_SIDE&&bc->side==3);
 /* a support on the fillet face (its element is the fillet constraint) and one on the hole wall (the hole's circle, generator the plate), made through the API */
 LabStructuralBC on_fillet=*bc;on_fillet.id=0;on_fillet.element=fillet->id;on_fillet.side=0;LabCommand c={.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=on_fillet};CHECK(!lab_apply(e,&c).code);
 LabStructuralBC on_wall=*bc;on_wall.id=0;on_wall.side=0;on_wall.mask=4;for(size_t i=0;i<lab_element_count(p);i++)if(lab_element_at(p,i)->type==LAB_SKETCH_CIRCLE&&lab_element_at(p,i)->sketch==id_named(p,"feature","Hole profile"))on_wall.element=lab_element_at(p,i)->id;
 c=(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=on_wall};CHECK(on_wall.element&&!lab_apply(e,&c).code);
 lab_cad_cache_destroy(cache);
 /* the formatter writes every phrase back as it was, and the two supports as `side 1 of fillet 1 of "Plate"` and `side 1 of "Hole" in "Plate"` */
 char *canonical=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(canonical);
 static const char *const lines_written[]={"    fillet rectangle 1 corner 3 = 5 mm\n","    chamfer rectangle 1 corner 1 = 2 mm\n","  cut \"Drilled plate\" of \"Plate\" with \"Hole\"\n",
  "    fillet point 4 = 5 mm\n","    chamfer point 2 = 2 mm\n","  union \"L with foot\" of \"L\" with \"Foot block\"\n","    fillet line 1 end, line 2 = 3 mm\n",
  "  intersect \"Wedge foot\" of \"Wedge body\" with \"Window block\"\n","  fixed left face of \"Plate\"\n","  force 1 kN along +x at right face of \"Plate\"\n",   /* side 2 of the cut plate is its only +x face */
  "  fixed side 1 of fillet 1 of \"Plate\"\n","  fixed z side 1 of \"Hole\" in \"Plate\"\n"};
 for(size_t i=0;i<sizeof lines_written/sizeof *lines_written;i++)if(!strstr(canonical,lines_written[i])){fprintf(stderr,"the formatted text lacks `%s`:\n%s\n",lines_written[i],canonical);exit(1);}
 LabReadableReport report;LabEditor *draft=lab_readable_apply(e,canonical,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&!report.created&&!report.edited&&!report.deleted);lab_editor_destroy(draft);
 LabEditor *again=build(canonical,"the formatted corners and Booleans");char *twice=lab_readable_format(lab_project(again),LAB_DEPTH_DETAIL);CHECK(twice&&!strcmp(canonical,twice));
 CHECK(equal_project("corners and Booleans",p,lab_project(again)));free(twice);lab_editor_destroy(again);
 printf("corners and Booleans: fillet rectangle 1 corner 3, chamfer point 2, fillet line 1 end, line 2, cut/union/intersect \"name\" of \"A\" with \"B\", supports `side 1 of fillet 1 of \"Plate\"` and `side 1 of \"Hole\" in \"Plate\"`: built, formatted back exactly, a fixpoint\n");
 round_trip("corners and Booleans",e);
 /* diagnostics: a Boolean without its second body, a corner on a constraint that is not a fillet or chamfer, a fifth rectangle corner */
 static const struct {const char *from,*to,*says;} wrong[]={
  {"  cut \"Drilled plate\" of \"Plate\" with \"Hole\"\n","  cut \"Drilled plate\" of \"Plate\"\n","expected with"},
  {"    chamfer rectangle 1 corner 1 = 2 mm\n","    distance rectangle 1 corner 1 = 2 mm\n","fillet or chamfer only"},
  {"    fillet rectangle 1 corner 3 = 5 mm\n","    fillet rectangle 1 corner 5 = 5 mm\n","corners 1 to 4"},
  {"  fixed side 1 of fillet 1 of \"Plate\"\n","  fixed side 2 of fillet 1 of \"Plate\"\n","makes one face"},
  {"  fixed side 1 of fillet 1 of \"Plate\"\n","  fixed side 1 of fillet 2 of \"Plate\"\n","has no fillet 2"},
 };
 for(size_t i=0;i<sizeof wrong/sizeof *wrong;i++){
  char *bad=replace_line(canonical,wrong[i].from,wrong[i].to);uint64_t revision=lab_project_revision(p);
  if(lab_readable_apply(e,bad,LAB_DEPTH_DETAIL,&report)||!report.diagnostic_count||!strstr(report.diagnostic[0].message,wrong[i].says)){fprintf(stderr,"expected a diagnostic saying \"%s\"\n",wrong[i].says);print_diagnostics(&report);exit(1);}
  CHECK(lab_project_revision(p)==revision);
  const char *shown=wrong[i].to+strspn(wrong[i].to," ");printf("  `%.*s`: line %u col %u: %s\n",(int)strcspn(shown,"\n"),shown,report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);
  free(bad);
 }
 free(canonical);lab_editor_destroy(e);
 /* a flat wall a cut made shares an orientation with a side of the plate: the name is ambiguous and the diagnostic names the wall by its tool */
 static const char square[]=
  "part \"Square\"\n"
  "  sketch \"Square profile\" on XY: rectangle (0, 0) size (100 mm, 50 mm)\n"
  "  extrude \"Square\" from \"Square profile\" by 10 mm\n"
  "  sketch \"Square hole profile\" on XY: rectangle (40 mm, 15 mm) size (20 mm, 20 mm)\n"
  "  extrude \"Square hole\" from \"Square hole profile\" by 10 mm\n"
  "  cut \"Holed square\" of \"Square\" with \"Square hole\"\n"
  "material \"steel\": density 7850 kg/m³, E 210 GPa, ν 0.3\n"
  "  reference_temperature 20 °C\n"
  "  provenance \"Synthetic test constants\"\n"
  "static study \"Square pull\"\n"
  "  region \"Square\" in \"steel\" at 20 °C\n"
  "  fixed right face of \"Square\"\n"
  "    tolerance 1e-6 mm\n";
 LabEditor *fresh_square=lab_editor_create();CHECK(fresh_square);
 CHECK(!lab_readable_apply(fresh_square,square,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count==1&&strstr(report.diagnostic[0].message,"ambiguous")&&strstr(report.diagnostic[0].message,"side 4 of \"Square hole\" in \"Square\""));
 printf("  `fixed right face of \"Square\"` with a square hole cut: line %u: %s\n",report.diagnostic[0].line,report.diagnostic[0].message);
 char *named_wall=replace_line(square,"  fixed right face of \"Square\"\n","  fixed side 4 of \"Square hole\" in \"Square\"\n");
 LabEditor *wall_draft=lab_readable_apply(fresh_square,named_wall,LAB_DEPTH_DETAIL,&report);if(!wall_draft)print_diagnostics(&report);CHECK(wall_draft);
 const LabStructuralBC *wall=lab_structural_bc_at(lab_project(wall_draft),0);const LabProject *dp=lab_project(wall_draft);
 CHECK(wall->generator==id_named(dp,"feature","Square")&&lab_element(dp,wall->element)->sketch==id_named(dp,"feature","Square hole profile")&&wall->side==3&&wall->role==LAB_SURFACE_SIDE);
 lab_editor_destroy(wall_draft);free(named_wall);lab_editor_destroy(fresh_square);
 puts("  `fixed side 4 of \"Square hole\" in \"Square\"`: the wall of the hole, generator the plate extrude, element the hole's rectangle");
}

/* ---- 8. edits in phrased form ---- */
static void phrased_edit(LabEditor *e,const char *text,const char *all,const char *from,const char *to,const char *what){
 char *changed=replace_line(text,from,to);LabReadableReport report;
 LabEditor *draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&report.edited==1&&!report.created&&!report.deleted);publish(e,draft);
 char *want=replace_line(all,from,to);expect_text(e,want);free(want);   /* the whole text is the text before with exactly that line changed */
 const char *a=from+strspn(from," "),*b=to+strspn(to," ");printf("  %-27s `%.*s` -> `%.*s`\n",what,(int)strcspn(a,"\n"),a,(int)strcspn(b,"\n"),b);
 free(changed);
}
static void test_phrase_edits(void){
 expected_style=LAB_READABLE_PHRASED;
 LabEditor *e=run_script("examples/structural-bracket.labscript");CHECK(e);const LabProject *p=lab_project(e);
 char *text=lab_readable_format(p,LAB_DEPTH_DETAIL),*all=lab_readable_format(p,LAB_DEPTH_ALL);CHECK(text&&all);
 LabStructuralLoad load=*lab_structural_load_at(p,0);LabStructuralBC bc=*lab_structural_bc_at(p,0);LabParameter thickness=*lab_parameter_at(p,0);
 printf("edits in phrased form, examples/structural-bracket.labscript and tests/fixtures/task/strip.lab:\n");
 phrased_edit(e,text,all,"  thickness = 15 mm\n","  thickness = 12 mm\n","a dimension:");
 p=lab_project(e);CHECK(lab_parameter_at(p,0)->id==thickness.id&&!strcmp(lab_parameter_at(p,0)->expression,"12 mm"));CHECK(!lab_undo(e).code);
 phrased_edit(e,text,all,"  force 1.5 N down at right face of \"Load bracket\"\n","  force 2 kN down at right face of \"Load bracket\"\n","a load magnitude:");
 p=lab_project(e);LabStructuralLoad after=*lab_structural_load_at(p,0);CHECK(after.id==load.id&&after.z==-2000);after.z=load.z;CHECK(!memcmp(&after,&load,sizeof after));CHECK(!lab_undo(e).code);
 phrased_edit(e,text,all,"  fixed left face of \"Load bracket\"\n","  fixed right face of \"Load bracket\"\n","a support face:");
 p=lab_project(e);LabStructuralBC moved=*lab_structural_bc_at(p,0);CHECK(moved.id==bc.id&&moved.role==LAB_SURFACE_END&&moved.generator==bc.generator);moved.role=bc.role;CHECK(!memcmp(&moved,&bc,sizeof moved));CHECK(!lab_undo(e).code);
 /* an addition and a deletion in phrased form */
 char *added=replace_line(text,"  force 1.5 N down at right face of \"Load bracket\"\n    tolerance 1e-6 mm\n","  force 1.5 N down at right face of \"Load bracket\"\n    tolerance 1e-6 mm\n  fixed y plane x = 150 mm \xC2\xB1 1e-6 mm of \"Load bracket\"\n");
 LabReadableReport report;LabEditor *draft=lab_readable_apply(e,added,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.created==1&&!report.edited&&!report.deleted);
 const LabStructuralBC *extra=lab_structural_bc_at(lab_project(draft),1);CHECK(extra->selector==1&&extra->axis==0&&extra->coordinate==0.15&&extra->tolerance==1e-9&&extra->mask==2&&extra->region==bc.region&&extra->study==bc.study);
 lab_editor_destroy(draft);free(added);
 char *removed=replace_line(text,"  force 1.5 N down at right face of \"Load bracket\"\n    tolerance 1e-6 mm\n","");
 draft=lab_readable_apply(e,removed,LAB_DEPTH_DETAIL,&report);CHECK(draft&&report.deleted==1&&!report.created&&!report.edited&&!lab_structural_load_count(lab_project(draft)));lab_editor_destroy(draft);free(removed);
 printf("  an addition and a deletion: `fixed y plane x = 150 mm \xC2\xB1 1e-6 mm of \"Load bracket\"` adds one support; removing the force line deletes the load\n");
 /* a rename in phrased form keeps the record: the extrude is edited, its supports and loads stay on it */
 char *renamed=replace_line(text,"  extrude \"Bracket arm\" from","  extrude \"Arm\" from");LabId arm=id_named(p,"feature","Bracket arm");
 draft=lab_readable_apply(e,renamed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.edited==1&&!report.created&&!report.deleted);
 CHECK(id_named(lab_project(draft),"feature","Arm")==arm&&lab_structural_bc_at(lab_project(draft),0)->generator==arm);lab_editor_destroy(draft);free(renamed);
 printf("  a rename: `extrude \"Arm\" from ...` edits the extrude (same ID); the support and the load stay on it\n");
 /* the semantic form of the same face is the same record: an empty difference */
 char *same=replace_line(text,"  fixed left face of \"Load bracket\"\n","  fixed start face of \"Bracket arm\"\n");
 draft=lab_readable_apply(e,same,LAB_DEPTH_DETAIL,&report);CHECK(draft&&!report.created&&!report.edited&&!report.deleted);lab_editor_destroy(draft);free(same);
 /* a generic block among the phrases: the load in its generic form, the same record */
 char *generic=lab_readable_format_style(p,LAB_DEPTH_DETAIL,LAB_READABLE_GENERIC);const char *block=strstr(generic,"structural.load \"load 1\"\n");CHECK(block);
 char *mixed=replace_line(text,"  force 1.5 N down at right face of \"Load bracket\"\n    tolerance 1e-6 mm\n",block);
 draft=lab_readable_apply(e,mixed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&!report.created&&!report.edited&&!report.deleted);lab_editor_destroy(draft);
 free(mixed);free(generic);free(text);free(all);lab_editor_destroy(e);
 /* a requirement limit; with another unit, the unit kept with the limit follows */
 e=lab_editor_create();CHECK(e&&!lab_load(e,"tests/fixtures/task/strip.lab").code);p=lab_project(e);
 text=lab_readable_format(p,LAB_DEPTH_DETAIL);all=lab_readable_format(p,LAB_DEPTH_ALL);CHECK(text&&all);LabRequirement before=*lab_requirement_at(p,0);
 phrased_edit(e,text,all,"ask \"Buckling factor at least 2\": buckling factor \xE2\x89\xA5 2 of","ask \"Buckling factor at least 2\": buckling factor \xE2\x89\xA5 2.5 of","a requirement limit:");
 LabRequirement now=*lab_requirement_at(lab_project(e),0);CHECK(now.id==before.id&&now.limit==2.5);now.limit=before.limit;CHECK(!memcmp(&now,&before,sizeof now));CHECK(!lab_undo(e).code);
 phrased_edit(e,text,all,"ask \"Mass at most 1 kg\": mass \xE2\x89\xA4 1 kg","ask \"Mass at most 1 kg\": mass \xE2\x89\xA4 900 g","a limit in another unit:");
 const LabRequirement *mass=lab_requirement_at(lab_project(e),1);CHECK(mass->limit==0.9&&!strcmp(mass->unit,"g"));
 free(text);free(all);lab_editor_destroy(e);
 expected_style=LAB_READABLE_GENERIC;
 printf("phrased edits: a dimension, a load magnitude, a support face, a requirement limit give exactly the expected records and text; the semantic form and the generic block of the same record are an empty difference\n");
}

/* ---- 9. step 4b: the phrases of circuits, mechanics, thermal and fluids ---- */
/* in three parts: a string literal of the language is at most 4095 bytes */
static const char *const domain_parts[3]={
  "part \"Base\"\n"
  "  sketch \"BaseProfile\" on XY: rectangle (-50 mm, -50 mm) size (100 mm, 100 mm)\n"
  "  extrude \"BaseSolid\" from \"BaseProfile\" by 250 mm\n"
  "part \"Arm\"\n"
  "  sketch \"ArmProfile\" on XY: rectangle (0, -15 mm) size (300 mm, 30 mm)\n"
  "  extrude \"ArmSolid\" from \"ArmProfile\" by 20 mm\n"
  "material \"steel\": density 7850 kg/m³, E 200 GPa, ν 0.3\n"
  "  reference_temperature 20 °C\n"
  "  provenance \"Synthetic test constants\"\n"
  "material \"rubber\": density 1100 kg/m³\n"
  "friction \"steel\" on \"rubber\": static 0.7, dynamic 0.5, restitution 0.2\n"
  "link \"Base\" to \"steel\"\n"
  "link \"Arm\" to \"rubber\"\n"
  "body of \"Base\": static, box collider\n"
  "body of \"Arm\": dynamic, 1.2 kg, capsule collider\n"
  "  size (10, 20, 30) mm\n"
  "  linear_damping 0.1 1/s\n"
  "revolute joint \"Arm\" to \"Base\": about (0, 1, 0), limits -40 deg .. 40 deg\n"
  "  anchor_b (0, 0, 250) mm\n"
  "prismatic joint \"Arm\" to \"Base\": about (1, 0, 0), limits 0 mm .. 50 mm\n"
  "servo actuator on \"joint 1\": target 0.3, max 2, gain 5\n"
  "simulation settings\n"
  "  dt 1 ms\n",
  "net \"GND\": ground\n"
  "net \"VCC\"\n"
  "net \"OUT\"\n"
  "voltage source \"V1\": 12 V, between \"VCC\" and \"GND\"\n"
  "resistor \"R1\": 4.7 kΩ, between \"VCC\" and \"OUT\"\n"
  "capacitor \"C1\": 1 µF, between \"OUT\" and \"GND\"\n"
  "motor \"M0\": 2 Ω, 10 mH, 0.2 N·m/A, 0.2 V·s/rad, of \"Arm\", on \"joint 1\", between \"OUT\" and \"GND\"\n"
  "bridge \"Driver\": 1, of \"Arm\", driven by pwm 2 of \"PI\", between \"VCC\", \"GND\", \"OUT\" and none\n"
  "switch \"S1\": driven by \"enable\", between \"VCC\" and \"OUT\"\n"
  "symbol of \"R1\": at (100, 50), rotation 1\n"
  "wire terminal 1 of \"R1\" to terminal 1 of \"V1\"\n"
  "  bend_x 12.5\n"
  "controller \"PI\": every 2 ms, of \"Arm\"\n"
  "  source \"pwm_set(2, 0.5);\"\n"
  "  adc 0 reads \"Encoder\": -100 V .. 100 V, 20 bits\n"
  "  gpio input 1 reads \"enable\"\n"
  "  pwm 2: 16 bits, 20 kHz\n"
  "  dac 3 drives \"enable\": 0 V .. 5 V\n"
  "signal \"enable\": initially high\n"
  "signal \"ready\"\n"
  "signal \"warm\"\n"
  "not gate from \"enable\" to \"ready\": delay 1 µs\n"
  "comparator gate from \"OUT\" to \"warm\": delay 1 µs, threshold 2.5 V\n"
  "angle sensor \"Encoder\": on \"joint 1\", of \"Arm\"\n"
  "  resolution 4096\n"
  "speed sensor \"Speed\": on \"joint 1\"\n"
  "circuit settings\n"
  "  coupling_interval 500 µs\n",
  "thermal properties of \"steel\": conductivity 50 W/(m·K), specific heat 500 J/(kg·K), emissivity 0.3\n"
  "thermal properties of \"rubber\": conductivity 0.2 W/(m·K)\n"
  "phase change of \"rubber\": 50 °C .. 55 °C, latent heat 200 kJ/kg\n"
  "thermal node \"Winding\": 0.25 J/K, of \"Arm\", at 25 °C, max 120 °C\n"
  "thermal node \"Case\": 0 J/K, from part mass, of \"Arm\"\n"
  "thermal node \"Air\": 1000 J/K\n"
  "conductance \"Winding\" to \"Case\": 0.2 W/K\n"
  "ideal contact \"Case\" to \"Air\"\n"
  "insulated \"Winding\" to \"Air\"\n"
  "heat source on \"Winding\": 5 W\n"
  "fixed temperature on \"Air\": 20 °C\n"
  "convection on \"Case\": 10 W/(m²·K) over 0.02 m² at 20 °C\n"
  "radiation on \"Case\": 0.9 over 0.02 m² to 20 °C\n"
  "coupling \"M0\" to \"Winding\": alpha 0.0039 1/K, max 180 °C\n"
  "thermal settings\n"
  "  interval 100 ms\n"
  "static study \"Mesh\": mesh 10 mm\n"
  "  region \"Base\" in \"steel\" at 20 °C\n"
  "steady thermal study \"Heat\": mesh of \"Mesh\"\n"
  "  steps 1\n"
  "  iterations 20000\n"
  "  initial_temperature 20 °C\n"
  "  dt 10 ms\n"
  "  tolerance 1e-10\n"
  "  fixed temperature 80 °C at bottom face of \"Base\"\n"
  "    tolerance 1e-6 mm\n"
  "  heat flux 2 kW/m² on side 1 of \"BaseSolid\"\n"
  "    tolerance 1e-6 mm\n"
  "    temperature 20 °C\n"
  "  convection 10 W/(m²·K) at 20 °C on end face of \"BaseSolid\"\n"
  "    tolerance 1e-6 mm\n"
  "  fixed temperature 30 °C at plane x = 50 mm ± 1 mm of \"Base\"\n"
  "  heat flux 1 kW/m² on whole boundary of \"Base\"\n"
  "    tolerance 1e-6 mm\n"
  "    temperature 20 °C\n"
  "fluid \"water\": density 1000 kg/m³, viscosity 0.001 Pa·s, specific heat 4000 J/(kg·K), conductivity 0.6 W/(m·K), at 20 °C\n"
  "  provenance \"Synthetic test fluid\"\n"
  "  reservoir \"Tank\"\n"
  "    volume 0.001 m³\n"
  "    area 0.01 m²\n"
  "    temperature 20 °C\n"
  "  junction \"Plate\"\n"
  "    volume 1e-6 m³\n"
  "    area 0.01 m²\n"
  "    temperature 20 °C\n"
  "  vented tank \"Vent\"\n"
  "    volume 0.001 m³\n"
  "    area 0.01 m²\n"
  "    temperature 20 °C\n"
  "pipe \"P1\" from \"Tank\" to \"Plate\": length 2 m, diameter 25 mm\n"
  "pump \"Pump\" from \"Plate\" to \"Vent\": diameter 4 mm\n"
  "  pressure 100 Pa\n"
  "valve \"V\" from \"Vent\" to \"Tank\": diameter 10 mm\n"
  "  loss 2\n"
  "  opening 0.5\n"
  "minor loss \"Elbow\" from \"Tank\" to \"Vent\": diameter 20 mm\n"
  "  loss 0.3\n"
  "flow study \"Channel\" of \"water\": laminar, 64 × 16 cells\n"
  "  velocity inlet 1 m/s at left\n"
  "    temperature 20 °C\n"
  "  pressure outlet 0 Pa at right\n"
  "    temperature 20 °C\n"
  "  wall at bottom\n"
  "    temperature 20 °C\n"
  "  slip at top\n"
  "    temperature 20 °C\n"
  "flow study \"Duct\" of \"water\": SST, 32 × 8 × 4 cells\n"
  "  periodic at left\n"
  "    temperature 20 °C\n"
  "  periodic at right\n"
  "    temperature 20 °C\n"
  "  wall at face 4\n"
  "    temperature 20 °C\n"};
static char *domain_phrase;
/* fields by name, through the catalog (record, index, field, element) */
static const AgentField *rf_field(const AgentRecord *r,const char *f){for(size_t k=0;k<r->field_count;k++)if(!strcmp(r->fields[k].name,f))return r->fields+k;fprintf(stderr,"no field %s.%s\n",r->name,f);exit(1);}
static const char *rf_at(const LabProject *p,const char *record,size_t i,const char *f,size_t e){const AgentRecord *r=lab_agent_record(record);CHECK(r&&i<r->count(p));const AgentField *a=rf_field(r,f);return (const char*)r->at(p,i)+a->offset+e*a->width;}
static double rf_d(const LabProject *p,const char *record,size_t i,const char *f,size_t e){double v;memcpy(&v,rf_at(p,record,i,f,e),sizeof v);return v;}
static unsigned rf_u(const LabProject *p,const char *record,size_t i,const char *f){unsigned v;memcpy(&v,rf_at(p,record,i,f,0),sizeof v);return v;}
static LabId rf_i(const LabProject *p,const char *record,size_t i,const char *f){LabId v;memcpy(&v,rf_at(p,record,i,f,0),sizeof v);return v;}
static LabId rf_id(const LabProject *p,const char *record,size_t i){return rf_i(p,record,i,"id");}
static size_t rf_n(const LabProject *p,const char *record){return lab_agent_record(record)->count(p);}
static void test_domain_phrases(void){
 size_t n=1;for(int i=0;i<3;i++)n+=strlen(domain_parts[i]);domain_phrase=malloc(n);CHECK(domain_phrase);domain_phrase[0]=0;for(int i=0;i<3;i++)strcat(domain_phrase,domain_parts[i]);
 LabEditor *e=build(domain_phrase,"the text with every phrase of the other domains");const LabProject *p=lab_project(e);
 /* circuits */
 size_t gnd=index_named(p,"net","GND"),vcc=index_named(p,"net","VCC");LabId out=id_named(p,"net","OUT");CHECK(rf_u(p,"net",gnd,"ground")==1&&!rf_u(p,"net",vcc,"ground"));
 size_t r1=index_named(p,"device","R1"),m0=index_named(p,"device","M0"),driver=index_named(p,"device","Driver"),s1=index_named(p,"device","S1");LabId arm_entity=id_named(p,"entity","Arm");
 CHECK(rf_u(p,"device",r1,"type")==LAB_E_RESISTOR&&rf_d(p,"device",r1,"parameter",0)==4700&&rf_u(p,"device",m0,"type")==LAB_E_MOTOR&&rf_d(p,"device",m0,"parameter",1)==0.01);
 CHECK(rf_i(p,"device",m0,"joint")==id_named(p,"joint","joint 1")&&rf_i(p,"device",m0,"entity")==arm_entity);
 size_t pi=index_named(p,"controller","PI");CHECK(rf_d(p,"controller",pi,"period",0)==0.002&&rf_i(p,"controller",pi,"entity")==arm_entity&&!strcmp(rf_at(p,"controller",pi,"source",0),"pwm_set(2, 0.5);"));
 long pwm=-1,adc=-1,dac=-1,gpio=-1;
 for(size_t i=0;i<rf_n(p,"pin");i++){CHECK(rf_i(p,"pin",i,"controller")==rf_id(p,"controller",pi));unsigned t=rf_u(p,"pin",i,"type");if(t==LAB_PIN_PWM)pwm=(long)i;if(t==LAB_PIN_ADC)adc=(long)i;if(t==LAB_PIN_DAC)dac=(long)i;if(t==LAB_PIN_GPIO_IN)gpio=(long)i;}
 CHECK(pwm>=0&&rf_u(p,"pin",(size_t)pwm,"index")==2&&rf_u(p,"pin",(size_t)pwm,"bits")==16&&rf_d(p,"pin",(size_t)pwm,"frequency",0)==20000);
 CHECK(adc>=0&&rf_d(p,"pin",(size_t)adc,"low",0)==-100&&rf_d(p,"pin",(size_t)adc,"high",0)==100&&rf_u(p,"pin",(size_t)adc,"bits")==20&&rf_i(p,"pin",(size_t)adc,"source")==id_named(p,"sensor","Encoder"));
 CHECK(dac>=0&&rf_i(p,"pin",(size_t)dac,"source")==id_named(p,"signal","enable")&&rf_d(p,"pin",(size_t)dac,"high",0)==5&&gpio>=0&&rf_i(p,"pin",(size_t)gpio,"source")==id_named(p,"signal","enable"));
 CHECK(rf_i(p,"device",driver,"control")==rf_id(p,"pin",(size_t)pwm)&&rf_i(p,"device",s1,"control")==id_named(p,"signal","enable")&&rf_u(p,"signal",index_named(p,"signal","enable"),"initial")==1);
 size_t terminals=0;LabId want[4]={rf_id(p,"net",vcc),rf_id(p,"net",gnd),out,0};
 for(size_t i=0;i<rf_n(p,"terminal");i++){
  if(rf_i(p,"terminal",i,"device")==rf_id(p,"device",driver)){CHECK(rf_u(p,"terminal",i,"ordinal")==terminals&&rf_i(p,"terminal",i,"net")==want[terminals]);terminals++;}
  if(rf_i(p,"terminal",i,"device")==rf_id(p,"device",r1))CHECK(rf_i(p,"terminal",i,"net")==(rf_u(p,"terminal",i,"ordinal")?out:rf_id(p,"net",vcc)));}
 CHECK(terminals==4);
 CHECK(rf_n(p,"wire")==1&&rf_d(p,"wire",0,"bend_x",0)==12.5);
 CHECK(rf_i(p,"symbol",0,"device")==rf_id(p,"device",r1)&&rf_d(p,"symbol",0,"x",0)==100&&rf_d(p,"symbol",0,"y",0)==50&&rf_u(p,"symbol",0,"rotation")==1);
 CHECK(rf_n(p,"logic")==2&&rf_u(p,"logic",0,"type")==0&&rf_i(p,"logic",0,"input_a")==id_named(p,"signal","enable")&&rf_i(p,"logic",0,"output")==id_named(p,"signal","ready")&&rf_d(p,"logic",0,"delay",0)==1e-6);
 CHECK(rf_u(p,"logic",1,"type")==4&&rf_i(p,"logic",1,"input_a")==out&&rf_d(p,"logic",1,"threshold",0)==2.5);
 size_t enc=index_named(p,"sensor","Encoder");CHECK(rf_u(p,"sensor",enc,"type")==0&&rf_u(p,"sensor",enc,"resolution")==4096&&rf_u(p,"sensor",index_named(p,"sensor","Speed"),"type")==1);
 /* mechanics */
 LabId arm=rf_id(p,"body",1),base=rf_id(p,"body",0);
 CHECK(rf_u(p,"joint",0,"type")==LAB_JOINT_REVOLUTE&&rf_i(p,"joint",0,"a")==arm&&rf_i(p,"joint",0,"b")==base&&rf_u(p,"joint",0,"limited")==1&&fabs(rf_d(p,"joint",0,"upper",0)-40*LAB_PI/180)<1e-15);
 CHECK(rf_d(p,"joint",0,"axis",1)==1&&rf_d(p,"joint",0,"anchor_b",2)==0.25&&rf_u(p,"joint",1,"type")==LAB_JOINT_PRISMATIC&&rf_d(p,"joint",1,"upper",0)==0.05&&rf_d(p,"joint",1,"axis",0)==1);
 CHECK(rf_u(p,"body",1,"motion")==1&&rf_d(p,"body",1,"mass",0)==1.2&&rf_d(p,"body",1,"linear_damping",0)==0.1&&rf_u(p,"body",0,"motion")==0);
 CHECK(rf_n(p,"collider")==2&&rf_i(p,"collider",1,"body")==arm&&rf_u(p,"collider",1,"type")==3&&rf_d(p,"collider",1,"size",2)==0.03);
 CHECK(rf_i(p,"actuator",0,"joint")==rf_id(p,"joint",0)&&rf_u(p,"actuator",0,"type")==3&&rf_d(p,"actuator",0,"target",0)==0.3&&rf_d(p,"actuator",0,"maximum",0)==2&&rf_d(p,"actuator",0,"gain",0)==5);
 CHECK(rf_i(p,"material_pair",0,"a")==id_named(p,"material","steel")&&rf_d(p,"material_pair",0,"static_friction",0)==0.7&&rf_d(p,"material_pair",0,"restitution",0)==0.2);
 CHECK(rf_i(p,"material_link",1,"entity")==arm_entity&&rf_i(p,"material_link",1,"material")==id_named(p,"material","rubber"));
 /* thermal */
 size_t winding=index_named(p,"thermal.node","Winding"),cs=index_named(p,"thermal.node","Case");
 CHECK(rf_d(p,"thermal.node",winding,"capacity",0)==0.25&&rf_d(p,"thermal.node",winding,"initial_temperature",0)==298.15&&rf_d(p,"thermal.node",winding,"maximum_temperature",0)==393.15);
 CHECK(rf_u(p,"thermal.node",cs,"policy")==1&&rf_i(p,"thermal.node",cs,"entity")==arm_entity);
 CHECK(rf_u(p,"thermal.connection",0,"type")==0&&rf_d(p,"thermal.connection",0,"conductance",0)==0.2&&rf_u(p,"thermal.connection",1,"type")==1&&rf_u(p,"thermal.connection",2,"type")==2);
 CHECK(rf_d(p,"thermal.boundary",0,"power",0)==5&&rf_d(p,"thermal.boundary",1,"temperature",0)==293.15&&rf_u(p,"thermal.boundary",2,"type")==2&&rf_d(p,"thermal.boundary",2,"coefficient",0)==10);
 CHECK(rf_d(p,"thermal.boundary",2,"area",0)==0.02&&rf_u(p,"thermal.boundary",3,"type")==3&&rf_d(p,"thermal.boundary",3,"coefficient",0)==0.9);
 CHECK(rf_d(p,"thermal.coupling",0,"alpha",0)==0.0039&&rf_i(p,"thermal.coupling",0,"device")==rf_id(p,"device",m0)&&rf_d(p,"thermal.material",0,"specific_heat",0)==500&&rf_d(p,"thermal.phase",0,"latent_heat",0)==200000);
 CHECK(rf_u(p,"thermal_fem.study",0,"type")==0&&rf_i(p,"thermal_fem.study",0,"mesh_study")==rf_id(p,"structural.study",0)&&rf_n(p,"thermal_fem.bc")==5);
 CHECK(rf_u(p,"thermal_fem.bc",1,"type")==1&&rf_d(p,"thermal_fem.bc",1,"flux",0)==2000&&rf_u(p,"thermal_fem.bc",1,"role")==2&&!rf_u(p,"thermal_fem.bc",1,"side")&&rf_i(p,"thermal_fem.bc",1,"region")==rf_id(p,"structural.region",0));
 CHECK(rf_u(p,"thermal_fem.bc",3,"selector")==1&&rf_d(p,"thermal_fem.bc",3,"coordinate",0)==0.05&&rf_u(p,"thermal_fem.bc",4,"selector")==2&&rf_u(p,"thermal_fem.bc",2,"role")==1);
 /* fluids */
 CHECK(rf_d(p,"fluid.medium",0,"density",0)==1000&&rf_d(p,"fluid.medium",0,"viscosity",0)==0.001&&rf_d(p,"fluid.medium",0,"temperature",0)==293.15);
 CHECK(rf_u(p,"fluid.node",0,"type")==1&&rf_d(p,"fluid.node",0,"volume",0)==0.001&&rf_u(p,"fluid.node",2,"type")==2&&rf_i(p,"fluid.node",1,"medium")==rf_id(p,"fluid.medium",0));
 CHECK(rf_u(p,"fluid.component",0,"type")==0&&rf_d(p,"fluid.component",0,"length",0)==2&&rf_d(p,"fluid.component",0,"diameter",0)==0.025&&rf_u(p,"fluid.component",1,"type")==3);
 CHECK(rf_d(p,"fluid.component",2,"opening",0)==0.5&&rf_u(p,"fluid.component",3,"type")==1&&rf_d(p,"fluid.component",3,"loss",0)==0.3);
 CHECK(rf_u(p,"fluid.study",0,"nx")==64&&rf_u(p,"fluid.study",0,"ny")==16&&!rf_u(p,"fluid.study",0,"nz")&&rf_u(p,"fluid.study",1,"flow_model")==1&&rf_u(p,"fluid.study",1,"nz")==4);
 CHECK(rf_u(p,"fluid.bc",0,"type")==1&&rf_d(p,"fluid.bc",0,"u",0)==1&&rf_u(p,"fluid.bc",1,"face")==1&&rf_u(p,"fluid.bc",4,"type")==4&&rf_u(p,"fluid.bc",6,"face")==4);
 /* the formatted text: a fixpoint, an empty difference, the same records as the generic text */
 char *canonical=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(canonical);LabReadableReport report;LabEditor *draft=lab_readable_apply(e,canonical,LAB_DEPTH_DETAIL,&report);
 if(!draft)print_diagnostics(&report);CHECK(draft&&!report.created&&!report.edited&&!report.deleted);lab_editor_destroy(draft);
 LabEditor *again=build(canonical,"the formatted text of the other domains");char *twice=lab_readable_format(lab_project(again),LAB_DEPTH_DETAIL);CHECK(twice&&!strcmp(canonical,twice));
 CHECK(equal_project("every phrase of the other domains",p,lab_project(again)));free(twice);lab_editor_destroy(again);
 CHECK(!generic_headers(canonical,domain_kinds));   /* every record of those domains is a phrase */
 round_trip("every phrase of the other domains",e);
 /* other spellings, the same records */
 char *other=replace_all(domain_phrase,"\"joint 1\"","joint \"joint 1\"");char *step;
#define SWAP(a,b) do{step=replace_line(other,a,b);free(other);other=step;}while(0)
 SWAP("resistor \"R1\": 4.7 kΩ, between \"VCC\" and \"OUT\"\n","resistor \"R1\": 4700 ohm, between \"VCC\", \"OUT\"\n");
 SWAP("driven by pwm 2 of \"PI\"","driven by pin \"pin 3\"");
 SWAP("revolute joint \"Arm\" to \"Base\": about (0, 1, 0), limits -40 deg .. 40 deg\n","revolute joint body \"body 2\" to \"Base\": limits -40 deg..40 deg, about (0, 1, 0)\n");
 SWAP("  adc 0 reads \"Encoder\": -100 V .. 100 V, 20 bits\n","  adc 0 on sensor \"Encoder\": 20 bits, -0.1 kV .. 100 V\n");
 SWAP("thermal node \"Winding\": 0.25 J/K, of \"Arm\", at 25 °C, max 120 °C\n","thermal node \"Winding\": max 393.15 K, at 298.15 K, of entity \"Arm\", 0.25 J/K\n");
 SWAP("convection on \"Case\": 10 W/(m²·K) over 0.02 m² at 20 °C\n","convection on \"Case\": 10 W/m2K over 200 cm2 at 293.15 K\n");
 SWAP("  velocity inlet 1 m/s at left\n","  velocity inlet 1 at left\n");
 SWAP("flow study \"Duct\" of \"water\": SST, 32 × 8 × 4 cells\n","flow study \"Duct\" of \"water\": 32 x 8 x 4 cells, SST\n");
 SWAP("link \"Arm\" to \"rubber\"\n","material_link \"material link 2\"\n  entity \"Arm\"\n  material \"rubber\"\n");
 SWAP("net \"VCC\"\n","net \"VCC\": \n");
#undef SWAP
 LabEditor *spelled=build(other,"the text of the other domains with other spellings");
 CHECK(equal_project("other spellings of the other domains",p,lab_project(spelled)));
 char *respelled=lab_readable_format(lab_project(spelled),LAB_DEPTH_DETAIL);CHECK(respelled&&!strcmp(respelled,canonical));
 printf("domain phrases: other spellings (ohm, a list with commas, a pin by its handle, a body by its handle, clauses in another order, K, cm2, a bare inlet velocity, x for ×, a generic link among the phrases, typed joints) build the same records and the same text\n");
 free(respelled);free(other);lab_editor_destroy(spelled);
 if(getenv("LAB_READABLE_SHOW"))fputs(canonical,stdout);
 static const struct {const char *from,*to,*says;} wrong[]={
  {"resistor \"R1\": 4.7 kΩ,","resistor \"R1\": 4.7 kQ,","not a unit of resistance"},
  {"revolute joint \"Arm\" to \"Base\"","revolute joint \"Arm\" to \"Plinth\"","no body is the body of"},
  {"  adc 0 reads \"Encoder\"","  adc 0 reads \"Nowhere\"","is not a net, sensor or signal"},
  {"pipe \"P1\" from \"Tank\" to \"Plate\": length 2000 mm","pipe \"P1\" from \"Tank\" to \"Plate\": lenght 2000 mm","expected length or diameter"},
  {"  velocity inlet 1 m/s at left\n","  velocity inlet 1 m/s at middle\n","expected left, right"},
  {"wire terminal 1 of \"R1\" to terminal 1 of \"V1\"","wire terminal 3 of \"R1\" to terminal 1 of \"V1\"","has no terminal 3"},
  {"between \"OUT\" and \"GND\"\nmotor","between \"OUT\" \"GND\"\nmotor","expected , or and"},
  {"thermal node \"Air\": 1000 J/K","thermal node \"Air\": 1000 W","not a unit of heat capacity"},
 };
 for(size_t i=0;i<sizeof wrong/sizeof *wrong;i++){
  char *bad=replace_line(canonical,wrong[i].from,wrong[i].to);uint64_t revision=lab_project_revision(p);
  bool refused=!lab_readable_apply(e,bad,LAB_DEPTH_DETAIL,&report)&&report.diagnostic_count>=1&&strstr(report.diagnostic[0].message,wrong[i].says)&&lab_project_revision(p)==revision;
  if(!refused){fprintf(stderr,"`%s`: ",wrong[i].to);print_diagnostics(&report);}
  CHECK(refused);
  const char *shown=wrong[i].to+strspn(wrong[i].to," ");printf("  `%.*s`: line %u col %u: %s\n",(int)strcspn(shown,"\n"),shown,report.diagnostic[0].line,report.diagnostic[0].column,report.diagnostic[0].message);
  free(bad);
 }
 printf("domain phrases: a text with every phrase of circuits, mechanics, thermal and fluids builds the expected records; the formatter writes it canonically (excerpt):\n%.*s",(int)(strstr(canonical,"# thermal\n")-strstr(canonical,"# electrical\n")),strstr(canonical,"# electrical\n"));
 free(canonical);lab_editor_destroy(e);
}
static void domain_edit(const char *project,const char *from,const char *to,const char *what,const char *record,const char *name){
 LabEditor *e=strstr(project,".labscript")?run_script(project):lab_editor_create();CHECK(e);if(!strstr(project,".labscript"))CHECK(!lab_load(e,project).code);
 const LabProject *p=lab_project(e);const AgentRecord *r=lab_agent_record(record);size_t index=index_named(p,record,name);
 unsigned char before[sizeof(LabCommand)];memcpy(before,r->at(p,index),r->size);
 char *text=lab_readable_format(p,LAB_DEPTH_DETAIL),*all=lab_readable_format(p,LAB_DEPTH_ALL);CHECK(text&&all);
 phrased_edit(e,text,all,from,to,what);
 const unsigned char *after=r->at(lab_project(e),index);size_t fields=0;CHECK(!memcmp(after,before,sizeof(LabId)));   /* the same record, edited in place */
 for(size_t k=0;k<r->field_count;k++){const AgentField *f=r->fields+k;if(f->type==AF_STRING?strncmp((const char*)before+f->offset,(const char*)after+f->offset,f->width):memcmp(before+f->offset,after+f->offset,f->count*f->width))fields++;}
 CHECK(fields==1);free(text);free(all);lab_editor_destroy(e);
}
static void test_domain_edits(void){
 expected_style=LAB_READABLE_PHRASED;
 printf("edits in phrased form of the other domains:\n");
 domain_edit("examples/controlled-arm.labscript","battery \"Battery12V\": 12 V,","battery \"Battery12V\": 24 V,","a battery voltage:","device","Battery12V");
 domain_edit("examples/controlled-arm.labscript","9 V, 2, between \"BatteryBus\" and","9 V, 2, between \"MotorOutput0\" and","a terminal's net:","terminal","terminal 1");
 domain_edit("examples/controlled-arm.labscript","limits -0.7 rad .. 0.7 rad","limits -0.5 rad .. 0.7 rad","a joint limit:","joint","joint 1");
 domain_edit("examples/controlled-arm.labscript","  adc 0 reads \"Encoder0\": -100 V .. 100 V, 20 bits\n","  adc 0 reads \"Encoder0\": -100 V .. 100 V, 16 bits\n","a pin resolution:","pin","pin 1");
 domain_edit("examples/thermal-motor.labscript","thermal node \"Motor winding\": 0.25 J/K","thermal node \"Motor winding\": 0.5 J/K","a node capacity:","thermal.node","Motor winding");
 domain_edit("examples/thermal-motor.labscript","convection on \"Battery lump\": 5 W/(m²·K)","convection on \"Battery lump\": 8 W/(m²·K)","a convection coefficient:","thermal.boundary","boundary 2");
 domain_edit("examples/fluid-motor.labscript","pipe \"Cooling tube\" from \"Motor cold plate\" to \"Radiator\": length 2000 mm, diameter 2 mm\n","pipe \"Cooling tube\" from \"Motor cold plate\" to \"Radiator\": length 2000 mm, diameter 3 mm\n","a pipe diameter:","fluid.component","Cooling tube");
 domain_edit("examples/cfd-obstacle.labscript","  pressure outlet 0 Pa at right\n","  pressure outlet 2 kPa at right\n","an outlet pressure:","fluid.bc","bc 2");
 expected_style=LAB_READABLE_GENERIC;
 /* a resistor: its value in the text, the same device */
 LabEditor *e=build(domain_phrase,"the text with every phrase of the other domains");LabId r1=id_named(lab_project(e),"device","R1");
 char *text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);char *changed=replace_line(text,"resistor \"R1\": 4.7 kΩ,","resistor \"R1\": 10 kΩ,");LabReadableReport report;
 LabEditor *draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);CHECK(draft&&report.edited==1&&!report.created&&!report.deleted);
 const LabElectricalDevice *now=lab_device(lab_project(draft),r1);CHECK(now&&now->parameter[0]==10000);lab_editor_destroy(draft);free(changed);
 /* a device added and one removed in phrased form: its terminals come and go with it */
 size_t devices=lab_device_count(lab_project(e)),terminals=lab_terminal_count(lab_project(e));
 changed=replace_line(text,"capacitor \"C1\": 1 µF, between \"OUT\" and \"GND\"\n","resistor \"R2\": 1 kΩ, between \"OUT\" and \"GND\"\n");
 draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.created>=1&&report.deleted>=1);
 const LabProject *q=lab_project(draft);CHECK(lab_device_count(q)==devices&&lab_terminal_count(q)==terminals);LabId r2=id_named(q,"device","R2");size_t wired=0;
 for(size_t i=0;i<lab_terminal_count(q);i++){const LabElectricalTerminal *t=lab_terminal_at(q,i);if(t->device==r2){CHECK(t->net==(t->ordinal?id_named(q,"net","GND"):id_named(q,"net","OUT")));wired++;}}
 CHECK(wired==2&&lab_device(q,r2)->parameter[0]==1000);lab_editor_destroy(draft);free(changed);free(text);lab_editor_destroy(e);
 printf("  a device added and one removed: `resistor \"R2\": 1 kΩ, between \"OUT\" and \"GND\"` in place of the capacitor: its two terminals on those nets, the capacitor's gone\n");
 /* a device written before the others: the terminals of the others keep their records though their positions (their handles) moved */
 e=build(domain_phrase,"the text with every phrase of the other domains");text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text);
 LabId before[64];size_t count=lab_terminal_count(lab_project(e));CHECK(count<=64);for(size_t i=0;i<count;i++)before[i]=lab_terminal_at(lab_project(e),i)->id;
 changed=replace_line(text,"voltage source \"V1\":","diode \"D1\": between \"OUT\" and \"GND\"\nvoltage source \"V1\":");
 draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.created>=1&&!report.deleted);q=lab_project(draft);CHECK(lab_terminal_count(q)==count+2);
 for(size_t i=0;i<count;i++){const LabElectricalTerminal *t=lab_terminal(q,before[i]),*was=lab_terminal(lab_project(e),before[i]);CHECK(t&&t->device==was->device&&t->net==was->net&&t->ordinal==was->ordinal);}
 lab_editor_destroy(draft);free(changed);free(text);lab_editor_destroy(e);
 printf("  a device written before the others: the terminals of the others keep their records, nets and ordinals\n");
 /* a pin written before the others in its controller: the others keep their records */
 e=run_script("examples/controlled-arm.labscript");CHECK(e);text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text);count=lab_pin_count(lab_project(e));CHECK(count<=64);
 for(size_t i=0;i<count;i++)before[i]=lab_pin_at(lab_project(e),i)->id;
 changed=replace_line(text,"  adc 0 reads \"Encoder0\"","  gpio output 5\n  adc 0 reads \"Encoder0\"");
 draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.created==1&&!report.deleted&&!report.edited);q=lab_project(draft);CHECK(lab_pin_count(q)==count+1);
 for(size_t i=0;i<count;i++){const LabControllerPin *pin=lab_pin(q,before[i]),*was=lab_pin(lab_project(e),before[i]);CHECK(pin&&!memcmp(pin,was,sizeof *pin));}
 lab_editor_destroy(draft);free(changed);free(text);lab_editor_destroy(e);
 printf("  a pin written before the others in its controller: one pin added, the others unchanged\n");
 e=run_script("examples/controlled-arm.labscript");CHECK(e);text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text);LabId first=lab_pin_at(lab_project(e),0)->id;
 changed=replace_line(text,"  adc 0 reads \"Encoder0\"","  adc 7 reads \"Encoder0\"");draft=lab_readable_apply(e,changed,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&report.edited==1&&!report.created&&!report.deleted&&lab_pin(lab_project(draft),first)->index==7);lab_editor_destroy(draft);free(changed);free(text);lab_editor_destroy(e);
 printf("  a pin's index edited: `adc 0` -> `adc 7` is the same pin\n");
 printf("  a resistor value:           `resistor \"R1\": 4.7 kΩ, ...` -> `resistor \"R1\": 10 kΩ, ...` edits the same device\n");
 printf("domain edits: a battery voltage, a terminal's net, a joint limit, a pin resolution, a node capacity, a convection coefficient, a pipe diameter, an outlet pressure, a resistor value give exactly the expected record, edited in place, and the expected text\n");
}
static void test_domain_sample(void){
 LabEditor *e=run_script("examples/controlled-arm.labscript");CHECK(e);char *text=lab_readable_format(lab_project(e),LAB_DEPTH_DETAIL);CHECK(text);
 const char *from=strstr(text,"# mechanics\n");CHECK(from);printf("the controlled arm, phrased (mechanics and circuit):\n%s",from);
 free(text);lab_editor_destroy(e);
}

/* ---- 10. comments (UI-4 step 4b, src/text/comments.c): attached to the record after them, by its ID; kept across reformatting, a depth switch, a rename and a deletion made
        elsewhere, and a save and a load ---- */
static const char *const commented=
 "# the part\npart \"L bracket\"\n  thickness = 8 mm\n  sketch \"L profile\" on XY: polygon (0, 0) (100 mm, 0) (100 mm, 10 mm) (10 mm, 10 mm) (10 mm, 50 mm) (0, 50 mm)\n"
 "  extrude \"Body\" from \"L profile\" by thickness\nmaterial \"steel\": density 7800 kg/m³, E 200 GPa, ν 0.3\n  expansion 0.000012 1/K\n  reference_temperature 20 °C\n  provenance \"handbook values\"\n\n# how it is held and loaded\n# (two lines)\n"
 "static study \"Does it hold\": mesh 5 mm\n  region \"L bracket\" in \"steel\" at 20 °C\n  # the wall side\n  fixed left face of \"L bracket\"\n    tolerance 0.001 mm\n  force 2 kN down at side 2 of \"Body\"\n    tolerance 0.001 mm\n"
 "# open: a fillet at the corner?\n";
static bool above_line(const char *text,const char *comment,const char *record){
 const char *at=strstr(text,record);if(!at)return false;size_t n=strlen(comment);const char *c=at;while(c>text&&c[-1]==' ')c--;   /* the start of the record's line */
 if(c-text<(long)n+1)return false;const char *start=c-1-n;while(start>text&&start[-1]==' ')start--;   /* the comment line, at any indentation */
 const char *line=c-1;while(line>text&&line[-1]!='\n')line--;const char *body=line;while(*body==' ')body++;return !strncmp(body,comment,n)&&body[n]=='\n';
}
static void test_comments(void){
 LabEditor *e=lab_editor_create();CHECK(e);LabReadableReport rep;LabEditor *d=lab_readable_apply(e,commented,LAB_DEPTH_DETAIL,&rep);if(!d)print_diagnostics(&rep);CHECK(d);
 CHECK(!lab_editor_publish(e,d,lab_project_revision(lab_project(e))).code);lab_editor_destroy(d);const LabProject *p=lab_project(e);
 char *formatted=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(formatted);
 LabReadableComment *c;size_t n;CHECK(lab_readable_comments(p,commented,formatted,&c,&n)&&n==4);
 CHECK(!strcmp(c[0].lines,"# the part")&&!strcmp(c[0].record,"entity")&&c[0].id==lab_entity_at(p,0)->id);
 CHECK(!strcmp(c[1].lines,"# how it is held and loaded\n# (two lines)")&&!strcmp(c[1].record,"structural.study")&&c[1].id==lab_structural_study_at(p,0)->id);
 CHECK(!strcmp(c[2].lines,"# the wall side")&&!strcmp(c[2].record,"structural.bc")&&c[2].id==lab_structural_bc_at(p,0)->id&&!strcmp(c[2].key,"fixed left face of \"L bracket\""));
 CHECK(!c[3].id&&!c[3].key[0]);   /* nothing after it: the end of the text */
 /* the formatter's headings are not comments of the person */
 {LabReadableComment *h;size_t hn;CHECK(lab_readable_comments(p,formatted,formatted,&h,&hn)&&hn==0);lab_readable_comments_free(h,hn);CHECK(strstr(formatted,"# CAD\n"));}
 /* a text written again (the formatter's, at both depths): every comment above its record, at its indentation; placing them again adds nothing */
 for(int depth=LAB_DEPTH_DETAIL;depth<=LAB_DEPTH_ALL;depth++){
  char *t=lab_readable_format(p,(LabReadableDepth)depth);CHECK(t);char *placed=lab_readable_comments_place(p,t,c,n);CHECK(placed);
  CHECK(above_line(placed,"# the part","part \"L bracket\"")&&above_line(placed,"# (two lines)","static study \"Does it hold\"")&&strstr(placed,"# how it is held and loaded\n# (two lines)\nstatic study"));
  CHECK(strstr(placed,"\n  # the wall side\n  fixed left face of \"L bracket\"\n"));
  size_t len=strlen(placed);CHECK(len>32&&!strcmp(placed+len-strlen("# open: a fillet at the corner?\n"),"# open: a fillet at the corner?\n"));
  CHECK(!lab_readable_comments_place(p,placed,c,n));
  /* and the text with its comments is still the same model: nothing to apply */
  LabEditor *again=lab_readable_apply(e,placed,(LabReadableDepth)depth,&rep);CHECK(again&&!rep.created&&!rep.edited&&!rep.deleted);lab_editor_destroy(again);
  free(placed);free(t);
 }
 /* edits from elsewhere: a rename keeps the comment on its record (by ID); a deleted record's comment goes to the end of the text, not lost */
 LabCommand rename={.kind=LAB_RENAME,.id=lab_entity_at(p,0)->id};strcpy(rename.name,"Wall bracket");CHECK(!lab_apply(e,&rename).code);
 CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=lab_structural_bc_at(lab_project(e),0)->id}).code);p=lab_project(e);
 {char *t=lab_readable_format(p,LAB_DEPTH_DETAIL);char *placed=lab_readable_comments_place(p,t,c,n);CHECK(placed);
  CHECK(above_line(placed,"# the part","part \"Wall bracket\"")&&!strstr(placed,"  # the wall side")&&strstr(placed,"\n# the wall side\n"));
  CHECK(strstr(placed,"# the wall side")>strstr(placed,"force 2 kN"));free(placed);free(t);}
 /* a save and a load: the IDs are the project's, so the comments find their records in the reopened project */
 CHECK(system("rm -rf build/readable-comments.lab build/readable-comments.lab.writer.lock")==0);CHECK(!lab_save(e,"build/readable-comments.lab").code);
 LabEditor *loaded=lab_editor_create();CHECK(loaded&&!lab_load(loaded,"build/readable-comments.lab").code);
 {char *t=lab_readable_format(lab_project(loaded),LAB_DEPTH_DETAIL);char *placed=lab_readable_comments_place(lab_project(loaded),t,c,n);CHECK(placed&&above_line(placed,"# the part","part \"Wall bracket\"")&&above_line(placed,"# (two lines)","static study"));free(placed);free(t);}
 lab_editor_destroy(loaded);CHECK(system("rm -rf build/readable-comments.lab build/readable-comments.lab.writer.lock")==0);
 /* a record line not in the model yet (typed, not applied): its comment is anchored by the words of the line */
 {const char *typed="part \"Plate\"\n\n# a new study\nmodal study \"Modes\": 6 modes\n";LabReadableComment *k;size_t kn;CHECK(lab_readable_comments(p,typed,NULL,&k,&kn)&&kn==1&&!k[0].id&&!strcmp(k[0].key,"modal study \"Modes\""));
  char *placed=lab_readable_comments_place(p,"part \"Plate\"\nmodal study \"Modes\": 6 modes\n",k,kn);CHECK(placed&&!strcmp(placed,typed));free(placed);lab_readable_comments_free(k,kn);}
 lab_readable_comments_free(c,n);free(formatted);lab_editor_destroy(e);
 printf("comments: attached to the record after them by its ID (by the words of the line before it is applied); put back above it after reformatting at both depths, a rename, a save and a load; a deleted record's comment moves to the end; the formatter's headings are not comments\n");
}
/* v0.1 (17 Dec 2026): a literal a parameter drives. The strut of the demo (build/ui5-strut.lab) has a section driven by the part's b and t: the text said `width 20 mm` /
   `height 3.5 mm`, the stored literals, while the solver used b and t (4.23 mm after an agent squared the section). Below every field the text writes the parameter lines
   and not the literals; the round trip stays exact (the live literal is kept); deleting a parameter line freezes the dimension the parameter gave. */
static const char strut_text[]=
 "part \"Strut\"\n  L = 1000 mm\n  b = 20 mm\n  t = 3.5 mm\n  sketch \"Strut section\" on YZ: rectangle (-b/2, -t/2) size (b, t)\n  extrude \"Strut\" from \"Strut section\" by L\n"
 "material \"steel\": density 7850 kg/m³, E 200 GPa, ν 0.3\n  expansion 0.000012 1/K\n  reference_temperature 20 °C\n  provenance \"handbook values\"\n"
 "buckling study \"Does it buckle\": beam, T10, mesh 250 mm, 1 mode\n  iterations 40000\n  tolerance 1e-8\n  region \"Strut\" in \"steel\" at 20 °C\n"
 "  clamped plane x = 0 mm ± 0.001 mm of \"Strut\"\n  resultant force 6.579736267392906 N along -x at plane x = 1000 mm ± 0.001 mm of \"Strut\"\n"
 "  convergence \"mesh check\": mesh 250 mm, 4 levels, ratio 2, metric 6\n    duration 1 s\n    absolute_tolerance 1e-9\n    relative_tolerance 0.03\n"
 "structural.section \"Strut section\"\n  width 20 mm\n  height 3.5 mm\n  width_parameter \"b\"\n  height_parameter \"t\"\n"
 "structural.idealization \"idealization 1\"\n  region \"region 1\"\n  section \"Strut section\"\n  length_parameter \"L\"\n  length 1000 mm\n  ax 1\n  yy 1\n"
 "ask \"does it buckle?\": buckling factor ≥ 2 of \"Strut\" from \"Does it buckle\" with evidence \"mesh check\"\n";
static void publish_text(LabEditor *e,const char *text){
 LabReadableReport report;LabEditor *draft=lab_readable_apply(e,text,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);
 CHECK(draft&&!lab_editor_publish(e,draft,lab_project_revision(lab_project(e))).code);lab_editor_destroy(draft);
}
static void test_driven_literals(void){
 LabEditor *e=lab_editor_create();CHECK(e);publish_text(e,strut_text);const LabProject *p=lab_project(e);
 CHECK(lab_structural_section_count(p)==1&&lab_structural_section_at(p,0)->width==.02&&lab_structural_section_at(p,0)->width_parameter);
 /* the agent squares the section: b and t change, the stored literals stay as they were */
 char *detail=lab_readable_format(p,LAB_DEPTH_DETAIL);CHECK(detail);
 char *square=replace_line(detail,"  b = 20 mm\n","  b = 4.23 mm\n"),*both=replace_line(square,"  t = 3.5 mm\n","  t = 4.23 mm\n");publish_text(e,both);free(square);free(both);free(detail);
 const LabStructuralSection *sec=lab_structural_section_at(p,0);CHECK(sec->width==.02&&sec->height==.0035);
 double d[4];LabSectionProperties props;CHECK(!lab_structural_section_evaluate(p,sec->id,&props,d).code&&d[0]==4.23e-3&&d[1]==4.23e-3);   /* what the solver uses */
 /* what a person reads: the parameters, never the stale literals */
 for(int depth=LAB_DEPTH_LINE;depth<LAB_DEPTH_ALL;depth++)for(int style=0;style<2;style++){
  char *text=lab_readable_format_style(p,(LabReadableDepth)depth,(LabReadableStyle)style);CHECK(text);
  if(strstr(text,"width 20 mm")||strstr(text,"height 3.5 mm")||strstr(text,"length 1000 mm")){fprintf(stderr,"%s\n",text);fail("strut","a literal a parameter drives is written");}
  if(depth==LAB_DEPTH_DETAIL&&!(strstr(text,"width_parameter \"b\"")&&strstr(text,"height_parameter \"t\"")&&strstr(text,"length_parameter \"L\"")))fail("strut","the parameter lines are missing");
  free(text);
 }
 char *all=lab_readable_format(p,LAB_DEPTH_ALL);CHECK(all&&strstr(all,"width 20 mm")&&strstr(all,"height 3.5 mm"));free(all);   /* every field: the record as stored */
 /* exact both ways, at every depth and into an empty project */
 unsigned before=failures;round_trip("strut with a driven section",e);CHECK(failures==before);
 /* a section that loses its parameter keeps the dimension the parameter gave, not the stale literal */
 detail=lab_readable_format(p,LAB_DEPTH_DETAIL);char *literal=replace_line(detail,"  width_parameter \"b\"\n","");
 LabReadableReport report;LabEditor *draft=lab_readable_apply(e,literal,LAB_DEPTH_DETAIL,&report);if(!draft)print_diagnostics(&report);CHECK(draft&&report.edited==1&&!report.created&&!report.deleted);
 const LabStructuralSection *now=lab_structural_section_at(lab_project(draft),0);CHECK(!now->width_parameter&&now->width==4.23e-3&&now->height==.0035&&now->height_parameter);
 lab_editor_destroy(draft);free(literal);free(detail);
 /* a literal written by the person is kept as written (it is not read while the parameter drives it) */
 detail=lab_readable_format(p,LAB_DEPTH_DETAIL);literal=replace_line(detail,"  width_parameter \"b\"\n","  width 7 mm\n  width_parameter \"b\"\n");
 draft=lab_readable_apply(e,literal,LAB_DEPTH_DETAIL,&report);CHECK(draft&&report.edited==1);CHECK(lab_structural_section_at(lab_project(draft),0)->width==7e-3&&lab_structural_section_at(lab_project(draft),0)->width_parameter);
 lab_editor_destroy(draft);free(literal);free(detail);
 lab_editor_destroy(e);
 puts("driven literals: the strut's section shows b and t, not its stale 20 x 3.5 mm; exact round trip; a dropped parameter freezes its value");
}
static void guide_example(void){
 /* Read the published example itself. Remove only Markdown indentation. */
 FILE *f=fopen("docs/READABLE_MODEL.md","r");CHECK(f);if(!f)return;
 char text[8192]={0},line[1024];bool found=false;
 while(fgets(line,sizeof line,f)){
  if(!strncmp(line,"   part \"L bracket\"",19))found=true;
  if(!found)continue;
  if(!strncmp(line,"   ```",6))break;
  if(strlen(line)<3||strlen(text)+strlen(line)>=sizeof text){found=false;break;}
  strcat(text,line+3);
 }
 fclose(f);CHECK(found);
 LabEditor *e=lab_editor_create();LabReadableReport r;
 LabEditor *d=lab_readable_apply(e,text,0,&r);
 if(!d||r.diagnostic_count)print_diagnostics(&r);
 CHECK(d&&r.diagnostic_count==0);
 if(d){const LabStructuralStudy *study=lab_structural_study_at(lab_project(d),0);CHECK(study&&study->element_order==2);lab_editor_destroy(d);}
 lab_editor_destroy(e);
}
static void handwritten(void){
 LabEditor *e=lab_editor_create();LabReadableReport report;
 const char *text="part \"Beam\"\n"
  "  sketch \"Profile\" on XY: rectangle (0, 0) size (10 mm, 20 mm)\n"
  "  extrude \"Body\" from \"Profile\" by 200 mm\n"
  "material \"alu\": density 2700 kg/m³, E 70 GPa, ν 0.33\n"
  "static study \"Bend\": mesh 5 mm\n"
  "  region \"Beam\" in \"alu\" at 20 °C\n"
  "  fixed top face of \"Beam\"\n"
  "  gravity 9.81 m/s² along -y on whole region of \"Beam\"\n"
  "  convergence \"mesh check\": mesh 10 mm, 3 levels, ratio 2, metric 0\n"
  "modal study \"Frequencies\": solid, mesh 5 mm\n"
  "static study \"Linear\": T4, mesh 5 mm\n"
  "static study \"Previous\": legacy T4, mesh 5 mm\n";
 for(unsigned depth=0;depth<=LAB_DEPTH_DETAIL;depth++){
  LabEditor *d=lab_readable_apply(e,text,depth,&report);CHECK(d&&report.diagnostic_count==0);
  if(d){const LabProject *p=lab_project(d);
   CHECK(lab_structural_study_count(p)==4&&lab_structural_study_at(p,0)->element_order==2);
   CHECK(lab_structural_study_at(p,1)->element_order==2&&lab_structural_study_at(p,2)->element_order==1);
   CHECK(lab_structural_study_at(p,3)->element_order==0);
   CHECK(lab_structural_material_at(p,0)->reference_temperature==293.15);
   CHECK(lab_structural_bc_at(p,0)->tolerance==1e-6&&lab_structural_load_at(p,0)->tolerance==1e-6);
   CHECK(lab_verification_study_at(p,0)->relative_tolerance==.03);
   lab_editor_destroy(d);}
 }
 lab_editor_destroy(e);
}
int main(void){
 guide_example();
 handwritten();
 test_metadata();test_driven_literals();test_defaults();test_quantities();test_projects();test_synthetic();
 size_t covered=0;char missing[2048]="";
 for(size_t t=0;t<lab_agent_record_count();t++){if(types_seen[t])covered++;else{size_t n=strlen(missing);snprintf(missing+n,sizeof missing-n,"%s%s",n?", ":"",lab_agent_record_at(t)->name);}}
 printf("coverage: %zu projects, %zu records round-tripped in both styles (%zu of them added to copies of examples; %zu written as phrases), %zu of %zu record types present (absent: %s)\n",projects_total,records_total,synthesized,phrased_total,covered,lab_agent_record_count(),*missing?missing:"none");
 test_edits();test_phrases();test_faces();test_corners_and_booleans();test_phrase_edits();
 test_domain_phrases();test_domain_edits();test_domain_sample();test_comments();
 if(failures){printf("FAIL: %u\n",failures);return 1;}
 printf("PASS readable model: metadata, defaults, exact quantities, round trip of every example and demo project in both styles, generic edits, every phrase (CAD, structural, circuits, mechanics, thermal, fluids), face names, phrased edits, comments anchored to their records\n");return 0;
}
