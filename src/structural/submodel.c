#include "lab/submodel.h"
#include "reduced_internal.h"
#include "internal.h"
#include "lab/platform.h"
#include "lab/structural_metrics.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
static double norm(LabVec3 p){return sqrt(lab_dot(p,p));}
const LabStructuralSubmodel *lab_submodel_for_study(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_submodel_count(p);i++){const LabStructuralSubmodel *v=lab_structural_submodel_at(p,i);if(v->study==study)return v;}return NULL;}
static void hash_bytes(uint64_t *h,const void *bytes,size_t n){const unsigned char *s=bytes;for(size_t i=0;i<n;i++){*h^=s[i];*h*=UINT64_C(1099511628211);}}
uint64_t lab_submodel_parent_hash(const LabProject *p,LabId study){
 if(!p||!lab_structural_study(p,study))return 0;
 /* Canonical persisted fields, never struct padding. Keep the full nonstructural
    design/material context conservatively, but isolate this parent's structural
    records so adding/refining a local study does not invalidate its parent. */
 LabProject view={0};if(!lab_project_clone(&view,p))return 0;view.next_id=1;view.structural_submodels_count=0;view.verification_studys_count=0;
#define FILTER(table,condition) do{size_t used=0;for(size_t i=0;i<view.table##_count;i++)if(condition)view.table[used++]=view.table[i];view.table##_count=used;}while(0)
 FILTER(structural_studies,view.structural_studies[i].id==study);
 FILTER(structural_regions,view.structural_regions[i].study==study);
 FILTER(structural_bcs,view.structural_bcs[i].study==study);
 FILTER(structural_loads,view.structural_loads[i].study==study);
 size_t used=0;for(size_t i=0;i<view.structural_idealizations_count;i++){bool match=false;for(size_t j=0;j<view.structural_regions_count;j++)match=match||view.structural_idealizations[i].region==view.structural_regions[j].id;if(match)view.structural_idealizations[used++]=view.structural_idealizations[i];}view.structural_idealizations_count=used;
 used=0;for(size_t i=0;i<view.structural_boundaries_count;i++){LabId source=view.structural_boundaries[i].source;bool match=false;for(size_t j=0;j<view.structural_bcs_count;j++)match=match||source==view.structural_bcs[j].id;for(size_t j=0;j<view.structural_loads_count;j++)match=match||source==view.structural_loads[j].id;if(match)view.structural_boundaries[used++]=view.structural_boundaries[i];}view.structural_boundaries_count=used;
#undef FILTER
 uint64_t hash=lab_definition_hash(&view);lab_project_free(&view);return hash;
}
static LabResult map_diagnostic(const LabStructuralResult *g,LabId region,LabVec3 point,double tol,LabVec3 *out,double *offset,double *disagreement,bool *junction,LabJunctionEvidence *projection){
 if(!g||!g->reduced||!g->displacement||!out||!isfinite(point.x)||!isfinite(point.y)||!isfinite(point.z)||!isfinite(tol)||!(tol>0))return lab_result(LAB_INVALID,region,"SUBMODEL_MAPPING_FAILED: Beam/Shell static field required");
 const LabReducedMesh *m=&g->reduced->mesh;double extension=0;for(size_t i=0;i<m->element_count;i++)if(m->elements[i].region==region)extension=fmax(extension,.5*m->elements[i].thickness);double best=INFINITY;LabVec3 result={0},wall_u[5]={{0}},wall_normal[5]={{0}};bool have_wall[5]={0},found=false;double jump=0;bool crossed=false;
 for(size_t i=0;i<m->element_count;i++){const LabReducedElement *e=m->elements+i;if(e->region!=region)continue;LabVec3 p0=lab_reduced_point(m,e,0),d=lab_sub(point,p0);double length=norm(lab_sub(lab_reduced_point(m,e,1),p0));double x=lab_dot(d,e->frame[0]);if(x< -tol||x>length+tol)continue;double a=fmax(0,fmin(1,x/length)),shape[4]={1-a,a,0,0};LabVec3 mid=lab_add(p0,lab_mul(e->frame[0],a*length));
  if(e->count==4){double width=norm(lab_sub(lab_reduced_point(m,e,3),p0)),y=lab_dot(d,e->frame[1]),z=lab_dot(d,e->frame[2]);if(y< -tol-extension||y>width+tol+extension||fabs(z)>e->thickness/2+tol)continue;double b=y/width;shape[0]=(1-a)*(1-b);shape[1]=a*(1-b);shape[2]=a*b;shape[3]=(1-a)*b;mid=lab_add(mid,lab_mul(e->frame[1],b*width));
  }
  LabVec3 delta=lab_sub(point,mid);double distance=norm(delta);LabVec3 u={0},theta={0};for(unsigned j=0;j<e->count;j++){const double *v=g->displacement+6*e->node[j];u=lab_add(u,lab_mul(lab_add((LabVec3){v[0],v[1],v[2]},lab_cross((LabVec3){v[3],v[4],v[5]},e->offset[j])),shape[j]));theta=lab_add(theta,lab_mul((LabVec3){v[3],v[4],v[5]},shape[j]));}LabVec3 mapped=lab_add(u,lab_cross(theta,delta));
  if(e->count==4&&e->wall<5){for(unsigned w=0;w<5;w++)if(have_wall[w]&&fabs(lab_dot(wall_normal[w],e->frame[2]))<1-1e-10){crossed=true;jump=fmax(jump,norm(lab_sub(mapped,wall_u[w])));}wall_u[e->wall]=mapped;wall_normal[e->wall]=e->frame[2];have_wall[e->wall]=true;}
  if(distance<best){result=mapped;best=distance;found=true;}
 }
 if(!found)return lab_result(LAB_REFERENCE_MISSING,region,"SUBMODEL_MAPPING_FAILED: point outside parent shell footprint/thickness or beam span");
 LabJunctionEvidence local;LabResult status=lab_submodel_junction(g,region,point,result,out,projection?projection:&local);if(status.code)return status;if(offset)*offset=best;if(disagreement)*disagreement=jump;if(junction)*junction=crossed;return lab_result(LAB_OK,region,"global translation and rotation mapped");
}
LabResult lab_submodel_map_diagnostic(const LabStructuralResult *g,LabId region,LabVec3 point,double tol,LabVec3 *out,double *offset,double *disagreement,bool *junction){return map_diagnostic(g,region,point,tol,out,offset,disagreement,junction,NULL);}
LabResult lab_submodel_map_point(const LabStructuralResult *g,LabId region,LabVec3 point,double tol,LabVec3 *out,double *offset){return lab_submodel_map_diagnostic(g,region,point,tol,out,offset,NULL,NULL);}
/* Bounded directional policy: rectangular walls aligned to global axes only.
   Outside the 10% thickness centre band release the normal translation. At a
   common-junction patch retain the single reconstructed vector. Zero normal
   traction on released DOFs is an explicit approximation, not transferred shear. */
