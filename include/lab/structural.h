#ifndef LAB_STRUCTURAL_H
#define LAB_STRUCTURAL_H
#include "lab/compute.h"
#include "lab/spd.h"
#include "lab/thermal.h"
#include "lab/verification.h"
#define LAB_STRUCTURAL_ACCESSORS(X) X(structural_submodel,LabStructuralSubmodel) X(structural_boundary,LabStructuralBoundary) X(structural_section,LabStructuralSection) X(structural_idealization,LabStructuralIdealization) X(structural_material,LabStructuralMaterial) X(structural_study,LabStructuralStudy) X(structural_region,LabStructuralRegion) X(structural_bc,LabStructuralBC) X(structural_load,LabStructuralLoad)
#define ACCESS(n,t) size_t lab_##n##_count(const LabProject *p);const t *lab_##n##_at(const LabProject *p,size_t i);const t *lab_##n(const LabProject *p,LabId id);
LAB_STRUCTURAL_ACCESSORS(ACCESS)
#undef ACCESS
LabStructuralStudy lab_structural_defaults(void);
enum { LAB_FEM_RECTANGLE_ASSUMED=32768, LAB_FEM_SECTION_MISMATCH=65536 };
const char *lab_fem_warning(unsigned bit);
typedef struct {uint32_t node[10];LabId region;double volume,quality;} LabFemTet;
typedef struct {uint32_t node[6],element;LabReference reference;LabId region;} LabFemFacet;
typedef struct {unsigned order;LabVec3 *nodes;LabFemTet *elements;LabFemFacet *facets;size_t node_count,element_count,facet_count;uint64_t hash;double minimum_volume,minimum_quality,maximum_quality,minimum_edge,maximum_edge;unsigned bad_elements;} LabFemMesh;
/* Independently owned derived mesh. No render representation used. */
LabResult lab_fem_mesh(const LabProject *p,LabCadCache *cad,LabId study,LabFemMesh *out);
typedef struct LabStructuralWorkspace LabStructuralWorkspace;
/* Sequential runtime cache: owns an assembled operator and its solver state.
   Never authoritative project data. Destroy after the last related RHS. */
LabStructuralWorkspace *lab_structural_workspace_create(void);
void lab_structural_workspace_destroy(LabStructuralWorkspace *workspace);
typedef struct LabFemCache LabFemCache;
LabFemCache *lab_fem_cache_create(void);
void lab_fem_cache_destroy(LabFemCache *cache);
size_t lab_fem_cache_builds(const LabFemCache *cache);
LabResult lab_fem_cached_mesh(LabFemCache *cache,const LabProject *p,LabCadCache *cad,LabId study,const LabFemMesh **out);
LabResult lab_fem_mesh_clone(const LabFemMesh *source,LabFemMesh *out);
void lab_fem_mesh_free(LabFemMesh *mesh);
/* engineering shear strain order xx yy zz xy yz xz; stress shear not doubled. */
static inline unsigned lab_fem_nodes(const LabFemMesh *m){return m->order==2?10:4;}
static inline unsigned lab_fem_face_nodes(const LabFemMesh *m){return m->order==2?6:3;}
LabResult lab_fem_local_refine(LabFemMesh *mesh,LabVec3 center,double radius,double size);
LabResult lab_fem_quadratic_mesh(LabFemMesh *mesh);
/* Quality of the corner tetrahedra of a mesh (T4 or the corners of a T10): aspect ratio = longest edge / smallest altitude, dihedral angles in degrees,
   smallest scaled Jacobian over the four corners; histogram of the aspect ratio in the classes <2, 2-4, 4-8, 8-16, >=16. */
typedef struct {size_t elements,worst_aspect_element,aspect_histogram[5];double maximum_aspect,mean_aspect,minimum_altitude,minimum_dihedral,maximum_dihedral,minimum_jacobian;} LabFemQuality;
LabResult lab_fem_mesh_quality(const LabFemMesh *mesh,LabFemQuality *quality);
/* Phase 23F. The mesh and solver paths no longer refuse above fixed 150,000 nodes / 600,000 tetrahedra / 24M nonzeros. These caps only keep 32-bit
   indices and size arithmetic safe; the resource decision is an estimate against a memory budget before the matrix is allocated (budget.c):
   default half of the available memory, LAB_SOLVE_MEMORY_MB or lab_structural_set_memory_budget_mb override it (0 restores the automatic value). */
