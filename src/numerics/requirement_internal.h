#ifndef LAB_REQUIREMENT_INTERNAL_H
#define LAB_REQUIREMENT_INTERNAL_H
#include "lab/requirement.h"
/* Shared by requirement_model.c, requirement_verdict.c and requirement_scope.c; not a public contract. */
bool lab_requirement_study_fits(const LabProject *p,const LabRequirement *r,LabId study,char *why,size_t capacity);
void lab_requirement_scope(const LabProject *p,const LabRequirement *r,LabId study,bool bounded,bool lower_bound,LabScope *out);
#endif
