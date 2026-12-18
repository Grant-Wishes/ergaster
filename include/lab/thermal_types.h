#ifndef LAB_THERMAL_TYPES_H
#define LAB_THERMAL_TYPES_H
/* Definitions only. SI: kelvin, joules, watts, seconds. */
#define LAB_THERMAL_MODEL_VERSION 1
#define LAB_THERMAL_SOLVER_VERSION 1
#define LAB_THERMAL_COUPLING_VERSION 1
typedef struct {
    LabId id,material; unsigned version;
    double specific_heat,conductivity,emissivity,minimum_temperature,maximum_temperature;
    char provenance[96];
} LabThermalMaterial;
/* Phase 25B: solid-liquid phase change of a material (its base material ID), for transient thermal FEM. The liquid fraction rises
   linearly from 0 at the solidus to 1 at the liquidus (K); the latent heat (J/kg) is released or absorbed over that interval.
   A pure substance melts at one temperature: give it a narrow interval (at least 0.01 K). One record per material. */
typedef struct {LabId id,material;unsigned version;double solidus,liquidus,latent_heat;} LabThermalPhase;
typedef enum { LAB_THERMAL_MANUAL, LAB_THERMAL_DERIVED } LabThermalCapacityPolicy;
typedef struct {
    LabId id,entity; unsigned version,policy; char name[96];
    double capacity,initial_temperature,maximum_temperature;
} LabThermalNode;
typedef enum { LAB_THERMAL_CONDUCTANCE, LAB_THERMAL_IDEAL, LAB_THERMAL_INSULATED } LabThermalConnectionType;
typedef struct { LabId id,a,b; unsigned type; double conductance; } LabThermalConnection;
typedef enum { LAB_THERMAL_HEAT, LAB_THERMAL_FIXED, LAB_THERMAL_CONVECTION, LAB_THERMAL_RADIATION } LabThermalBoundaryType;
/* Radiation uses coefficient as emissivity [0,1], area m2, temperature K. */
typedef struct { LabId id,node; unsigned type; double power,temperature,coefficient,area; } LabThermalBoundary;
/* Exactly one thermal owner per electrical device. Heat is its recorded I²R loss.
   alpha=0 disables feedback. No automatic conversion of mechanical losses. */
typedef struct { LabId id,node,device; unsigned version; double alpha,reference_temperature,minimum_temperature,maximum_temperature; } LabThermalCoupling;
typedef struct { LabId id; unsigned version,solver_version,coupling_version,iterations; double interval,tolerance;unsigned coupling_mode,coupling_iterations,aitken;double coupling_tolerance,relaxation; } LabThermalSettings;
/* Spatial thermal FEM definitions reference an independently derived FEM mesh
   study. They do not reuse lumped node temperature as a spatial gradient. */
typedef struct {LabId id,mesh_study;unsigned version,type,steps,iterations;double initial_temperature,dt,tolerance,source;char name[96];} LabThermalFemStudy;
typedef struct {LabId id,study,region,generator,element;unsigned selector,role,side,axis,type;double coordinate,tolerance,temperature,flux,coefficient;} LabThermalFemBC;
#endif
