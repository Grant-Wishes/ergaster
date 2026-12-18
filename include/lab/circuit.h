#ifndef LAB_CIRCUIT_H
#define LAB_CIRCUIT_H
#include "lab/electrical.h"
typedef struct LabCircuit LabCircuit;
typedef struct {
    LabId id;double voltage,current,power,heat,soc,back_emf,torque;
    double current_integral,electrical_energy,heat_energy,conversion_energy,stored_energy;
} LabDeviceState;
typedef struct {
    double time,last_dt,min_dt,max_dt,residual,error_estimate,assembly_seconds,linear_seconds;
    uint64_t accepted,rejected,newton_iterations;size_t unknowns,devices,memory_bytes;
    bool dc,singular,failed;unsigned warnings,linear_backend,linear_iterations;double linear_residual;LabId problem;
} LabCircuitDiagnostics;
/* Borrowed definition must remain immutable and alive until destroy. */
LabResult lab_circuit_create(const LabProject *project,LabCircuit **out);
/* 0 automatic (dense <512), 1 dense reference, 2 scaled sparse GMRES/ILU. */
LabResult lab_circuit_create_backend(const LabProject *project,unsigned backend,LabCircuit **out);
void lab_circuit_destroy(LabCircuit *c);
LabResult lab_circuit_reset(LabCircuit *c);
LabResult lab_circuit_dc(LabCircuit *c);
/* Transient starts from explicitly declared C voltage / L current, not a DC OP.
   Adaptive steps stop exactly at target and known source breakpoints. */
LabResult lab_circuit_advance(LabCircuit *c,double target);
LabResult lab_circuit_set_control(LabCircuit *c,LabId device,double value);
LabResult lab_circuit_set_speed(LabCircuit *c,LabId motor,double omega);
LabResult lab_circuit_set_resistance_factor(LabCircuit *c,LabId device,double factor);
double lab_circuit_voltage(const LabCircuit *c,LabId net);
const LabDeviceState *lab_circuit_device(const LabCircuit *c,LabId device);
const LabDeviceState *lab_circuit_device_at(const LabCircuit *c,size_t index);
const LabCircuitDiagnostics *lab_circuit_diagnostics(const LabCircuit *c);
/* Pure waveform functions are also used by the scheduler and validation tools. */
double lab_source_value(const LabElectricalDevice *d,double time);
double lab_source_breakpoint(const LabElectricalDevice *d,double after);
/* Same-definition runtime checkpoints for partitioned trial steps. */
LabResult lab_circuit_copy_state(LabCircuit *destination,const LabCircuit *source);
#endif
