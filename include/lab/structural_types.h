#ifndef LAB_STRUCTURAL_TYPES_H
#define LAB_STRUCTURAL_TYPES_H
#define LAB_STRUCTURAL_MODEL_VERSION 1
#define LAB_FEM_MESHER_VERSION 5
#define LAB_FEM_SOLVER_VERSION 4
/* Material extension; base Material remains owner of density/provenance. */
typedef struct {LabId id,material;unsigned version;double young,poisson,expansion,reference_temperature;char provenance[96];} LabStructuralMaterial;
/* Phase 23F. thin_layers >= 2 selects the graded thin-wall sweep mesh (thin_wall.c) for a solid local study of a rectilinear extruded section: layers per wall
   thickness (the level of the refinement ladder; size/refinement then only cap the far field), growth the geometric ratio of the grading (0: 1.2), thin_min the
   smallest cell as a multiple of the layer thickness (0: 1.5), thin_max the largest as a multiple (0: 8), thin_flat_axial / thin_flat_plane the distance in wall
   thicknesses over which the smallest size is kept next to an axial discontinuity plane / a junction or free edge (0: 2 / 1). Zero layers: the uniform sweep mesher. */
typedef struct {LabId id;unsigned version,type,iterations,modes,refinement,element_order,preconditioner,idealization,thin_layers,idealization_rule;double size,minimum_size,tolerance,local_x,local_y,local_z,local_radius,local_size,thin_growth,thin_min,thin_max,thin_flat_axial,thin_flat_plane;char name[96];} LabStructuralStudy;
/* One region per selected evaluated Part. Multiple regions are disconnected unless
   their CAD is a single swept solid; no implicit contact/tie between Parts. */
typedef struct {LabId id,study,part,material,thermal_node;double temperature;} LabStructuralRegion;
/* selector 0 semantic surface, 1 world construction plane, 2 whole region,
   3 coordinate point, 4 axis-aligned box centred at (px,py,pz) with half extents
   (hx,hy,hz). Surface element=0 explicitly selects all matching sides.
   role=0 start,1 end,2 side; axis=0/1/2; mask bits x/y/z. */
typedef struct {LabId id,study,region,generator,element;unsigned selector,role,side,axis,mask;double coordinate,tolerance,x,y,z,px,py,pz,rx,ry,rz,hx,hy,hz;} LabStructuralBC;
/* type 0 total force distributed over selected nodes, 1 traction Pa,
   2 inward pressure Pa, 3 acceleration m/s2 over region, 4 total nodal moment,
   5 reduced-shell boundary line load N/m, 6 resultant force N spread uniformly
   over the selected boundary measure (beam node, shell edge length, solid facet area). */
typedef struct {LabId id,study,region,generator,element;unsigned selector,role,side,axis,type;double coordinate,tolerance,x,y,z,pressure,px,py,pz,hx,hy,hz;} LabStructuralLoad;

/* Persistent nonlinear definitions; integration-point history is runtime only. */
typedef struct {LabId id;LabId material;double yield;double hardening;double plastic_limit;double heat_fraction;} LabStructuralPlastic;
typedef struct {LabId id;LabId material;unsigned property;unsigned range;double temperature;double value;} LabStructuralProperty;
typedef struct {LabId id;LabId study;unsigned geometric;unsigned iterations;unsigned increments;unsigned line_search;double initial_step;double minimum_step;double maximum_step;double force_tolerance;double displacement_tolerance;unsigned solver;unsigned stability_policy;double critical_tolerance;unsigned direct_memory_mb;
    /* Phase 23H arc-length control (all zero = path control as before). control 0 structural.path, 1 arc_length. */
    unsigned control;double arc_initial,arc_minimum,arc_maximum;unsigned arc_iterations;double arc_load_scale,arc_lambda_target,arc_max_displacement;unsigned arc_max_steps;double arc_max_path;unsigned arc_allow_negative,arc_max_critical,arc_branch_switch;double arc_localization;unsigned shell_layers;} LabStructuralNonlinear;
/* Phase 25B: transient dynamics of a linear study of type 4. Newmark average acceleration (gamma 1/2, beta 1/4), Rayleigh damping
   C = mass_damping M + stiffness_damping K, zero initial state, the static loads of the study scaled by f(t):
   function 0 step, 1 ramp to 1 at duration, 2 half-sine pulse of length duration, 3 rectangular pulse of length duration,
   4 harmonic sin(2 pi t / period). One record per study; without one the study uses lab_structural_dynamic_defaults. */
typedef struct {LabId id,study;unsigned version,steps,function;double dt,mass_damping,stiffness_damping,duration,period;} LabStructuralDynamic;
typedef struct {LabId id;LabId study;unsigned sequence;double load;double displacement;double thermal;} LabStructuralPath;
typedef struct {LabId id;LabId study;LabId region;LabId generator;LabId element;unsigned selector;unsigned role;unsigned side;unsigned axis;double coordinate;double tolerance;double nx;double ny;double nz;double offset;double penalty;} LabStructuralContact;
/* Explicit prismatic idealization. Parameter references share CAD dimensions;
   zero references select the literal SI dimension, never inferred geometry. */
typedef struct {LabId id,width_parameter,height_parameter,web_parameter,flange_parameter;unsigned family;double width,height,web,flange;char name[96];} LabStructuralSection;
typedef struct {LabId id,region,section,length_parameter;double length,ox,oy,oz,ax,ay,az,yx,yy,yz;} LabStructuralIdealization;
/* Phase 22: an engineering boundary augments a selected load or support.
   source references the original selection and force/prescribed motion. Modes:
   0 measure-distributed resultant, 1 remote force+moment, 2 bearing on planar face,
   3 fixed region, 4 pinned reduced point, 5 axis roller, 6 prescribed rigid reference.
   zone is a physical reach in metres from the selected region, independent of mesh.
   surface=0 boundary edge/facet, 1 shell surface. Reference and moment are global SI. */
typedef struct {LabId id,source;unsigned kind,surface;double ox,oy,oz,mx,my,mz,zone;char provenance[96];} LabStructuralBoundary;
/* Bounded swept-span submodel. begin/end are fractions of the native extrusion.
   Cut planes are driven; retained physical ends keep explicitly defined loads/BCs. */
typedef struct {LabId id,study,global_study,region,global_region;double begin,end,mapping_tolerance;char name[96];unsigned cut_policy;} LabStructuralSubmodel;
#endif
