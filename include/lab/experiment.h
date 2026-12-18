#ifndef LAB_EXPERIMENT_H
#define LAB_EXPERIMENT_H
#include "lab/simulation.h"
typedef struct { LabId source; unsigned kind; char name[48],unit[16]; } LabMeasurementChannel;
typedef struct LabExperiment LabExperiment;
typedef struct { double minimum,maximum,final,peak,rms; } LabChannelStatistics;
typedef struct { LabChannelStatistics a,b; double final_difference,final_percent,rms_difference; bool percent_defined; } LabExperimentComparison;
LabResult lab_experiment_create(const LabProject *p,unsigned sample_stride,LabExperiment **out);
void lab_experiment_destroy(LabExperiment *e);
/* Retain an immutable completed run for another UI/API owner; release with destroy. */
LabExperiment *lab_experiment_retain(LabExperiment *e);
/* Simulation is borrowed and mutable only while recording. */
LabSimulationInstance *lab_experiment_runtime(LabExperiment *e);
/* Read-only live or completed runtime; NULL for loaded series without a runtime. */
const LabSimulationInstance *lab_experiment_simulation(const LabExperiment *e);
LabResult lab_experiment_step(LabExperiment *e);
LabResult lab_experiment_finish(LabExperiment *e);
bool lab_experiment_complete(const LabExperiment *e);
size_t lab_experiment_samples(const LabExperiment *e);
size_t lab_experiment_channels(const LabExperiment *e);
const LabMeasurementChannel *lab_experiment_channel(const LabExperiment *e,size_t channel);
double lab_experiment_value(const LabExperiment *e,size_t sample,size_t channel);
LabId lab_experiment_id(const LabExperiment *e);
uint64_t lab_experiment_revision(const LabExperiment *e);
LabResult lab_experiment_statistics(const LabExperiment *e,size_t channel,LabChannelStatistics *out);
LabResult lab_experiment_compare(const LabExperiment *a,const LabExperiment *b,size_t ca,size_t cb,LabExperimentComparison *out);
/* Atomic immutable result publication beneath DIRECTORY/runs; never overwrites a run. */
LabResult lab_experiment_store(LabExperiment *e,const char *directory);
LabResult lab_experiment_load(const char *run_directory,LabExperiment **out);
LabResult lab_experiment_csv(const LabExperiment *e,const char *path);
#endif
