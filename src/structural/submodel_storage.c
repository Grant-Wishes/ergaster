#include "lab/submodel.h"
#include "binary_stream.h"
#include "internal.h"
#include "lab/platform.h"
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
static void vector(LabBinaryStream *s,LabVec3 *v){lab_binary_real(s,&v->x);lab_binary_real(s,&v->y);lab_binary_real(s,&v->z);}
static void resultant(LabBinaryStream *s,LabResultant *v){vector(s,&v->force);vector(s,&v->moment);}
LabResult lab_submodel_storage(LabStructuralResult *r,const char *directory,bool read){
 const LabStructuralSubmodel *definition=lab_submodel_for_study(lab_project(r->definition),r->study);if(!definition)return lab_result(LAB_OK,r->study,"ordinary result");
 if(!read&&!r->submodel)return lab_result(LAB_INVALID,r->study,"submodel result has no provenance");
 char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"submodel.bin"))return lab_result(LAB_INVALID,r->study,"submodel path");
 int fd=open(path,read?O_RDONLY|O_NOFOLLOW:O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,r->study,"submodel provenance file required");FILE *file=fdopen(fd,read?"rb":"wb");if(!file){close(fd);return lab_result(LAB_IO,r->study,"submodel stream");}
 LabSubmodelEvidence v=read?(LabSubmodelEvidence){0}:*r->submodel;LabBinaryStream s={file,read,true,UINT64_C(14695981039346656037),false};char magic[8];if(read){if(fread(magic,1,8,file)!=8||memcmp(magic,"LABSUB04",8))s.ok=false;}else if(fwrite("LABSUB04",1,8,file)!=8)s.ok=false;
 uint64_t version=v.version,nodes=v.mapped_nodes;lab_binary_word(&s,&version);lab_binary_word(&s,&nodes);lab_binary_word(&s,&v.definition);lab_binary_word(&s,&v.global_study);lab_binary_word(&s,&v.global_revision);lab_binary_word(&s,&v.global_mesh_hash);lab_binary_word(&s,&v.global_definition_hash);lab_binary_word(&s,&v.transfer_hash);lab_binary_real(&s,&v.maximum_offset);lab_binary_real(&s,&v.mapping_seconds);
 v.balanced=true;for(unsigned k=0;k<2;k++){uint64_t measured=v.interface_measured[k];lab_binary_word(&s,&measured);if(measured>1)s.ok=false;v.interface_measured[k]=measured!=0;resultant(&s,v.local_interface+k);resultant(&s,v.global_interface+k);lab_binary_real(&s,v.force_discrepancy+k);lab_binary_real(&s,v.moment_discrepancy+k);if(v.force_discrepancy[k]<0||v.moment_discrepancy[k]<0)s.ok=false;if(measured)v.balanced=v.balanced&&v.force_discrepancy[k]<=.05&&v.moment_discrepancy[k]<=.05;}
 uint64_t junctions=v.junction_nodes;lab_binary_word(&s,&junctions);lab_binary_real(&s,&v.maximum_mapping_disagreement);if(junctions>nodes||v.maximum_mapping_disagreement<0)s.ok=false;v.junction_nodes=(size_t)junctions;
 uint64_t released=v.released_dofs,policy=v.cut_policy;lab_binary_word(&s,&released);lab_binary_word(&s,&policy);for(unsigned k=0;k<2;k++){lab_binary_real(&s,v.interface_work+k);resultant(&s,v.interface_traction+k);}if(released>3*nodes||policy>2||policy!=definition->cut_policy)s.ok=false;v.released_dofs=(size_t)released;v.cut_policy=(unsigned)policy;
 uint64_t projected=v.projected_nodes,branches=v.maximum_incident_branches;lab_binary_word(&s,&projected);lab_binary_word(&s,&branches);lab_binary_real(&s,&v.maximum_projection_residual);lab_binary_real(&s,&v.maximum_projection_correction);lab_binary_real(&s,&v.maximum_junction_radius);if(projected>nodes||branches>5||v.maximum_projection_residual<0||v.maximum_projection_correction<0||v.maximum_junction_radius<0)s.ok=false;v.projected_nodes=(size_t)projected;v.maximum_incident_branches=(unsigned)branches;
 for(unsigned k=0;k<2;k++){uint64_t discrete=v.discrete_interface[k];lab_binary_word(&s,&discrete);if(discrete>1)s.ok=false;v.discrete_interface[k]=discrete!=0;lab_binary_real(&s,v.cut_zone_fraction+k);if(v.cut_zone_fraction[k]<0||v.cut_zone_fraction[k]>1)s.ok=false;resultant(&s,v.centroid_interface+k);}
 if(version!=LAB_SUBMODEL_TRANSFER_VERSION||!nodes||nodes>r->mesh.node_count||v.maximum_offset<0||v.mapping_seconds<0||v.definition!=definition->id||v.global_study!=definition->global_study||!v.global_mesh_hash||!v.transfer_hash||v.global_definition_hash!=lab_submodel_parent_hash(lab_project(r->definition),v.global_study))s.ok=false;
 uint64_t expected=s.hash,checksum=expected;lab_binary_word(&s,&checksum);if(read){if(checksum!=expected||fgetc(file)!=EOF||ferror(file))s.ok=false;}else if(fflush(file)||lab_sync_file(fd))s.ok=false;if(fclose(file))s.ok=false;
 if(s.ok&&read){v.version=LAB_SUBMODEL_TRANSFER_VERSION;v.mapped_nodes=(size_t)nodes;r->submodel=malloc(sizeof v);if(!r->submodel)return lab_result(LAB_OOM,r->study,"submodel evidence");*r->submodel=v;}
 return lab_result(s.ok?LAB_OK:LAB_MALFORMED,r->study,s.ok?"submodel provenance preserved":"invalid/truncated/stale submodel provenance");
}
