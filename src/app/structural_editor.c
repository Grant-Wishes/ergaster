#include "lab/nonlinear.h"
#include "../app/app.h"
#include "results.h"
#include "lab/structural.h"
#include "lab/submodel.h"
#include "lab/structural_metrics.h"
#include "lab/thermal_fem.h"
#include "../agent/records.h"
#include "engineering_fields.h"
#include "reduced_structural_view.h"
#include "nonlinear_curves_view.h"
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
struct LabStructuralUi {
 LabThermalFemResult *heat;LabId heat_study;bool show_heat;
 LabReducedMesh reduced_preview;
 LabFemCache *cache;const LabFemMesh *preview;uint64_t preview_revision;
 LabStructuralResult *results[16];size_t count,selected,compare;
 LabId study,record;unsigned tab,page,map,mode,curve,zone_view;size_t probe;
 bool advanced,path_edit;bool edges,nodes,deformed,overlay,reactions,animate,manual_range;
 char result_path[512];
 LabFemConvergence convergence;bool convergence_valid;double convergence_threshold;
 double scale,minimum,maximum,modal_scale;float scroll;
 LabCurveView curves;const LabStructuralResult *curve_result;unsigned curve_plain;int nav_rows;   /* Phase 23H-close, Mac cycle 23C: the equilibrium-path chart (curve 5 of the nonlinear plot) */
};
static struct LabStructuralUi *state(LabApp *a){if(!a->structural){a->structural=calloc(1,sizeof *a->structural);if(a->structural){a->structural->cache=lab_fem_cache_create();a->structural->edges=true;a->structural->deformed=true;a->structural->scale=100;a->structural->convergence_threshold=.05;}}return a->structural;}
LabResult lab_structural_ui_adopt(LabApp *a,LabStructuralResult *r){
 struct LabStructuralUi *s=state(a);LabResult status={.code=LAB_OK};
 if(!s||!r){status.code=LAB_OOM;snprintf(status.message,sizeof status.message,"Structural result owner unavailable");return status;}
 if(s->count==16){status.code=LAB_CONFLICT;snprintf(status.message,sizeof status.message,"Structural result limit 16");return status;}
 s->results[s->count]=r;s->selected=s->count++;s->preview=NULL;lab_reduced_mesh_free(&s->reduced_preview);s->show_heat=false;s->study=r->study;
 snprintf(status.message,sizeof status.message,"Structural result available in Analyze");return status;
}
void lab_structural_ui_select_study(LabApp *a,LabId study){struct LabStructuralUi *s=state(a);if(!s)return;s->study=study;for(size_t i=0;i<s->count;i++)if(s->results[i]->study==study)s->selected=i;}
void lab_structural_ui_destroy(LabApp *a){if(a->structural){for(size_t i=0;i<a->structural->count;i++)lab_structural_result_destroy(a->structural->results[i]);lab_curve_view_destroy(&a->structural->curves);lab_thermal_fem_destroy(a->structural->heat);lab_fem_cache_destroy(a->structural->cache);lab_reduced_mesh_free(&a->structural->reduced_preview);free(a->structural);a->structural=NULL;}}
static void message(LabApp *a,LabCode code,const char *text){LabResult r={.code=code};snprintf(r.message,sizeof r.message,"%s",text);lab_app_status(a,r);}
static LabId apply(LabApp *a,LabCommand command){LabResult r=lab_apply(a->editor,&command);lab_app_status(a,r);return r.code?0:r.id;}
static bool numeric(LabApp *a,unsigned id,float x,float *y,const char *label,double *value,const char *unit){
 lab_text_size(&a->canvas,x,*y+5,label,lab_design()->muted,13,LAB_FONT_UI);bool edited=lab_ui_quantity(&a->ui,&a->canvas,id,(LabRect){x+154,*y,132,28},value,unit);*y+=34;return edited;
}
static void new_study(LabApp *a){struct LabStructuralUi *s=state(a);const LabProject *p=lab_project(a->editor);if(!a->selected||!lab_entity(p,a->selected)){message(a,LAB_INVALID,"Select a CAD Part in BUILD first");return;}if(lab_begin(a->editor).code)return;
 LabId material=lab_entity_material(p,a->selected);if(!material)material=apply(a,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=2700,.name="Generic structural example (unverified)"}});
 LabId elastic=material?apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=material,.young=70e9,.poisson=.33,.expansion=23e-6,.reference_temperature=293.15,.provenance="Unverified generic example; replace with sourced values"}}):0;
 LabStructuralStudy study=lab_structural_defaults();LabMeasurements m;if(!lab_cad_measure(a->cad,a->selected,&m).code)study.size=fmax(1e-6,lab_sub(m.maximum,m.minimum).x/8);
 LabId id=elastic?apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=study}):0;
 LabId region=id?apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=id,.part=a->selected,.material=elastic,.temperature=293.15}}):0;
 if(region){lab_app_status(a,lab_commit(a->editor));s->study=id;s->record=id;s->tab=0;}else if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);
}
static const LabStructuralRegion *region_for(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==study)return lab_structural_region_at(p,i);return NULL;}
static void support_or_load(LabApp *a,bool load){struct LabStructuralUi *s=state(a);const LabStructuralRegion *region=region_for(lab_project(a->editor),s->study);if(!region){message(a,LAB_INVALID,"Create a study region first");return;}LabMeasurements m;LabResult status=lab_cad_measure(a->cad,region->part,&m);if(status.code){lab_app_status(a,status);return;}
 if(load){LabStructuralLoad v={.study=s->study,.region=region->id,.selector=1,.coordinate=m.maximum.x,.tolerance=1e-8,.z=-1};if(!lab_structural_study(lab_project(a->editor),s->study)->idealization&&a->picked_surface.part==region->part){v.selector=0;v.generator=a->picked_surface.generator;v.element=a->picked_surface.element;v.side=a->picked_surface.side;v.role=a->picked_surface.role;}s->record=apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load=v});s->tab=4;}
 else{LabStructuralBC v={.study=s->study,.region=region->id,.selector=1,.coordinate=m.minimum.x,.tolerance=1e-8,.mask=lab_structural_study(lab_project(a->editor),s->study)->idealization?63:7};if(!lab_structural_study(lab_project(a->editor),s->study)->idealization&&a->picked_surface.part==region->part){v.selector=0;v.generator=a->picked_surface.generator;v.element=a->picked_surface.element;v.side=a->picked_surface.side;v.role=a->picked_surface.role;}s->record=apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=v});s->tab=3;}s->page=0;
}
/* UI-2: the synchronous solve of the window is gone: a structural study runs in Study, in the background (results.c). */
static const AgentRecord *record_type(unsigned tab){const char *names[]={"structural.study","structural.region","structural.material","structural.bc","structural.load","thermal_fem.study","thermal_fem.bc","structural.nonlinear","structural.plastic","structural.property","structural.path","structural.contact","structural.section","structural.idealization","structural.boundary","structural.submodel"};return lab_agent_record(names[tab%16]);}
static bool in_study(const LabProject *p,const AgentRecord *record,const void *v,LabId study){if(!strcmp(record->name,"structural.boundary")){const LabStructuralBoundary *b=v;const LabStructuralLoad *l=lab_structural_load(p,b->source);const LabStructuralBC *bc=lab_structural_bc(p,b->source);return (l&&l->study==study)||(bc&&bc->study==study);}
 if(!strcmp(record->name,"structural.section")){for(size_t i=0;i<lab_structural_idealization_count(p);i++){const LabStructuralIdealization *d=lab_structural_idealization_at(p,i);const LabStructuralRegion *r=lab_structural_region(p,d->region);if(r&&r->study==study&&d->section==((const LabStructuralSection*)v)->id)return true;}return false;}
 if(!strcmp(record->name,"structural.idealization")){const LabStructuralRegion *r=lab_structural_region(p,((const LabStructuralIdealization*)v)->region);return r&&r->study==study;}
 if(!strcmp(record->name,"thermal_fem.study"))return ((const LabThermalFemStudy*)v)->mesh_study==study;
 if(!strcmp(record->name,"thermal_fem.bc")){const LabThermalFemStudy *heat=lab_thermal_fem_study(p,((const LabThermalFemBC*)v)->study);return heat&&heat->mesh_study==study;}if(!strcmp(record->name,"structural.study"))return *(const LabId*)v==study;if(!strcmp(record->name,"structural.material")||!strcmp(record->name,"structural.plastic")||!strcmp(record->name,"structural.property"))return true;const LabId *ids=v;return ids[1]==study;}