#define LAB_FEM_SANITY_NODES 4000000u
#define LAB_FEM_SANITY_TETS 16000000u
#define LAB_FEM_SANITY_FACETS 64000000u
#define LAB_FEM_SANITY_NNZ ((size_t)1500000000u)
typedef struct {size_t nodes,elements,dofs,nnz;double estimate_bytes,budget_bytes,available_bytes;char source[24];} LabSolveBudget;
void lab_structural_set_memory_budget_mb(double megabytes);
/* Phase 24B-E: the calling thread (a job worker) solves under exactly this many bytes, read from nothing: 0 restores the automatic value. */
void lab_structural_set_thread_budget(double bytes);
double lab_available_memory_bytes(void);
double lab_structural_memory_budget(LabSolveBudget *info);
double lab_structural_estimate_bytes(size_t nodes,size_t elements,size_t nnz,unsigned components);
/* Phase 25B: entries the SPD preconditioner factor of a dofs x dofs system with nnz nonzeros may use under the memory budget. */
size_t lab_structural_factor_limit(size_t dofs,size_t nnz);
/* Phase 25B: bytes the memory budget leaves after the estimate of that solve (0 when none): the direct Cholesky's limit. */
double lab_structural_solver_bytes(size_t dofs,size_t nnz);
LabResult lab_structural_check_budget(size_t nodes,size_t elements,size_t nnz,unsigned components,LabSolveBudget *out);
/* Affine geometry T4/T10, barycentric coordinates. T10 edge order:
   01,12,02,03,13,23. Curved geometry is not silently inferred. */
LabResult lab_fem_shape(const LabVec3 p[4],unsigned order,const double l[4],double shape[10],double gradient[10][3],double *volume);
LabResult lab_fem_thermal_load(const LabVec3 p[4],unsigned order,double young,double poisson,double alpha,double reference,const double *temperature,double *force,double *self_energy);
LabResult lab_fem_quadratic_element(const LabVec3 p[4],double young,double poisson,double K[30][30],double thermal[30],double mass[10][10]);
LabResult lab_fem_constitutive(double young,double poisson,double d[6][6]);
LabResult lab_fem_element(const LabVec3 points[4],double young,double poisson,double b[6][12],double k[12][12],double *volume);
typedef struct {double strain[6],stress[6],von_mises,principal[3],temperature;double integration_strain[4][6],integration_stress[4][6];} LabFemElementResult;
typedef struct {unsigned iterations,warnings;size_t dofs,constrained,nonzeros,memory;double residual,equilibrium,strain_energy,external_work,mass,maximum_displacement,maximum_stress,assembly_seconds,solve_seconds,mesh_seconds,linear_seconds,recovery_seconds;} LabFemDiagnostics;
/* Phase 25B: the history of a transient dynamics result (study type 4), one entry per step from t = 0. The result's displacement,
   reactions and stresses are those of peak_step, the step of the largest nodal displacement. Work and dissipation accumulate with
   the midpoint rule, for which undamped and Rayleigh-damped Newmark average acceleration conserves energy exactly:
   energy_residual = max |work - kinetic - strain - dissipated| / max(work, kinetic + strain) measures the solve, not a model error. */
typedef struct LabDynamicResult {size_t steps;unsigned function,peak_step,solver_iterations;double dt,mass_damping,stiffness_damping,peak_time,peak_displacement,energy_residual,factor_seconds,step_seconds;
 double *time,*load_factor,*maximum_displacement,*kinetic,*strain,*work,*dissipated;} LabDynamicResult;
