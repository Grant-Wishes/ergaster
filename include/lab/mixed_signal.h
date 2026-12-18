#ifndef LAB_MIXED_SIGNAL_H
#define LAB_MIXED_SIGNAL_H
#include "lab/circuit.h"
#include "lab/controller.h"
typedef struct LabMixedSignal LabMixedSignal;
typedef LabResult (*LabSensorSample)(void *context,LabId sensor,double *value);
typedef struct { LabId id;double value,sampled,active_duty;unsigned level;uint64_t edges,cycles; } LabPinState;
typedef struct { LabId id;double time;LabControlState execution;bool failed; } LabControllerRuntime;
typedef struct { double time;uint64_t sequence;LabId target;unsigned kind;double value; } LabMixedEvent;
typedef struct { double time,controller_seconds,event_seconds;uint64_t events;size_t queued,log_count,memory_bytes;unsigned warnings;bool failed; } LabMixedDiagnostics;
/* Mixed runtime owns circuit, compiled programs, controller state and event queue;
   project remains borrowed. Sensor callbacks may only inspect current runtime. */
LabResult lab_mixed_create(const LabProject *project,LabSensorSample sample,void *context,LabMixedSignal **out);
void lab_mixed_destroy(LabMixedSignal *m);
LabResult lab_mixed_reset(LabMixedSignal *m);
LabResult lab_mixed_advance(LabMixedSignal *m,double target);
LabResult lab_mixed_schedule_signal(LabMixedSignal *m,LabId signal,unsigned value,double time);
LabResult lab_mixed_motor_speed(LabMixedSignal *m,LabId motor,double omega);
LabResult lab_mixed_resistance_factor(LabMixedSignal *m,LabId device,double factor);
const LabCircuit *lab_mixed_circuit(const LabMixedSignal *m);
const LabPinState *lab_mixed_pin(const LabMixedSignal *m,LabId pin);
const LabControllerRuntime *lab_mixed_controller(const LabMixedSignal *m,LabId controller);
unsigned lab_mixed_signal(const LabMixedSignal *m,LabId signal);
const LabMixedDiagnostics *lab_mixed_diagnostics(const LabMixedSignal *m);
size_t lab_mixed_event_count(const LabMixedSignal *m);
const LabMixedEvent *lab_mixed_event_at(const LabMixedSignal *m,size_t index);
/* Same-definition runtime checkpoints for partitioned trial steps. */
LabResult lab_mixed_copy_state(LabMixedSignal *destination,const LabMixedSignal *source);
LabResult lab_mixed_clone(const LabMixedSignal *source,LabMixedSignal **out);
#endif
