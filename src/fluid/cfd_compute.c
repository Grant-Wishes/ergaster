#include "../numerics/compute_solve.h"
#include "cfd_internal.h"
#include "../compute/cartesian.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
LabResult lab_cfd_set_compute(LabCfd *c,LabComputeBackend backend){
 if(!c||c->sealed||c->d.steps)return lab_result(LAB_CONFLICT,0,"select compute before first CFD step");
 if((unsigned)backend>LAB_COMPUTE_AUTO)return lab_result(LAB_INVALID,0,"invalid compute selection");
 if(c->s.flow_model==2){if(backend==LAB_COMPUTE_CUDA)return lab_result(LAB_GPU_UNSUPPORTED_OPERATION,c->s.id,"advanced CFD CPU reference path; CUDA unvalidated");backend=LAB_COMPUTE_CPU;}
 if(c->gas)return lab_result(LAB_OK,c->s.id,"CPU conservative Euler selected");
 backend=lab_compute_select(backend,c->s.nz?(c->rans?LAB_COMPUTE_WORK_RANS3:LAB_COMPUTE_WORK_CFD3):LAB_COMPUTE_WORK_CFD2,c->cells);
 LabSparseExecution next={0};LabResult r=lab_sparse_execution_init(&next,&c->matrix,c->fixed,backend);if(r.code)return r;
 LabSparseExecution previous=c->execution;LabCartesianCompute *old=c->cartesian;c->cartesian=NULL;c->execution=next;
 if(c->s.nz&&!c->rans&&c->execution.context){LabCartesian g={.s=c->s,.m=c->m,.grid=c->grid,.size=c->size,.cells=c->cells};memcpy(g.bc,c->bc,sizeof g.bc);memcpy(g.periodic,c->periodic,sizeof g.periodic);LabComputeStatus status=lab_cartesian_create(&c->execution,&g,c->u,c->v,c->w,c->t,c->p,&c->cartesian);if(status.code){lab_sparse_execution_free(&c->execution);c->execution=previous;c->cartesian=old;return lab_compute_result(status);}c->execution.stats=*lab_compute_stats(c->execution.context);}
 next=c->execution;c->execution=previous;lab_cartesian_destroy(old);lab_sparse_execution_free(&c->execution);c->execution=next;
 return r;
}
const LabComputeStats *lab_cfd_compute(const LabCfd *c){static const LabComputeStats cpu={.backend=LAB_COMPUTE_CPU,.version=LAB_COMPUTE_VERSION,.precision_bits=64};return c&&(c->sealed||c->execution.stats.precision_bits)?&c->execution.stats:&cpu;}
LabResult lab_cfd_compute_sync(const LabCfd *c){if(!c||!c->cartesian)return lab_result(LAB_OK,0,"CPU fields current");LabComputeStatus s=lab_cartesian_download(c->cartesian,c->u,c->v,c->w,c->t,c->p);((LabCfd*)c)->execution.stats=*lab_compute_stats(c->execution.context);return lab_compute_result(s);}
LabResult lab_cfd_compute_step(LabCfd *c,double dt,const LabThermalRuntime *solid,double *energy,size_t count){
 if(c->sealed)return lab_result(LAB_CONFLICT,c->s.id,"sealed CFD result");
 if(!isfinite(dt)||dt<=0||dt>c->s.dt*(1+1e-12)||(energy&&count!=c->definition.thermal_nodes_count))return lab_result(LAB_INVALID,c->s.id,"invalid CUDA CFD step");
 double wall[6]={0};for(unsigned f=0;f<6;f++)if(c->bc[f].thermal==3){const LabThermalState *state=lab_thermal_state(solid,c->bc[f].thermal_node);if(!state)return lab_result(LAB_REFERENCE_MISSING,c->bc[f].thermal_node,"thermal boundary state missing");wall[f]=state->temperature;}
 LabCartesianStep step;LabComputeStatus status=lab_cartesian_step(c->cartesian,dt,wall,&step);if(status.code==LAB_COMPUTE_NONCONVERGENCE||status.code==LAB_COMPUTE_SINGULAR)return lab_result(LAB_CFD_PRESSURE_NONCONVERGENCE,c->s.id,status.message);if(status.code)return lab_compute_result(status);if(step.cfl_exceeded)return lab_result(LAB_CFD_CFL_EXCEEDED,c->s.id,"CUDA CFL requires smaller dt");if(step.mass_incompatible)return lab_result(LAB_CFD_INVALID_BOUNDARY,c->s.id,"closed boundary mass incompatibility");
 const double *m=step.metric;if(energy)for(unsigned f=0;f<6;f++)if(c->bc[f].thermal==3)energy[lab_index(&c->definition,c->bc[f].thermal_node)->index]+=m[10+f];
 LabCfdDiagnostics *d=&c->d;d->time+=dt;d->steps++;d->dt=dt;d->requested_dt=c->s.dt;d->stability_rate=step.rate;d->dt_limiter=dt<c->s.dt*(1-1e-12)?1:0;d->cfl=dt*step.adv_rate;d->momentum_change=m[2];d->temperature_change=m[3];d->divergence=m[4];d->maximum_velocity=m[5];d->maximum_temperature=m[6];d->inflow=m[7];d->outflow=m[8];d->mass_imbalance=c->m.density*fabs(m[7]-m[8]);d->energy_residual=m[1]-m[0];d->stored_energy+=m[1];d->boundary_energy+=m[0];d->momentum_seconds+=step.momentum_seconds;d->pressure_seconds+=step.pressure_seconds;d->thermal_seconds+=step.thermal_seconds;d->pressure_iterations=step.pressure.iterations;d->pressure_residual=step.pressure.residual;d->reynolds=c->m.density*m[5]*fmin(c->s.width,fmin(c->s.height,c->s.depth))/c->m.viscosity;if(d->reynolds>1000)d->warnings|=1;d->steady=d->steps>10&&m[2]/dt<1e-7&&m[3]/dt<1e-7&&m[4]<1e-7&&d->pressure_residual<=c->s.tolerance&&d->mass_imbalance<1e-8;
 if(c->sample_count==256){memmove(c->samples,c->samples+1,255*sizeof *c->samples);c->sample_count--;}c->samples[c->sample_count++]=(LabCfdSample){d->time,d->divergence,d->maximum_velocity,d->maximum_temperature,d->mass_imbalance};return lab_result(LAB_OK,c->s.id,"CUDA resident CFD step accepted");
}

