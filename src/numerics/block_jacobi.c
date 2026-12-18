#include "lab/sparse.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>

/* A principal nodal block of an SPD matrix is SPD. Constrained components are
   eliminated before factorization; they must not couple back into free DOFs. */
LabResult lab_sparse_block3(const LabSparse *a,const unsigned char *fixed,double **out){
 if(!out)return lab_result(LAB_INVALID,0,"missing block inverse output");
 *out=NULL;
 if(!a||!a->n||a->n%3||a->n>SIZE_MAX/(3*sizeof(double)))return lab_result(LAB_INVALID,0,"block Jacobi requires xyz nodal triples");
 double *inverse=calloc(a->n*3,sizeof(double));
 if(!inverse)return lab_result(LAB_OOM,0,"block Jacobi inverses");
 for(size_t base=0;base<a->n;base+=3){
  double l[3][3]={{0}},scale[3];
  for(unsigned i=0;i<3;i++){
   double d=fixed&&fixed[base+i]?1:a->diagonal[base+i];
   if(!isfinite(d)||d<=0){free(inverse);return lab_result(LAB_FEM_SINGULAR,0,"block Jacobi nonpositive diagonal");}
   scale[i]=1/sqrt(d);
  }
  for(unsigned i=0;i<3;i++){
   l[i][i]=1;
   if(!fixed||!fixed[base+i])for(size_t k=a->row[base+i];k<a->row[base+i+1];k++){
    size_t j=a->col[k];if(j>=base&&j<base+i&&(!fixed||!fixed[j]))l[i][j-base]=a->value[k]*scale[i]*scale[j-base];
   }
   for(unsigned j=0;j<=i;j++){
    double v=l[i][j];for(unsigned k=0;k<j;k++)v-=l[i][k]*l[j][k];
    if(i==j){if(!isfinite(v)||v<=1e-14){free(inverse);return lab_result(LAB_FEM_SINGULAR,0,"block Jacobi singular/ill-conditioned nodal block");}l[i][j]=sqrt(v);}
    else l[i][j]=v/l[j][j];
   }
  }
  for(unsigned column=0;column<3;column++){
   double z[3]={0};
   for(unsigned i=0;i<3;i++){double v=i==column?1:0;for(unsigned j=0;j<i;j++)v-=l[i][j]*z[j];z[i]=v/l[i][i];}
   for(unsigned i=3;i-->0;){for(unsigned j=i+1;j<3;j++)z[i]-=l[j][i]*z[j];z[i]/=l[i][i];}
   for(unsigned i=0;i<3;i++)inverse[base*3+i*3+column]=(fixed&&(fixed[base+i]||fixed[base+column]))?0:z[i]*scale[i]*scale[column];
  }
 }
 *out=inverse;return lab_result(LAB_OK,0,"FP64 nodal block Jacobi ready");
}
