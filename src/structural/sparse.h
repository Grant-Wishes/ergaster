#ifndef LAB_FEM_SPARSE_H
#define LAB_FEM_SPARSE_H
#include "lab/structural.h"
#include "lab/sparse.h"
LabResult fem_sparse_pattern_components(const LabFemMesh *mesh,unsigned components,LabSparse *a);
LabResult fem_sparse_connectivity(size_t nodes,size_t elements,unsigned element_nodes,const void *connectivity,size_t stride,unsigned components,LabSparse *a);
LabResult fem_check_supports(size_t n,const LabVec3 *nodes,size_t elements,unsigned element_nodes,const void *connectivity,size_t stride,unsigned components,const unsigned char *fixed);
#endif
