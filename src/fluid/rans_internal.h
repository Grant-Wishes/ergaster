#ifndef LAB_RANS_INTERNAL_H
#define LAB_RANS_INTERNAL_H
#include "lab/sst.h"
typedef struct {
    double *storage,*k,*omega,*next_k,*next_omega,*distance,*nut,*sigma_k,*sigma_w;
    LabSstClosure *closure;
    double k_residual,omega_residual,max_nut,yplus_min,yplus_max,yplus_mean;
    double wall_area,wall_valid_area,wall_shear_max;
    uint64_t floored,trial_floored;
    double trial_k_residual,trial_omega_residual;
    double closure_seconds,transport_seconds[2];
} LabRans;
LabResult lab_rans_create(LabCfd *c);
void lab_rans_destroy(LabRans *r);
LabResult lab_rans_prepare(LabCfd *c,double dt);
void lab_rans_momentum(LabCfd *c,double dt);
void lab_rans_commit(LabCfd *c,double dt);
double lab_rans_rate(const LabCfd *c);
double lab_rans_conductivity(const LabCfd *c,size_t row,int neighbor);
void lab_rans_probe(const LabCfd *c,size_t row,LabCfdProbe *out);
#endif
