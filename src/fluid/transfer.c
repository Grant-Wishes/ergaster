#include "lab/fluid_transfer.h"
#include "cfd_internal.h"
#include "../structural/selection.h"
#include "lab/platform.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {double position[3],force[3],heat,area;uint32_t node[6];double weight[6];bool mapped,solid;} Sample;
void lab_fluid_mapped_destroy(LabFluidMappedLoad *r){if(r){free(r->force);free(r->heat);free(r);}}
static double coordinate(LabVec3 p,unsigned a){return a==0?p.x:a==1?p.y:p.z;}
static void cross(const double a[3],const double b[3],double v[3]){v[0]=a[1]*b[2]-a[2]*b[1];v[1]=a[2]*b[0]-a[0]*b[2];v[2]=a[0]*b[1]-a[1]*b[0];}
LabResult lab_cfd_map_surface(const LabCfd *c,const LabProject *p,LabCadCache *cad,LabId id,LabFluidMappedLoad **out){
 if(!c||!p||!cad||!out)return lab_result(LAB_INVALID,id,"interface mapping arguments");
 *out=NULL;const LabFluidInterface *definition=lab_fluid_interface(p,id);
 if(!definition||definition->study!=c->s.id)return lab_result(LAB_REFERENCE_MISSING,id,"interface/source study mismatch");
 if(lab_cfd_stale(c,p))return lab_result(LAB_CFD_STALE_RESULT,id,"load transfer requires current frozen CFD definition");
 unsigned face=definition->face,axis=face/2,a=(axis+1)%3,b=(axis+2)%3;
 if(!c->s.nz&&axis==2)return lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"2D extrusion has no solved Z wall");
 if(c->bc[face].type!=0&&c->bc[face].type!=3)return lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"interface must select a physical wall");
 if(definition->mode&&c->gas)return lab_result(LAB_INVALID,id,"inviscid Euler has no wall heat transfer");
 if(definition->mode&&c->bc[face].thermal!=1&&c->bc[face].thermal!=2)return lab_result(LAB_CHT_INTERFACE_MAPPING_FAILED,id,"wall requires solved fixed-temperature or prescribed-flux thermal BC");
 LabResult status=lab_cfd_compute_sync(c);if(status.code)return status;
 double start=lab_monotonic_seconds();LabFemMesh mesh={0};LabFluidMappedLoad *r=NULL;Sample *samples=NULL;
 LabId mesh_study=definition->target;if(definition->mode){const LabThermalFemStudy *thermal=lab_thermal_fem_study(p,definition->target);if(!thermal)return lab_result(LAB_REFERENCE_MISSING,id,"target thermal study missing");mesh_study=thermal->mesh_study;}
 status=lab_fem_mesh(p,cad,mesh_study,&mesh);if(status.code)goto done;
 r=calloc(1,sizeof *r);if(!r){status=lab_result(LAB_OOM,id,"mapped load");goto done;}
 r->nodes=mesh.node_count;r->force=calloc(mesh.node_count,3*sizeof(double));r->heat=calloc(mesh.node_count,sizeof(double));
 unsigned n[3]={c->s.nx,c->s.ny,c->s.nz?c->s.nz:1};double h[3]={c->grid.dx,c->grid.dy,c->s.nz?c->grid.dz:c->s.depth},origin[3]={c->s.x,c->s.y,c->s.z};
 size_t count=(size_t)n[a]*n[b];samples=calloc(count,sizeof *samples);if(!r->force||!r->heat||!samples){status=lab_result(LAB_OOM,id,"interface sample buffers");goto done;}
 double plane=origin[axis]+(face%2?n[axis]*h[axis]:0),sign=face%2?1:-1,area=h[a]*h[b],total_area=0;
 for(unsigned j=0;j<n[b];j++)for(unsigned i=0;i<n[a];i++){
  Sample *sample=samples+(size_t)j*n[a]+i;unsigned cell[3]={0};cell[axis]=face%2?n[axis]-1:0;cell[a]=i;cell[b]=j;LabCfdProbe probe;
  status=c->s.nz?lab_cfd_probe3(c,cell[0],cell[1],cell[2],&probe):lab_cfd_probe(c,cell[0],cell[1],&probe);if(status.code)goto done;
  sample->solid=probe.solid;if(probe.solid)continue;
  for(unsigned k=0;k<3;k++)sample->position[k]=origin[k]+(cell[k]+.5)*h[k];
  sample->position[axis]=plane;sample->area=area;total_area+=area;
  if(definition->pressure)sample->force[axis]=sign*(probe.pressure-definition->reference_pressure)*area;
  if(definition->shear&&!c->gas&&c->bc[face].type==0){double velocity[3]={probe.u,probe.v,probe.w},wall[3]={c->bc[face].u,c->bc[face].v,c->bc[face].w};for(unsigned k=0;k<3;k++)if(k!=axis)sample->force[k]=2*c->m.viscosity*(velocity[k]-wall[k])*area/h[axis];}
  if(definition->mode)sample->heat=c->bc[face].thermal==2?-c->bc[face].flux*area:2*c->m.conductivity*(probe.temperature-c->bc[face].temperature)*area/h[axis];
 }
 double selected_area=0;
 for(size_t f=0;f<mesh.facet_count;f++){
  const LabFemFacet *facet=mesh.facets+f;if(!lab_fem_facet_selected(&mesh,facet,definition->region,definition->generator,definition->element,0,definition->role,definition->side,axis,plane,definition->tolerance))continue;
  LabVec3 v[3];double x[3],y[3];for(unsigned k=0;k<3;k++){v[k]=mesh.nodes[facet->node[k]];if(fabs(coordinate(v[k],axis)-plane)>definition->tolerance){status=lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"selected CAD surface is not coincident with CFD wall plane");goto done;}x[k]=coordinate(v[k],a);y[k]=coordinate(v[k],b);}
  const LabFemTet *tet=mesh.elements+facet->element;double centre=0;
  for(unsigned k=0;k<4;k++)centre+=coordinate(mesh.nodes[tet->node[k]],axis)*.25;
  if(sign*(centre-plane)<=0){status=lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"solid must lie outside the selected CFD wall normal");goto done;}
  double det=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0]);selected_area+=.5*fabs(det);
  if(fabs(det)<1e-30){status=lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"degenerate interface facet");goto done;}
  double xmin=fmin(x[0],fmin(x[1],x[2])),xmax=fmax(x[0],fmax(x[1],x[2])),ymin=fmin(y[0],fmin(y[1],y[2])),ymax=fmax(y[0],fmax(y[1],y[2]));
  int lo[2]={(int)ceil((xmin-origin[a])/h[a]-.5-1e-10),(int)ceil((ymin-origin[b])/h[b]-.5-1e-10)},hi[2]={(int)floor((xmax-origin[a])/h[a]-.5+1e-10),(int)floor((ymax-origin[b])/h[b]-.5+1e-10)};
  for(unsigned k=0;k<2;k++){if(lo[k]<0)lo[k]=0;unsigned extent=k?n[b]:n[a];if(hi[k]>=(int)extent)hi[k]=(int)extent-1;}
  for(int j=lo[1];j<=hi[1];j++)for(int i=lo[0];i<=hi[0];i++){
   Sample *sample=samples+(size_t)j*n[a]+(unsigned)i;if(sample->mapped||sample->solid)continue;
   double dx=sample->position[a]-x[0],dy=sample->position[b]-y[0];double l[3];l[1]=(dx*(y[2]-y[0])-dy*(x[2]-x[0]))/det;l[2]=((x[1]-x[0])*dy-(y[1]-y[0])*dx)/det;l[0]=1-l[1]-l[2];
   if(l[0]<-1e-9||l[1]<-1e-9||l[2]<-1e-9)continue;
   for(unsigned k=0;k<lab_fem_face_nodes(&mesh);k++)sample->node[k]=facet->node[k];
   for(unsigned k=0;k<3;k++)sample->weight[k]=mesh.order==2?l[k]*(2*l[k]-1):l[k];
   if(mesh.order==2)for(unsigned k=0;k<3;k++)sample->weight[k+3]=4*l[k]*l[(k+1)%3];
   sample->mapped=true;
  }
 }
 if(fabs(selected_area-total_area)>1e-8*fmax(selected_area,total_area)||total_area==0){status=lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"interface must cover complete coincident wall area");goto done;}
 r->evidence=(LabFluidTransferEvidence){.interface_id=id,.source_study=c->s.id,.target_study=definition->target,.source_definition=c->definition_hash,.source_grid=c->grid.hash,.mesh_hash=mesh.hash,.source_time=c->d.time};
 for(size_t i=0;i<count;i++){
  const Sample *s=samples+i;if(s->solid)continue;if(!s->mapped){status=lab_result(LAB_FLUID_STRUCTURE_MAPPING_FAILED,id,"CFD wall sample outside selected CAD facets");goto done;}
  double moment[3];cross(s->position,s->force,moment);
  for(unsigned a=0;a<3;a++){r->evidence.force[a]+=s->force[a];r->evidence.moment[a]+=moment[a];}
  r->evidence.heat_w+=s->heat;r->evidence.samples++;
  for(unsigned j=0;j<lab_fem_face_nodes(&mesh);j++){size_t node=s->node[j];r->heat[node]+=s->weight[j]*s->heat;for(unsigned a=0;a<3;a++)r->force[3*node+a]+=s->weight[j]*s->force[a];}
 }
 {double force[3]={0},moment[3]={0},heat=0;for(size_t i=0;i<mesh.node_count;i++){double pos[3]={mesh.nodes[i].x,mesh.nodes[i].y,mesh.nodes[i].z},m[3];cross(pos,r->force+3*i,m);for(unsigned a=0;a<3;a++){force[a]+=r->force[3*i+a];moment[a]+=m[a];}heat+=r->heat[i];}
  for(unsigned a=0;a<3;a++){r->evidence.force_error=fmax(r->evidence.force_error,fabs(force[a]-r->evidence.force[a]));r->evidence.moment_error=fmax(r->evidence.moment_error,fabs(moment[a]-r->evidence.moment[a]));}
  if(fabs(heat-r->evidence.heat_w)>1e-10*fmax(1,fabs(heat))){status=lab_result(LAB_CHT_INTERFACE_MAPPING_FAILED,id,"heat projection balance failed");goto done;}}
 r->evidence.seconds=lab_monotonic_seconds()-start;*out=r;r=NULL;status=lab_result(LAB_OK,id,"semantic planar wall load mapped conservatively");