static void add_nonlinear_definition(LabApp *a,unsigned tab){
 struct LabStructuralUi *ui=state(a);const LabProject *p=lab_project(a->editor);
 const LabStructuralStudy *study=lab_structural_study(p,ui->study);if(!study){message(a,LAB_INVALID,"Choose a structural study");return;}
 LabStructuralStudy definition=*study;LabStructuralRegion region={0};for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->study==study->id){region=*lab_structural_region_at(p,i);break;}
 if(!region.id){message(a,LAB_REFERENCE_MISSING,"Assign a structural region first");return;}
 LabCommand command={0};
 if(tab==7){command.kind=LAB_SET_STRUCTURAL_NONLINEAR;command.structural_nonlinear=lab_structural_nonlinear_defaults(study->id);if(study->idealization==2)command.structural_nonlinear.geometric=1;}
 else if(tab==8){command.kind=LAB_SET_STRUCTURAL_PLASTIC;command.structural_plastic=(LabStructuralPlastic){.material=region.material,.yield=250e6,.hardening=0,.plastic_limit=.05};}
 else if(tab==9){const LabStructuralMaterial *m=lab_structural_material(p,region.material);double temperature=m->reference_temperature;for(size_t i=0;i<lab_structural_property_count(p);i++){const LabStructuralProperty *v=lab_structural_property_at(p,i);if(v->material==m->id&&v->property==0)temperature=fmax(temperature,v->temperature+100);}command.kind=LAB_SET_STRUCTURAL_PROPERTY;command.structural_property=(LabStructuralProperty){.material=m->id,.temperature=temperature,.value=m->young};}
 else if(tab==10){unsigned sequence=0;for(size_t i=0;i<lab_structural_path_count(p);i++)if(lab_structural_path_at(p,i)->study==study->id)sequence=lab_structural_path_at(p,i)->sequence+1;command.kind=LAB_SET_STRUCTURAL_PATH;command.structural_path=(LabStructuralPath){.study=study->id,.sequence=sequence,.load=1,.displacement=1,.thermal=1};}
 else if(tab==11){LabMeasurements bounds;LabResult status=lab_cad_measure(a->cad,region.part,&bounds);if(status.code){lab_app_status(a,status);return;}command.kind=LAB_SET_STRUCTURAL_CONTACT;command.structural_contact=(LabStructuralContact){.study=study->id,.region=region.id,.selector=1,.axis=0,.coordinate=bounds.maximum.x,.tolerance=1e-8,.nx=-1,.offset=-bounds.maximum.x-.001};}
 else return;
 if(lab_begin(a->editor).code)return;
 definition.type=2;
 if(!apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=definition.id,.structural_study=definition})){if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);return;}
 LabId id=apply(a,command);if(id){lab_app_status(a,lab_commit(a->editor));ui->tab=tab;ui->record=id;ui->page=0;}else if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);
}
static void create_section(LabApp *a){
 struct LabStructuralUi *ui=state(a);const LabStructuralRegion *r=region_for(lab_project(a->editor),ui->study);if(!r){message(a,LAB_REFERENCE_MISSING,"Choose a structural region first");return;}LabId region=r->id;LabMeasurements m;LabResult status=lab_cad_measure(a->cad,r->part,&m);if(status.code){lab_app_status(a,status);return;}LabVec3 size=lab_sub(m.maximum,m.minimum);
 if(size.x<=0||size.y<=0||size.z<=0){message(a,LAB_INVALID,"Prismatic definition needs positive dimensions");return;}
 if(lab_begin(a->editor).code)return;
 LabId section=apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.structural_section={.family=0,.width=size.y,.height=size.z,.web=.1*fmin(size.y,size.z),.flange=.1*fmin(size.y,size.z),.name="Explicit section — review shape and dimensions"}});
 LabId idealization=section?apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_IDEALIZATION,.structural_idealization={.region=region,.section=section,.length=size.x,.ox=m.minimum.x,.oy=(m.minimum.y+m.maximum.y)/2,.oz=(m.minimum.z+m.maximum.z)/2,.ax=1,.yy=1}}):0;
 if(idealization){lab_app_status(a,lab_commit(a->editor));ui->tab=12;ui->record=section;ui->page=0;}else if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);
}
static void preview_mesh(LabApp *a){struct LabStructuralUi *s=state(a);const LabProject *p=lab_project(a->editor);const LabStructuralStudy *study=lab_structural_study(p,s->study);s->preview=NULL;lab_reduced_mesh_free(&s->reduced_preview);if(!study)return;lab_app_status(a,study->idealization?lab_reduced_mesh(p,a->cad,s->study,&s->reduced_preview):lab_fem_cached_mesh(s->cache,p,a->cad,s->study,&s->preview));s->preview_revision=lab_project_revision(p);}
static LabReducedView reduced_view(struct LabStructuralUi *s,const LabStructuralResult *r){
 double scale=s->scale;if(r&&r->mode_count){const double *mode=r->modes+6*lab_structural_node_count(r)*(s->mode%r->mode_count);double peak=0;for(size_t i=0;i<lab_structural_node_count(r);i++)peak=fmax(peak,hypot(hypot(mode[6*i],mode[6*i+1]),mode[6*i+2]));scale=peak>0?.02/peak:0;if(s->animate)scale*=sin(lab_monotonic_seconds()*3);}
 return (LabReducedView){.map=s->map,.mode=s->mode,.scale=scale,.minimum=s->minimum,.maximum=s->maximum,.deformed=s->deformed,.edges=s->edges,.overlay=s->overlay,.normals=s->nodes,.manual=s->manual_range};
}
static void create_local_submodel(LabApp *a){
 struct LabStructuralUi *ui=state(a);const LabProject *p=lab_project(a->editor);const LabStructuralStudy *parent=lab_structural_study(p,ui->study);const LabStructuralRegion *region=region_for(p,ui->study);
 if(!parent||parent->type||!parent->idealization||!region){message(a,LAB_INVALID,"Select a static Beam or Shell study first");return;}
 LabStructuralStudy local=*parent;LabStructuralRegion lr=*region;LabId global=parent->id,global_region=region->id;local.id=0;local.idealization=0;local.element_order=2;local.size=fmin(local.size,.005);snprintf(local.name,sizeof local.name,"Local verification");if(lab_begin(a->editor).code)return;
 LabId study=apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=local});lr.id=0;lr.study=study;LabId rid=study?apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region=lr}):0;
 LabId sub=rid?apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel={.study=study,.global_study=global,.region=rid,.global_region=global_region,.begin=.4,.end=.6,.mapping_tolerance=1e-7,.name="Selected local span: edit begin/end"}}):0;
 if(sub){lab_app_status(a,lab_commit(a->editor));ui->study=study;ui->record=sub;ui->tab=15;ui->page=0;}else if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);
}
static void inspector(LabApp *a){struct LabStructuralUi *s=state(a);float x=a->viewport.x+a->viewport.w+12,y=84-a->inspector_scroll;const LabProject *p=lab_project(a->editor);const char *tabs[]={"Study","Region","Material","Supports","Loads","Heat study","Heat boundary","Nonlinear","J2","Property","Load path","Contact","Section","Idealization frame","Load / support region","Local submodel"};
 lab_text_size(&a->canvas,x,y,tabs[s->tab],lab_design()->text,17,LAB_FONT_UI);y+=34;
 const AgentRecord *record=record_type(s->tab);const void *selected=NULL;size_t count=record->count(p);for(size_t i=0;i<count;i++){const void *v=record->at(p,i);if(!in_study(p,record,v,s->study))continue;if(!selected)selected=v;if(*(const LabId*)v==s->record){selected=v;break;}}
 if(s->tab>=7&&s->tab<12){if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,280,25},"Add nonlinear definition",false)){add_nonlinear_definition(a,s->tab);return;}y+=31;}
 if(!selected&&(s->tab==12||s->tab==13)){if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,280,28},"Create explicit section / frame",false))create_section(a);return;}
 if(!selected){lab_text_size(&a->canvas,x,y,"No definition selected",lab_design()->muted,13,LAB_FONT_UI);return;}s->record=*(const LabId*)selected;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,98,28},"Next record",false)){bool seen=false;for(size_t pass=0;pass<2;pass++)for(size_t i=0;i<count;i++){const void *v=record->at(p,i);if(in_study(p,record,v,s->study)){if(seen){s->record=*(const LabId*)v;return;}if(*(const LabId*)v==s->record)seen=true;}}}
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+104,y,98,28},"More fields",false))s->page=(s->page+1)%lab_engineering_pages(record);
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+208,y,78,28},"Delete",false)){apply(a,(LabCommand){.kind=s->tab>=5&&s->tab<=6?LAB_DELETE_THERMAL_FEM:LAB_DELETE_STRUCTURAL,.id=s->record});return;}y+=33;
 char title[128];lab_record_name(p,record,selected,title,sizeof title);lab_text_size(&a->canvas,x,y,title,lab_design()->muted,12,LAB_FONT_MONO);
 y+=26;
 if(s->tab==3||s->tab==4){
  const LabStructuralBoundary *old=lab_boundary_for_source(p,s->record);unsigned choice=old?(s->tab==4?old->kind+1:old->kind-3):0;
  const char *load_names[]={"Direct","Distributed","Remote","Bearing"},*support_names[]={"Fixed","Pinned point","Roller","Remote support"};unsigned options=s->tab==4?4:4;
  lab_text_size(&a->canvas,x,y,s->tab==4?"Load application":"Support type",lab_design()->text,13,LAB_FONT_UI);y+=24;
  for(unsigned k=0;k<options;k++){if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+(k%2)*145,y+(k/2)*32,140,28},s->tab==4?load_names[k]:support_names[k],choice==k)){
    if(s->tab==4&&k==0){if(old)apply(a,(LabCommand){.kind=LAB_DELETE_STRUCTURAL,.id=old->id});return;}
    LabStructuralBoundary b=old?*old:(LabStructuralBoundary){.source=s->record,.zone=.01,.provenance="User selected engineering region"};b.kind=s->tab==4?k-1:k+3;
    if(!old){const LabStructuralRegion *reg=region_for(p,s->study);LabMeasurements bounds;if(reg&&!lab_cad_measure(a->cad,reg->part,&bounds).code){b.ox=s->tab==4?bounds.maximum.x:bounds.minimum.x;b.oy=(bounds.minimum.y+bounds.maximum.y)/2;b.oz=(bounds.minimum.z+bounds.maximum.z)/2;}}
    if(apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.id=b.id,.structural_boundary=b})){s->tab=14;s->record=b.id?b.id:lab_structural_boundary_at(lab_project(a->editor),lab_structural_boundary_count(lab_project(a->editor))-1)->id;s->page=0;}return;
   }}y+=70;
 }
 LabCommand command={.kind=record->edit,.id=s->record};char *data=(char*)&command+record->offset;memcpy(data,selected,record->size);bool changed=false;
 changed=lab_engineering_fields(a,record,data,8100,s->page,x,&y,a->width-x-14);
 if(changed){apply(a,command);return;}
 if(s->tab==0){
  LabStructuralStudy study=*(const LabStructuralStudy*)selected;lab_text_size(&a->canvas,x,y,"Idealization",lab_design()->muted,13,LAB_FONT_UI);y+=23;
  if(lab_engineering_enum(a,"structural.study","idealization",&study.idealization,(LabRect){x,y,280,28})){bool defined=false;for(size_t i=0;i<lab_structural_idealization_count(p);i++){const LabStructuralRegion *r=lab_structural_region(p,lab_structural_idealization_at(p,i)->region);if(r&&r->study==study.id)defined=true;}if(study.idealization&&!defined)message(a,LAB_INVALID,"Define and review section / frame before selecting Beam or Shell");else apply(a,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study.id,.structural_study=study});return;}y+=34;
  if(study.idealization==2&&study.type==2){lab_text_size(&a->canvas,x,y,"Elastic shell · dead loads · rotation < 180°",lab_design()->muted,12,LAB_FONT_UI);y+=24;}
  if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,280,28},"Section / orientation",false)){s->tab=12;s->record=0;s->page=0;return;}
 }
 if(s->tab==12){LabSectionProperties properties;LabResult result=lab_structural_section_evaluate(p,s->record,&properties,NULL);if(!result.code){char text[180];snprintf(text,sizeof text,"A %.5g m² · Iy %.5g m⁴",properties.area,properties.iy);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=23;snprintf(text,sizeof text,"Iz %.5g m⁴ · J %.5g m⁴",properties.iz,properties.j);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=23;const LabStructuralRegion *region=region_for(p,s->study);if(region){const LabStructuralMaterial *material=lab_structural_material(p,region->material);snprintf(text,sizeof text,"Mass/length %.5g kg/m",properties.area*lab_material(p,material->material)->density);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=23;}
  if(properties.warping_model){snprintf(text,sizeof text,"Open section · shear centre %.3g mm from centroid · Cw %.3g mm⁶",1e3*hypot(properties.sc_y,properties.sc_z),properties.cw*1e18);lab_text_size(&a->canvas,x,y,text,lab_design()->warning,12,LAB_FONT_MONO);y+=23;lab_text_size(&a->canvas,x,y,"Beam: centroid axis, Saint-Venant torsion only · advisory; the shell decides",lab_design()->muted,12,LAB_FONT_UI);}}}


}
static double scalar(const struct LabStructuralUi *s,const LabStructuralResult *r,size_t element){const LabFemElementResult *v=r->elements+element;if(r->nonlinear&&s->map>=6){const LabNonlinearResult *n=r->nonlinear;double value=0;if(s->map<=8){for(unsigned q=0;q<n->quadrature;q++){const LabMaterialState *ip=n->state+element*n->quadrature+q;value=fmax(value,s->map==6?ip->equivalent_plastic_strain:s->map==7?(ip->equivalent_plastic_strain>0?1:0):ip->plastic_work);}return value;}const LabFemTet *t=r->mesh.elements+element;for(unsigned q=0;q<lab_fem_nodes(&r->mesh);q++)value+=s->map==9?n->contact_pressure[t->node[q]]:n->contact_gap[t->node[q]];return value/lab_fem_nodes(&r->mesh);}if(s->map==1)return v->von_mises;if(s->map==2)return v->principal[0];if(s->map==3){double q=0;for(unsigned i=0;i<6;i++)q+=v->strain[i]*v->strain[i];return sqrt(q);}if(s->map==4)return r->mesh.elements[element].quality;if(s->map==5)return v->temperature;double q=0;unsigned count=r->mesh.order==2?10:4;for(unsigned i=0;i<count;i++){size_t n=r->mesh.elements[element].node[i]*3;q+=hypot(hypot((r->mode_count?r->modes+(s->mode%r->mode_count)*r->mesh.node_count*3:r->displacement)[n],(r->mode_count?r->modes+(s->mode%r->mode_count)*r->mesh.node_count*3:r->displacement)[n+1]),(r->mode_count?r->modes+(s->mode%r->mode_count)*r->mesh.node_count*3:r->displacement)[n+2]);}return q/count;}
static LabColor map_color(double f){f=fmin(1,fmax(0,f));return (LabColor){.12f+.80f*f,.20f+.67f*f,.43f-.2f*f,1};}
static double heat_scalar(const LabThermalFemResult *r,size_t element){const LabFemTet *t=r->mesh.elements+element;double value=0;for(unsigned j=0;j<lab_fem_nodes(&r->mesh);j++)value+=r->temperature[t->node[j]]*(r->mesh.order==2?(j<4?-.125:.25):.25);return value;}
static void new_heat_study(LabApp *a){struct LabStructuralUi *s=state(a);const LabProject *p=lab_project(a->editor);if(!lab_structural_study(p,s->study)){message(a,LAB_INVALID,"Choose a mesh study first");return;}if(lab_begin(a->editor).code)return;bool ok=true;LabId first_region=0,part=0;
 for(size_t i=0;i<lab_structural_region_count(p);i++){LabStructuralRegion copy=*lab_structural_region_at(p,i);const LabStructuralRegion *region=&copy;if(region->study!=s->study)continue;LabId base=lab_structural_material(p,region->material)->material;bool found=false;for(size_t j=0;j<lab_thermal_material_count(p);j++)if(lab_thermal_material_at(p,j)->material==base)found=true;if(!found)ok=ok&&apply(a,(LabCommand){.kind=LAB_SET_THERMAL_MATERIAL,.thermal_material={.version=1,.material=base,.specific_heat=1000,.conductivity=1,.minimum_temperature=200,.maximum_temperature=1000,.provenance="Unverified generic heat example; replace with material data"}});if(!first_region){first_region=region->id;part=region->part;}}
 LabId id=ok?apply(a,(LabCommand){.kind=LAB_SET_THERMAL_FEM_STUDY,.thermal_fem_study={.mesh_study=s->study,.version=1,.steps=100,.iterations=20000,.initial_temperature=300,.dt=.01,.tolerance=1e-9,.name="Spatial heat — edit example boundaries"}}):0;LabMeasurements m;if(id&&first_region&&!lab_cad_measure(a->cad,part,&m).code){ok=apply(a,(LabCommand){.kind=LAB_SET_THERMAL_FEM_BC,.thermal_fem_bc={.study=id,.region=first_region,.selector=1,.axis=0,.coordinate=m.minimum.x,.tolerance=1e-8,.temperature=400}})!=0;ok=ok&&apply(a,(LabCommand){.kind=LAB_SET_THERMAL_FEM_BC,.thermal_fem_bc={.study=id,.region=first_region,.selector=1,.axis=0,.coordinate=m.maximum.x,.tolerance=1e-8,.type=2,.temperature=300,.coefficient=10}});}else ok=false;
 if(ok){lab_app_status(a,lab_commit(a->editor));s->heat_study=id;s->tab=5;s->record=id;s->page=0;}else if(lab_in_transaction(a->editor))(void)lab_rollback(a->editor);
}
static const LabFemMesh *display_mesh(LabApp *a,const LabStructuralResult **result){struct LabStructuralUi *s=state(a);*result=NULL;if(!s)return NULL;if(s->show_heat&&s->heat)return &s->heat->mesh;if(s->preview&&s->preview_revision==lab_project_revision(lab_project(a->editor)))return s->preview;if(s->count){*result=s->results[s->selected];return &(*result)->mesh;}return NULL;}
static LabVec3 point(const struct LabStructuralUi *s,const LabStructuralResult *r,const LabFemMesh *m,uint32_t node,double time){LabVec3 p=m->nodes[node];if(!r||!s->deformed)return p;const double *u=r->displacement;double scale=s->scale;if(r->mode_count){u=r->modes+(s->mode%r->mode_count)*m->node_count*3;scale=s->modal_scale;if(s->animate)scale*=sin(time*3);}return lab_add(p,lab_vec(u[3*node]*scale,u[3*node+1]*scale,u[3*node+2]*scale));}
LabRect lab_structural_viewport(const LabApp *a){LabRect r=a->viewport;if(lab_study_active(a)||lab_result_active(a))return r;if(a->structural_panel&&a->workspace==LAB_WORKSPACE_ANALYZE){r.y+=118;r.h=fmaxf(80,r.h-368);}return r;}
void lab_structural_render(LabApp *a){if(lab_study_active(a)||lab_result_active(a))return;if(!a->structural_panel||(a->workspace!=LAB_WORKSPACE_SIMULATE&&a->workspace!=LAB_WORKSPACE_ANALYZE))return;struct LabStructuralUi *s=state(a);const LabStructuralResult *r;const LabFemMesh *m=display_mesh(a,&r);if(s->reduced_preview.node_count&&s->preview_revision==lab_project_revision(lab_project(a->editor))){LabReducedView view=reduced_view(s,NULL);lab_reduced_view_draw(a,lab_structural_viewport(a),&s->reduced_preview,NULL,&view);return;}if(!m)return;if(r&&r->reduced){if(s->reactions){double peak=0;for(size_t i=0;i<r->reduced->mesh.node_count;i++)peak=fmax(peak,hypot(hypot(r->reaction[6*i],r->reaction[6*i+1]),r->reaction[6*i+2]));if(peak>0)for(size_t i=0;i<r->reduced->mesh.node_count;i++){LabVec3 v=lab_vec(r->reaction[6*i],r->reaction[6*i+1],r->reaction[6*i+2]);if(lab_dot(v,v)>peak*peak*.0004)lab_render_line(&a->canvas,&a->camera,lab_structural_viewport(a),r->reduced->mesh.nodes[i],lab_add(r->reduced->mesh.nodes[i],lab_mul(v,.02/peak)),lab_design()->warning,2);}}LabReducedView view=reduced_view(s,r);lab_reduced_view_draw(a,lab_structural_viewport(a),&r->reduced->mesh,r,&view);return;}if(r&&r->mode_count){s->map=0;const double *mode=r->modes+(s->mode%r->mode_count)*m->node_count*3;double peak=0;for(size_t i=0;i<m->node_count*3;i++)peak=fmax(peak,fabs(mode[i]));s->modal_scale=peak>0?.02/peak:0;}double lo=INFINITY,hi=-INFINITY;if(r)for(size_t i=0;i<m->element_count;i++){double v=scalar(s,r,i);lo=fmin(lo,v);hi=fmax(hi,v);}else if(s->show_heat&&s->heat){lo=s->heat->minimum;hi=s->heat->maximum;}else{lo=0;hi=1;}if(s->manual_range){lo=s->minimum;hi=s->maximum;}if(!(hi>lo))hi=lo+1;double time=lab_monotonic_seconds();
 for(size_t i=0;i<m->facet_count;i++)for(unsigned sub=0;sub<(m->order==2?4u:1u);sub++){LabFemFacet facet=m->facets[i];const unsigned triangles[4][3]={{0,3,5},{3,1,4},{5,4,2},{3,4,5}};if(m->order==2)for(unsigned j=0;j<3;j++)facet.node[j]=m->facets[i].node[triangles[sub][j]];const LabFemFacet *f=&facet;LabVec3 p[3];for(unsigned j=0;j<3;j++)p[j]=point(s,r,m,f->node[j],time);LabColor color=map_color(r?(scalar(s,r,f->element)-lo)/(hi-lo):s->show_heat&&s->heat?(heat_scalar(s->heat,f->element)-lo)/(hi-lo):m->elements[f->element].quality);lab_render_triangle(&a->canvas,&a->camera,lab_structural_viewport(a),p[0],p[1],p[2],color);if(s->edges)for(unsigned j=0;j<3;j++)lab_render_line(&a->canvas,&a->camera,lab_structural_viewport(a),p[j],p[(j+1)%3],lab_design()->border,1);if(s->overlay&&r)for(unsigned j=0;j<3;j++)lab_render_line(&a->canvas,&a->camera,lab_structural_viewport(a),m->nodes[f->node[j]],m->nodes[f->node[(j+1)%3]],lab_design()->muted,1);}
 if(r&&s->reactions){double peak=0;for(size_t i=0;i<m->node_count;i++)peak=fmax(peak,hypot(hypot(r->reaction[3*i],r->reaction[3*i+1]),r->reaction[3*i+2]));if(peak>0)for(size_t i=0;i<m->node_count;i++){LabVec3 v=lab_vec(r->reaction[3*i],r->reaction[3*i+1],r->reaction[3*i+2]);if(sqrt(lab_dot(v,v))>peak*.02)lab_render_line(&a->canvas,&a->camera,lab_structural_viewport(a),m->nodes[i],lab_add(m->nodes[i],lab_mul(v,.02/peak)),lab_design()->warning,2);}}
 a->canvas.world_count=a->canvas.count;
}
static double curve_x(const LabNonlinearIncrement *v,unsigned curve){return curve==0||curve==4?v->maximum_displacement:v->load;}
static double curve_y(const LabNonlinearIncrement *v,unsigned curve){switch(curve){case 1:return v->maximum_plastic_strain;case 2:return v->iterations;case 3:return v->plastic_work;case 4:return v->contact_force;default:return v->reaction;}}
/* Stability of the load-controlled path: inertia of the reduced tangent at every accepted equilibrium. */
static void stability_text(const LabNonlinearResult *n,char *text,size_t capacity){
 if(n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH)snprintf(text,capacity,"arc length: %s%s · %u critical point(s) · %u UNSTABLE increments",lab_nonlinear_termination_name(n->termination),n->complete?"":" (PARTIAL path)",n->critical_point_count,n->unstable_increments);   /* Phase 23H: a minimal honest line; the curves of the arc-length path are for the next UI cycle */
 else if(n->termination==LAB_NONLINEAR_TERMINATION_CRITICAL_POINT)snprintf(text,capacity,"STOPPED at critical point, load factor in [%.5g, %.5g]",n->critical.load_lo,n->critical.load_hi);
 else if(!n->inertia_available)snprintf(text,capacity,"stability not available (iterative solver)");
 else if(n->unstable_increments)snprintf(text,capacity,"%u UNSTABLE increments (path not stable)",n->unstable_increments);
 else if(n->unknown_increments)snprintf(text,capacity,"stability unverified for %u increments",n->unknown_increments);
 else snprintf(text,capacity,"all accepted equilibria stable (LDLT inertia)");
}
/* The sixth view of the nonlinear plot is the equilibrium path (load factor against a displacement, stability, critical points, how the path ended). It is the first view
   of a nonlinear shell result, which is the one that carries that information; the older views stay one click away. */