static LabResult cut_mask(const LabStructuralResult *g,LabId region,LabVec3 point,double tolerance,const LabJunctionEvidence *projection,unsigned *mask,unsigned *wall,bool *central){
 const LabReducedMesh *m=&g->reduced->mesh;double best=INFINITY;const LabReducedElement *chosen=NULL;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;if(e->region!=region||e->count!=4)continue;
  LabVec3 delta=lab_sub(point,lab_reduced_point(m,e,0));double x=lab_dot(delta,e->frame[0]),y=lab_dot(delta,e->frame[1]),z=fabs(lab_dot(delta,e->frame[2]));
  double length=norm(lab_sub(lab_reduced_point(m,e,1),lab_reduced_point(m,e,0))),width=norm(lab_sub(lab_reduced_point(m,e,3),lab_reduced_point(m,e,0)));
  if(x< -tolerance||x>length+tolerance||y< -e->thickness/2-tolerance||y>width+e->thickness/2+tolerance||z>e->thickness/2+tolerance)continue;
  if(z<best){best=z;chosen=e;}
 }
 if(!chosen)return lab_result(LAB_REFERENCE_MISSING,region,"SUBMODEL_MAPPING_FAILED: directional cut has no wall");
 double n[3]={chosen->frame[2].x,chosen->frame[2].y,chosen->frame[2].z};unsigned axis=0;while(axis<3&&fabs(n[axis])<1-1e-10)axis++;
 if(axis==3)return lab_result(LAB_MESH_UNSUPPORTED,region,"SUBMODEL_MAPPING_FAILED: directional cut requires axis-aligned wall normals");
 *wall=chosen->wall;*central=best<=.05*chosen->thickness+tolerance||projection->incident_branches!=0;*mask=*central?7:7u^(1u<<axis);
 return lab_result(LAB_OK,region,"experimental tangential cut");
}
static LabResult mixed_traction(const LabStructuralResult *g,LabStructuralResult *r,const LabStructuralSubmodel *s);
LabResult lab_submodel_apply(const LabProject *p,const LabStructuralResult *g,LabStructuralResult *r,unsigned char *fixed){
 const LabStructuralSubmodel *s=lab_submodel_for_study(p,r->study);if(!s)return lab_result(LAB_OK,r->study,"ordinary structural study");
 uint64_t current=g?lab_submodel_parent_hash(p,s->global_study):0,frozen=g?lab_submodel_parent_hash(lab_project(g->definition),s->global_study):0;if(g&&(!current||!frozen))return lab_result(LAB_OOM,s->id,"submodel canonical parent identity");
 if(!g||g->study!=s->global_study||!g->reduced||g->mode_count||g->nonlinear||g->temperature_field||current!=frozen)return lab_result(LAB_CONFLICT,s->id,"SUBMODEL_STALE: missing or changed global static result");
 r->submodel=calloc(1,sizeof *r->submodel);if(!r->submodel)return lab_result(LAB_OOM,s->id,"submodel transfer evidence");LabSubmodelEvidence *e=r->submodel;
 *e=(LabSubmodelEvidence){.definition=s->id,.global_study=g->study,.global_revision=g->revision,.global_mesh_hash=lab_structural_mesh_hash(g),.global_definition_hash=current,.version=LAB_SUBMODEL_TRANSFER_VERSION,.cut_policy=s->cut_policy,.transfer_hash=UINT64_C(14695981039346656037)};

#define FIELD(name) hash_bytes(&e->transfer_hash,&s->name,sizeof s->name)
 FIELD(id);FIELD(study);FIELD(global_study);FIELD(region);FIELD(global_region);FIELD(begin);FIELD(end);FIELD(mapping_tolerance);FIELD(cut_policy);hash_bytes(&e->transfer_hash,s->name,strlen(s->name)+1);
#undef FIELD
hash_bytes(&e->transfer_hash,&e->global_definition_hash,sizeof(uint64_t));hash_bytes(&e->transfer_hash,&e->global_mesh_hash,sizeof(uint64_t));hash_bytes(&e->transfer_hash,g->displacement,g->diagnostics.dofs*sizeof(double));hash_bytes(&e->transfer_hash,&r->mesh.hash,sizeof(uint64_t));
 double start=lab_monotonic_seconds();unsigned char *selected=calloc(r->mesh.node_count,1);if(!selected)return lab_result(LAB_OOM,s->id,"submodel boundary nodes");
 for(size_t i=0;i<r->mesh.facet_count;i++){const LabFemFacet *f=r->mesh.facets+i;if(f->region!=s->region)continue;bool cut=(f->reference.role==LAB_SURFACE_START&&s->begin>0)||(f->reference.role==LAB_SURFACE_END&&s->end<1);if(cut)for(unsigned j=0;j<6;j++)selected[f->node[j]]=1;}
 size_t wall_nodes[2][5]={{0}},centre_nodes[2][5]={{0}};
 LabResult status=lab_result(LAB_OK,s->id,"submodel boundary transfer complete");for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i]){LabVec3 u;double d,jump;bool junction;LabJunctionEvidence projection;status=map_diagnostic(g,s->global_region,r->mesh.nodes[i],s->mapping_tolerance,&u,&d,&jump,&junction,&projection);if(status.code)break;unsigned mask=7,wall=0;bool central=true;
 if(s->cut_policy==1){status=cut_mask(g,s->global_region,r->mesh.nodes[i],s->mapping_tolerance,&projection,&mask,&wall,&central);if(status.code)break;
 /* The axial coordinates distinguish the two cuts for an interior submodel. */
 const LabStructuralIdealization *ideal=lab_region_idealization(lab_project(g->definition),s->global_region);LabVec3 frame[3];double span;status=lab_element_frame((LabVec3){ideal->ax,ideal->ay,ideal->az},(LabVec3){ideal->yx,ideal->yy,ideal->yz},frame);if(status.code)break;status=lab_idealization_length(lab_project(g->definition),ideal,&span);if(status.code)break;
 double x=lab_dot(lab_sub(r->mesh.nodes[i],(LabVec3){ideal->ox,ideal->oy,ideal->oz}),frame[0])/span;unsigned side=fabs(x-s->begin)<fabs(x-s->end)?0:1;wall_nodes[side][wall]++;centre_nodes[side][wall]+=central;}
 if(s->cut_policy==2){const LabStructuralIdealization *ideal=lab_region_idealization(lab_project(g->definition),s->global_region);LabVec3 frame[3];status=lab_element_frame((LabVec3){ideal->ax,ideal->ay,ideal->az},(LabVec3){ideal->yx,ideal->yy,ideal->yz},frame);if(status.code)break;double axis[3]={frame[0].x,frame[0].y,frame[0].z};unsigned k=0;while(k<3&&fabs(axis[k])<1-1e-10)k++;if(k==3){status=lab_result(LAB_MESH_UNSUPPORTED,s->id,"SUBMODEL_MAPPING_FAILED: mixed cut requires axis-aligned extrusion");break;}mask=1u<<k;}
 double v[3]={u.x,u.y,u.z};for(unsigned k=0;k<3;k++){if(!(mask&(1u<<k))){e->released_dofs++;continue;}size_t row=3*i+k;if(fixed[row]&&fabs(r->displacement[row]-v[k])>1e-12){status=lab_result(LAB_CONFLICT,s->id,"SUBMODEL_MAPPING_FAILED: cut overlaps prescribed support");break;}fixed[row]=1;r->displacement[row]=v[k];}if(status.code)break;e->projected_nodes+=projection.incident_branches!=0;e->maximum_incident_branches=e->maximum_incident_branches>projection.incident_branches?e->maximum_incident_branches:projection.incident_branches;e->maximum_projection_residual=fmax(e->maximum_projection_residual,projection.projection_residual);e->maximum_projection_correction=fmax(e->maximum_projection_correction,projection.correction);e->maximum_junction_radius=fmax(e->maximum_junction_radius,projection.core_radius);e->mapped_nodes++;e->junction_nodes+=junction;e->maximum_mapping_disagreement=fmax(e->maximum_mapping_disagreement,jump);e->maximum_offset=fmax(e->maximum_offset,d);}
 for(unsigned side=0;side<2;side++)for(unsigned wall=0;wall<5;wall++)if(!status.code&&wall_nodes[side][wall]&&!centre_nodes[side][wall])status=lab_result(LAB_CONFLICT,s->id,"SUBMODEL_MAPPING_FAILED: directional cut has no normal anchor layer");
 free(selected);if(!status.code&&s->cut_policy==2)status=mixed_traction(g,r,s);e->mapping_seconds=lab_monotonic_seconds()-start;if(!status.code&&!e->mapped_nodes)return lab_result(LAB_REFERENCE_MISSING,s->id,"SUBMODEL_MAPPING_FAILED: no cut boundary");return status;
}
static LabResult interface_resultant(const LabStructuralResult *g,LabId region,double fraction,int sign,LabVec3 reference,LabResultant *out){
 const LabProject *p=lab_project(g->definition);const LabStructuralIdealization *d=lab_region_idealization(p,region);if(!d)return lab_result(LAB_INVALID,region,"global interface idealization missing");LabVec3 frame[3],origin={d->ox,d->oy,d->oz};double length;LabResult st=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},frame);if(st.code)return st;st=lab_idealization_length(p,d,&length);if(st.code)return st;
 double station=fraction*length;const LabReducedMesh *m=&g->reduced->mesh;LabResultant v={0};unsigned matched=0;
 for(size_t i=0;i<m->element_count;i++){const LabReducedElement *e=m->elements+i;if(e->region!=region)continue;LabVec3 p0=lab_reduced_point(m,e,0),p1=lab_reduced_point(m,e,1);double a=lab_dot(lab_sub(p0,origin),frame[0]),b=lab_dot(lab_sub(p1,origin),frame[0]);/* use the element inside the retained region at exact row boundaries */
  bool match=sign<0?station>=a-1e-10&&station<b-1e-10:station>a+1e-10&&station<=b+1e-10;if(!match)continue;matched++;double t=(station-a)/(b-a);LabVec3 at=lab_add(p0,lab_mul(frame[0],station-a)),f={0},moment={0};const LabReducedElementResult *q=g->reduced->elements+i;
  if(e->count==2){double values[6];for(unsigned j=0;j<6;j++)values[j]=sign*(-(1-t)*q->end_force[j]+t*q->end_force[j+6]);for(unsigned j=0;j<3;j++){f=lab_add(f,lab_mul(e->frame[j],values[j]));moment=lab_add(moment,lab_mul(e->frame[j],values[j+3]));}}
  else{double width=e->measure/(b-a);at=lab_add(at,lab_mul(e->frame[1],width/2));f=lab_mul(lab_add(lab_add(lab_mul(e->frame[0],q->membrane[0]),lab_mul(e->frame[1],q->membrane[2])),lab_mul(e->frame[2],q->shear[0])),sign*width);moment=lab_mul(lab_sub(lab_mul(e->frame[1],q->bending[0]),lab_mul(e->frame[0],q->bending[2])),sign*width);}
  v.force=lab_add(v.force,f);v.moment=lab_add(v.moment,lab_add(moment,lab_cross(lab_sub(at,reference),f)));
 }
 if(!matched)return lab_result(LAB_REFERENCE_MISSING,region,"SUBMODEL_MAPPING_FAILED: global interface has no section elements");
 *out=v;return lab_result(LAB_OK,region,"global section resultant");
}
/* At an existing shell row, sum FE nodal actions on the retained side.
   This is a discrete virtual-work section resultant, distinct from centroid stress.
   Do not use it through a loaded element: its equivalent nodal loads would also
   need partitioning. Fall back explicitly to the recorded constitutive estimate. */
