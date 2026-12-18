#ifndef LAB_CFD_H
#define LAB_CFD_H
#include "lab/fluid.h"
#include "lab/compute.h"
typedef struct LabCfd LabCfd;
typedef struct {double time,residual,velocity,temperature,mass_imbalance;} LabCfdSample;
size_t lab_cfd_sample_count(const LabCfd *c);
const LabCfdSample *lab_cfd_sample(const LabCfd *c,size_t i);
typedef struct {unsigned nx,ny,nz;double x,y,z,dx,dy,dz,depth;unsigned char *solid;uint64_t hash;} LabCfdGrid;
typedef struct {double time,dt,cfl,divergence,pressure_residual,momentum_change,mass_imbalance,inflow,outflow,energy_residual,stored_energy,boundary_energy,maximum_velocity,maximum_temperature,reynolds,momentum_seconds,pressure_seconds,thermal_seconds;double pressure_force[3],viscous_force[3];double requested_dt,stability_rate,temperature_change;unsigned dt_limiter;uint64_t steps;unsigned pressure_iterations,warnings;size_t memory_bytes;bool steady;} LabCfdDiagnostics;
typedef struct {bool solid;double x,y,z,pressure,u,v,w,temperature,divergence,vorticity;
 double density,mach,total_energy; /* gas: kg/m3, dimensionless, J/m3 */
 double turbulent_k,turbulent_omega,turbulent_viscosity,wall_distance,yplus,wall_shear;
} LabCfdProbe;
typedef struct {
 double k_residual,omega_residual,maximum_viscosity_ratio;
 double yplus_min,yplus_mean,yplus_max,valid_wall_area_fraction,maximum_wall_shear;
 uint64_t floor_events;
 bool transport_converged,wall_valid;
} LabSstDiagnostics;
typedef struct {double mass,momentum[3],energy,mach_min,mach_max,flux_seconds;uint64_t rejected_steps;} LabGasDiagnostics;
typedef struct {
 double area_m2,heat_into_fluid_w,wall_temperature_k;
 double reference_temperature_k,reference_length_m,reference_speed_m_s;
 double reynolds,prandtl,effective_h_w_m2_k,nusselt;
 bool coefficient_defined;
} LabCfdWallThermal;
/* Postprocessing with caller-declared reference quantities. The effective h is
   derived from the solved wall flux, never a replacement boundary condition. */
LabResult lab_cfd_wall_thermal(const LabCfd *c,unsigned face,double reference_temperature_k,
 double reference_length_m,double reference_speed_m_s,LabCfdWallThermal *out);
LabId lab_cfd_study_id(const LabCfd *c);
unsigned lab_cfd_flow_model(const LabCfd *c);
bool lab_cfd_gas_diagnostics(const LabCfd *c,LabGasDiagnostics *out);
bool lab_cfd_sst_diagnostics(const LabCfd *c,LabSstDiagnostics *out);
/* Each runtime freezes its own project definition. All fields are derived,
   distinct from render/collision/FEM. No command/history mutation on stepping. */
typedef struct LabCfdCache LabCfdCache;
LabCfdCache *lab_cfd_cache_create(void);
void lab_cfd_cache_destroy(LabCfdCache *cache);
size_t lab_cfd_cache_builds(const LabCfdCache *cache);
LabResult lab_cfd_create_cached(const LabProject *p,LabId study,LabCfdCache *cache,LabCfd **out);
LabResult lab_cfd_create(const LabProject *p,LabId study,LabCfd **out);
/* Independent unsealed continuation on a supported backend. */
LabResult lab_cfd_clone(const LabCfd *source,LabComputeBackend backend,LabCfd **out);
void lab_cfd_compute_cancel(LabCfd *c,LabComputeCancel cancel,void *user);
LabResult lab_cfd_set_compute(LabCfd *c,LabComputeBackend backend);
const LabComputeStats *lab_cfd_compute(const LabCfd *c);
void lab_cfd_seal(LabCfd *c);
void lab_cfd_destroy(LabCfd *c);
typedef struct {unsigned iterations;double residual,relaxation;bool converged;} LabCfdCoupling;
/* Strong partitioned solid/CFD thermal macro step, configured by existing
   thermal settings. Failed trials restore both domains; FP64 backend-neutral. */
LabResult lab_cfd_strong_step(LabCfd *c,double dt,LabThermalRuntime *thermal,LabCfdCoupling *diagnostics);
LabResult lab_cfd_step(LabCfd *c,double dt,const LabThermalRuntime *thermal,double *solid_energy,size_t count);
LabResult lab_cfd_run(LabCfd *c,unsigned steps,const LabThermalRuntime *thermal);
const LabCfdDiagnostics *lab_cfd_diagnostics(const LabCfd *c);
const LabCfdGrid *lab_cfd_grid(const LabCfd *c);
LabResult lab_cfd_probe(const LabCfd *c,unsigned i,unsigned j,LabCfdProbe *out);
LabResult lab_cfd_probe3(const LabCfd *c,unsigned i,unsigned j,unsigned k,LabCfdProbe *out);
/* Stable Euler streamline visualization, cell-size limited, stops at solid/outside. */
size_t lab_cfd_streamline(const LabCfd *c,double x,double y,double *xy,size_t capacity);
LabResult lab_cfd_store(const LabCfd *c,const char *directory);
LabResult lab_cfd_load(const char *directory,LabCfd **out);
bool lab_cfd_stale(const LabCfd *c,const LabProject *p);
#endif
