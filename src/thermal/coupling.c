#include "../mechanics/runtime.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
const LabFluidNetwork *lab_simulation_fluid(const LabSimulationInstance *s){return s?s->fluid:NULL;}
const LabThermalRuntime *lab_simulation_thermal(const LabSimulationInstance *s){return s?s->thermal:NULL;}
double lab_simulation_thermal_pending(const LabSimulationInstance *s){double sum=0;if(s&&s->thermal)for(size_t i=0;i<s->definition.thermal_nodes_count;i++)sum+=s->thermal_energy[i];return sum;}
LabResult lab_thermal_coupling_create(LabSimulationInstance *s){
    s->thermal_stride=(uint64_t)fmax(1,ceil(.05/s->settings.dt));
    if(!s->definition.thermal_nodes_count)return lab_result(LAB_OK,0,"no thermal domain");
    LabResult r=lab_thermal_create(&s->definition,&s->thermal);if(r.code)return r;
    s->thermal_energy=calloc(s->definition.thermal_nodes_count,sizeof(double));
    s->thermal_previous=calloc(s->definition.thermal_couplings_count?s->definition.thermal_couplings_count:1,sizeof(double));
    if(!s->thermal_energy||!s->thermal_previous)return lab_result(LAB_OOM,0,"thermal coupling buffers unavailable");
    LabThermalSettings cfg=s->definition.thermal_settings_count?s->definition.thermal_settings[0]:lab_thermal_defaults();
    s->thermal_stride=(uint64_t)fmax(1,ceil(cfg.interval/s->settings.dt-1e-12));
    s->diagnostics.memory_bytes+=lab_thermal_diagnostics(s->thermal)->memory_bytes+(s->definition.thermal_nodes_count+s->definition.thermal_couplings_count)*sizeof(double);
    return lab_thermal_coupling_before(s);
}
LabResult lab_thermal_coupling_before(LabSimulationInstance *s){
    if(!s->thermal||!s->mixed)return lab_result(LAB_OK,0,"no electrical thermal feedback");
    for(size_t i=0;i<s->definition.thermal_couplings_count;i++){
        const LabThermalCoupling *c=s->definition.thermal_couplings+i;const LabThermalState *v=lab_thermal_state(s->thermal,c->node);
        double factor=1+c->alpha*(v->temperature-c->reference_temperature);
        LabResult r=lab_mixed_resistance_factor(s->mixed,c->device,factor);if(r.code)return r;
    }
    return lab_result(LAB_OK,0,"held temperatures sampled into electrical resistance");
}
static LabResult flush(LabSimulationInstance *s,double target){
    double previous=s->thermal?lab_thermal_diagnostics(s->thermal)->time:s->fluid?lab_fluid_network_diagnostics(s->fluid)->time:target;
    double dt=target-previous;
    if(dt<=1e-14)return lab_result(LAB_OK,0,"thermal state synchronized");
    if(s->fluid){LabResult r=lab_fluid_network_step(s->fluid,dt,s->thermal,s->thermal_energy,s->definition.thermal_nodes_count);if(r.code)return r;}
    if(!s->thermal)return lab_result(LAB_OK,0,"fluid interval complete");
    LabResult r=lab_thermal_step(s->thermal,dt,s->thermal_energy,s->definition.thermal_nodes_count);
    if(!r.code)memset(s->thermal_energy,0,s->definition.thermal_nodes_count*sizeof(double));
    return r;
}
LabResult lab_thermal_coupling_after(LabSimulationInstance *s){
    if(lab_strong_enabled(s))return lab_result(LAB_OK,0,"strong thermal interval already published");
    if(!s->thermal&&!s->fluid)return lab_result(LAB_OK,0,"no thermal/fluid domain");
    for(size_t i=0;i<s->definition.thermal_couplings_count;i++){
        const LabThermalCoupling *c=s->definition.thermal_couplings+i;
        const LabDeviceState *v=lab_circuit_device(lab_mixed_circuit(s->mixed),c->device);
        if(!v||!isfinite(v->heat_energy))return lab_result(LAB_EVALUATION,c->device,"electrical heat integral unavailable");
        const LabIndexEntry *node=lab_index(&s->definition,c->node);
        double energy=v->heat_energy-s->thermal_previous[i];
        if(energy< -1e-12||!isfinite(energy))return lab_result(LAB_EVALUATION,c->device,"nonmonotonic electrical heat integral");
        s->thermal_energy[node->index]+=fmax(0,energy);s->thermal_previous[i]=v->heat_energy;
    }
    uint64_t step=s->diagnostics.steps+1;
    return step%s->thermal_stride?lab_result(LAB_OK,0,"heat accumulated between thermal ticks"):flush(s,step*s->settings.dt);
}
LabResult lab_simulation_flush_thermal(LabSimulationInstance *s){
    if(!s||s->sealed||s->failed)return lab_result(LAB_CONFLICT,0,"cannot flush missing, sealed or failed simulation");
    if(!s->thermal&&!s->fluid)return lab_result(LAB_OK,0,"no thermal/fluid domain");
    LabResult r=flush(s,s->diagnostics.time);if(r.code){s->failed=true;s->paused=true;}return r;
}
LabResult lab_thermal_coupling_reset(LabSimulationInstance *s){
    if(s->fluid){LabResult r=lab_fluid_network_reset(s->fluid);if(!r.code)r=lab_fluid_network_solve(s->fluid);if(r.code)return r;}
    if(!s->thermal)return lab_result(LAB_OK,0,"fluid reset");
    if(!s->thermal&&!s->fluid)return lab_result(LAB_OK,0,"no thermal/fluid domain");
    memset(s->thermal_energy,0,s->definition.thermal_nodes_count*sizeof(double));
    memset(s->thermal_previous,0,s->definition.thermal_couplings_count*sizeof(double));
    LabResult r=lab_thermal_reset(s->thermal);return r.code?r:lab_thermal_coupling_before(s);
}