static LabResult discrete_section(const LabStructuralResult *g,LabId region,double fraction,int sign,LabVec3 reference,LabResultant *out,bool *available){
 *available=false;if(!g->reduced||g->reduced->mesh.representation!=2)return lab_result(LAB_OK,region,"beam section already uses end actions");
 const LabProject *p=lab_project(g->definition);const LabStructuralIdealization *d=lab_region_idealization(p,region);LabVec3 frame[3],origin={d->ox,d->oy,d->oz};double length;LabResult st=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},frame);if(st.code)return st;st=lab_idealization_length(p,d,&length);if(st.code)return st;
 const LabStructuralRegion *r=lab_structural_region(p,region);const LabStructuralMaterial *mat=lab_structural_material(p,r->material);double rho=lab_material(p,mat->material)->density,station=fraction*length;LabResultant sum={0};size_t matched=0;
 const LabReducedMesh *m=&g->reduced->mesh;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;if(e->region!=region)continue;
  double a=lab_dot(lab_sub(m->nodes[e->node[0]],origin),frame[0]),b=lab_dot(lab_sub(m->nodes[e->node[1]],origin),frame[0]);
  if(fabs(station-(sign<0?a:b))>1e-10*fmax(1,length))continue;
  for(unsigned n=0;n<4;n++)for(unsigned c=0;c<6;c++)if(fabs(g->force[6*e->node[n]+c])>1e-12)return lab_result(LAB_OK,region,"cut row contains external nodal load; retain centroid estimate");
  LabVec3 points[4];double k[576],mass[576],u[24];for(unsigned n=0;n<4;n++){points[n]=m->nodes[e->node[n]];memcpy(u+6*n,g->displacement+6*e->node[n],6*sizeof(double));}
  st=lab_reduced_shell_element(m,e,mat->young,mat->poisson,rho,k,mass);if(st.code)return st;
  for(unsigned n=0;n<4;n++)if(sign<0?(n==0||n==3):(n==1||n==2)){
   double q[6]={0};for(unsigned c=0;c<6;c++)for(unsigned j=0;j<24;j++)q[c]+=k[(6*n+c)*24+j]*u[j];LabVec3 f={q[0],q[1],q[2]},moment={q[3],q[4],q[5]};sum.force=lab_add(sum.force,f);sum.moment=lab_add(sum.moment,lab_add(moment,lab_cross(lab_sub(points[n],reference),f)));
  }
  matched++;
 }
 if(matched){*available=true;*out=sum;}return lab_result(LAB_OK,region,"discrete shell section actions");
}
/* Complementary mixed support-end cut. Prescribed axial displacement is
   work-conjugate to axial force and the two bending moments. The free transverse
   field receives transverse resultant and axial torque through consistent
   face quadrature, using the existing distributing-load implementation. */
