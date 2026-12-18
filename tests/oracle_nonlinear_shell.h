#ifndef LAB_ORACLE_NONLINEAR_SHELL_H
#define LAB_ORACLE_NONLINEAR_SHELL_H
#include "lab/nonlinear_shell.h"
/* Test-only reference implementation (long double second-order Jet AD). */
LabResult lab_nonlinear_shell_element_oracle(const LabVec3 reference[4],double thickness,
 double young,double poisson,const double displacement[24],LabNonlinearShellElement *out);
#endif
