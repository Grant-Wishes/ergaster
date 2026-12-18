#include "sparse.h"
#include "internal.h"
#include <stdlib.h>
#include <math.h>
static uint32_t root(uint32_t *parents,uint32_t x){while(parents[x]!=x){parents[x]=parents[parents[x]];x=parents[x];}return x;}
static bool rank_six(double a[6][6]){double maximum=0;for(unsigned i=0;i<6;i++)maximum=fmax(maximum,a[i][i]);for(unsigned k=0;k<6;k++){unsigned pivot=k;for(unsigned i=k+1;i<6;i++)if(fabs(a[i][k])>fabs(a[pivot][k]))pivot=i;if(fabs(a[pivot][k])<=fmax(maximum,1)*1e-11)return false;for(unsigned j=0;j<6;j++){double v=a[k][j];a[k][j]=a[pivot][j];a[pivot][j]=v;}for(unsigned i=k+1;i<6;i++){double f=a[i][k]/a[k][k];for(unsigned j=k;j<6;j++)a[i][j]-=f*a[k][j];}}return true;}
LabResult fem_check_supports(size_t n,const LabVec3 *nodes,size_t elements,unsigned en,const void *connectivity,size_t stride,unsigned components,const unsigned char *fixed){
 uint32_t *parents=malloc(n*sizeof *parents);double *gram=calloc(n*36,sizeof *gram);LabVec3 *centers=calloc(n,sizeof *centers);size_t *counts=calloc(n,sizeof *counts);double *scale=calloc(n,sizeof *scale);
 if(!parents||!gram||!centers||!counts||!scale){free(parents);free(gram);free(centers);free(counts);free(scale);return lab_result(LAB_OOM,0,"FEM rigid mode detection");}
 for(size_t i=0;i<n;i++)parents[i]=(uint32_t)i;
 for(size_t i=0;i<elements;i++)for(unsigned j=1;j<en;j++)parents[root(parents,((const uint32_t*)((const char*)connectivity+i*stride))[j])]=root(parents,((const uint32_t*)((const char*)connectivity+i*stride))[0]);
 for(size_t i=0;i<n;i++){uint32_t r=root(parents,(uint32_t)i);centers[r]=lab_add(centers[r],nodes[i]);counts[r]++;}
 for(size_t i=0;i<n;i++)if(counts[i])centers[i]=lab_mul(centers[i],1.0/counts[i]);
 for(size_t i=0;i<n;i++){uint32_t r=root(parents,(uint32_t)i);LabVec3 p=lab_sub(nodes[i],centers[r]);scale[r]=fmax(scale[r],sqrt(lab_dot(p,p)));}
 for(size_t i=0;i<n;i++){uint32_t r=root(parents,(uint32_t)i);LabVec3 p=lab_mul(lab_sub(nodes[i],centers[r]),1/fmax(scale[r],1e-30));double row[6][6]={{1,0,0,0,p.z,-p.y},{0,1,0,-p.z,0,p.x},{0,0,1,p.y,-p.x,0},{0,0,0,1,0,0},{0,0,0,0,1,0},{0,0,0,0,0,1}};for(unsigned k=0;k<components;k++)if(fixed[components*i+k])for(unsigned a=0;a<6;a++)for(unsigned b=0;b<6;b++)gram[36*r+6*a+b]+=row[k][a]*row[k][b];}
 bool ok=true;for(size_t i=0;i<n;i++)if(counts[i]&&!rank_six((double(*)[6])(gram+36*i)))ok=false;
 free(parents);free(gram);free(centers);free(counts);free(scale);return lab_result(ok?LAB_OK:LAB_FEM_SINGULAR,0,ok?"rigid modes constrained":"FEM_SINGULAR_SYSTEM: LIKELY_RIGID_BODY_MODE in structural component");
}
