#ifndef LAB_COMPRESSIBLE_INTERNAL_H
#define LAB_COMPRESSIBLE_INTERNAL_H
/* Conserved cell arrays [rho,rho*u,rho*v,rho*w,rho*E], no MAC projection. */
typedef struct {
    double *state,*trial,*rhs;
    double initial[5],boundary[5],balance[5],mach_min,mach_max,flux_seconds;
    uint64_t rejected_steps;
} LabCompressible;
LabResult lab_compressible_create(const LabProject *p,LabId study,LabCfd **out);
void lab_compressible_destroy(LabCompressible *g);
LabResult lab_compressible_step(LabCfd *c,double dt);
double lab_compressible_rate(const LabCfd *c);
LabResult lab_compressible_probe(const LabCfd *c,unsigned i,unsigned j,unsigned k,LabCfdProbe *out);
#endif