static LabResult mixed_traction(const LabStructuralResult *g,LabStructuralResult *r,const LabStructuralSubmodel *s){
 const LabStructuralIdealization *d=lab_region_idealization(lab_project(g->definition),s->global_region);LabVec3 frame[3];double length;LabResult st=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},frame);if(st.code)return st;
 st=lab_idealization_length(lab_project(g->definition),d,&length);if(st.code)return st;LabVec3 reference=lab_add((LabVec3){d->ox,d->oy,d->oz},lab_mul(frame[0],s->end*length));
 LabResultant action;bool discrete=false;st=discrete_section(g,s->global_region,s->end,1,reference,&action,&discrete);if(st.code)return st;
 if(!discrete)return lab_result(LAB_CONFLICT,s->id,"SUBMODEL_MAPPING_FAILED: mixed cut requires an unloaded global mesh row");
 LabVec3 transverse=lab_sub(action.force,lab_mul(frame[0],lab_dot(action.force,frame[0]))),torque=lab_mul(frame[0],lab_dot(action.moment,frame[0]));
 double axial[3]={frame[0].x,frame[0].y,frame[0].z},at[3]={reference.x,reference.y,reference.z};unsigned axis=0;while(axis<2&&fabs(axial[axis])<1-1e-10)axis++;
 LabStructuralLoad load={.study=s->study,.region=s->region,.selector=1,.axis=axis,.coordinate=at[axis],.role=LAB_SURFACE_END,.tolerance=s->mapping_tolerance,.x=transverse.x,.y=transverse.y,.z=transverse.z};
 LabStructuralBoundary boundary={.kind=1,.ox=reference.x,.oy=reference.y,.oz=reference.z,.mx=torque.x,.my=torque.y,.mz=torque.z};LabBoundaryEvidence evidence;
 st=lab_boundary_load(r,&load,&boundary,r->force,&evidence);if(st.code)return st;
 r->submodel->interface_traction[1]=evidence.applied;return lab_result(LAB_OK,s->id,"experimental complementary transverse resultant transfer");
}
LabResult lab_submodel_equilibrium(const LabStructuralResult *g,LabStructuralResult *r){
 if(!r->submodel)return lab_result(LAB_OK,r->study,"ordinary result");
 const LabStructuralSubmodel *s=lab_submodel_for_study(lab_project(r->definition),r->study);LabSubmodelEvidence *e=r->submodel;unsigned char *selected=calloc(r->mesh.node_count,1);if(!selected)return lab_result(LAB_OOM,s->id,"interface equilibrium");e->balanced=true;LabResult st=lab_result(LAB_OK,s->id,"submodel interface equilibrium measured");
 for(unsigned side=0;side<2;side++){double fraction=side?s->end:s->begin;if(fraction==0||fraction==1)continue;memset(selected,0,r->mesh.node_count);for(size_t i=0;i<r->mesh.facet_count;i++){const LabFemFacet *f=r->mesh.facets+i;if(f->region==s->region&&(unsigned)f->reference.role==side)for(unsigned j=0;j<6;j++)selected[f->node[j]]=1;}
  LabVec3 reference={0};size_t count=0;for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i]){reference=lab_add(reference,r->mesh.nodes[i]);count++;}if(!count){st=lab_result(LAB_REFERENCE_MISSING,s->id,"SUBMODEL_MAPPING_FAILED: missing cut");break;}reference=lab_mul(reference,1.0/count);
  e->interface_work[side]=0;for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i])for(unsigned k=0;k<3;k++)e->interface_work[side]+=.5*r->reaction[3*i+k]*r->displacement[3*i+k];
  e->local_interface[side]=lab_resultant(r->mesh.nodes,r->mesh.node_count,3,r->reaction,selected,reference);
  if(s->cut_policy==2){LabResultant applied=lab_resultant(r->mesh.nodes,r->mesh.node_count,3,r->force,selected,reference);e->interface_traction[side]=applied;e->local_interface[side].force=lab_add(e->local_interface[side].force,applied.force);e->local_interface[side].moment=lab_add(e->local_interface[side].moment,applied.moment);for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i])for(unsigned k=0;k<3;k++)e->interface_work[side]+=.5*r->force[3*i+k]*r->displacement[3*i+k];}
