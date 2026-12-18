#include "sparse.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
static int pair_compare(const void *a,const void *b){uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;return x<y?-1:x>y;}
LabResult fem_sparse_connectivity(size_t nodes,size_t elements,unsigned en,const void *connectivity,size_t stride,unsigned components,LabSparse *a){
 if(components!=1&&components!=3&&components!=6)return lab_result(LAB_INVALID,0,"invalid FEM component count");
 memset(a,0,sizeof *a);if(elements>LAB_FEM_SANITY_TETS||nodes>LAB_FEM_SANITY_NODES)return lab_result(LAB_OOM,0,"FEM sparse size beyond the sanity caps");
 size_t count=elements*en*en;uint64_t *pairs=malloc(count*sizeof *pairs);if(!pairs)return lab_result(LAB_OOM,0,"FEM sparse adjacency");
 for(size_t i=0;i<elements;i++)for(unsigned j=0;j<en;j++)for(unsigned k=0;k<en;k++)pairs[en*en*i+en*j+k]=((uint64_t)((const uint32_t*)((const char*)connectivity+i*stride))[j]<<32)|((const uint32_t*)((const char*)connectivity+i*stride))[k];
 qsort(pairs,count,sizeof *pairs,pair_compare);size_t unique=0;for(size_t i=0;i<count;i++)if(!i||pairs[i]!=pairs[i-1])pairs[unique++]=pairs[i];
 a->n=nodes*components;a->nnz=unique*components*components;
 {LabResult budget=lab_structural_check_budget(nodes,elements,a->nnz,components,NULL);if(budget.code){free(pairs);a->n=a->nnz=0;return budget;}}
 a->row=calloc(a->n+1,sizeof *a->row);a->col=malloc(a->nnz*sizeof *a->col);a->value=calloc(a->nnz,sizeof *a->value);a->diagonal=calloc(a->n,sizeof *a->diagonal);
 if(!a->row||!a->col||!a->value||!a->diagonal){free(pairs);lab_sparse_free(a);return lab_result(LAB_OOM,0,"FEM CSR buffers");}
 size_t cursor=0,entry=0;for(size_t node=0;node<nodes;node++){
  size_t start=cursor;while(cursor<unique&&(pairs[cursor]>>32)==node)cursor++;
  for(unsigned axis=0;axis<components;axis++){a->row[components*node+axis]=entry;for(size_t k=start;k<cursor;k++)for(unsigned j=0;j<components;j++)a->col[entry++]=(uint32_t)pairs[k]*components+j;}
 }
 a->row[a->n]=entry;free(pairs);return lab_result(LAB_OK,0,"deterministic CSR pattern");
}

LabResult fem_sparse_pattern_components(const LabFemMesh *m,unsigned components,LabSparse *a){return fem_sparse_connectivity(m->node_count,m->element_count,lab_fem_nodes(m),m->elements,sizeof *m->elements,components,a);}