LabResult lab_cfd_strong_step(LabCfd *c,double dt,LabThermalRuntime *thermal,LabCfdCoupling *diagnostics){
 if(!c||!thermal||!diagnostics||c->sealed||!c->definition.thermal_settings_count||c->definition.thermal_settings[0].coupling_mode!=1||!isfinite(dt)||dt<=0)return lab_result(LAB_INVALID,0,"strong CFD/thermal settings required");
 if(c->s.flow_model)return lab_result(LAB_GPU_UNSUPPORTED_OPERATION,c->s.id,"advanced CFD strong-coupling checkpoint not yet supported");
 *diagnostics=(LabCfdCoupling){0};uint64_t thermal_hash=lab_thermal_definition_hash(thermal);if(!thermal_hash)return lab_result(LAB_OOM,c->s.id,"thermal coupling definition identity");if(thermal_hash!=c->definition_hash||fabs(lab_thermal_diagnostics(thermal)->time-c->d.time)>1e-12*fmax(1,fabs(c->d.time)))return lab_result(LAB_CONFLICT,c->s.id,"strong coupling requires identical definitions and aligned clocks");const LabThermalSettings *cfg=c->definition.thermal_settings;size_t n=c->definition.thermal_nodes_count;if(!n)return lab_result(LAB_INVALID,c->s.id,"no coupled thermal nodes");
 LabThermalRuntime *trial=NULL,*view=NULL;double *buffer=calloc(4*n,sizeof(double)),*saved=NULL;LabResult status=lab_result(LAB_OOM,c->s.id,"CFD coupling workspace");bool checkpoint=false;LabCfdDiagnostics before=c->d;LabCfdSample samples[256];memcpy(samples,c->samples,sizeof samples);size_t sample_count=c->sample_count;
 if(!buffer)goto done;
 for(size_t i=0;i<n;i++){const LabThermalState *state=lab_thermal_state_at(thermal,i);if(!state||state->id!=c->definition.thermal_nodes[i].id){status=lab_result(LAB_CONFLICT,c->s.id,"thermal coupling node identity/order differs");goto done;}}
 status=lab_thermal_clone(thermal,&trial);if(status.code)goto done;status=lab_thermal_clone(thermal,&view);if(status.code)goto done;
 if(c->cartesian){status=lab_compute_result(lab_cartesian_checkpoint(c->cartesian,true));if(status.code)goto done;}else{saved=malloc(5*c->size*sizeof(double));if(!saved){status=lab_result(LAB_OOM,c->s.id,"CFD field checkpoint");goto done;}double *fields[5]={c->u,c->v,c->w,c->t,c->p};for(unsigned i=0;i<5;i++){if(fields[i])memcpy(saved+i*c->size,fields[i],c->size*sizeof(double));else memset(saved+i*c->size,0,c->size*sizeof(double));}}checkpoint=true;
 double *guess=buffer,*energy=buffer+n,*previous=buffer+2*n,*residual=buffer+3*n;for(size_t i=0;i<n;i++)guess[i]=lab_thermal_state_at(thermal,i)->temperature;double omega=cfg->relaxation;
 for(unsigned iteration=0;iteration<cfg->coupling_iterations;iteration++){
  if(c->cartesian){status=lab_compute_result(lab_cartesian_checkpoint(c->cartesian,false));if(status.code)goto done;}else{double *fields[5]={c->u,c->v,c->w,c->t,c->p};for(unsigned i=0;i<5;i++)if(fields[i])memcpy(fields[i],saved+i*c->size,c->size*sizeof(double));}
  c->d=before;c->sample_count=sample_count;memcpy(c->samples,samples,sizeof samples);memset(energy,0,n*sizeof(double));status=lab_thermal_copy_state(trial,thermal);if(status.code)goto done;status=lab_thermal_exchange_view(view,guess,n);if(status.code)goto done;status=lab_cfd_step(c,dt,view,energy,n);if(status.code)goto done;status=lab_thermal_step(trial,dt,energy,n);if(status.code)goto done;
  double norm=0,dot=0,den=0;for(size_t i=0;i<n;i++){double t=lab_thermal_state_at(trial,i)->temperature;residual[i]=t-guess[i];norm=fmax(norm,fabs(residual[i])/fmax(1,fabs(t)));double change=residual[i]-previous[i];dot+=previous[i]*change;den+=change*change;}
  diagnostics->iterations=iteration+1;diagnostics->residual=norm;diagnostics->relaxation=omega;
  if(norm<=cfg->coupling_tolerance){status=lab_thermal_copy_state(thermal,trial);if(status.code)goto done;diagnostics->converged=true;status=lab_result(LAB_OK,c->s.id,"strong CFD/thermal exchange converged");goto done;}
  if(cfg->aitken&&iteration&&den>1e-28)omega=fmin(1,fmax(.01,-omega*dot/den));
  for(size_t i=0;i<n;i++){guess[i]+=omega*residual[i];previous[i]=residual[i];}
 }
 status=lab_result(LAB_EVALUATION,c->s.id,"COUPLING_NONCONVERGENCE: CFD/solid exchange not published");
 done:if(status.code&&checkpoint){if(c->cartesian){LabComputeStatus rollback=lab_cartesian_checkpoint(c->cartesian,false);if(rollback.code)status=lab_compute_result(rollback);}else{double *fields[5]={c->u,c->v,c->w,c->t,c->p};for(unsigned i=0;i<5;i++)if(fields[i])memcpy(fields[i],saved+i*c->size,c->size*sizeof(double));}c->d=before;c->sample_count=sample_count;memcpy(c->samples,samples,sizeof samples);}free(saved);free(buffer);lab_thermal_destroy(trial);lab_thermal_destroy(view);return status;
}

void lab_cfd_compute_cancel(LabCfd *c,LabComputeCancel cancel,void *user){if(c){c->execution.cancel=cancel;c->execution.cancel_user=user;}}
