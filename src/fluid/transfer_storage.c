#include "transfer_storage.h"
#include "internal.h"
#include "binary_stream.h"
#include "lab/fluid.h"
#include "lab/platform.h"
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/stat.h>
LabResult lab_fluid_transfer_io(const char *directory,bool read,LabFluidTransferEvidence *e,const LabProject *p,LabId target,uint64_t mesh){
 char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"fluid-transfer.bin"))return lab_result(LAB_INVALID,target,"transfer result path");
 int fd=open(path,read?O_RDONLY|O_NOFOLLOW:O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
 if(fd<0)return lab_result(LAB_IO,target,"transfer provenance stream");
 FILE *f=fdopen(fd,read?"rb":"wb");if(!f){close(fd);return lab_result(LAB_IO,target,"transfer provenance stream");}
 LabBinaryStream s={f,read,true,UINT64_C(14695981039346656037),false};char magic[8]={'L','A','B','X','F','R','0','1'};
 if(read){if(fread(magic,1,8,f)!=8||memcmp(magic,"LABXFR01",8))s.ok=false;}else if(fwrite(magic,1,8,f)!=8)s.ok=false;
 lab_binary_word(&s,&e->interface_id);lab_binary_word(&s,&e->source_study);lab_binary_word(&s,&e->target_study);
 lab_binary_word(&s,&e->source_definition);lab_binary_word(&s,&e->source_grid);lab_binary_word(&s,&e->mesh_hash);
 lab_binary_real(&s,&e->source_time);for(unsigned i=0;i<3;i++){lab_binary_real(&s,e->force+i);lab_binary_real(&s,e->moment+i);}
 lab_binary_real(&s,&e->heat_w);lab_binary_real(&s,&e->force_error);lab_binary_real(&s,&e->moment_error);lab_binary_real(&s,&e->seconds);
 uint64_t samples=e->samples;lab_binary_word(&s,&samples);if(samples>UINT64_C(8388608))s.ok=false;if(read)e->samples=(size_t)samples;
 uint64_t expected=s.hash,checksum=expected;lab_binary_word(&s,&checksum);
 if(read){if(checksum!=expected||fgetc(f)!=EOF||ferror(f))s.ok=false;}else if(fflush(f)||lab_sync_file(fd))s.ok=false;
 if(fclose(f))s.ok=false;
 if(!s.ok)return lab_result(LAB_MALFORMED,target,"invalid transfer provenance encoding/checksum");
 if(e->interface_id){const LabFluidInterface *v=lab_fluid_interface(p,e->interface_id);
  if(!v||v->study!=e->source_study||v->target!=target||e->target_study!=target||e->mesh_hash!=mesh||!e->source_definition||!e->source_grid||!e->samples||e->source_time<0||e->force_error<0||e->moment_error<0||e->seconds<0)return lab_result(LAB_MALFORMED,target,"transfer provenance definition/mesh mismatch");
 }else if(e->source_study||e->target_study||e->samples)return lab_result(LAB_MALFORMED,target,"incomplete transfer provenance");
 return lab_result(LAB_OK,target,"current transfer provenance");
}