st=interface_resultant(g,s->global_region,fraction,side?1:-1,reference,e->global_interface+side);if(st.code)break;e->centroid_interface[side]=e->global_interface[side];
  st=discrete_section(g,s->global_region,fraction,side?1:-1,reference,e->global_interface+side,e->discrete_interface+side);if(st.code)break;e->interface_measured[side]=true;
  size_t zone_count=lab_structural_boundary_count(lab_project(g->definition));
  LabBoundaryZone *zones=zone_count?calloc(zone_count,sizeof *zones):NULL;if(zone_count&&!zones){st=lab_result(LAB_OOM,s->id,"cut zone diagnostics");break;}st=lab_boundary_zones(g,zones,zone_count,&zone_count);if(st.code){free(zones);break;}size_t tagged=0;for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i])tagged+=lab_boundary_zone_at(zones,zone_count,s->global_region,r->mesh.nodes[i])!=0;free(zones);e->cut_zone_fraction[side]=(double)tagged/count;
  double radius=0;for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i])radius=fmax(radius,norm(lab_sub(r->mesh.nodes[i],reference)));
  e->force_discrepancy[side]=norm(lab_sub(e->local_interface[side].force,e->global_interface[side].force))/fmax(fmax(norm(e->global_interface[side].force),norm(e->global_interface[side].moment)/fmax(radius,1e-12)),1);
  e->moment_discrepancy[side]=norm(lab_sub(e->local_interface[side].moment,e->global_interface[side].moment))/fmax(norm(e->global_interface[side].moment),1e-3);
  e->balanced=e->balanced&&e->force_discrepancy[side]<=.05&&e->moment_discrepancy[side]<=.05;
 }
 free(selected);return st;
}
LabResult lab_submodel_solve(const LabProject *p,LabCadCache *cad,LabId id,const LabStructuralResult *global,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out){
 const LabStructuralSubmodel *s=lab_structural_submodel(p,id);if(!s){if(out)*out=NULL;return lab_result(LAB_NOT_FOUND,id,"submodel definition missing");}LabResult st=lab_structural_solve_submodel(p,cad,s->study,global,backend,cancel,user,out);if(st.code==LAB_FEM_NONCONVERGENCE){char detail[120];snprintf(detail,sizeof detail,"%.110s",st.message);snprintf(st.message,sizeof st.message,"SUBMODEL_NONCONVERGENCE: %s",detail);}return st;
}