void lab_dynamic_result_destroy(LabDynamicResult *dynamic);
typedef struct LabStructuralResult {LabId study;uint64_t revision,definition_hash;LabEditor *definition;LabFemMesh mesh;double *displacement,*reaction,*force,*mass,*temperature_field;LabFemElementResult *elements;double *frequencies,*modes;unsigned mesher_version;/* Stored producer version; zero means current in-memory producer. */unsigned mode_count,mode_iterations[12],mode_inner_iterations[12];double mode_residuals[12],mode_orthogonality;LabFemDiagnostics diagnostics;LabComputeStats compute;LabSpdEvidence solver;struct LabReducedResult *reduced;struct LabNonlinearResult *nonlinear;struct LabSubmodelEvidence *submodel;LabFluidTransferEvidence fluid_source;unsigned input_sources;/* Phase 24D, runtime only: bit 1 a lumped thermal runtime, 2 a spatial temperature field, 4 a mapped load field was an input of this solve. Such a result is not a function of the project definition, so the result store never adopts it. */double memory_budget_bytes;/* Host memory budget in force when the solve started, frozen with the result (0: not recorded, e.g. a loaded result). A result is immutable, so what it reports about the host must not follow the free memory of the moment it is asked. */struct LabDynamicResult *dynamic;/* Phase 25B: transient history, study type 4 */} LabStructuralResult;
typedef struct {size_t count,elements[16],dofs[16];double displacement[16],stress[16],relative_change[16],threshold;bool converged;LabNumericalEvidence evidence;} LabFemConvergence;
/* Output immutable after success. Thermal input is sampled, never borrowed by result. */
LabResult lab_structural_solve(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,LabStructuralResult **out);
typedef struct {uint64_t mesh_hash;size_t count;const double *temperature;} LabFemTemperatureField;
typedef struct {uint64_t mesh_hash;size_t count;const double *values;} LabFemLoadField;
/* Borrowed node-count field with three force components per node. */
LabResult lab_structural_solve_load_field(const LabProject *p,LabCadCache *cad,LabId study,const LabFemLoadField *load,LabComputeBackend backend,LabStructuralResult **out);
LabResult lab_structural_solve_field(const LabProject *p,LabCadCache *cad,LabId study,const LabFemTemperatureField *field,LabStructuralResult **out);
LabResult lab_structural_solve_cached(const LabProject *p,LabCadCache *cad,LabFemCache *cache,LabId study,const LabThermalRuntime *thermal,LabStructuralResult **out);
LabResult lab_structural_store(const LabStructuralResult *result,const char *directory);
/* An estimate of the memory a result holds (mesh, fields, element results, modes, nonlinear path), for the accounting of what the project keeps. */
size_t lab_structural_result_bytes(const LabStructuralResult *result);
LabResult lab_structural_load_result(const char *directory,LabStructuralResult **out);
LabResult lab_structural_convergence(const LabStructuralResult *const *results,size_t count,double tolerance,LabFemConvergence *out);
LabResult lab_fem_recover_stress(const LabStructuralResult *result,double *nodal_stress,size_t count);
LabResult lab_structural_solve_controlled(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out);LabResult lab_structural_solve_reusing(LabStructuralWorkspace *workspace,const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabComputeCancel cancel,void *user,LabStructuralResult **out);
LabResult lab_structural_solve_compute(const LabProject *p,LabCadCache *cad,LabId study,const LabThermalRuntime *thermal,const LabFemTemperatureField *field,LabComputeBackend backend,LabStructuralResult **out);
void lab_structural_result_destroy(LabStructuralResult *result);
size_t lab_structural_plastic_count(const LabProject *p);
const LabStructuralPlastic *lab_structural_plastic_at(const LabProject *p,size_t i);
const LabStructuralPlastic *lab_structural_plastic(const LabProject *p,LabId id);
size_t lab_structural_property_count(const LabProject *p);
const LabStructuralProperty *lab_structural_property_at(const LabProject *p,size_t i);
const LabStructuralProperty *lab_structural_property(const LabProject *p,LabId id);
size_t lab_structural_nonlinear_count(const LabProject *p);
const LabStructuralNonlinear *lab_structural_nonlinear_at(const LabProject *p,size_t i);
const LabStructuralNonlinear *lab_structural_nonlinear(const LabProject *p,LabId id);
size_t lab_structural_dynamic_count(const LabProject *p);
const LabStructuralDynamic *lab_structural_dynamic_at(const LabProject *p,size_t i);
const LabStructuralDynamic *lab_structural_dynamic(const LabProject *p,LabId id);
/* The dynamic settings of a type-4 study: its record, or 1000 steps of 1e-4 s of a step load, undamped. */
LabStructuralDynamic lab_structural_dynamic_for(const LabProject *p,LabId study);
size_t lab_structural_path_count(const LabProject *p);
const LabStructuralPath *lab_structural_path_at(const LabProject *p,size_t i);
const LabStructuralPath *lab_structural_path(const LabProject *p,LabId id);
size_t lab_structural_contact_count(const LabProject *p);
const LabStructuralContact *lab_structural_contact_at(const LabProject *p,size_t i);
const LabStructuralContact *lab_structural_contact(const LabProject *p,LabId id);
LabStructuralNonlinear lab_structural_nonlinear_defaults(LabId study);
#endif