done:free(samples);lab_fem_mesh_free(&mesh);lab_fluid_mapped_destroy(r);return status;
}
LabResult lab_cfd_transfer_structure(const LabCfd *c,const LabProject *p,LabCadCache *cad,LabId id,LabComputeBackend backend,LabStructuralResult **out,LabFluidTransferEvidence *evidence){
 if(!out||!evidence)return lab_result(LAB_INVALID,id,"transfer output required");
 *out=NULL;const LabFluidInterface *v=lab_fluid_interface(p,id);if(!v||v->mode)return lab_result(LAB_INVALID,id,"structural interface required");
 LabFluidMappedLoad *load=NULL;LabResult status=lab_cfd_map_surface(c,p,cad,id,&load);if(status.code)return status;
 LabFemLoadField field={load->evidence.mesh_hash,load->nodes,load->force};status=lab_structural_solve_load_field(p,cad,v->target,&field,backend,out);if(!status.code){*evidence=load->evidence;(*out)->fluid_source=load->evidence;}lab_fluid_mapped_destroy(load);return status;
}
LabResult lab_cfd_transfer_heat(const LabCfd *c,const LabProject *p,LabCadCache *cad,LabId id,LabComputeBackend backend,LabThermalFemResult **out,LabFluidTransferEvidence *evidence){
 if(!out||!evidence)return lab_result(LAB_INVALID,id,"transfer output required");
 *out=NULL;const LabFluidInterface *v=lab_fluid_interface(p,id);if(!v||v->mode!=1)return lab_result(LAB_INVALID,id,"thermal interface required");
 LabFluidMappedLoad *load=NULL;LabResult status=lab_cfd_map_surface(c,p,cad,id,&load);if(status.code)return status;
 LabFemLoadField field={load->evidence.mesh_hash,load->nodes,load->heat};status=lab_thermal_fem_solve_heat_field(p,cad,v->target,&field,backend,out);if(!status.code){*evidence=load->evidence;(*out)->fluid_source=load->evidence;}lab_fluid_mapped_destroy(load);return status;
}