LabResult lab_submodel_verify(const LabStructuralResult *const *results,size_t count,unsigned metric,const double lo[3],const double hi[3],double tolerance,LabVerificationStudy *study,LabNumericalEvidence *evidence){
 if(!results||!lo||!hi||count<3||count>16||metric>3||!study||!evidence)return lab_result(LAB_INVALID,0,"local evidence requires 3..16 results; metric 0 regional mean stress, 1 strain energy, 2 cut force norm, 3 linearized stress along lo->hi");
 LabFemConvergence compatibility;LabResult st=lab_structural_convergence(results,count,tolerance,&compatibility);if(st.code)return st;
 *study=(LabVerificationStudy){.version=1,.target=results[0]->study,.kind=LAB_REFINE_SPACE,.count=count,.quantity=(metric==0||metric==3)?LAB_QUANTITY_STRESS_REGION:LAB_QUANTITY_GENERIC,.absolute_tolerance=1e-12,.relative_tolerance=tolerance};strcpy(study->metric,metric==3?"local linearized path stress":metric==0?"local volume-weighted stress":metric==1?"local strain energy":"local cut force norm");strcpy(study->unit,(metric==0||metric==3)?"Pa":metric==1?"J":"N");
 for(size_t i=0;i<count;i++){const LabStructuralResult *r=results[i];const LabSubmodelEvidence *v=r->submodel,*first=results[0]->submodel;if(!v||!first||v->global_definition_hash!=first->global_definition_hash||v->global_mesh_hash!=first->global_mesh_hash||v->global_revision!=first->global_revision)return lab_result(LAB_CONFLICT,r->study,"SUBMODEL_STALE: refinement changed its parent result");const LabStructuralStudy *s=lab_structural_study(lab_project(r->definition),r->study);LabStressRegion region={0};LabStressLinearization path={0};if(metric==3){st=lab_structural_linearize(r,(LabVec3){lo[0],lo[1],lo[2]},(LabVec3){hi[0],hi[1],hi[2]},64,&path);region.mean=path.membrane_vm;region.elements=r->mesh.element_count;}else st=lab_structural_stress_region(r,3,1,95,lo,hi,&region);if(st.code)return st;
  double balance=0;for(unsigned k=0;k<2;k++)if(v->interface_measured[k])balance=fmax(balance,fmax(v->force_discrepancy[k],v->moment_discrepancy[k]));
  study->levels[i]=(LabVerificationLevel){.resolution=s->thin_layers?lab_structural_mean_wall_thickness(r)/s->thin_layers:ldexp(s->size,-(int)s->refinement),.value=metric==3?path.linearized_vm:metric==0?region.mean:metric==1?r->diagnostics.strain_energy:norm(v->local_interface[v->interface_measured[0]?0:1].force),.raw_peak=r->diagnostics.maximum_stress,.region_mean=region.mean,.region_percentile=region.percentile95,.region_elements=region.elements,.peak_x=region.raw_peak_position.x,.peak_y=region.raw_peak_position.y,.peak_z=region.raw_peak_position.z,.peak_origin=region.raw_peak_origin,.elements=r->mesh.element_count,.dofs=r->diagnostics.dofs,.design_hash=v->global_definition_hash,.result_hash=v->transfer_hash,.residual=r->diagnostics.residual,.solver_tolerance=s->tolerance,.balance=balance,.balance_tolerance=.05,.converged=true,.balance_measured=true,.solver_version=LAB_FEM_SOLVER_VERSION,.model_version=1,.structural_solver=r->solver};
 }
 return lab_verification_evaluate(study,evidence);
}

