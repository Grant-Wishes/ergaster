#include "lab/compute_result.h"
#include "lab/platform.h"
#include "../core/internal.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#define WORDS 26
#define BYTES (8+WORDS*8+128+8)
static void put(unsigned char *p,uint64_t v){for(unsigned i=0;i<8;i++)p[i]=(unsigned char)(v>>(8*i));}
static uint64_t get(const unsigned char *p){uint64_t v=0;for(unsigned i=0;i<8;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static uint64_t hash(const unsigned char *p,size_t n){uint64_t h=UINT64_C(14695981039346656037);for(size_t i=0;i<n;i++){h^=p[i];h*=UINT64_C(1099511628211);}return h;}
static bool sync_directory(const char *directory){int fd=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);if(fd<0)return false;bool ok=lab_sync_directory(fd)==0;if(close(fd))ok=false;return ok;}
LabResult lab_compute_store(const char *directory,const LabComputeStats *s,uint64_t identity){
 if(!s||!directory||s->backend>LAB_COMPUTE_CUDA||s->version!=1||s->precision_bits!=64||!isfinite(s->device_seconds)||s->device_seconds<0)return lab_result(LAB_INVALID,0,"invalid execution provenance");
 unsigned char bytes[BYTES]={0};memcpy(bytes,"LABCMP01",8);uint64_t time=0;memcpy(&time,&s->device_seconds,8);const LabComputeDevice *d=&s->device;
 uint64_t values[WORDS]={identity,s->version,s->backend,s->precision_bits,s->allocated_bytes,s->peak_bytes,s->allocations,s->uploaded_bytes,s->downloaded_bytes,time,d->available,d->integrated,d->managed,d->pageable,d->major,d->minor,(unsigned)d->driver_version,(unsigned)d->runtime_version,(unsigned)d->toolkit_version,(unsigned)d->fp32_fp64_ratio,d->total_bytes,d->free_bytes,0,0,0,0};for(unsigned i=0;i<WORDS;i++)put(bytes+8+8*i,values[i]);memcpy(bytes+8+WORDS*8,d->name,128);bytes[BYTES-9]=0;put(bytes+BYTES-8,hash(bytes,BYTES-8));char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"compute.bin"))return lab_result(LAB_INVALID,0,"provenance path");int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,0,"create execution provenance");FILE *f=fdopen(fd,"wb");if(!f){close(fd);return lab_result(LAB_IO,0,"provenance stream");}bool ok=fwrite(bytes,1,sizeof bytes,f)==sizeof bytes;if(fflush(f)||lab_sync_file(fd))ok=false;if(fclose(f))ok=false;if(ok&&!sync_directory(directory))ok=false;return lab_result(ok?LAB_OK:LAB_IO,0,"execution provenance stored");
}
LabResult lab_compute_load(const char *directory,LabComputeStats *s,uint64_t identity){
 if(!s||!directory)return lab_result(LAB_INVALID,0,"provenance arguments");
 memset(s,0,sizeof *s);char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"compute.bin"))return lab_result(LAB_INVALID,0,"provenance path");int fd=open(path,O_RDONLY|O_NOFOLLOW);if(fd<0)return lab_result(errno==ENOENT?LAB_RESULT_FORMAT_UNSUPPORTED:LAB_IO,0,errno==ENOENT?"current result requires compute.bin":"provenance open");struct stat st;if(fstat(fd,&st)||st.st_size!=BYTES){close(fd);return lab_result(LAB_MALFORMED,0,"provenance length");}unsigned char bytes[BYTES];FILE *f=fdopen(fd,"rb");if(!f){close(fd);return lab_result(LAB_IO,0,"provenance read stream");}bool ok=fread(bytes,1,sizeof bytes,f)==sizeof bytes&&!ferror(f);fclose(f);if(!ok||memcmp(bytes,"LABCMP01",8)||get(bytes+BYTES-8)!=hash(bytes,BYTES-8))return lab_result(LAB_MALFORMED,0,"provenance checksum/version");uint64_t v[WORDS];for(unsigned i=0;i<WORDS;i++)v[i]=get(bytes+8+8*i);double time;memcpy(&time,v+9,8);if(v[0]!=identity||v[1]!=1||v[2]>1||v[3]!=64||v[4]>v[5]||!isfinite(time)||time<0||v[10]>1||v[11]>1||v[12]>1||v[13]>1||v[14]>100||v[15]>100||v[16]>1000000||v[17]>1000000||v[18]>1000000||v[19]>10000||v[21]>v[20]||v[22]||v[23]||v[24]||v[25]||!memchr(bytes+8+WORDS*8,0,128))return lab_result(LAB_MALFORMED,0,"invalid execution provenance");
 *s=(LabComputeStats){.backend=(LabComputeBackend)v[2],.version=(unsigned)v[1],.precision_bits=(unsigned)v[3],.allocated_bytes=(size_t)v[4],.peak_bytes=(size_t)v[5],.allocations=(size_t)v[6],.uploaded_bytes=v[7],.downloaded_bytes=v[8],.device_seconds=time,.device={.available=v[10]!=0,.integrated=v[11]!=0,.managed=v[12]!=0,.pageable=v[13]!=0,.major=(unsigned)v[14],.minor=(unsigned)v[15],.driver_version=(int)v[16],.runtime_version=(int)v[17],.toolkit_version=(int)v[18],.fp32_fp64_ratio=(int)v[19],.total_bytes=v[20],.free_bytes=v[21]}};memcpy(s->device.name,bytes+8+WORDS*8,128);return lab_result(LAB_OK,0,"execution provenance loaded");
}
LabResult lab_compute_equivalence(const double *cpu,const double *candidate,size_t n,double absolute,double relative,LabBackendEquivalence *out){
 if(!out||!cpu||!candidate||!n||!isfinite(absolute)||!isfinite(relative)||absolute<0||relative<0)return lab_result(LAB_INVALID,0,"invalid backend comparison");
 *out=(LabBackendEquivalence){.absolute_tolerance=absolute,.relative_tolerance=relative,.count=n};double norm=0,delta=0;bool pass=true;for(size_t i=0;i<n;i++){if(!isfinite(cpu[i])||!isfinite(candidate[i]))return lab_result(LAB_INVALID,0,"nonfinite backend comparison");double d=fabs(cpu[i]-candidate[i]);out->maximum_absolute=fmax(out->maximum_absolute,d);norm=hypot(norm,cpu[i]);delta=hypot(delta,d);if(d>absolute+relative*fabs(cpu[i]))pass=false;}if(!isfinite(norm)||!isfinite(delta))return lab_result(LAB_INVALID,0,"backend comparison norm overflow");out->relative_l2=norm?delta/norm:delta;if(!isfinite(out->maximum_absolute)||!isfinite(out->relative_l2))return lab_result(LAB_INVALID,0,"backend comparison norm overflow");out->measured=true;out->passed=pass;return lab_result(LAB_OK,0,"measured CPU equivalence; not a physical accuracy claim");
}

