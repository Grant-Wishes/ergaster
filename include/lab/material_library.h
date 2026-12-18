#ifndef LAB_MATERIAL_LIBRARY_H
#define LAB_MATERIAL_LIBRARY_H
#include "lab/core.h"
/* Phase 25B. A built-in library of common engineering materials and fluids. Every entry names its standard or datasheet
   and the basis of its numbers (a standard's specified minimum, a handbook's typical value, or an indicative datasheet
   value for materials whose properties depend on processing). Applying an entry creates ordinary project records in one
   transaction (material, structural material, J2 plastic data for ductile metals, temperature tables where the standard
   gives them, thermal material; or a fluid medium), with the source in their provenance, so they can be edited, undone
   and saved like any other record. Nothing here certifies a design: the person owns the choice of material and grade. */
typedef enum {LAB_LIBRARY_METAL,LAB_LIBRARY_POLYMER,LAB_LIBRARY_MINERAL,LAB_LIBRARY_FLUID} LabLibraryClass;
typedef enum {LAB_LIBRARY_MINIMUM,LAB_LIBRARY_TYPICAL,LAB_LIBRARY_INDICATIVE} LabLibraryBasis;
/* Reduction factors at a temperature: E(T) = young * E(20 C), yield(T) = yield * yield(20 C). */
typedef struct {double celsius,young,yield;} LabLibraryFactor;
typedef struct {
 const char *key,*name,*standard,*source,*notes;
 LabLibraryClass kind;LabLibraryBasis basis;
 double density,young,poisson,expansion;            /* kg/m3, Pa, -, 1/K (mean 20-100 C) */
 double yield,tensile,tensile_max,elongation;       /* Pa (0: brittle, no J2 record), Pa, Pa (0: no upper bound), fraction */
 double conductivity,specific_heat;                 /* W/(m K), J/(kg K), near 20 C */
 double minimum_temperature,maximum_temperature;    /* K: range in which the constant values are offered */
 double viscosity;                                  /* fluids: Pa s */
 const LabLibraryFactor *factors;size_t factor_count;
 double color[3];                                   /* linear RGB for the base material */
} LabLibraryMaterial;
size_t lab_material_library_count(void);
const LabLibraryMaterial *lab_material_library_at(size_t index);
const LabLibraryMaterial *lab_material_library_find(const char *key);
const char *lab_material_library_class_name(LabLibraryClass kind);
const char *lab_material_library_basis_name(LabLibraryBasis basis);
/* The records created by an application (0 for those not created). */
typedef struct {LabId material,structural,plastic,thermal,medium;size_t properties;} LabLibraryApplied;
/* Creates the records of `entry` in the editor's project: inside the open transaction if there is one, else in its own. */
LabResult lab_material_library_apply(LabEditor *editor,const LabLibraryMaterial *entry,LabLibraryApplied *out);
#endif
