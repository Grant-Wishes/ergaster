#ifndef LAB_REDUCED_STRUCTURAL_VIEW_H
#define LAB_REDUCED_STRUCTURAL_VIEW_H
#include "app.h"
#include "lab/reduced_structural.h"
typedef struct {unsigned map,mode;double scale,minimum,maximum;bool deformed,edges,overlay,normals,manual;} LabReducedView;
double lab_reduced_view_value(const LabReducedMesh *mesh,const LabStructuralResult *r,const LabReducedView *view,size_t element);
void lab_reduced_view_draw(LabApp *a,LabRect viewport,const LabReducedMesh *mesh,const LabStructuralResult *r,const LabReducedView *view);
bool lab_reduced_view_pick(LabApp *a,LabRect viewport,const LabReducedMesh *mesh,const LabStructuralResult *r,const LabReducedView *view,double x,double y,size_t *element);
const char *lab_reduced_view_quantity(unsigned representation,unsigned map);
const char *lab_reduced_view_unit(unsigned representation,unsigned map);
#endif
