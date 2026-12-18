#ifndef LAB_FLUID_TYPES_H
#define LAB_FLUID_TYPES_H
#define LAB_FLUID_MODEL_VERSION 1
#define LAB_CFD_SOLVER_VERSION 3
#define LAB_FLUID_COUPLING_VERSION 1
typedef struct {
    LabId id; /* stable ID */
    unsigned version; /* model version 1 */
    double density; /* kg/m3 */
    double viscosity; /* dynamic Pa s */
    double specific_heat; /* J/(kg K) */
    double conductivity; /* W/(m K) */
    double temperature; /* reference K */
    char name[96]; /* medium name */
    char provenance[96]; /* reference/example status */
} LabFluidMedium;
typedef struct {
    LabId id; /* stable ID */
    LabId medium; /* fluid medium ID */
    LabId thermal_node; /* explicit solid thermal node or 0 */
    unsigned type; /* 0 junction 1 infinite pressure/temperature reservoir 2 vented tank */
    double pressure; /* gauge Pa boundary */
    double elevation; /* reference height m */
    double volume; /* initial fluid volume m3 */
    double area; /* tank cross section m2 */
    double temperature; /* initial/inlet K */
    double conductance; /* solid-fluid hA W/K */
    double power; /* explicit heat source W */
    char name[96]; /* node name */
} LabFluidNode;
typedef struct {
    LabId id; /* stable ID */
    LabId a; /* upstream node ID; positive flow a to b */
    LabId b; /* downstream node ID */
    unsigned type; /* 0 pipe 1 minor loss 2 valve 3 pressure/curve pump */
    double length; /* pipe length m */
    double diameter; /* circular hydraulic diameter m */
    double roughness; /* absolute roughness m */
    double loss; /* minor coefficient K */
    double opening; /* valve fraction 0..1; K/opening^2 */
    double pressure; /* pump shutoff rise Pa */
    double curve; /* pump rise = pressure - curve Q|Q|; Pa s2/m6 */
    char name[96]; /* component name */
} LabFluidComponent;
typedef struct {
    LabId id; /* stable ID */
    LabId medium; /* fluid medium ID */
    LabId obstacle; /* evaluated Part ID or 0 */
    unsigned version; /* CFD model/grid version 1 */
    unsigned nx; /* cells X 4..256 */
    unsigned ny; /* cells Y 4..256 */
    unsigned iterations; /* pressure CG cap */
    double x; /* domain origin m */
    double y; /* domain origin m */
    double z; /* CAD classification slice coordinate m */
    double width; /* domain width m */
    double height; /* domain height m */
    double depth; /* extruded flow depth m */
    double dt; /* maximum transient step s */
    double tolerance; /* pressure relative residual */
    double temperature; /* initial fluid K */
    double u; /* initial X velocity m/s */
    double v; /* initial Y velocity m/s */
    double ax; /* X body acceleration m/s2 */
    double ay; /* Y body acceleration m/s2 */
    char name[96]; /* CFD study name */
    unsigned nz,advection; /* nz=0 2D; 4..128 3D (max 2097152 cells). 0 upwind, 1 minmod reconstruction */
    double w,az; /* Z velocity / acceleration SI */
    unsigned flow_model; /* 0 incompressible laminar, 1 SST-2003m, 2 ideal-gas Euler */
    double turbulent_k, turbulent_omega, turbulent_prandtl;
    double k_floor, omega_floor, turbulence_relaxation, turbulence_tolerance;
    double yplus_limit; /* wall-resolved first-cell target, not a wall function */
    double gas_gamma, gas_constant, reference_pressure, compressible_cfl;
} LabFluidStudy;
typedef struct {
    LabId id; /* stable ID */
    LabId study; /* CFD study ID */
    LabId thermal_node; /* lumped solid node for thermal type 3 */
    unsigned face; /* 0 left 1 right 2 bottom 3 top */
    unsigned type; /* 0 wall 1 velocity inlet 2 pressure outlet 3 slip 4 periodic paired axis */
    unsigned thermal; /* 0 insulated 1 fixed K 2 inward flux W/m2 3 explicit solid exchange */
    double u; /* X wall/inlet velocity m/s */
    double v; /* Y wall/inlet velocity m/s */
    double pressure; /* outlet gauge Pa */
    double temperature; /* boundary K */
    double flux; /* inward heat W/m2 */
    double coefficient; /* solid heat transfer W/(m2 K) */
    double w; /* Z velocity SI */
} LabFluidBC;
typedef struct {
 LabId id,study,target,region,generator,element;
 unsigned mode,face,role,side,pressure,shear;
 double tolerance,reference_pressure;
 char name[96];
} LabFluidInterface;
typedef struct {
 LabId interface_id,source_study,target_study;
 uint64_t source_definition,source_grid,mesh_hash;
 double source_time,force[3],moment[3],heat_w,force_error,moment_error,seconds;
 size_t samples;
} LabFluidTransferEvidence;
#endif
