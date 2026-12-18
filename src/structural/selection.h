#ifndef LAB_FEM_SELECTION_H
#define LAB_FEM_SELECTION_H
#include "lab/structural.h"
#include <math.h>
/* Selection is evaluated on this independently generated mesh. Plane selectors
   are explicit world construction planes, not inferred face numbering. */
static inline bool lab_fem_facet_selected(const LabFemMesh *m,const LabFemFacet *f,LabId region,LabId generator,LabId element,unsigned selector,unsigned role,unsigned side,unsigned axis,double coordinate,double tolerance){
 if(f->region!=region)return false;
 if(selector==2)return true;
 if(selector==0)return f->reference.generator==generator&&f->reference.role==(LabSurfaceRole)role&&(!element||(f->reference.element==element&&f->reference.side==side));
 if(selector!=1)return false;
 for(unsigned i=0;i<3;i++){LabVec3 p=m->nodes[f->node[i]];double v[3]={p.x,p.y,p.z};if(fabs(v[axis]-coordinate)>tolerance)return false;}return true;
}
#endif