/* Optional measured equivalence is separate from scientific fields and from
   refinement evidence. It can only be supplied by an explicit comparison. */
static LabResult equivalence_io(const char *directory,LabBackendEquivalence *e,uint64_t identity,bool read){
 if(!directory||!e)return lab_result(LAB_INVALID,0,"equivalence arguments");
 unsigned char b[80]={0};char path[LAB_PATH_CAP];
 if(!lab_path_join(path,sizeof path,directory,"equivalence.bin"))return lab_result(LAB_INVALID,0,"equivalence path");
 if(read){memset(e,0,sizeof *e);int fd=open(path,O_RDONLY|O_NOFOLLOW);if(fd<0)return lab_result(errno==ENOENT?LAB_OK:LAB_IO,0,"equivalence unavailable");struct stat st;if(fstat(fd,&st)||st.st_size!=sizeof b){close(fd);return lab_result(LAB_MALFORMED,0,"equivalence length");}FILE *f=fdopen(fd,"rb");if(!f){close(fd);return lab_result(LAB_IO,0,"equivalence stream");}bool ok=fread(b,1,sizeof b,f)==sizeof b&&!ferror(f);fclose(f);if(!ok||memcmp(b,"LABEQV01",8)||get(b+72)!=hash(b,72)||get(b+8)!=identity||get(b+16)>1||get(b+24)>1)return lab_result(LAB_MALFORMED,0,"equivalence identity/checksum/version");e->measured=get(b+16)!=0;e->passed=get(b+24)!=0;e->count=(size_t)get(b+32);double *values[]={&e->maximum_absolute,&e->relative_l2,&e->absolute_tolerance,&e->relative_tolerance};for(unsigned i=0;i<4;i++){uint64_t bits=get(b+40+8*i);memcpy(values[i],&bits,8);}}
 if(!isfinite(e->maximum_absolute)||!isfinite(e->relative_l2)||!isfinite(e->absolute_tolerance)||!isfinite(e->relative_tolerance)||e->maximum_absolute<0||e->relative_l2<0||e->absolute_tolerance<0||e->relative_tolerance<0||(e->measured&&!e->count)||(!e->measured&&(e->passed||e->count)))return lab_result(read?LAB_MALFORMED:LAB_INVALID,0,"invalid equivalence evidence");
 if(read)return lab_result(LAB_OK,0,"equivalence loaded");
 memcpy(b,"LABEQV01",8);put(b+8,identity);put(b+16,e->measured);put(b+24,e->passed);put(b+32,e->count);double values[]={e->maximum_absolute,e->relative_l2,e->absolute_tolerance,e->relative_tolerance};for(unsigned i=0;i<4;i++){uint64_t bits;memcpy(&bits,values+i,8);put(b+40+8*i,bits);}put(b+72,hash(b,72));int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,0,"equivalence create");FILE *f=fdopen(fd,"wb");if(!f){close(fd);return lab_result(LAB_IO,0,"equivalence stream");}bool ok=fwrite(b,1,sizeof b,f)==sizeof b;if(fflush(f)||lab_sync_file(fd))ok=false;if(fclose(f))ok=false;if(ok&&!sync_directory(directory))ok=false;return lab_result(ok?LAB_OK:LAB_IO,0,"equivalence stored");
}
LabResult lab_compute_equivalence_store(const char *directory,const LabBackendEquivalence *e,uint64_t identity){if(!e)return lab_result(LAB_INVALID,0,"missing equivalence");LabBackendEquivalence copy=*e;return equivalence_io(directory,&copy,identity,false);}
LabResult lab_compute_equivalence_load(const char *directory,LabBackendEquivalence *e,uint64_t identity){return equivalence_io(directory,e,identity,true);}