#define CURVE_PATH 5u
static bool path_chart_active(const struct LabStructuralUi *s){return s&&s->count&&s->curve==CURVE_PATH&&s->results[s->selected]->nonlinear;}
static void nonlinear_plot(LabApp *a,const LabNonlinearResult *n){
 float x=a->viewport.x+94,y=a->viewport.y+a->viewport.h-154,width=a->viewport.w-124,height=84; /* the plot, its tick labels and the two footnote lines end above the status bar; the legend above has its own room (L5) */
 if(width<100||a->viewport.h<460)return;
 struct LabStructuralUi *ui=state(a);const char *titles[]={"Reaction N / displacement m","Plastic strain / load factor","Newton iterations / load factor","Plastic work J / load factor","Contact force N / displacement m","Equilibrium path · load factor λ / displacement · stability · critical points"};
 if(ui->curve_result!=ui->results[ui->selected]){ui->curve_result=ui->results[ui->selected];if(ui->results[ui->selected]->reduced&&n->formulation==1)ui->curve=CURVE_PATH;else if(ui->curve==CURVE_PATH)ui->curve=0;ui->curve_plain=0;}
 if(ui->curve!=CURVE_PATH){
  float chart_width=fminf(190,width*.35f);
  if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y-30,width-chart_width-6,25},titles[ui->curve],false))ui->curve=(ui->curve+1)%5;   /* the older views cycle among themselves */
  if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+width-chart_width,y-30,chart_width,25},"Equilibrium path",false)){ui->curve_plain=ui->curve;ui->curve=CURVE_PATH;}
 }
 if(ui->curve==CURVE_PATH){
  LabRect view=lab_structural_viewport(a),chart={a->viewport.x+12,view.y-4,a->viewport.w-24,a->viewport.y+a->viewport.h-38-(view.y-4)};
  lab_curve_view_draw(a,&ui->curves,n,chart);if(ui->curves.leave)ui->curve=ui->curve_plain<5?ui->curve_plain:0;
  char text[192];const LabNonlinearIncrement *last=n->increments+n->increment_count-1;snprintf(text,sizeof text,"%u accepted / %u rejected · final Newton %u · R %.3g · du %.3g",n->accepted,n->rejected,n->increment_count?last->iterations:0,n->increment_count?last->residual:0.,n->increment_count?last->correction:0.);lab_text_fit(&a->canvas,(LabRect){x,a->viewport.y+a->viewport.h-36,a->viewport.w-24,16},text,lab_design()->muted,13,LAB_FONT_MONO); /* inside the pane, above the status bar (L4) */
  char state[160];stability_text(n,state,sizeof state);lab_text_fit(&a->canvas,(LabRect){x,a->viewport.y+a->viewport.h-20,a->viewport.w-24,16},state,n->termination||n->unstable_increments?lab_design()->text:lab_design()->muted,13,LAB_FONT_MONO);
  return;
 }
 double xmin=0,xmax=0,ymin=0,ymax=0;for(size_t i=0;i<n->increment_count;i++)if(n->increments[i].accepted){double xv=curve_x(n->increments+i,ui->curve),yv=curve_y(n->increments+i,ui->curve);xmin=fmin(xmin,xv);xmax=fmax(xmax,xv);ymin=fmin(ymin,yv);ymax=fmax(ymax,yv);}
 LabPlotTransform plot={.x0=xmin,.x1=fmax(xmax,xmin+1e-12),.y0=ymin,.y1=fmax(ymax,ymin+1e-12),.rect={x,y,width,height}};
 lab_scientific_axes(&a->canvas,&plot,"",ui->curve==0||ui->curve==4?"m":"",ui->curve==0||ui->curve==4?"N":ui->curve==3?"J":"");bool previous=false;float px=0,py=0;
 for(size_t i=0;i<n->increment_count;i++){const LabNonlinearIncrement *v=n->increments+i;if(!v->accepted)continue;float qx,qy;if(lab_plot_point(&plot,curve_x(v,ui->curve),curve_y(v,ui->curve),&qx,&qy)){if(previous)lab_line_2d(&a->canvas,px,py,qx,qy,2,lab_design()->plot[0]);lab_circle(&a->canvas,qx,qy,2,lab_design()->plot[0]);px=qx;py=qy;previous=true;}}
 char text[192];const LabNonlinearIncrement *last=n->increments+n->increment_count-1;
 snprintf(text,sizeof text,"%u accepted / %u rejected · final Newton %u · R %.3g · du %.3g",n->accepted,n->rejected,last->iterations,last->residual,last->correction);lab_text_fit(&a->canvas,(LabRect){x,a->viewport.y+a->viewport.h-36,a->viewport.w-24,16},text,lab_design()->muted,13,LAB_FONT_MONO); /* inside the pane, above the status bar (L4) */
 char state[160];stability_text(n,state,sizeof state);lab_text_fit(&a->canvas,(LabRect){x,a->viewport.y+a->viewport.h-20,a->viewport.w-24,16},state,n->termination||n->unstable_increments?lab_design()->text:lab_design()->muted,13,LAB_FONT_MONO);
}
static void result_ui(LabApp *a,float x,float y){struct LabStructuralUi *s=state(a);if(s->show_heat&&s->heat){const LabThermalFemResult *t=s->heat;char text[192];const char *title="Spatial heat / Numerical Quality";lab_text_size(&a->canvas,x,y,title,lab_design()->text,14,LAB_FONT_UI);y+=30;snprintf(text,sizeof text,"%.6g .. %.6g K",t->minimum,t->maximum);lab_text_size(&a->canvas,x,y,text,lab_design()->text,13,LAB_FONT_MONO);y+=25;snprintf(text,sizeof text,"%s FP64 / PCG %u / residual %.3g",lab_compute_backend_name(t->compute.backend),t->iterations,t->residual);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=25;snprintf(text,sizeof text,"Time %.6g s / %u steps",t->time,t->steps);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=25;snprintf(text,sizeof text,"Stored %.6g J / heat %.6g J",t->energy,t->heat_input);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=25;snprintf(text,sizeof text,"Balance %.3g / warnings %u",t->balance,t->warnings);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);y+=25;lab_text_size(&a->canvas,x,y,"UNVERIFIED: mesh/time refinement needed",lab_design()->warning,11,LAB_FONT_UI);return;}if(!s->count)return;LabStructuralResult *r=s->results[s->selected];
 unsigned warnings=0;for(unsigned bit=1;bit<=LAB_FEM_SECTION_MISMATCH;bit<<=1)warnings+=(r->diagnostics.warnings&bit)!=0;
 if(warnings){char count[64];snprintf(count,sizeof count,"%u scientific warning%s",warnings,warnings==1?"":"s");lab_text_size(&a->canvas,x,y,count,lab_design()->warning,15,LAB_FONT_UI);y+=26;for(unsigned bit=1;bit<=8192;bit<<=1)if(r->diagnostics.warnings&bit)lab_warning_callout(&a->canvas,(LabRect){x,0,a->width-x-14,0},&y,lab_fem_warning(bit));}
 if((!r->nonlinear&&s->map>=6)||(r->reduced&&r->mode_count))s->map=0;
 char text[192];snprintf(text,sizeof text,"Compute %s / FP%u",lab_compute_backend_name(r->compute.backend),r->compute.precision_bits);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,11,LAB_FONT_MONO);y+=22;const char *maps[]={"Displacement m","von Mises Pa","Principal 1 Pa","Strain (engineering)","Element quality","Temperature K","Equivalent plastic strain","Yielded history","Plastic work J/m3","Contact pressure Pa","Contact gap m"};
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,a->width-x-14,28},r->reduced?(r->mode_count?"Mode shape (arbitrary amplitude)":lab_reduced_view_quantity(r->reduced->mesh.representation,s->map)):maps[s->map],true))s->map=(s->map+1)%(!r->reduced&&r->nonlinear?11:6);
 y+=31;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,85,25},"Mesh edges",s->edges))s->edges=!s->edges;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+90,y,85,25},r->reduced?"Normals/frame":"FEM nodes",s->nodes))s->nodes=!s->nodes;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+180,y,100,25},"Reactions",s->reactions))s->reactions=!s->reactions;
 y+=31;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,94,28},"Deformed",s->deformed))s->deformed=!s->deformed;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+100,y,110,28},"Undeformed",s->overlay))s->overlay=!s->overlay;
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x+216,y,78,28},"Animate",s->animate))s->animate=!s->animate;
 y+=32;
 numeric(a,8400,x,&y,"Exaggeration ×",&s->scale,"");
 if(r->mode_count){snprintf(text,sizeof text,r->reduced&&r->reduced->buckling?"Buckling %u: λ %.6g":"Mode %u: %.6g Hz",s->mode%r->mode_count+1,r->reduced&&r->reduced->buckling?r->reduced->factors[s->mode%r->mode_count]:r->frequencies[s->mode%r->mode_count]);
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,280,25},text,true))s->mode=(s->mode+1)%r->mode_count;
 y+=31;lab_text_size(&a->canvas,x,y,"Mode amplitude arbitrary, not physical",lab_design()->warning,12,LAB_FONT_UI);
 y+=24;
 if(r->reduced&&r->reduced->buckling&&r->reduced->reference_load>0){char reference[48],critical[48];lab_format_quantity(reference,sizeof reference,r->reduced->reference_load,"N");lab_format_quantity(critical,sizeof critical,r->reduced->reference_load*r->reduced->factors[s->mode%r->mode_count],"N");snprintf(text,sizeof text,"Net reference %s → critical %s",reference,critical);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,11,LAB_FONT_MONO);y+=24;}
 }
 if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,280,25},s->manual_range?"Manual color range":"Auto color range",s->manual_range))s->manual_range=!s->manual_range;
 y+=31;if(s->manual_range){numeric(a,8401,x,&y,"Minimum SI",&s->minimum,"");numeric(a,8402,x,&y,"Maximum SI",&s->maximum,"");}
 if(s->zone_view){char zone[180];if(s->zone_view==3)snprintf(zone,sizeof zone,"Local submodel: %s",r->submodel?(!r->submodel->balanced?"interface imbalance; unverified":r->submodel->junction_nodes?"junction mapping unverified":r->submodel->cut_zone_fraction[0]>0||r->submodel->cut_zone_fraction[1]>0?"cut intersects boundary zone":"cut and refinement studies required"):"not run");else snprintf(zone,sizeof zone,"%s: local stress remains unverified",s->zone_view==1?"Load zone":"Support zone");lab_text_size(&a->canvas,x,y,zone,lab_design()->warning,12,LAB_FONT_UI);y+=25;}
 if(s->zone_view==1||s->zone_view==2){
  const LabProject *definition=lab_project(r->definition);size_t capacity=lab_structural_boundary_count(definition),count=0;LabBoundaryZone *zones=capacity?calloc(capacity,sizeof *zones):NULL;
  if(zones&&!lab_boundary_zones(r,zones,capacity,&count).code){double maximum=0,weighted=0,measure=0;for(size_t i=0;i<count;i++)if(zones[i].support==(unsigned)(s->zone_view==2)){LabStressRegion region;if(!lab_structural_stress_region(r,3,1,95,zones[i].lo,zones[i].hi,&region).code){maximum=fmax(maximum,region.maximum);weighted+=region.mean*region.measure;measure+=region.measure;}}if(measure>0){snprintf(text,sizeof text,"Zone mean %.4g MPa; max %.4g MPa",weighted/measure/1e6,maximum/1e6);lab_text_size(&a->canvas,x,y,text,lab_design()->text,12,LAB_FONT_MONO);y+=23;}}
  free(zones);
 }
 const LabFemDiagnostics *d=&r->diagnostics;
 snprintf(text,sizeof text,"%zu nodes / %zu elements / %zu DOF",lab_structural_node_count(r),lab_structural_element_count(r),d->dofs);lab_text_size(&a->canvas,x,y,text,lab_design()->text,12,LAB_FONT_MONO);
 y+=23;
 char u[64],stress[64];lab_format_quantity(u,sizeof u,d->maximum_displacement,"m");lab_format_quantity(stress,sizeof stress,d->maximum_stress,"Pa");snprintf(text,sizeof text,"Displacement %s · %s",u,stress);lab_text_size(&a->canvas,x,y,text,lab_design()->text,12,LAB_FONT_MONO);
 y+=23;
 lab_format_quantity(u,sizeof u,d->mass,"kg");lab_format_quantity(stress,sizeof stress,d->strain_energy,"J");snprintf(text,sizeof text,"Mass %s · Energy %s",u,stress);lab_text_size(&a->canvas,x,y,text,lab_design()->text,12,LAB_FONT_MONO);
 y+=23;
 snprintf(text,sizeof text,"%s · %s %u · residual %.3g",lab_compute_backend_name(r->compute.backend),r->nonlinear?(r->nonlinear->solver==LAB_NONLINEAR_SOLVER_DIRECT?"LDLT":"MINRES"):"PCG",d->iterations,d->residual);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,12,LAB_FONT_MONO);
 y+=23;
 snprintf(text,sizeof text,"Equilibrium %.3g · warnings %u",d->equilibrium,warnings);lab_text_size(&a->canvas,x,y,text,d->warnings?lab_design()->warning:lab_design()->muted,12,LAB_FONT_MONO);
 y+=23;

 if(r->reduced&&s->probe<r->reduced->mesh.element_count){const LabReducedElementResult *e=r->reduced->elements+s->probe;const LabReducedElement *element=r->reduced->mesh.elements+s->probe;const char *labels[4]={"Top σxx","Bottom σxx","Membrane Nxx","Bending Mxx"};double v[4]={e->top[0],e->bottom[0],e->membrane[0],e->bending[0]};if(element->count==2){labels[0]="Axial N";labels[1]="Torsion T";labels[2]="Bending My";labels[3]="Bending Mz";v[0]=e->end_force[6];v[1]=e->end_force[9];v[2]=e->end_force[10];v[3]=e->end_force[11];}for(unsigned i=0;i<4;i++){lab_format_quantity(stress,sizeof stress,v[i],element->count==2?(i?"Nm":"N"):i<2?"Pa":i==2?"N/m":"N");snprintf(text,sizeof text,"Probe · %s %s",labels[i],stress);lab_text_size(&a->canvas,x,y,text,lab_design()->accent,12,LAB_FONT_MONO);y+=22;}if(r->reduced->buckling)lab_warning_callout(&a->canvas,(LabRect){x,0,a->width-x-14,0},&y,"Factor multiplies the reference load. Perfect-geometry linear buckling; not collapse strength. Mesh verification required.");}
 if(s->probe<r->mesh.element_count){const LabFemElementResult *v=r->elements+s->probe;lab_format_quantity(stress,sizeof stress,v->von_mises,"Pa");snprintf(text,sizeof text,"Probe · von Mises %s",stress);lab_text_size(&a->canvas,x,y,text,lab_design()->accent,12,LAB_FONT_MONO);
 y+=21;lab_format_quantity(stress,sizeof stress,v->stress[0],"Pa");snprintf(text,sizeof text,"σxx %s · εxx %.3g",stress,v->strain[0]);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,11,LAB_FONT_MONO);
 LabVec3 center={0},displacement={0};const LabFemTet *tet=r->mesh.elements+s->probe;for(unsigned j=0;j<(r->mesh.order==2?10u:4u);j++){size_t n=tet->node[j];double shape=r->mesh.order==2?(j<4?-.125:.25):.25;center=lab_add(center,lab_mul(r->mesh.nodes[n],shape));displacement=lab_add(displacement,lab_mul(lab_vec(r->displacement[3*n],r->displacement[3*n+1],r->displacement[3*n+2]),shape));}
 y+=21;char q[3][48];lab_format_quantity(q[0],48,center.x,"m");lab_format_quantity(q[1],48,center.y,"m");lab_format_quantity(q[2],48,center.z,"m");snprintf(text,sizeof text,"Position %s, %s, %s",q[0],q[1],q[2]);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,11,LAB_FONT_MONO);
 y+=21;lab_format_quantity(q[0],48,displacement.x,"m");lab_format_quantity(q[1],48,displacement.y,"m");lab_format_quantity(q[2],48,displacement.z,"m");snprintf(text,sizeof text,"u %s, %s, %s",q[0],q[1],q[2]);lab_text_size(&a->canvas,x,y,text,lab_design()->muted,11,LAB_FONT_MONO);}
}
/* A row of the scrolling navigation list: its rectangle when it fits between top and bottom, an off-screen empty one otherwise (nothing is drawn, nothing can be clicked). */
static LabRect nav_row(LabLayout *l,float top,float bottom,float size){LabRect r=lab_layout_next(l,size);return r.y>=top&&r.y+r.h<=bottom?r:(LabRect){-4000,-4000,0,0};}
void lab_structural_ui(LabApp *a){
 struct LabStructuralUi *s=state(a);if(!s)return;const LabProject *p=lab_project(a->editor);bool analyze=a->workspace==LAB_WORKSPACE_ANALYZE;
 float left=a->viewport.x,right=left+a->viewport.w,bottom=a->viewport.y+a->viewport.h;
 lab_rect(&a->canvas,(LabRect){0,44,left,bottom-44},lab_design()->surface);lab_rect(&a->canvas,(LabRect){right,44,a->width-right,bottom-44},lab_design()->surface);
 lab_text_size(&a->canvas,14,56,analyze?"Structural results":"Structural workflow",lab_design()->text,17,LAB_FONT_UI);
 /* Mac cycle 23: the list of studies, steps and advanced records is longer than the window (nine studies in the demo project); it scrolls with the wheel and a row that does not fit is not drawn,
    instead of being squeezed onto the last pixels where it could not be read or reached */
 LabLayout navigation=lab_layout((LabRect){14,88-(float)a->tree_scroll*36,left-28,4000},true,6,0);const float nav_top=84,nav_bottom=bottom-12-(analyze?0:38); /* in setup the Advanced switch is pinned under the list, never scrolled out of reach (L8) */
 if(!analyze&&lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,30),"New structural study",false)){new_study(a);return;}
 for(size_t i=0;i<lab_structural_study_count(p);i++){const LabStructuralStudy *study=lab_structural_study_at(p,i);if(!s->study)s->study=study->id;if(lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,30),study->name,s->study==study->id)){s->study=s->record=study->id;s->tab=s->page=0;s->preview=NULL;lab_reduced_mesh_free(&s->reduced_preview);a->inspector_scroll=0;}}
 if(!s->heat_study)for(size_t i=0;i<lab_thermal_fem_study_count(p);i++)if(lab_thermal_fem_study_at(p,i)->mesh_study==s->study){s->heat_study=lab_thermal_fem_study_at(p,i)->id;break;}
 if(!analyze){
  const char *steps[]={"Study","Material","Support","Load","Mesh","Solve","Verify"};
  bool support=false,load=false;for(size_t i=0;i<lab_structural_bc_count(p);i++)support|=lab_structural_bc_at(p,i)->study==s->study;for(size_t i=0;i<lab_structural_load_count(p);i++)load|=lab_structural_load_at(p,i)->study==s->study;
  const LabStructuralRegion *region=region_for(p,s->study);
  bool done[]={s->study!=0,region&&lab_structural_material(p,region->material),support,load,s->preview||s->reduced_preview.node_count||s->count,s->count>0,a->numerical&&a->numerical->study.target==s->study};
  for(unsigned i=0;i<7;i++){LabRect row=nav_row(&navigation,nav_top,nav_bottom,31);lab_icon(&a->canvas,done[i]?LAB_ICON_CHECK:LAB_ICON_WARNING,(LabRect){row.x,row.y+7,16,16},done[i]?lab_design()->success:lab_design()->muted);row.x+=23;row.w-=23;
   /* Mesh, Solve and Verify are actions with their own buttons above the model: here they only report whether they are done. A list item either navigates or acts, never both (L12). */
   if(i>=4){lab_text_fit(&a->canvas,(LabRect){row.x+8,row.y+6,fmaxf(0,row.w-16),20},steps[i],lab_design()->muted,14,LAB_FONT_UI);lab_ui_tooltip(&a->ui,row,"Done or not yet; run it with the buttons above the model");continue;}
   if(lab_ui_button(&a->ui,&a->canvas,row,steps[i],(i==0&&s->tab==0)||(i==1&&s->tab==2)||(i==2&&s->tab==3)||(i==3&&s->tab==4))){
    s->page=0;a->inspector_scroll=0;
    if(i<4){s->tab=i==0?0:i==1?2:i==2?3:4;s->record=0;if(i==2&&!support)support_or_load(a,false);if(i==3&&!load)support_or_load(a,true);}
    else if(i==4){preview_mesh(a);}
    else lab_app_status(a,lab_app_verify(a,0,s->study));
   }
  }
  if(lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,30),"Local verification / Submodel",false)){create_local_submodel(a);return;}
  if(lab_ui_toggle(&a->ui,&a->canvas,(LabRect){14,bottom-12-30,left-28,30},"Advanced",&s->advanced))a->inspector_scroll=0;
  if(s->advanced){const char *advanced[]={"Region","Heat study","Heat BC","Nonlinear","J2","Property","Load path","Contact","Section","Idealization frame","Boundary region","Local submodel"};unsigned tabs[]={1,5,6,7,8,9,10,11,12,13,14,15};for(unsigned i=0;i<12;i++)if(lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,26),advanced[i],s->tab==tabs[i])){s->tab=tabs[i];s->record=0;s->page=0;a->inspector_scroll=0;}}
  {float content=navigation.cursor,visible=nav_bottom-88;s->nav_rows=content>visible?(int)ceilf((content-visible)/36.f)+1:0;if(a->tree_scroll>s->nav_rows)a->tree_scroll=s->nav_rows;
   if(s->nav_rows>0){float track=nav_bottom-nav_top,thumb=fmaxf(24,track*visible/content),at=nav_top+(track-thumb)*(float)a->tree_scroll/(float)s->nav_rows;lab_round_rect(&a->canvas,(LabRect){left-9,at,4,thumb},2,lab_design()->border_strong);}} /* the list scrolls: say so */
  LabRect clip=a->canvas.clip;a->canvas.clip=(LabRect){right,80,a->width-right,bottom-80};inspector(a);a->canvas.clip=clip;
 }else{
  if(lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,30),"Back to setup",false))lab_app_switch_workspace(a,LAB_WORKSPACE_SIMULATE);
  const char *views[]={"Global","Load zone","Support zone","Local submodel"};for(unsigned k=0;k<4;k++)if(lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,26),views[k],s->zone_view==k))s->zone_view=k;
  if(!s->result_path[0])snprintf(s->result_path,sizeof s->result_path,"%.450s/structural-result",a->path);
  LabRect file=nav_row(&navigation,nav_top,nav_bottom,28);if(lab_ui_button(&a->ui,&a->canvas,file,"structural-result · Location",s->path_edit))s->path_edit=!s->path_edit;lab_ui_tooltip(&a->ui,file,s->result_path);
  if(s->path_edit){char out[512];if(lab_ui_field(&a->ui,&a->canvas,8460,nav_row(&navigation,nav_top,nav_bottom,28),s->result_path,out,sizeof out))snprintf(s->result_path,sizeof s->result_path,"%s",out);}
  LabRect row=nav_row(&navigation,nav_top,nav_bottom,28);
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,0,2,6),"Store result",false)&&s->count)lab_app_status(a,lab_structural_store(s->results[s->selected],s->result_path));
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,1,2,6),"Load result",false)&&s->count<16){LabStructuralResult *r=NULL;LabResult status=lab_structural_load_result(s->result_path,&r);lab_app_status(a,status);if(!status.code)lab_structural_ui_adopt(a,r);}
  for(size_t i=0;i<s->count;i++){char label[128];const LabStructuralResult *r=s->results[i];const LabStructuralStudy *study=lab_structural_study(p,r->study);snprintf(label,sizeof label,"%s · rev %llu",study?study->name:"Structural",(unsigned long long)r->revision);{unsigned same=0,order=0;for(size_t j=0;j<s->count;j++)if(s->results[j]->study==r->study&&s->results[j]->revision==r->revision){same++;if(j<i)order++;}if(same>1){char n[24];snprintf(n,sizeof n," · run %u",order+1);size_t used=strlen(label);if(used+strlen(n)<sizeof label)strcat(label,n);}} /* two solves of one revision get different labels (L9) */if(lab_ui_button(&a->ui,&a->canvas,nav_row(&navigation,nav_top,nav_bottom,30),label,s->selected==i)){s->selected=i;s->preview=NULL;lab_reduced_mesh_free(&s->reduced_preview);a->inspector_scroll=0;}}
  {float content=navigation.cursor,visible=nav_bottom-88;s->nav_rows=content>visible?(int)ceilf((content-visible)/36.f)+1:0;if(a->tree_scroll>s->nav_rows)a->tree_scroll=s->nav_rows;}
  LabRect clip=a->canvas.clip;a->canvas.clip=(LabRect){right,80,a->width-right,bottom-80};result_ui(a,right+12,88-a->inspector_scroll);a->canvas.clip=clip;
  if(!s->count)lab_text_size(&a->canvas,right+12,90,"No result yet — run it in Study",lab_design()->muted,13,LAB_FONT_UI);
  if(s->count&&s->results[s->selected]->nonlinear)nonlinear_plot(a,s->results[s->selected]->nonlinear);
  else if(s->count){float y=bottom-93;lab_text_size(&a->canvas,left+20,y,s->convergence_valid?(s->convergence.converged?"Result comparison · convergence criterion met":"Result comparison · convergence not established"):"Result comparison · same CAD and loads required",lab_design()->text,14,LAB_FONT_UI);y+=28;for(size_t i=s->count>3?s->count-3:0;i<s->count;i++){char value[64],change[80]="Baseline",line[180];lab_format_quantity(value,sizeof value,s->results[i]->diagnostics.maximum_displacement,"m");if(i)lab_format_percent_change(change,sizeof change,s->results[i-1]->diagnostics.maximum_displacement,s->results[i]->diagnostics.maximum_displacement);snprintf(line,sizeof line,"%zu DOF · %s · %s",s->results[i]->diagnostics.dofs,value,change);lab_text_size(&a->canvas,left+20,y,line,lab_design()->muted,13,LAB_FONT_MONO);y+=22;}}
 }
 LabLayout toolbar=lab_layout((LabRect){left+12,86,a->viewport.w-24,100},true,6,0);LabRect row=lab_layout_next(&toolbar,30);
 if(!analyze){
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,0,4,6),"Add support",false))support_or_load(a,false);
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,1,4,6),"Add load",false))support_or_load(a,true);
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,2,4,6),"Generate FEM",false)){preview_mesh(a);}
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,3,4,6),"Run in Study",false)){a->hosted_heat=false;lab_study_select(a,s->study);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);return;}
 }else if(lab_ui_button(&a->ui,&a->canvas,(LabRect){row.x,row.y,150,row.h},"Verify results",false)&&s->count){const LabStructuralResult *runs[16];size_t count=s->count>3?3:s->count;for(size_t i=0;i<count;i++)runs[i]=s->results[s->count-count+i];LabResult status=lab_structural_convergence(runs,count,s->convergence_threshold,&s->convergence);s->convergence_valid=!status.code;lab_app_status(a,status);if(!status.code)lab_app_status(a,(LabResult){.message="Convergence comparison completed; inspect Numerical Quality for study evidence"});}
 row=lab_layout_next(&toolbar,30);if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,0,3,6),"Verify study",false))lab_app_status(a,lab_app_verify(a,s->show_heat?1:0,s->show_heat?s->heat_study:s->study));
 if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,1,3,6),"Numerical Quality",a->numerical_visible))a->numerical_visible=!a->numerical_visible;
 if(!analyze)lab_compute_ui(a,lab_layout_cell(row,2,3,6).x,row.y);
 if(!analyze&&s->advanced){row=lab_layout_next(&toolbar,30);
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,0,3,6),"New heat study",false))new_heat_study(a);
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,1,3,6),"Solve heat",false)){LabThermalFemResult *heat=NULL;LabResult r=lab_thermal_fem_solve_compute(p,a->cad,s->heat_study,a->compute_backend,&heat);lab_app_status(a,r);if(!r.code){lab_thermal_fem_destroy(s->heat);s->heat=heat;s->show_heat=true;s->preview=NULL;}}
  if(lab_ui_button(&a->ui,&a->canvas,lab_layout_cell(row,2,3,6),"Thermal stress",false)&&s->heat&&s->count<16){LabFemTemperatureField field={s->heat->mesh.hash,s->heat->mesh.node_count,s->heat->temperature};LabStructuralResult *r=NULL;LabResult status=lab_structural_solve_compute(p,a->cad,s->study,NULL,&field,a->compute_backend,&r);lab_app_status(a,status);if(!status.code)lab_structural_ui_adopt(a,r);}
 }
}
void lab_structural_labels(LabApp *a){if(lab_study_active(a)||lab_result_active(a))return;if(!a->structural_panel||(a->workspace!=LAB_WORKSPACE_SIMULATE&&a->workspace!=LAB_WORKSPACE_ANALYZE))return;struct LabStructuralUi *s=state(a);if(a->workspace==LAB_WORKSPACE_ANALYZE&&path_chart_active(s))return;const LabStructuralResult *r;const LabFemMesh *m=display_mesh(a,&r);if(!m)return;LabRect clip=a->canvas.clip;a->canvas.clip=lab_structural_viewport(a);
 if(r&&r->reduced){LabReducedView options=reduced_view(s,r);const LabReducedMesh *mesh=&r->reduced->mesh;double low=INFINITY,high=-INFINITY;for(size_t i=0;i<mesh->element_count;i++){double v=lab_reduced_view_value(mesh,r,&options,i);low=fmin(low,v);high=fmax(high,v);}LabRect view=lab_structural_viewport(a);if(a->workspace==LAB_WORKSPACE_ANALYZE)a->canvas.clip=a->viewport;lab_result_legend(&a->canvas,(LabRect){view.x+14,view.y+view.h+(a->workspace==LAB_WORKSPACE_ANALYZE?6:-110),view.w-28,70},r->mode_count?"Mode shape · arbitrary amplitude":lab_reduced_view_quantity(mesh->representation,s->map),r->mode_count?"":lab_reduced_view_unit(mesh->representation,s->map),low,high);a->canvas.clip=clip;lab_numerical_panel(a);return;}
 if(s->nodes)for(size_t i=0;i<m->node_count;i++){double x,y;if(lab_camera_project(&a->camera,lab_structural_viewport(a),point(s,r,m,(uint32_t)i,lab_monotonic_seconds()),&x,&y))lab_circle(&a->canvas,x,y,2,lab_design()->text);}
 LabRect view=lab_structural_viewport(a);float x=view.x+14,y=a->workspace==LAB_WORKSPACE_ANALYZE?view.y+view.h+6:view.y+view.h-110;if(a->workspace==LAB_WORKSPACE_ANALYZE)a->canvas.clip=a->viewport;double lo=INFINITY,hi=-INFINITY;for(size_t i=0;i<m->element_count;i++){double v=r?scalar(s,r,i):s->show_heat&&s->heat?heat_scalar(s->heat,i):m->elements[i].quality;lo=fmin(lo,v);hi=fmax(hi,v);}if(s->manual_range){lo=s->minimum;hi=s->maximum;}
 const char *quantities[]={"Displacement (element mean)","von Mises","Principal stress","Strain","Element quality","Temperature","Equivalent plastic strain","Yielded history","Plastic work","Contact pressure","Contact gap"};const char *units[]={"m","Pa","Pa","","","K","","","J/m3","Pa","m"};
 lab_result_legend(&a->canvas,(LabRect){x,y,view.w-28,70},r&&r->mode_count?"Mode shape · arbitrary amplitude":r?quantities[s->map]:s->show_heat?"Temperature":"Element quality",r&&r->mode_count?"":r?units[s->map]:s->show_heat?"K":"",lo,hi);
 char text[160];snprintf(text,sizeof text,"%s · frozen revision %llu",r&&r->mode_count?"Visual amplitude 20 mm":"Mesh convergence required",(unsigned long long)(r?r->revision:lab_project_revision(lab_project(a->editor))));lab_text_fit(&a->canvas,(LabRect){x,y+83,view.w-28,21},text,lab_design()->muted,13,LAB_FONT_UI);
 a->canvas.clip=clip;
 lab_numerical_panel(a);
}
bool lab_structural_event(LabApp *a,const LabEvent *event){if(lab_study_active(a)||lab_result_active(a))return false;if(!a->structural_panel||a->workspace!=LAB_WORKSPACE_ANALYZE||event->kind!=LAB_EVENT_DOWN||event->button!=0||!lab_contains(a->viewport,event->x,event->y))return false;struct LabStructuralUi *s=state(a);if(path_chart_active(s))return false;const LabStructuralResult *r;const LabFemMesh *m=display_mesh(a,&r);if(!m)return false;if(r&&r->reduced){LabReducedView view=reduced_view(s,r);return lab_reduced_view_pick(a,lab_structural_viewport(a),&r->reduced->mesh,r,&view,event->x,event->y,&s->probe);}LabVec3 origin,direction;lab_camera_ray(&a->camera,lab_structural_viewport(a),event->x,event->y,&origin,&direction);double nearest=INFINITY;for(size_t i=0;i<m->facet_count;i++){const LabFemFacet *f=m->facets+i;LabVec3 p[3];for(unsigned j=0;j<3;j++)p[j]=point(s,r,m,f->node[j],lab_monotonic_seconds());LabVec3 e1=lab_sub(p[1],p[0]),e2=lab_sub(p[2],p[0]),h=lab_cross(direction,e2);double det=lab_dot(e1,h);if(fabs(det)<1e-20)continue;LabVec3 v=lab_sub(origin,p[0]);double u=lab_dot(v,h)/det;if(u<0||u>1)continue;LabVec3 q=lab_cross(v,e1);double w=lab_dot(direction,q)/det,depth=lab_dot(e2,q)/det;if(w<0||u+w>1||depth<0||depth>=nearest)continue;nearest=depth;s->probe=f->element;}return isfinite(nearest);}
int lab_structural_nav_rows(const LabApp *a){return a->structural?a->structural->nav_rows:0;}

size_t lab_structural_ui_result_count(const LabApp *a){return a->structural?a->structural->count:0;}
const LabStructuralResult *lab_structural_ui_result(const LabApp *a,size_t index){return a->structural&&index<a->structural->count?a->structural->results[index]:NULL;}
