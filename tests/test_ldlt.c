/* Phase 23D-B2: symmetric indefinite skyline LDL^T without pivoting, validated against the
   pivoted dense LU (src/electrical/linear.c) and a dense Jacobi eigenvalue solver:
   SPD random, indefinite with analytically known inertia, real nonlinear-shell tangents
   (stable near-singular S1 / one negative eigenvalue S2), singular and nonfinite matrices,
   multi-RHS, determinism, symbolic reuse, fixed-DOF semantics and the memory budget. */
#include "reduced_fixture.h"
#include "lab/ldlt.h"
#include "lab/linear.h"
#include "lab/nonlinear_shell.h"
#include <stdint.h>
#define PI 3.14159265358979323846
#define CHECK(x) do{if(!(x)){fprintf(stderr,"ldlt:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static uint64_t rng=0x9e3779b97f4a7c15ull;
static double uniform(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return (double)(rng>>11)/9007199254740992.0*2-1;}
/* Dense symmetric matrix <-> CSR (full pattern of the nonzeros). */
static LabSparse csr_from_dense(size_t n,const double *a){
 LabSparse s={.n=n};size_t nnz=0;for(size_t i=0;i<n;i++)for(size_t j=0;j<n;j++)nnz+=a[i*n+j]!=0||i==j;
 s.nnz=nnz;s.row=calloc(n+1,sizeof *s.row);s.col=malloc(nnz*sizeof *s.col);s.value=malloc(nnz*sizeof(double));s.diagonal=calloc(n,sizeof(double));REQUIRE(s.row&&s.col&&s.value&&s.diagonal);
 size_t at=0;for(size_t i=0;i<n;i++){s.row[i]=at;for(size_t j=0;j<n;j++)if(a[i*n+j]!=0||i==j){s.col[at]=(uint32_t)j;s.value[at]=a[i*n+j];if(i==j)s.diagonal[i]=a[i*n+j];at++;}}
 s.row[n]=at;return s;
}
static void jacobi(size_t n,double *a,double *w){
 for(int sweep=0;sweep<80;sweep++){
  double off=0,diag=0;for(size_t i=0;i<n;i++){diag+=a[i*n+i]*a[i*n+i];for(size_t j=i+1;j<n;j++)off+=a[i*n+j]*a[i*n+j];}
  if(off<=1e-28*(diag+off))break;
  for(size_t p=0;p<n;p++)for(size_t q=p+1;q<n;q++){
   double apq=a[p*n+q];if(fabs(apq)<1e-300)continue;
   double theta=(a[q*n+q]-a[p*n+p])/(2*apq),t=(theta>=0?1:-1)/(fabs(theta)+sqrt(theta*theta+1)),c=1/sqrt(t*t+1),s=t*c;
   for(size_t k=0;k<n;k++){double akp=a[k*n+p],akq=a[k*n+q];a[k*n+p]=c*akp-s*akq;a[k*n+q]=s*akp+c*akq;}
   for(size_t k=0;k<n;k++){double apk=a[p*n+k],aqk=a[q*n+k];a[p*n+k]=c*apk-s*aqk;a[q*n+k]=s*apk+c*aqk;}
  }
 }
 for(size_t i=0;i<n;i++)w[i]=a[i*n+i];
}
/* Reduced dense matrix (free DOFs) and its Jacobi inertia. */
static void dense_inertia(size_t n,const double *a,const unsigned char *fixed,size_t *neg,size_t *pos,size_t *nul,double *lo,double *hi,double *logdet){
 size_t nf=0;size_t *map=malloc(n*sizeof *map);for(size_t i=0;i<n;i++)if(!fixed||!fixed[i])map[nf++]=i;
 double *r=malloc(nf*nf*sizeof(double)),*w=malloc(nf*sizeof(double));
 for(size_t i=0;i<nf;i++)for(size_t j=0;j<nf;j++)r[i*nf+j]=.5*(a[map[i]*n+map[j]]+a[map[j]*n+map[i]]);
 jacobi(nf,r,w);double scale=0;for(size_t i=0;i<nf;i++)scale=fmax(scale,fabs(w[i]));
 *neg=*pos=*nul=0;*lo=INFINITY;*hi=-INFINITY;*logdet=0;
 for(size_t i=0;i<nf;i++){if(w[i]<-1e-11*scale)(*neg)++;else if(w[i]>1e-11*scale)(*pos)++;else (*nul)++;*lo=fmin(*lo,w[i]);*hi=fmax(*hi,w[i]);*logdet+=log(fabs(w[i]));}
 free(map);free(r);free(w);
}
static double relative_residual(const LabSparse *a,const unsigned char *fixed,const double *x,const double *b){
 double r=0,bn=0;for(size_t i=0;i<a->n;i++){if(fixed&&fixed[i])continue;double s=b[i];for(size_t k=a->row[i];k<a->row[i+1];k++)if(!fixed||!fixed[a->col[k]])s-=a->value[k]*x[a->col[k]];r+=s*s;bn+=b[i]*b[i];}
 return sqrt(r/fmax(bn,1e-300));
}
/* Reference: dense pivoted LU of the reduced matrix. */
static void dense_solve(size_t n,const double *a,const unsigned char *fixed,const double *b,double *x){
 size_t nf=0;size_t *map=malloc(n*sizeof *map);for(size_t i=0;i<n;i++)if(!fixed||!fixed[i])map[nf++]=i;
 double *m=malloc(nf*nf*sizeof(double)),*rhs=malloc(nf*sizeof(double)),*sol=malloc(nf*sizeof(double));
 for(size_t i=0;i<nf;i++){rhs[i]=b[map[i]];for(size_t j=0;j<nf;j++)m[i*nf+j]=a[map[i]*n+map[j]];}
 LabLinearSolver *lu=NULL;REQUIRE(!lab_linear_create(nf,&lu).code);LabResult st=lab_linear_solve(lu,m,rhs,sol);REQUIRE(!st.code);
 for(size_t i=0;i<n;i++)x[i]=0;
 for(size_t i=0;i<nf;i++)x[map[i]]=sol[i];
 lab_linear_destroy(lu);free(map);free(m);free(rhs);free(sol);
}
typedef struct {double residual,raw,error;LabLdltInertia inertia;LabLdltEstimate estimate;} Report;
static Report run(const char *label,size_t n,const double *dense,const unsigned char *fixed,size_t expect_neg,bool compare_oracle){
 LabSparse a=csr_from_dense(n,dense);LabLdltSymbolic *sym=NULL;LabLdltEstimate est;
 CHECK(!lab_ldlt_symbolic(&a,fixed,0,&sym,&est).code);LabLdlt *f=NULL;CHECK(!lab_ldlt_create(sym,&f).code);
 Report r={.estimate=est};CHECK(!lab_ldlt_factor(f,&a,0,&r.inertia).code);
 size_t nf=est.free_dofs,oneg=0,opos=0,onul=0;double lo=0,hi=0,logdet=0;
 if(compare_oracle){dense_inertia(n,dense,fixed,&oneg,&opos,&onul,&lo,&hi,&logdet);}
 printf("%-34s n %5zu free %5zu profile %8zu | LDLT neg %zu pos %zu null %zu state %d",label,n,nf,est.profile_entries,r.inertia.negative,r.inertia.positive,r.inertia.quasi_null,r.inertia.state);
 if(compare_oracle)printf(" | Jacobi neg %zu pos %zu null %zu min %.3e max %.3e",oneg,opos,onul,lo,hi);
 CHECK(r.inertia.state==LAB_LDLT_OK&&r.inertia.negative==expect_neg&&r.inertia.positive==nf-expect_neg&&r.inertia.quasi_null==0);
 if(compare_oracle){CHECK(oneg==expect_neg&&opos==nf-expect_neg&&onul==0);double sign=(expect_neg&1)?-1:1;CHECK(r.inertia.determinant_sign==(int)sign);double dl=fabs(r.inertia.log_abs_determinant-logdet)/fmax(1,fabs(logdet));printf(" | logdet err %.1e",dl);CHECK(dl<1e-9);}
 double *b=malloc(n*sizeof(double)),*x=malloc(n*sizeof(double)),*xr=malloc(n*sizeof(double));for(size_t i=0;i<n;i++)b[i]=uniform();
 CHECK(!lab_ldlt_solve(f,1,b,x).code);r.raw=relative_residual(&a,fixed,x,b);
 CHECK(!lab_ldlt_solve_refined(f,&a,1,b,x,2,NULL).code);r.residual=relative_residual(&a,fixed,x,b);
 dense_solve(n,dense,fixed,b,xr);double e=0,xn=0;for(size_t i=0;i<n;i++){e+=(x[i]-xr[i])*(x[i]-xr[i]);xn+=xr[i]*xr[i];}r.error=sqrt(e/fmax(xn,1e-300));
 for(size_t i=0;i<n;i++)if(fixed&&fixed[i])CHECK(x[i]==0);
 printf(" | residual raw %.2e refined %.2e error vs LU %.2e\n",r.raw,r.residual,r.error);
 free(b);free(x);free(xr);lab_ldlt_destroy(f);lab_ldlt_symbolic_destroy(sym);lab_sparse_free(&a);return r;
}
static double *laplacian2d(size_t m,double shift){
 size_t n=m*m;double *a=calloc(n*n,sizeof(double));
 for(size_t i=0;i<m;i++)for(size_t j=0;j<m;j++){size_t k=i*m+j;a[k*n+k]=4-shift;if(i)a[k*n+k-m]=-1;if(i+1<m)a[k*n+k+m]=-1;if(j)a[k*n+k-1]=-1;if(j+1<m)a[k*n+k+1]=-1;}
 return a;
}
/* 2D Dirichlet Laplacian eigenvalues 4-2cos(i pi/(m+1))-2cos(j pi/(m+1)); count those below `shift`. */
static size_t laplacian_below(size_t m,double shift){
 size_t c=0;for(size_t i=1;i<=m;i++)for(size_t j=1;j<=m;j++)c+=4-2*cos(i*PI/(m+1))-2*cos(j*PI/(m+1))<shift;return c;
}
/* Strip-column tangent at the uniform axial pre-strain of P (dead end load): u_x = -P/(E A) x. */
typedef struct {size_t n;double *dense;unsigned char *fixed;LabSparse sparse;} Tangent;
static Tangent strip_tangent(unsigned divisions,double force,double *critical){
 ReducedFixture f=reduced_fixture(2,0,10,1,.1,0,0,10.0/divisions);
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=1.2e6;mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabReducedMesh mesh={0};REQUIRE(!lab_reduced_mesh(lab_project(f.editor),f.cad,f.study,&mesh).code);
 Tangent t={.n=6*mesh.node_count};t.dense=calloc(t.n*t.n,sizeof(double));t.fixed=calloc(t.n,1);REQUIRE(t.dense&&t.fixed);
 double strain=force/(1.2e6*1*.1);
 for(size_t i=0;i<mesh.node_count;i++)if(fabs(mesh.nodes[i].x)<1e-9)for(unsigned c=0;c<6;c++)t.fixed[6*i+c]=1;
 for(size_t e=0;e<mesh.element_count;e++){
  const LabReducedElement *el=mesh.elements+e;LabVec3 p[4];double u[24]={0};
  for(unsigned a=0;a<4;a++){p[a]=mesh.nodes[el->node[a]];u[6*a]=-strain*p[a].x;}
  LabNonlinearShellElement out;REQUIRE(!lab_nonlinear_shell_element(p,el->thickness,mat.young,mat.poisson,u,&out).code);
  for(unsigned a=0;a<24;a++)for(unsigned b=0;b<24;b++)t.dense[(6*el->node[a/6]+a%6)*t.n+6*el->node[b/6]+b%6]+=out.tangent[24*a+b];
 }
 t.sparse=csr_from_dense(t.n,t.dense);*critical=0;lab_reduced_mesh_free(&mesh);lab_cad_cache_destroy(f.cad);lab_editor_destroy(f.editor);return t;
}
int main(void){
 /* 1. random SPD with fixed DOFs */
 for(size_t n=60;n<=400;n+=170){
  double *a=calloc(n*n,sizeof(double));unsigned char *fixed=calloc(n,1);
  for(size_t i=0;i<n;i++){for(size_t k=1;k<=6;k++)if(i>=k){double v=uniform();a[i*n+i-k]=a[(i-k)*n+i]=v;}}
  for(size_t t=0;t<n;t++){size_t i=(size_t)((uniform()*.5+.5)*(n-1)),j=(size_t)((uniform()*.5+.5)*(n-1));if(i!=j){double v=uniform()*.3;a[i*n+j]=a[j*n+i]=v;}}
  for(size_t i=0;i<n;i++){double s=0;for(size_t j=0;j<n;j++)s+=fabs(a[i*n+j]);a[i*n+i]=s+1;}
  for(size_t i=0;i<n;i+=11)fixed[i]=1;
  char label[64];snprintf(label,sizeof label,"random SPD (10%% fixed)");Report r=run(label,n,a,fixed,0,n<=230);CHECK(r.residual<=1e-12);free(a);free(fixed);
 }
 /* 2. indefinite, analytic spectrum: 2D Dirichlet Laplacian minus a shift */
 const double shifts[]={.37,1.19,2.43,3.77,5.11,7.31};
 for(unsigned s=0;s<6;s++){size_t m=13;double *a=laplacian2d(m,shifts[s]);size_t expect=laplacian_below(m,shifts[s]);char label[64];snprintf(label,sizeof label,"Laplacian 13x13 - %.2f I",shifts[s]);Report r=run(label,m*m,a,NULL,expect,true);CHECK(r.residual<=1e-12);free(a);}
 {size_t m=20;double *a=laplacian2d(m,3.3);size_t expect=laplacian_below(m,3.3);Report r=run("Laplacian 20x20 - 3.3 I",m*m,a,NULL,expect,false);CHECK(r.residual<=1e-11);free(a);}
 /* 3. real nonlinear-shell tangents (analytic axial pre-strain of the 23D-0 strip, P = 0.971 and 1.619 Pcr) */
 for(unsigned k=0;k<2;k++){
  double critical;Tangent t=strip_tangent(16,k?4.0:2.4,&critical);
  size_t neg=0,pos=0,nul=0;double lo,hi,logdet;dense_inertia(t.n,t.dense,t.fixed,&neg,&pos,&nul,&lo,&hi,&logdet);
  printf("shell tangent %s: Jacobi negative %zu min eigenvalue %.4e max %.4e cond %.2e\n",k?"S2 (1.62 Pcr)":"S1 (0.971 Pcr)",neg,lo,hi,hi/fabs(lo));
  Report r=run(k?"strip tangent S2 (1.62 Pcr)":"strip tangent S1 (0.971 Pcr)",t.n,t.dense,t.fixed,neg,true);
  CHECK(neg==(k?1u:0u));CHECK(r.residual<=1e-8);
  free(t.dense);free(t.fixed);lab_sparse_free(&t.sparse);
 }
 /* 4. singular / nonfinite */
 {size_t m=10,n=m*m;double *a=laplacian2d(m,0);for(size_t i=0;i<m;i++)for(size_t j=0;j<m;j++){size_t k=i*m+j;a[k*n+k]=(i>0)+(i+1<m)+(j>0)+(j+1<m);} /* Neumann: constants in the kernel */
  LabSparse s=csr_from_dense(n,a);LabLdltSymbolic *sym=NULL;LabLdlt *f=NULL;LabLdltInertia in;CHECK(!lab_ldlt_symbolic(&s,NULL,0,&sym,NULL).code&&!lab_ldlt_create(sym,&f).code&&!lab_ldlt_factor(f,&s,0,&in).code);
  printf("singular Neumann Laplacian: state %d pivot DOF %zu value %.3e scale %.2g negative %zu quasi-null %zu\n",in.state,in.index,in.value,in.scale,in.negative,in.quasi_null);
  CHECK(in.state==LAB_LDLT_QUASI_NULL_PIVOT&&in.index<n&&in.quasi_null==1&&fabs(in.value)<=1e-12*in.scale&&in.determinant_sign==0);
  double b[100]={0},x[100];CHECK(lab_ldlt_solve(f,1,b,x).code==LAB_INVALID);
  lab_ldlt_destroy(f);lab_ldlt_symbolic_destroy(sym);lab_sparse_free(&s);free(a);}
 {size_t n=40;double *a=calloc(n*n,sizeof(double));for(size_t i=0;i<n;i++)a[i*n+i]=i==17?0:1;
  LabSparse s=csr_from_dense(n,a);LabLdltSymbolic *sym=NULL;LabLdlt *f=NULL;LabLdltInertia in;CHECK(!lab_ldlt_symbolic(&s,NULL,0,&sym,NULL).code&&!lab_ldlt_create(sym,&f).code&&!lab_ldlt_factor(f,&s,0,&in).code);
  printf("zero diagonal entry: state %d pivot DOF %zu\n",in.state,in.index);CHECK(in.state==LAB_LDLT_QUASI_NULL_PIVOT&&in.index==17);
  for(size_t q=s.row[17];q<s.row[18];q++)if(s.col[q]==17)s.value[q]=1;
  s.value[s.row[5]]=NAN;CHECK(!lab_ldlt_factor(f,&s,0,&in).code&&in.state==LAB_LDLT_NONFINITE);
  lab_ldlt_destroy(f);lab_ldlt_symbolic_destroy(sym);lab_sparse_free(&s);free(a);}
 /* 5. multi-RHS, determinism, symbolic reuse with new values, budget */
 {size_t m=15,n=m*m;double *a=laplacian2d(m,2.9);LabSparse s=csr_from_dense(n,a);unsigned char fixed[225]={0};for(size_t i=0;i<m;i++)fixed[i]=1;
  LabLdltSymbolic *sym=NULL;LabLdltEstimate est;LabLdlt *f=NULL;LabLdltInertia in,in2;CHECK(!lab_ldlt_symbolic(&s,fixed,0,&sym,&est).code&&!lab_ldlt_create(sym,&f).code&&!lab_ldlt_factor(f,&s,0,&in).code&&in.state==LAB_LDLT_OK);
  double b[5*225],x[5*225],y[225];for(size_t i=0;i<5*n;i++)b[i]=uniform();
  CHECK(!lab_ldlt_solve(f,5,b,x).code);for(unsigned r=0;r<5;r++){CHECK(!lab_ldlt_solve(f,1,b+r*n,y).code);CHECK(!memcmp(y,x+r*n,n*sizeof(double)));}
  LabLdltInertia again;CHECK(!lab_ldlt_factor(f,&s,0,&again).code&&!memcmp(&in.negative,&again.negative,sizeof(size_t))&&in.log_abs_determinant==again.log_abs_determinant);
  double z[225];CHECK(!lab_ldlt_solve(f,1,b,z).code&&!memcmp(z,x,n*sizeof(double)));
  for(size_t k=0;k<s.nnz;k++)s.value[k]*=2;
  CHECK(!lab_ldlt_factor(f,&s,0,&in2).code&&in2.state==LAB_LDLT_OK&&in2.negative==in.negative);
  CHECK(fabs(in2.log_abs_determinant-in.log_abs_determinant-est.free_dofs*log(2))<1e-9);
  printf("multi-RHS, repeat determinism, symbolic reuse with scaled values (log det shift %.12g vs %.12g): PASS\n",in2.log_abs_determinant-in.log_abs_determinant,est.free_dofs*log(2));
  LabLdltSymbolic *refused=NULL;LabLdltEstimate e2;LabResult st=lab_ldlt_symbolic(&s,fixed,est.bytes/2,&refused,&e2);
  CHECK(e2.refused);
  printf("budget refusal: code %d \"%s\"; estimate %zu bytes, profile %zu\n",st.code,st.message,e2.bytes,e2.profile_entries);CHECK(st.code==LAB_OOM&&!refused&&e2.bytes==est.bytes);
  lab_ldlt_destroy(f);lab_ldlt_symbolic_destroy(sym);lab_sparse_free(&s);free(a);}
 /* element growth: a tiny first pivot of an indefinite matrix makes the sign pattern untrustworthy, not silently wrong */
 {double a[4]={1e-8,1, 1,1e-8};LabSparse s=csr_from_dense(2,a);LabLdltSymbolic *sym=NULL;LabLdlt *f=NULL;LabLdltInertia in;
  CHECK(!lab_ldlt_symbolic(&s,NULL,0,&sym,NULL).code&&!lab_ldlt_create(sym,&f).code&&!lab_ldlt_factor(f,&s,0,&in).code);
  printf("small leading pivot: state %d growth %.3g (limit %g), counts neg %zu pos %zu\n",in.state,in.growth,LAB_LDLT_GROWTH_LIMIT,in.negative,in.positive);
  CHECK(in.state==LAB_LDLT_GROWTH&&in.growth>LAB_LDLT_GROWTH_LIMIT);lab_ldlt_destroy(f);lab_ldlt_symbolic_destroy(sym);lab_sparse_free(&s);}
 {size_t m=8,n=m*m;double *a=laplacian2d(m,1.1);LabSparse s=csr_from_dense(n,a);CHECK(lab_ldlt_asymmetry(&s,NULL)==0);
  size_t q=s.row[3];s.value[q]*=1.5;double asym=lab_ldlt_asymmetry(&s,NULL);printf("asymmetry of a perturbed matrix %.3g\n",asym);CHECK(asym>1e-3&&asym<.1);lab_sparse_free(&s);free(a);}
 puts("LDLT skyline factorization, inertia, solve, singular states, growth, budget: PASS");return 0;
}
