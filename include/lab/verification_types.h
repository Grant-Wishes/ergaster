#ifndef LAB_VERIFICATION_TYPES_H
#define LAB_VERIFICATION_TYPES_H
/* Refinement controls are SI and geometric: initial / ratio^level.
   domain 0 structural, 1 spatial heat, 2 CFD, 3 simulation/experiment.
   kind 0 mesh, 1 time, 2 algebraic tolerance, 3 coupling interval, 4 nonlinear load-path increment. */
/* Structural metric 7 strain energy J, 8 support reaction N along `axis`, 9 mass-weighted
   mean displacement along `axis` of nodes inside the box, 10 stress statistic over element
   centroids inside the box (axis 0..2 normal stress n.S.n, 3 von Mises; statistic 0 maximum,
   1 measure-weighted mean, 2 measure-weighted percentile). The box is explicit (SI metres). */
typedef struct {LabId id,target,source;unsigned version,domain,kind,levels,metric,axis,statistic;double initial,ratio,duration,absolute_tolerance,relative_tolerance,percentile,x0,y0,z0,x1,y1,z1;char name[96];} LabVerificationDefinition;
#endif
