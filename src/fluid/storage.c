#include "binary_stream.h"
#include "cfd_internal.h"
#include "lab/compute_result.h"
#include "lab/platform.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <limits.h>
_Static_assert(CHAR_BIT==8 && sizeof(double)==8 && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024,"CFD result encoding requires IEEE-754 binary64 and octets");
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
static void diagnostics(LabBinaryStream *s,LabCfdDiagnostics *d){
#define D(field) lab_binary_real(s,&d->field)
 D(time);D(dt);D(cfl);D(divergence);D(pressure_residual);D(momentum_change);D(mass_imbalance);D(inflow);D(outflow);D(energy_residual);D(stored_energy);D(boundary_energy);D(maximum_velocity);D(maximum_temperature);D(reynolds);D(momentum_seconds);D(pressure_seconds);D(thermal_seconds);D(pressure_force[0]);D(pressure_force[1]);D(viscous_force[0]);D(viscous_force[1]);{D(pressure_force[2]);D(viscous_force[2]);D(requested_dt);D(stability_rate);D(temperature_change);}
 {uint64_t limiter=d->dt_limiter;lab_binary_word(s,&limiter);if(limiter>1)s->ok=false;if(s->read)d->dt_limiter=(unsigned)limiter;}
#undef D
 lab_binary_word(s,&d->steps);uint64_t it=d->pressure_iterations,w=d->warnings,steady=d->steady;lab_binary_word(s,&it);lab_binary_word(s,&w);lab_binary_word(s,&steady);if(it>100000||w>UINT32_MAX||steady>1||d->time<0||d->dt<0||d->maximum_temperature<=0)s->ok=false;if(s->read){d->pressure_iterations=(unsigned)it;d->warnings=(unsigned)w;d->steady=steady!=0;}
}
static void advanced_fields(LabBinaryStream *s,LabCfd *c){
 if(c->rans){
  LabRans *r=c->rans;
  for(size_t i=0;i<c->cells;i++){
   lab_binary_real(s,r->k+i);lab_binary_real(s,r->omega+i);lab_binary_real(s,r->nut+i);
   double distance=r->distance[i];lab_binary_real(s,&distance);
   if(r->k[i]<0||r->omega[i]<=0||r->nut[i]<0||distance!=r->distance[i])s->ok=false;
  }
  double *d[]={&r->k_residual,&r->omega_residual,&r->max_nut,&r->yplus_min,&r->yplus_max,&r->yplus_mean,&r->wall_area,&r->wall_valid_area,&r->wall_shear_max};
  for(unsigned i=0;i<9;i++){lab_binary_real(s,d[i]);if(*d[i]<0)s->ok=false;}
  lab_binary_word(s,&r->floored);
  if(r->wall_valid_area>r->wall_area||r->yplus_min>r->yplus_max)s->ok=false;
 }
 if(c->gas){
  LabCompressible *g=c->gas;
  for(size_t i=0;i<5*c->cells;i++)lab_binary_real(s,g->state+i);
  for(unsigned i=0;i<5;i++){lab_binary_real(s,g->initial+i);lab_binary_real(s,g->boundary+i);lab_binary_real(s,g->balance+i);}
  lab_binary_real(s,&g->mach_min);lab_binary_real(s,&g->mach_max);lab_binary_real(s,&g->flux_seconds);lab_binary_word(s,&g->rejected_steps);
  if(!isfinite(lab_compressible_rate(c))||g->mach_min<0||g->mach_max>=1||g->mach_min>g->mach_max||g->flux_seconds<0)s->ok=false;
 }
}
LabResult lab_cfd_store(const LabCfd *c,const char *directory){
 LabResult sync=lab_cfd_compute_sync(c);if(sync.code)return sync;
 if(!c||!directory)return lab_result(LAB_INVALID,0,"CFD result store arguments");
 char path[LAB_PATH_CAP];if(!lab_path_join(path,sizeof path,directory,"definition"))return lab_result(LAB_INVALID,0,"CFD path too long");if(mkdir(directory,0700))return lab_result(LAB_IO,0,"immutable CFD directory must not exist");
 LabEditor e={.project=c->definition};LabResult r=lab_save(&e,path);if(r.code)return r;
 if(!lab_path_join(path,sizeof path,directory,"fields.bin"))return lab_result(LAB_INVALID,0,"CFD path too long");
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,0,"CFD field creation");
 FILE *f=fdopen(fd,"wb");if(!f){close(fd);return lab_result(LAB_IO,0,"CFD stream");}LabBinaryStream s={f,false,true,UINT64_C(14695981039346656037),false};if(fwrite("LABCFD03",1,8,f)!=8)s.ok=false;
 uint64_t header[]={3,c->s.id,c->definition_hash,c->grid.hash,c->s.nx,c->s.ny,c->size,c->sample_count};for(unsigned i=0;i<8;i++)lab_binary_word(&s,header+i);uint64_t nz=c->s.nz;lab_binary_word(&s,&nz);uint64_t flow=c->s.flow_model;lab_binary_word(&s,&flow);
 LabCfdDiagnostics d=c->d;diagnostics(&s,&d);for(size_t k=0;k<c->sample_count;k++){LabCfdSample sample=c->samples[k];lab_binary_real(&s,&sample.time);lab_binary_real(&s,&sample.residual);lab_binary_real(&s,&sample.velocity);lab_binary_real(&s,&sample.temperature);lab_binary_real(&s,&sample.mass_imbalance);}
 if(!c->gas)for(size_t i=0;i<c->size;i++){double v[]={c->p[i],c->u[i],c->v[i],c->t[i]};for(unsigned k=0;k<4;k++)lab_binary_real(&s,v+k);if(c->s.nz){double w=c->w[i];lab_binary_real(&s,&w);}}
 advanced_fields(&s,(LabCfd *)c);uint64_t checksum=s.hash;lab_binary_word(&s,&checksum);if(fflush(f)||lab_sync_file(fd))s.ok=false;if(fclose(f))s.ok=false;if(!s.ok)return lab_result(LAB_IO,0,"CFD incomplete fields, unpublished");
 r=lab_compute_store(directory,lab_cfd_compute(c),c->grid.hash);if(r.code)return r;
 if(!lab_path_join(path,sizeof path,directory,"metadata.txt"))return lab_result(LAB_INVALID,0,"CFD path too long");
 fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,0,"CFD publication metadata");f=fdopen(fd,"w");if(!f){close(fd);return lab_result(LAB_IO,0,"CFD metadata stream");}
 bool ok=fprintf(f,"LAB_CFD_RESULT 3\nmodel 1 solver 3 classifier 2 coupling 1\nunits m s Pa m/s K J N\nstudy %llu definition_hash %llu grid_hash %llu\nCartesian nx %u ny %u nz %u depth %.17g advection %u\nalgorithms: laminar_MAC_or_SST2003m_projection; ideal_gas_Euler_Rusanov_minmod_SSPRK2; FP64_backend_in_compute_provenance\ntime %.17g dt_max %.17g pressure_tolerance %.17g\n",(unsigned long long)c->s.id,(unsigned long long)c->definition_hash,(unsigned long long)c->grid.hash,c->s.nx,c->s.ny,c->s.nz,c->s.depth,c->s.advection,c->d.time,c->s.dt,c->s.tolerance)>0;if(fflush(f)||lab_sync_file(fd))ok=false;if(fclose(f))ok=false;
 fd=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);if(fd<0)ok=false;else{if(lab_sync_directory(fd))ok=false;close(fd);}return lab_result(ok?LAB_OK:LAB_IO,c->s.id,ok?"CFD snapshot published":"CFD publication failed");
}
LabResult lab_cfd_load(const char *directory,LabCfd **out){
 if(!out||!directory)return lab_result(LAB_INVALID,0,"CFD result load arguments");
 *out=NULL;char path[LAB_PATH_CAP],magic[8],line[64];
 if(!lab_path_join(path,sizeof path,directory,"metadata.txt"))return lab_result(LAB_INVALID,0,"CFD path too long");
 FILE *f=fopen(path,"r");if(!f)return lab_result(LAB_IO,0,"CFD result not published");bool ok=fgets(line,sizeof line,f)&&!strcmp(line,"LAB_CFD_RESULT 3\n");fclose(f);if(!ok)return lab_result(LAB_RESULT_FORMAT_UNSUPPORTED,0,"supported CFD result format: 3");
 if(!lab_path_join(path,sizeof path,directory,"fields.bin"))return lab_result(LAB_INVALID,0,"CFD path too long");
 f=fopen(path,"rb");if(!f)return lab_result(LAB_IO,0,"CFD fields missing");LabBinaryStream s={f,true,true,UINT64_C(14695981039346656037),false};s.ok=fread(magic,1,8,f)==8&&!memcmp(magic,"LABCFD03",8);uint64_t h[8]={0};for(unsigned k=0;k<8&&s.ok;k++)lab_binary_word(&s,h+k);uint64_t nz=0,flow=0;lab_binary_word(&s,&nz);lab_binary_word(&s,&flow);struct stat st;uint64_t size=(h[4]+2)*(h[5]+2)*(nz?nz+2:1),cells=h[4]*h[5]*(nz?nz:1);
 uint64_t payload=flow==2?40*cells+18*8+8:size*(nz?40:32)+(flow==1?32*cells+9*8+8:0);
 uint64_t expected=8+10*8+27*8+5*8+40*h[7]+payload+8;
 if(h[7]>256||h[0]!=3||flow>2||(nz&&(nz<4||nz>128||h[4]*h[5]*nz>2097152))||h[4]<4||h[4]>256||h[5]<4||h[5]>256||h[6]!=size||fstat(fileno(f),&st)||st.st_size<0||(uint64_t)st.st_size!=expected)s.ok=false;
 LabEditor *e=NULL;LabCfd *c=NULL;LabResult r=lab_result(LAB_MALFORMED,0,"invalid CFD header/count/length/checksum");if(!s.ok)goto done;e=lab_editor_create();if(!e){r=lab_result(LAB_OOM,0,"CFD frozen definition");goto done;}
 if(!lab_path_join(path,sizeof path,directory,"definition"))goto done;
 r=lab_load(e,path);if(r.code)goto done;r=lab_cfd_create(lab_project(e),h[1],&c);if(r.code)goto done;
 uint64_t definition=c->definition_hash;if(!definition||definition!=h[2]||c->grid.hash!=h[3]||c->s.nx!=h[4]||c->s.ny!=h[5]||c->s.nz!=nz||c->s.flow_model!=flow){r=lab_result(LAB_CFD_STALE_RESULT,h[1],"CFD frozen definition/grid mismatch");goto done;}
 diagnostics(&s,&c->d);c->sample_count=(size_t)h[7];for(size_t k=0;k<c->sample_count;k++){LabCfdSample *sample=c->samples+k;lab_binary_real(&s,&sample->time);lab_binary_real(&s,&sample->residual);lab_binary_real(&s,&sample->velocity);lab_binary_real(&s,&sample->temperature);lab_binary_real(&s,&sample->mass_imbalance);if(sample->time<0||(k&&sample->time<=c->samples[k-1].time))s.ok=false;}
 if(!c->gas)for(size_t i=0;i<c->size&&s.ok;i++){lab_binary_real(&s,c->p+i);lab_binary_real(&s,c->u+i);lab_binary_real(&s,c->v+i);lab_binary_real(&s,c->t+i);if(nz)lab_binary_real(&s,c->w+i);if(c->t[i]<=0)s.ok=false;}
 advanced_fields(&s,c);uint64_t expected_hash=s.hash,checksum=0;lab_binary_word(&s,&checksum);if(checksum!=expected_hash||fgetc(f)!=EOF||ferror(f))s.ok=false;r=lab_result(s.ok?LAB_OK:LAB_MALFORMED,h[1],s.ok?"CFD immutable field snapshot loaded":"CFD corrupt/nonfinite/truncated result");if(s.ok){r=lab_compute_load(directory,&c->execution.stats,c->grid.hash);if(r.code)s.ok=false;}if(s.ok){c->sealed=true;*out=c;c=NULL;}
 done:fclose(f);lab_editor_destroy(e);lab_cfd_destroy(c);return r;
}
