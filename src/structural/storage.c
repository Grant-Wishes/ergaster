#include "binary_stream.h"
#include "../numerics/spd_storage.h"
#include "../fluid/transfer_storage.h"
#include "nonlinear_internal.h"
#include "dynamics.h"
#include "lab/reduced_structural.h"
#include "lab/compute_result.h"
#include "lab/platform.h"
#include "lab/submodel.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
/* Current format: explicit little endian uint64 and IEEE-754 binary64, no padding. */
static void index32(LabBinaryStream *s,uint32_t *v,uint64_t bound){uint64_t u=*v;lab_binary_word(s,&u);if(u>=bound)s->ok=false;if(s->read)*v=(uint32_t)u;}
static void number(LabBinaryStream *s,size_t *v,uint64_t limit){uint64_t u=*v;lab_binary_word(s,&u);if(u>limit)s->ok=false;if(s->read)*v=(size_t)u;}
static void uint_value(LabBinaryStream *s,unsigned *v,uint64_t limit){uint64_t u=*v;lab_binary_word(s,&u);if(u>limit)s->ok=false;if(s->read)*v=(unsigned)u;}
static void vector3(LabBinaryStream *s,LabVec3 *v){lab_binary_real(s,&v->x);lab_binary_real(s,&v->y);lab_binary_real(s,&v->z);}
static void reference(LabBinaryStream *s,LabReference *r){lab_binary_word(s,&r->part);lab_binary_word(s,&r->feature);lab_binary_word(s,&r->generator);lab_binary_word(s,&r->element);uint_value(s,&r->side,100000);unsigned role=r->role;uint_value(s,&role,2);if(s->read)r->role=(LabSurfaceRole)role;uint_value(s,&r->path.depth,8);for(unsigned i=0;i<8;i++){lab_binary_word(s,&r->path.feature[i]);uint_value(s,&r->path.copy[i],100000);}}
static void solver_payload(LabBinaryStream *s,LabStructuralResult *r){
 lab_spd_evidence_stream(s,&r->solver);
 for(unsigned i=0;i<12;i++){uint_value(s,&r->mode_iterations[i],160);uint_value(s,&r->mode_inner_iterations[i],16000000);}
 lab_binary_real(s,&r->diagnostics.mesh_seconds);lab_binary_real(s,&r->diagnostics.linear_seconds);lab_binary_real(s,&r->diagnostics.recovery_seconds);
 if(r->solver.factor.breakdown_row!=SIZE_MAX&&r->solver.factor.breakdown_row>=r->diagnostics.dofs)s->ok=false;
}
static void diagnostics(LabBinaryStream *s,LabStructuralResult *r){
 LabFemDiagnostics *d=&r->diagnostics;uint_value(s,&d->iterations,288000000);uint_value(s,&d->warnings,UINT32_MAX);number(s,&d->dofs,3*(uint64_t)LAB_FEM_SANITY_NODES);number(s,&d->constrained,3*(uint64_t)LAB_FEM_SANITY_NODES);number(s,&d->nonzeros,LAB_FEM_SANITY_NNZ);number(s,&d->memory,UINT64_C(1000000000000));
 lab_binary_real(s,&d->residual);lab_binary_real(s,&d->equilibrium);lab_binary_real(s,&d->strain_energy);lab_binary_real(s,&d->external_work);lab_binary_real(s,&d->mass);lab_binary_real(s,&d->maximum_displacement);lab_binary_real(s,&d->maximum_stress);lab_binary_real(s,&d->assembly_seconds);lab_binary_real(s,&d->solve_seconds);
}
static void reduced_payload(LabBinaryStream *s,LabStructuralResult *r,unsigned representation){
 if(s->read){r->reduced=calloc(1,sizeof *r->reduced);if(!r->reduced){s->ok=false;s->oom=true;return;}}
 LabReducedResult *v=r->reduced;LabReducedMesh *m=&v->mesh;m->representation=representation;
 lab_binary_word(s,&r->study);lab_binary_word(s,&r->revision);lab_binary_word(s,&r->definition_hash);lab_binary_word(s,&m->hash);number(s,&m->node_count,100000);number(s,&m->element_count,200000);uint_value(s,&r->mode_count,12);
 if(!s->ok||m->node_count<2||!m->element_count){s->ok=false;return;}
 size_t n=6*m->node_count;unsigned en=representation==1?2:4;
 lab_binary_real(s,&m->maximum_edge);lab_binary_real(s,&m->minimum_quality);unsigned buckling=v->buckling;uint_value(s,&buckling,1);v->buckling=buckling;
 lab_binary_real(s,&v->reference_load);lab_binary_real(s,&v->preload_residual);lab_binary_real(s,&v->slenderness);uint_value(s,&v->warnings,UINT32_MAX);
 if(m->maximum_edge<=0||m->minimum_quality<=0||m->minimum_quality>1||v->preload_residual<0||v->reference_load<0){s->ok=false;return;}
 if(s->read){
  struct stat st;uint64_t minimum=128+24*m->node_count+32*n+(8*(en+14)+240)*m->element_count+8*(1+n)*r->mode_count;
  if(fstat(fileno(s->file),&st)||st.st_size<0||(uint64_t)st.st_size<minimum){s->ok=false;return;}
  m->nodes=calloc(m->node_count,sizeof *m->nodes);m->elements=calloc(m->element_count,sizeof *m->elements);v->elements=calloc(m->element_count,sizeof *v->elements);
  r->displacement=calloc(n,sizeof(double));r->reaction=calloc(n,sizeof(double));r->force=calloc(n,sizeof(double));r->mass=calloc(n,sizeof(double));
  if(r->mode_count){r->modes=calloc(n*r->mode_count,sizeof(double));if(buckling)v->factors=calloc(r->mode_count,sizeof(double));else r->frequencies=calloc(r->mode_count,sizeof(double));}
  if(!m->nodes||!m->elements||!v->elements||!r->displacement||!r->reaction||!r->force||!r->mass||(r->mode_count&&(!r->modes||!(buckling?v->factors:r->frequencies)))){s->ok=false;s->oom=true;return;}
 }
 for(size_t i=0;i<m->node_count&&s->ok;i++)vector3(s,m->nodes+i);
 for(size_t i=0;i<m->element_count&&s->ok;i++){
  LabReducedElement *e=m->elements+i;e->count=en;
  for(unsigned a=0;a<en;a++){index32(s,e->node+a,m->node_count);for(unsigned b=0;b<a;b++)if(e->node[a]==e->node[b])s->ok=false;}
  for(unsigned a=0;a<en;a++)vector3(s,e->offset+a);
  uint_value(s,&e->wall,4);lab_binary_word(s,&e->region);lab_binary_real(s,&e->thickness);for(unsigned j=0;j<3;j++)vector3(s,e->frame+j);lab_binary_real(s,&e->measure);lab_binary_real(s,&e->quality);
  if(e->measure<=0||e->quality<=0||e->quality>1||(representation==2&&e->thickness<=0))s->ok=false;
  for(unsigned a=0;a<3;a++)for(unsigned b=0;b<3;b++)if(fabs(lab_dot(e->frame[a],e->frame[b])-(a==b))>1e-8)s->ok=false;
  if(lab_dot(lab_cross(e->frame[0],e->frame[1]),e->frame[2])<.999999)s->ok=false;
 }
 for(size_t i=0;i<n&&s->ok;i++){lab_binary_real(s,r->displacement+i);lab_binary_real(s,r->reaction+i);lab_binary_real(s,r->force+i);lab_binary_real(s,r->mass+i);if(r->mass[i]<0)s->ok=false;}
 for(size_t i=0;i<m->element_count&&s->ok;i++){
  LabReducedElementResult *e=v->elements+i;
  for(unsigned j=0;j<12;j++)lab_binary_real(s,e->end_force+j);
  for(unsigned j=0;j<3;j++){lab_binary_real(s,e->membrane+j);lab_binary_real(s,e->bending+j);lab_binary_real(s,e->top+j);lab_binary_real(s,e->mid+j);lab_binary_real(s,e->bottom+j);}
  for(unsigned j=0;j<2;j++)lab_binary_real(s,e->shear+j);
  lab_binary_real(s,&e->maximum_stress);if(e->maximum_stress<0)s->ok=false;
 }
 diagnostics(s,r);if(r->diagnostics.dofs!=n||r->diagnostics.constrained>n)s->ok=false;
 double *eigenvalues=buckling?v->factors:r->frequencies;
 for(unsigned i=0;i<r->mode_count&&s->ok;i++){lab_binary_real(s,eigenvalues+i);if(eigenvalues[i]<=0)s->ok=false;for(size_t j=0;j<n&&s->ok;j++)lab_binary_real(s,r->modes+n*i+j);}
 for(unsigned i=0;i<12;i++)lab_binary_real(s,r->mode_residuals+i);
 lab_binary_real(s,&r->mode_orthogonality);solver_payload(s,r);
}
static void payload(LabBinaryStream *s,LabStructuralResult *r){
 unsigned representation=r->reduced?r->reduced->mesh.representation:0;uint_value(s,&representation,2);if(!s->ok)return;if(representation){reduced_payload(s,r,representation);return;}
 LabFemMesh *m=&r->mesh;uint_value(s,&m->order,2);lab_binary_word(s,&r->study);lab_binary_word(s,&r->revision);lab_binary_word(s,&r->definition_hash);lab_binary_word(s,&m->hash);number(s,&m->node_count,LAB_FEM_SANITY_NODES);number(s,&m->element_count,LAB_FEM_SANITY_TETS);number(s,&m->facet_count,LAB_FEM_SANITY_FACETS);uint_value(s,&r->mode_count,12);size_t thermal_count=r->temperature_field?m->node_count:0;number(s,&thermal_count,LAB_FEM_SANITY_NODES);if(thermal_count&&thermal_count!=m->node_count)s->ok=false;
 if(!s->ok||m->node_count<4||!m->element_count){s->ok=false;return;}size_t n=3*m->node_count;
 if(s->read){struct stat statbuf;uint64_t expected=8+80*8+72+120+8*thermal_count+120*m->node_count+(192+(m->order==2?48:0)+384)*m->element_count+(224+(m->order==2?24:0))*m->facet_count+48+120+8*(uint64_t)r->mode_count*(1+n)+8;if(fstat(fileno(s->file),&statbuf)||statbuf.st_size<0||(uint64_t)statbuf.st_size!=expected){s->ok=false;return;}m->nodes=calloc(m->node_count,sizeof *m->nodes);m->elements=calloc(m->element_count,sizeof *m->elements);m->facets=calloc(m->facet_count,sizeof *m->facets);r->elements=calloc(m->element_count,sizeof *r->elements);r->displacement=calloc(n,sizeof(double));r->reaction=calloc(n,sizeof(double));r->force=calloc(n,sizeof(double));r->mass=calloc(n,sizeof(double));r->frequencies=calloc(r->mode_count?r->mode_count:1,sizeof(double));r->modes=calloc(r->mode_count?n*r->mode_count:1,sizeof(double));if(!m->nodes||!m->elements||!m->facets||!r->elements||!r->displacement||!r->reaction||!r->force||!r->mass||!r->frequencies||!r->modes){s->ok=false;s->oom=true;return;}}
 if(s->read&&thermal_count){r->temperature_field=calloc(thermal_count,sizeof(double));if(!r->temperature_field){s->ok=false;s->oom=true;return;}}
 for(size_t i=0;i<thermal_count&&s->ok;i++){lab_binary_real(s,r->temperature_field+i);if(r->temperature_field[i]<=0)s->ok=false;}
 for(size_t i=0;i<m->node_count&&s->ok;i++)vector3(s,m->nodes+i);
 for(size_t i=0;i<m->element_count&&s->ok;i++){LabFemTet *t=m->elements+i;for(unsigned j=0;j<lab_fem_nodes(m);j++)index32(s,t->node+j,m->node_count);lab_binary_word(s,&t->region);lab_binary_real(s,&t->volume);lab_binary_real(s,&t->quality);if(t->volume<=0||t->quality<=0||t->quality>1.000001)s->ok=false;for(unsigned a=0;a<lab_fem_nodes(m);a++)for(unsigned b=0;b<a;b++)if(t->node[a]==t->node[b])s->ok=false;}
 for(size_t i=0;i<m->facet_count&&s->ok;i++){LabFemFacet *f=m->facets+i;for(unsigned j=0;j<lab_fem_face_nodes(m);j++)index32(s,f->node+j,m->node_count);index32(s,&f->element,m->element_count);lab_binary_word(s,&f->region);reference(s,&f->reference);}
 for(size_t i=0;i<n&&s->ok;i++){lab_binary_real(s,r->displacement+i);lab_binary_real(s,r->reaction+i);lab_binary_real(s,r->force+i);lab_binary_real(s,r->mass+i);if(r->mass[i]<=0)s->ok=false;}
 for(size_t i=0;i<m->element_count&&s->ok;i++){LabFemElementResult *v=r->elements+i;for(unsigned j=0;j<6;j++){lab_binary_real(s,v->strain+j);lab_binary_real(s,v->stress+j);}lab_binary_real(s,&v->von_mises);for(unsigned j=0;j<3;j++)lab_binary_real(s,v->principal+j);lab_binary_real(s,&v->temperature);if(v->von_mises<0||v->temperature<=0)s->ok=false;for(unsigned ip=0;ip<4;ip++)for(unsigned j=0;j<6;j++){lab_binary_real(s,&v->integration_strain[ip][j]);lab_binary_real(s,&v->integration_stress[ip][j]);}}
 lab_binary_real(s,&m->minimum_volume);lab_binary_real(s,&m->minimum_quality);lab_binary_real(s,&m->maximum_quality);lab_binary_real(s,&m->minimum_edge);lab_binary_real(s,&m->maximum_edge);uint_value(s,&m->bad_elements,0);
 diagnostics(s,r);
 LabFemDiagnostics *d=&r->diagnostics;
 for(unsigned i=0;i<r->mode_count&&s->ok;i++){lab_binary_real(s,r->frequencies+i);if(r->frequencies[i]<=0)s->ok=false;for(size_t j=0;j<n&&s->ok;j++)lab_binary_real(s,r->modes+i*n+j);}
 {for(unsigned i=0;i<12;i++)lab_binary_real(s,r->mode_residuals+i);lab_binary_real(s,&r->mode_orthogonality);}
 solver_payload(s,r);
 if(d->dofs!=n||d->constrained>n)s->ok=false;
}
LabResult lab_structural_store(const LabStructuralResult *r,const char *directory){
 if(!r||!r->definition||!directory)return lab_result(LAB_INVALID,0,"invalid structural result store");
 char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"definition"))return lab_result(LAB_INVALID,r->study,"result path too long");
 if(mkdir(directory,0700))return lab_result(LAB_IO,r->study,"immutable result directory must not exist");
 LabResult status=lab_save(r->definition,path);if(status.code)return status;
 if(!lab_path_join(path,sizeof path,directory,"results.bin"))return lab_result(LAB_INVALID,r->study,"result path too long");
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,r->study,"cannot create structural result");FILE *f=fdopen(fd,"wb");if(!f){close(fd);return lab_result(LAB_IO,r->study,"result stream");}
 LabBinaryStream s={f,false,true,UINT64_C(14695981039346656037),false};if(fwrite("LABFEM06",1,8,f)!=8)s.ok=false;LabStructuralResult copy=*r;copy.definition_hash=lab_definition_hash(lab_project(r->definition));if(!copy.definition_hash)s.ok=false;payload(&s,&copy);uint64_t checksum=s.hash;lab_binary_word(&s,&checksum);if(fflush(f)||lab_sync_file(fd))s.ok=false;if(fclose(f))s.ok=false;if(!s.ok)return lab_result(LAB_IO,r->study,"incomplete structural result; no publication marker");
 status=lab_fluid_transfer_io(directory,false,&copy.fluid_source,lab_project(r->definition),r->study,lab_structural_mesh_hash(r));if(status.code)return status;
 status=lab_submodel_storage(&copy,directory,false);if(status.code)return status;
 status=lab_nonlinear_store(r,directory);if(status.code)return status;
 status=lab_dynamic_store(r,directory);if(status.code)return status;
 status=lab_compute_store(directory,&r->compute,lab_structural_mesh_hash(r));if(status.code)return status;
 if(!lab_path_join(path,sizeof path,directory,"metadata.txt"))return lab_result(LAB_INVALID,r->study,"result path too long");
 fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,r->study,"result metadata creation failed");f=fdopen(fd,"w");if(!f){close(fd);return lab_result(LAB_IO,r->study,"result metadata stream");}
 bool ok=fprintf(f,"LAB_FEM_RESULT 7\nmodel 1 solver 4 mesher %u\nunits m rad N Nm Pa N_per_m kg K Hz dimensionless_factor\nraw_element_stress engineering_shear_strain\nstudy %llu revision %llu mesh_hash %llu\nnodes %zu elements %zu modes %u\n",r->mesher_version?r->mesher_version:(r->reduced?3u:LAB_FEM_MESHER_VERSION),(unsigned long long)r->study,(unsigned long long)r->revision,(unsigned long long)lab_structural_mesh_hash(r),lab_structural_node_count(r),lab_structural_element_count(r),r->mode_count)>0;if(fflush(f)||lab_sync_file(fd))ok=false;if(fclose(f))ok=false;fd=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);if(fd<0)ok=false;else{if(lab_sync_directory(fd))ok=false;close(fd);}return lab_result(ok?LAB_OK:LAB_IO,r->study,ok?"immutable structural result stored":"structural result sync failed");
}
LabResult lab_structural_load_result(const char *directory,LabStructuralResult **out){
 if(!out||!directory)return lab_result(LAB_INVALID,0,"invalid result load");
 *out=NULL;char path[LAB_PATH_CAP],line[128];
 if(!lab_path_join(path,sizeof path,directory,"metadata.txt"))return lab_result(LAB_INVALID,0,"result path too long");
 FILE *f=fopen(path,"r");if(!f)return lab_result(LAB_IO,0,"result not published");bool ok=fgets(line,sizeof line,f)&&!strcmp(line,"LAB_FEM_RESULT 7\n");unsigned mesher=0;char extra;ok=ok&&fgets(line,sizeof line,f)&&sscanf(line,"model 1 solver 4 mesher %u %c",&mesher,&extra)==1&&mesher>0&&mesher<=LAB_FEM_MESHER_VERSION;fclose(f);if(!ok)return lab_result(LAB_RESULT_FORMAT_UNSUPPORTED,0,"supported FEM result format: 7");
 if(!lab_path_join(path,sizeof path,directory,"results.bin"))return lab_result(LAB_INVALID,0,"result path too long");
 f=fopen(path,"rb");if(!f)return lab_result(LAB_IO,0,"missing FEM binary");char magic[8];ok=fread(magic,1,8,f)==8&&!memcmp(magic,"LABFEM06",8);LabStructuralResult *r=calloc(1,sizeof *r);if(!r){fclose(f);return lab_result(LAB_OOM,0,"result allocation");}LabBinaryStream s={f,true,ok,UINT64_C(14695981039346656037),false};if(s.ok)payload(&s,r);uint64_t expected=s.hash,checksum=0;if(s.ok){lab_binary_word(&s,&checksum);if(checksum!=expected)s.ok=false;}if(fgetc(f)!=EOF||ferror(f))s.ok=false;fclose(f);LabResult status=lab_result(s.oom?LAB_OOM:LAB_MALFORMED,0,"invalid/truncated/nonfinite FEM result or allocation failure");if(!s.ok)goto fail;
 r->mesher_version=mesher;r->definition=lab_editor_create();if(!r->definition){status=lab_result(LAB_OOM,0,"result definition");goto fail;}if(!lab_path_join(path,sizeof path,directory,"definition"))goto fail;status=lab_load(r->definition,path);if(status.code)goto fail;
 const LabProject *p=lab_project(r->definition);if(r->reduced){const LabStructuralStudy *study=lab_structural_study(p,r->study);if(!study||r->reduced->buckling!=(study->type==3)||((study->type==1||study->type==3)&&!r->mode_count)){status=lab_result(LAB_MALFORMED,r->study,"reduced result analysis type mismatch");goto fail;}}if(lab_definition_hash(p)!=r->definition_hash||!lab_structural_study(p,r->study)||lab_structural_study(p,r->study)->idealization!=(r->reduced?r->reduced->mesh.representation:0)){status=lab_result(LAB_MALFORMED,r->study,"FEM result definition revision mismatch");goto fail;}
 for(size_t i=0;i<lab_structural_element_count(r);i++)if(!lab_structural_region(p,r->reduced?r->reduced->mesh.elements[i].region:r->mesh.elements[i].region)){status=lab_result(LAB_MALFORMED,r->study,"FEM region missing");goto fail;}
 status=lab_fluid_transfer_io(directory,true,&r->fluid_source,p,r->study,lab_structural_mesh_hash(r));if(status.code)goto fail;
 status=lab_submodel_storage(r,directory,true);if(status.code)goto fail;
 status=lab_nonlinear_load(r,directory);if(status.code)goto fail;
 status=lab_dynamic_load(r,directory);if(status.code)goto fail;
 status=lab_compute_load(directory,&r->compute,lab_structural_mesh_hash(r));if(status.code)goto fail;
 *out=r;return lab_result(LAB_OK,r->study,"immutable structural result loaded");
 fail:lab_structural_result_destroy(r);return status;
}