LabResult lab_cfd_wall_thermal(const LabCfd *c,unsigned face,double temperature,double length,double speed,LabCfdWallThermal *out){
 if(!c||!out||face>=(c->s.nz?6u:4u)||!isfinite(temperature)||temperature<=0||!isfinite(length)||length<=0||!isfinite(speed)||speed<0)
  return lab_result(LAB_INVALID,0,"wall diagnostic needs face, positive reference T/length and nonnegative reference speed");
 memset(out,0,sizeof *out);
 if(c->gas||c->m.conductivity<=0||(c->bc[face].thermal!=1&&c->bc[face].thermal!=2)||(c->bc[face].type!=0&&c->bc[face].type!=3))
  return lab_result(LAB_CFD_INVALID_BOUNDARY,c->s.id,"thermal diagnostic requires a conducting incompressible thermal wall");
 LabResult status=lab_cfd_compute_sync(c);if(status.code)return status;
 unsigned n[3]={c->s.nx,c->s.ny,c->s.nz?c->s.nz:1},axis=face/2,a=(axis+1)%3,b=(axis+2)%3;
 double h[3]={c->grid.dx,c->grid.dy,c->s.nz?c->grid.dz:c->s.depth},area=h[a]*h[b];
 for(unsigned j=0;j<n[b];j++)for(unsigned i=0;i<n[a];i++){
  unsigned cell[3]={0};cell[axis]=face%2?n[axis]-1:0;cell[a]=i;cell[b]=j;LabCfdProbe v;
  status=c->s.nz?lab_cfd_probe3(c,cell[0],cell[1],cell[2],&v):lab_cfd_probe(c,cell[0],cell[1],&v);if(status.code)return status;if(v.solid)continue;
  double tw=c->bc[face].temperature,flux=2*c->m.conductivity*(tw-v.temperature)/h[axis];
  if(c->bc[face].thermal==2){flux=c->bc[face].flux;tw=v.temperature+flux*h[axis]/(2*c->m.conductivity);}
  out->area_m2+=area;out->heat_into_fluid_w+=area*flux;out->wall_temperature_k+=area*tw;
 }
 if(out->area_m2<=0)return lab_result(LAB_CFD_INVALID_BOUNDARY,c->s.id,"wall has no exposed fluid area");
 out->wall_temperature_k/=out->area_m2;out->reference_temperature_k=temperature;out->reference_length_m=length;out->reference_speed_m_s=speed;
 out->reynolds=c->m.density*speed*length/c->m.viscosity;out->prandtl=c->m.viscosity*c->m.specific_heat/c->m.conductivity;
 double delta=out->wall_temperature_k-temperature;
 out->coefficient_defined=fabs(delta)>1e-10*fmax(temperature,out->wall_temperature_k);
 if(out->coefficient_defined){out->effective_h_w_m2_k=out->heat_into_fluid_w/(out->area_m2*delta);out->nusselt=out->effective_h_w_m2_k*length/c->m.conductivity;}
 if(!isfinite(out->heat_into_fluid_w)||!isfinite(out->wall_temperature_k)||!isfinite(out->reynolds)||!isfinite(out->prandtl)||!isfinite(out->effective_h_w_m2_k)||!isfinite(out->nusselt))
  return lab_result(LAB_INVALID,c->s.id,"wall reference quantities overflow diagnostic range");
 return lab_result(LAB_OK,c->s.id,out->coefficient_defined?"CFD-derived heat transfer; explicit reference quantities":"effective coefficient undefined: wall and reference temperatures coincide");
}
