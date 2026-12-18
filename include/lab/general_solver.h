#ifndef LAB_GENERAL_SOLVER_H
#define LAB_GENERAL_SOLVER_H
#include "lab/sparse.h"
typedef struct {unsigned iterations,restarts;double residual,seconds;size_t bytes;bool ilu_used;} LabGeneralDiagnostics;
/* General nonsymmetric CSR; row matching + row/column equilibration + ILU(0)
   right-preconditioned restarted GMRES. No fill, no diagonal perturbation.
   Output unchanged unless true residual meets tolerance. */
LabResult lab_sparse_gmres(const LabSparse *matrix,const double *rhs,double *solution,double tolerance,unsigned restart,unsigned max_iterations,LabGeneralDiagnostics *diagnostics);
/* Symmetric indefinite MINRES, with positive IC(0) if supplied or absolute
   diagonal preconditioning. True unscaled residual controls acceptance. */
LabResult lab_sparse_minres(const LabSparse *matrix,const double *rhs,double *solution,double tolerance,unsigned max_iterations,LabGeneralDiagnostics *diagnostics);
LabResult lab_sparse_minres_controlled(const LabSparse *matrix,const double *rhs,double *solution,double tolerance,unsigned max_iterations,bool (*cancel)(void *),void *user,LabGeneralDiagnostics *diagnostics);
#endif
