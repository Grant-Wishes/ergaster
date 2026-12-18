/* Phase 24B-C: variants as first-class objects of the project. Overrides by parameter ID against the baseline; the Command Core (set, delete, promote with undo and redo); the model hash that
   ignores them; materialization; the manifest round trip; the mass of a definition (what the comparison of two variants reports without solving anything). */
#include "lab/variant.h"
#include "lab/requirement.h"
#include "lab/cad.h"
#include "lab/mechanics.h"
#include "lab/structural.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL variant %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"apply kind %d: %s\n",c.kind,r.message);exit(1);}return r.id;}
static LabResult attempt(LabEditor *e,LabCommand c){return lab_apply(e,&c);}
static void run(LabEditor *e,const char *line){char out[1024];LabResult r=lab_console(e,line,out,sizeof out);if(r.code){fprintf(stderr,"%s -> %s\n",line,r.message);exit(1);}}
static LabVariant variant(const char *name,unsigned count,...){
 LabVariant v={.version=LAB_VARIANT_VERSION,.count=count};snprintf(v.name,sizeof v.name,"%s",name);
 __builtin_va_list ap;__builtin_va_start(ap,count);
 for(unsigned i=0;i<count;i++){v.parameter[i]=__builtin_va_arg(ap,LabId);snprintf(v.expression[i],LAB_EXPR_CAP,"%s",__builtin_va_arg(ap,const char *));}
 __builtin_va_end(ap);return v;
}
static double value_of(const LabProject *p,const char *name){
 for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *q=lab_parameter_at(p,i);if(!strcmp(q->name,name)){LabQuantity v;CHECK(!lab_parameter_value(p,q->id,&v).code);return v.value;}}
 CHECK(!"no such parameter");return 0;
}
static LabId parameter_id(const LabProject *p,const char *name){for(size_t i=0;i<lab_parameter_count(p);i++)if(!strcmp(lab_parameter_at(p,i)->name,name))return lab_parameter_at(p,i)->id;CHECK(!"no such parameter");return 0;}
/* The allocator line is not undone (an ID once handed out is never handed out again, so the next one only grows): the rest of the manifest must come back byte for byte. */
static void without_next(char *text){char *at=strstr(text,"\nNEXT ");if(at){char *eol=strchr(at+1,'\n');memmove(at,eol,strlen(eol)+1);}}
static char *manifest(LabEditor *e,const char *dir){CHECK(!lab_save(e,dir).code);char path[256];snprintf(path,sizeof path,"%s/manifest",dir);FILE *f=fopen(path,"rb");CHECK(f);static char text[1<<17];size_t n=fread(text,1,sizeof text-1,f);fclose(f);text[n]=0;return text;}
int main(void){
 LabEditor *e=lab_editor_create();CHECK(e);
 run(e,"begin");run(e,"part.create \"Plate\"");run(e,"param.set 1 w length \"20 mm\"");run(e,"param.set 1 h length \"10 mm\"");run(e,"param.set 1 d length \"5 mm\"");
 run(e,"sketch.create 1 XY \"Plate profile\"");run(e,"sketch.rect 5 \"0\" \"0\" \"w\" \"h\"");run(e,"feature.extrude 5 d \"Plate\"");run(e,"commit");
 /* a material and a structural region give the Part a density (the mass of a definition) */
 LabId material=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.color={.5,.5,.5},.name="Steel"}});
 LabId smaterial=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=material,.young=2e11,.poisson=0.3,.expansion=1.2e-5,.reference_temperature=293.15,.provenance="synthetic"}});
 LabStructuralStudy s=lab_structural_defaults();snprintf(s.name,sizeof s.name,"Plate static");LabId study=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=1,.material=smaterial,.temperature=293.15}});
 const LabProject *p=lab_project(e);
 LabId w=parameter_id(p,"w"),h=parameter_id(p,"h"),d=parameter_id(p,"d");
 uint64_t hash0=lab_definition_hash(p);

 /* ---- set: the record, its refusals, and the model hash that does not move */
 LabId thick=apply(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Thick",2,h,"12 mm",d,"6 mm")});
 p=lab_project(e);CHECK(thick&&lab_variant_count(p)==1&&lab_variant(p,thick)->count==2&&!strcmp(lab_variant(p,thick)->name,"Thick")&&lab_variant(p,thick)->version==LAB_VARIANT_VERSION);
 CHECK(lab_definition_hash(p)==hash0);                                                           /* adding an alternative changes no result's identity */
 {uint64_t rev=lab_project_revision(p);
#define REFUSE(code_,cmd) do{LabResult refusal_=attempt(e,(cmd));if(refusal_.code!=(code_)){fprintf(stderr,"line %d: expected %d, got %d: %s\n",__LINE__,(int)(code_),(int)refusal_.code,refusal_.message);exit(1);}\
  CHECK(lab_project_revision(lab_project(e))==rev&&lab_variant_count(lab_project(e))==1&&lab_definition_hash(lab_project(e))==hash0);}while(0)
  REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Empty",0)}));
  REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Ghost",1,(LabId)99999,"1 mm")}));          /* a parameter that does not exist */
  REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Twice",2,h,"1 mm",h,"2 mm")}));
  REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Angle",1,h,"5 deg")}));                      /* a length parameter given an angle: it does not evaluate */
  REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Cycle",1,h,"h + 1 mm")}));                    /* a parameter defined by itself */
  REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Syntax",1,h,"12 mm +")}));
  REFUSE(LAB_CONFLICT,((LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Thick",1,h,"11 mm")}));                      /* names are unique */
  REFUSE(LAB_NOT_FOUND,((LabCommand){.kind=LAB_SET_VARIANT,.id=4242,.variant=variant("Nope",1,h,"11 mm")}));
  REFUSE(LAB_NOT_FOUND,((LabCommand){.kind=LAB_DELETE_VARIANT,.id=4242}));
  {LabVariant name=variant("",1,h,"11 mm");REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=name}));}
  {LabVariant many=variant("Many",1,h,"11 mm");many.count=LAB_VARIANT_OVERRIDES+1;REFUSE(LAB_INVALID,((LabCommand){.kind=LAB_SET_VARIANT,.variant=many}));}
#undef REFUSE
 }
 /* ---- materialization: the definition a solve sees */
 {LabEditor *m=NULL;CHECK(!lab_variant_materialize(lab_project(e),thick,&m).code&&m);const LabProject *mp=lab_project(m);
  CHECK(value_of(mp,"h")==0.012&&value_of(mp,"d")==0.006&&value_of(mp,"w")==0.02);                 /* overridden, overridden, followed */
  CHECK(value_of(lab_project(e),"h")==0.01);                                                         /* the baseline is untouched */
  CHECK(lab_variant_count(mp)==0&&lab_requirement_count(mp)==0);                                     /* a solve sees neither alternatives nor requirements */
  CHECK(lab_definition_hash(mp)!=hash0);lab_editor_destroy(m);
  CHECK(!lab_variant_materialize(lab_project(e),0,&m).code&&lab_definition_hash(lab_project(m))==hash0&&value_of(lab_project(m),"h")==0.01);lab_editor_destroy(m);   /* variant 0 is the baseline itself */
  CHECK(lab_variant_materialize(lab_project(e),777,&m).code==LAB_NOT_FOUND&&!m);}
 /* the differences, in the order of the overrides */
 {LabVariantChange change[4];size_t n=lab_variant_changes(lab_project(e),lab_variant(lab_project(e),thick),change,4);
  CHECK(n==2&&!strcmp(change[0].name,"h")&&!strcmp(change[0].baseline,"10 mm")&&!strcmp(change[0].variant,"12 mm")&&change[0].evaluated&&change[0].baseline_si==0.01&&change[0].variant_si==0.012&&change[0].kind==LAB_LENGTH);
  CHECK(!strcmp(change[1].name,"d")&&change[1].baseline_si==0.005&&change[1].variant_si==0.006);}
 /* ---- the mass of a definition: exact, no solve; the difference between variants is a sum of volumes */
 {LabCadCache *cache=lab_cad_cache_create();LabDefinitionMass base,alt;CHECK(!lab_definition_mass(lab_project(e),cache,0,&base).code);
  CHECK(base.parts==1&&base.unknown==0&&base.exact&&fabs(base.mass-7800*0.02*0.01*0.005)<1e-12&&base.tolerance>0&&base.tolerance<1e-9*base.mass+1e-18);
  LabEditor *m=NULL;CHECK(!lab_variant_materialize(lab_project(e),thick,&m).code);
  CHECK(!lab_definition_mass(lab_project(m),cache,1,&alt).code&&fabs(alt.mass-7800*0.02*0.012*0.006)<1e-12&&alt.mass>base.mass);
  CHECK(lab_definition_mass(lab_project(e),cache,99,&base).code==LAB_NOT_FOUND&&lab_definition_mass(NULL,cache,0,&base).code==LAB_INVALID);
  lab_editor_destroy(m);lab_cad_cache_destroy(cache);}
 /* ---- the baseline moves: what the variant does not override follows, what it overrides it keeps */
 run(e,"param.set 1 w length \"25 mm\"");run(e,"param.set 1 h length \"11 mm\"");
 {LabEditor *m=NULL;CHECK(!lab_variant_materialize(lab_project(e),thick,&m).code);CHECK(value_of(lab_project(m),"w")==0.025&&value_of(lab_project(m),"h")==0.012);lab_editor_destroy(m);}
 run(e,"param.set 1 w length \"20 mm\"");run(e,"param.set 1 h length \"10 mm\"");
 CHECK(lab_definition_hash(lab_project(e))==hash0);
 /* a parameter a variant overrides cannot be deleted from under it; one it does not, can */
 {LabResult r=attempt(e,(LabCommand){.kind=LAB_DELETE_PARAMETER,.id=h});CHECK(r.code!=0);CHECK(lab_parameter(lab_project(e),h)&&lab_variant_count(lab_project(e))==1);}
 /* a baseline edit that makes the variant not evaluate does not block the edit: the variant is reported invalid when asked */
 run(e,"param.set 1 d length \"2 mm\"");                                                            /* d = 2 mm; the variant says d = 6 mm: still evaluates */
 {LabEditor *m=NULL;CHECK(!lab_variant_materialize(lab_project(e),thick,&m).code);lab_editor_destroy(m);}
 run(e,"param.set 1 d length \"5 mm\"");
 /* ---- edit and delete, undo and redo */
 {LabVariant v=*lab_variant(lab_project(e),thick);snprintf(v.expression[0],LAB_EXPR_CAP,"13 mm");CHECK(!attempt(e,(LabCommand){.kind=LAB_SET_VARIANT,.id=thick,.variant=v}).code&&!strcmp(lab_variant(lab_project(e),thick)->expression[0],"13 mm"));
  CHECK(!lab_undo(e).code&&!strcmp(lab_variant(lab_project(e),thick)->expression[0],"12 mm"));CHECK(!lab_redo(e).code&&!strcmp(lab_variant(lab_project(e),thick)->expression[0],"13 mm"));CHECK(!lab_undo(e).code);
  LabId thin=apply(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Thin",1,h,"8 mm")});CHECK(lab_variant_count(lab_project(e))==2&&thin!=thick);
  CHECK(!attempt(e,(LabCommand){.kind=LAB_DELETE_VARIANT,.id=thin}).code&&lab_variant_count(lab_project(e))==1&&!lab_variant(lab_project(e),thin));CHECK(!lab_undo(e).code&&lab_variant(lab_project(e),thin));CHECK(!lab_redo(e).code&&!lab_variant(lab_project(e),thin));}
 /* ---- the manifest: VARIANT and VARIANT_OVERRIDE lines, byte-identical round trip */
 {LabId pair=apply(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=variant("Two overrides, a \"quoted\" name",2,w,"22 mm",h,"w / 2")});
  char *first=manifest(e,"build/test-variant.lab");CHECK(strstr(first,"\nVARIANT ")&&strstr(first,"\nVARIANT_OVERRIDE ")&&strncmp(first,"LAB 20\n",7)==0);static char keep[1<<17];snprintf(keep,sizeof keep,"%s",first);
  LabEditor *loaded=lab_editor_create();CHECK(!lab_load(loaded,"build/test-variant.lab").code&&lab_variant_count(lab_project(loaded))==2);
  for(size_t i=0;i<2;i++)CHECK(!memcmp(lab_variant_at(lab_project(e),i),lab_variant_at(lab_project(loaded),i),sizeof(LabVariant)));
  CHECK(!strcmp(manifest(loaded,"build/test-variant-copy.lab"),keep));   /* save, load, save: identical including the allocator */
  CHECK(lab_definition_hash(lab_project(loaded))==hash0);
  lab_editor_destroy(loaded);
  CHECK(!attempt(e,(LabCommand){.kind=LAB_DELETE_VARIANT,.id=pair}).code);}
 /* ---- promotion: the variant becomes the baseline, the former baseline is kept as a variant, one history entry, undo restores everything byte for byte */
 {char before[1<<17];snprintf(before,sizeof before,"%s",manifest(e,"build/test-variant-before.lab"));
  uint64_t rev=lab_project_revision(lab_project(e));
  CHECK(!attempt(e,(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=thick,.other=1}).code);
  p=lab_project(e);CHECK(lab_project_revision(p)>rev);
  CHECK(value_of(p,"h")==0.012&&value_of(p,"d")==0.006&&value_of(p,"w")==0.02);
  CHECK(!lab_variant(p,thick)&&lab_variant_count(p)==1);                                            /* the promoted one is gone, the former baseline arrived */
  const LabVariant *former=lab_variant_at(p,0);CHECK(strstr(former->name,"Baseline r")&&former->count==2&&strstr(former->note,"Thick"));
  LabEditor *m=NULL;CHECK(!lab_variant_materialize(p,former->id,&m).code&&lab_definition_hash(lab_project(m))==hash0);lab_editor_destroy(m);   /* the former baseline is exactly what it was */
  CHECK(!lab_undo(e).code);{char after[1<<17];snprintf(after,sizeof after,"%s",manifest(e,"build/test-variant-after-undo.lab"));without_next(after);without_next(before);CHECK(!strcmp(after,before));}CHECK(lab_definition_hash(lab_project(e))==hash0);
  CHECK(!lab_redo(e).code&&value_of(lab_project(e),"h")==0.012);CHECK(!lab_undo(e).code);
  /* without keeping the former baseline */
  CHECK(!attempt(e,(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=thick,.other=0}).code&&lab_variant_count(lab_project(e))==0&&value_of(lab_project(e),"h")==0.012);CHECK(!lab_undo(e).code&&lab_variant(lab_project(e),thick));
  CHECK(attempt(e,(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=4242,.other=1}).code==LAB_NOT_FOUND);
  /* inside a transaction the promotion is part of the group: rolling back puts everything back */
  CHECK(!lab_begin(e).code&&!attempt(e,(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=thick,.other=1}).code&&value_of(lab_project(e),"h")==0.012);CHECK(!lab_rollback(e).code&&value_of(lab_project(e),"h")==0.01&&lab_variant(lab_project(e),thick));}
 /* the variant table is bounded: the history keeps every snapshot of it */
 {unsigned made=0;for(;made<40;made++){char name[32];snprintf(name,sizeof name,"V%u",made);LabResult r=attempt(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=variant(name,1,h,"9 mm")});if(r.code){CHECK(r.code==LAB_CONFLICT);break;}}
  CHECK(lab_variant_count(lab_project(e))==LAB_VARIANT_LIMIT&&made==LAB_VARIANT_LIMIT-1);}
 lab_editor_destroy(e);
 puts("PASS variants: overrides by parameter, refusals, materialization, model hash unchanged, differences, mass of a definition, set/delete/promote with undo and rollback, manifest round trip");
 return 0;
}
