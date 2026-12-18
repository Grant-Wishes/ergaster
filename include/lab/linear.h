#ifndef LAB_LINEAR_H
#define LAB_LINEAR_H
#include "lab/core.h"
/* Backend boundary: matrix ownership stays with assembly; the solver owns its
   factorization workspace. Row-major input is an adapter for the dense backend. */
typedef struct LabLinearSolver LabLinearSolver;
typedef struct { size_t dimension,rank;double minimum_pivot,seconds; } LabLinearDiagnostics;
LabResult lab_linear_create(size_t dimension,LabLinearSolver **out);
void lab_linear_destroy(LabLinearSolver *solver);
LabResult lab_linear_solve(LabLinearSolver *solver,const double *matrix,const double *rhs,double *solution);
const LabLinearDiagnostics *lab_linear_diagnostics(const LabLinearSolver *solver);
size_t lab_linear_bytes(const LabLinearSolver *solver);
#endif
