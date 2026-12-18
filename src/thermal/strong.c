#include "../mechanics/runtime.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
bool lab_strong_enabled(const LabSimulationInstance *s){return s&&s->thermal&&s->definition.thermal_settings_count&&s->definition.thermal_settings[0].coupling_mode==1;}
LabResult lab_strong_advance(LabSimulationInstance *s,double target){
 const LabProject *p=&s->definition;const LabThermalSettings *cfg=&p->thermal_settings[0];size_t n=p->thermal_nodes_count;double dt=target-lab_thermal_diagnostics(s->thermal)->time;
 if(!lab_strong_enabled(s)||!isfinite(dt)||dt<=0)return lab_result(LAB_INVALID,0,"invalid strong coupling interval");
 LabMixedSignal *mixed=NULL;LabFluidNetwork *fluid=NULL;LabThermalRuntime *heat=NULL,*view=NULL;double *buffer=calloc(4*n,sizeof(double));LabResult r=lab_result(LAB_OOM,0,"strong coupling buffers");if(!buffer)return r;double *guess=buffer,*energy=buffer+n,*previous=buffer+2*n,*residual=buffer+3*n;
 if(s->mixed){r=lab_mixed_clone(s->mixed,&mixed);if(r.code)goto done;}
 if(s->fluid){r=lab_fluid_network_create(p,&fluid);if(r.code)goto done;}
 r=lab_thermal_create(p,&heat);if(r.code)goto done;r=lab_thermal_create(p,&view);if(r.code)goto done;
 for(size_t i=0;i<n;i++)guess[i]=lab_thermal_state_at(s->thermal,i)->temperature;
 s->coupling.strong_converged=false;double omega=cfg->relaxation;
 for(unsigned iteration=0;iteration<cfg->coupling_iterations;iteration++){
  memset(energy,0,n*sizeof(double));r=lab_thermal_copy_state(heat,s->thermal);if(r.code)goto done;r=lab_thermal_exchange_view(view,guess,n);if(r.code)goto done;
  if(mixed){r=lab_mixed_copy_state(mixed,s->mixed);if(r.code)goto done;for(size_t j=0;j<p->thermal_couplings_count;j++){const LabThermalCoupling *c=p->thermal_couplings+j;size_t i=lab_index(p,c->node)->index;r=lab_mixed_resistance_factor(mixed,c->device,1+c->alpha*(guess[i]-c->reference_temperature));if(r.code)goto done;}r=lab_mixed_advance(mixed,target);if(r.code)goto done;
   for(size_t j=0;j<p->thermal_couplings_count;j++){const LabThermalCoupling *c=p->thermal_couplings+j;const LabDeviceState *before=lab_circuit_device(lab_mixed_circuit(s->mixed),c->device),*after=lab_circuit_device(lab_mixed_circuit(mixed),c->device);if(!before||!after||!isfinite(after->heat_energy-before->heat_energy)||after->heat_energy<before->heat_energy-1e-12){r=lab_result(LAB_EVALUATION,c->device,"invalid strong electrical heat transfer");goto done;}energy[lab_index(p,c->node)->index]+=fmax(0,after->heat_energy-before->heat_energy);}
  }
  if(fluid){r=lab_fluid_network_copy_state(fluid,s->fluid);if(r.code)goto done;r=lab_fluid_network_step(fluid,dt,view,energy,n);if(r.code)goto done;}
  r=lab_thermal_step(heat,dt,energy,n);if(r.code)goto done;double norm=0,dot=0,den=0;for(size_t i=0;i<n;i++){double temperature=lab_thermal_state_at(heat,i)->temperature;residual[i]=temperature-guess[i];norm=fmax(norm,fabs(residual[i])/fmax(1,fabs(temperature)));double change=residual[i]-previous[i];dot+=previous[i]*change;den+=change*change;}
  s->coupling.strong_iterations=iteration+1;s->coupling.strong_residual=norm;s->coupling.relaxation=omega;
  if(norm<=cfg->coupling_tolerance){LabThermalRuntime *old_heat=s->thermal;s->thermal=heat;heat=old_heat;if(mixed){LabMixedSignal *old=s->mixed;s->mixed=mixed;mixed=old;}if(fluid){LabFluidNetwork *old=s->fluid;s->fluid=fluid;fluid=old;}memset(s->thermal_energy,0,n*sizeof(double));for(size_t j=0;j<p->thermal_couplings_count;j++)s->thermal_previous[j]=lab_circuit_device(lab_mixed_circuit(s->mixed),p->thermal_couplings[j].device)->heat_energy;s->coupling.strong_converged=true;r=lab_result(LAB_OK,0,"strong electrical/fluid/thermal macro interval converged and published");goto done;}
  if(cfg->aitken&&iteration&&den>1e-28)omega=fmin(1,fmax(.01,-omega*dot/den));
  for(size_t i=0;i<n;i++){guess[i]+=omega*residual[i];previous[i]=residual[i];}
 }
 r=lab_result(LAB_EVALUATION,0,"COUPLING_NONCONVERGENCE: exchanged temperature residual exceeds tolerance; no trial state published");
 done:free(buffer);lab_mixed_destroy(mixed);lab_fluid_network_destroy(fluid);lab_thermal_destroy(heat);lab_thermal_destroy(view);return r;
}