LabResult lab_submodel_verify_scl(const LabStructuralResult *const *results,size_t count,unsigned metric,const double start[3],const double end[3],const double axial[3],double tolerance,LabVerificationStudy *study,LabNumericalEvidence *evidence){
 if(!results||!start||!end||!axial||count<3||count>16||(metric!=4&&metric!=5)||!study||!evidence)return lab_result(LAB_INVALID,0,"SCL evidence requires 3..16 results, metric 4 (membrane+bending) or 5 (membrane), start, end and axial vectors");
 LabFemConvergence compatibility;LabResult st=lab_structural_convergence(results,count,tolerance,&compatibility);if(st.code)return st;
 *study=(LabVerificationStudy){.version=1,.target=results[0]->study,.kind=LAB_REFINE_SPACE,.count=count,.quantity=LAB_QUANTITY_STRESS_LINEARIZED,.absolute_tolerance=1e-12,.relative_tolerance=tolerance};
 strcpy(study->metric,metric==4?"local SCL membrane+bending equivalent stress":"local SCL membrane equivalent stress");strcpy(study->unit,"Pa");
 for(size_t i=0;i<count;i++){
  const LabStructuralResult *r=results[i];const LabSubmodelEvidence *v=r->submodel,*first=results[0]->submodel;
  if(!v||!first||v->global_definition_hash!=first->global_definition_hash||v->global_mesh_hash!=first->global_mesh_hash||v->global_revision!=first->global_revision)return lab_result(LAB_CONFLICT,r->study,"SUBMODEL_STALE: refinement changed its parent result");
  const LabStructuralStudy *s=lab_structural_study(lab_project(r->definition),r->study);LabSclResult line;st=lab_structural_scl(r,start,end,axial,0,&line);if(st.code)return st;
  double balance=0;for(unsigned k=0;k<2;k++)if(v->interface_measured[k])balance=fmax(balance,fmax(v->force_discrepancy[k],v->moment_discrepancy[k]));
  const double value=metric==4?line.membrane_bending_vm:line.membrane_vm;
  /* A fixed line has one position at every level: the peak position fields hold its midpoint, so nothing can be read as a moving hotspot. */
  /* Phase 23F: the nominal size is the layer thickness of a thin-wall ladder (exact ratios between the levels, strictly decreasing) or the requested size; the MEASURED local size of the elements around the line and the wall thickness are what the resolution rule reads. */
  study->levels[i]=(LabVerificationLevel){.resolution=s->thin_layers?line.thickness/s->thin_layers:ldexp(s->size,-(int)s->refinement),.minimum_thickness=line.thickness,.local_size=line.local_size,.value=value,.raw_peak=line.total_vm_maximum,.region_mean=line.membrane_vm,.region_percentile=line.membrane_bending_vm,.region_elements=line.elements_crossed,
   .peak_x=.5*(start[0]+end[0]),.peak_y=.5*(start[1]+end[1]),.peak_z=.5*(start[2]+end[2]),.peak_origin=LAB_PEAK_OTHER,.elements=r->mesh.element_count,.dofs=r->diagnostics.dofs,.design_hash=v->global_definition_hash,.result_hash=v->transfer_hash,
   .residual=r->diagnostics.residual,.solver_tolerance=s->tolerance,.balance=balance,.balance_tolerance=.05,.converged=true,.balance_measured=true,.solver_version=LAB_FEM_SOLVER_VERSION,.model_version=1,.structural_solver=r->solver};
 }
 return lab_verification_evaluate(study,evidence);
}

const char *lab_submodel_diagnostic_status(const LabSubmodelEvidence *v){
 if(!v)return "LOCAL_REFINEMENT_UNVERIFIED";
 if(!v->balanced)return "TRANSFER_EQUILIBRIUM_FAILED";
 if(v->projected_nodes)return "JUNCTION_PROJECTION_UNVERIFIED";
 if(v->junction_nodes)return "JUNCTION_MAPPING_UNVERIFIED";
 if(v->cut_zone_fraction[0]>0||v->cut_zone_fraction[1]>0)return "CUT_LOCATION_SENSITIVE";
 return "LOCAL_REFINEMENT_UNVERIFIED"; /* No single solve proves cut/global/local convergence. */
}
