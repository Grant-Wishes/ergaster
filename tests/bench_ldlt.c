/* Phase 23D-B2 performance: skyline LDL^T time / memory / bandwidth on shell tangents at the zero state
   (the linear stiffness = the nonlinear tangent there). Usage: bench_ldlt <case> <size>
   case: plate N | strip N | box h_mm | ibeam h_mm | channel h_mm */
#include "reduced_fixture.h"
#include "lab/ldlt.h"
#include "lab/nonlinear_shell.h"
#include "lab/platform.h"
#include "../src/structural/sparse.h"
int main(int argc,char **argv){
 if(argc<3){fprintf(stderr,"usage\n");return 2;}
 const char *kind=argv[1];double size=atof(argv[2]);ReducedFixture f;
 if(!strcmp(kind,"plate"))f=reduced_fixture(2,0,1,1,.01,0,0,1.0/size);
 else if(!strcmp(kind,"strip"))f=reduced_fixture(2,0,10,1,.1,0,0,10.0/size);
 else if(!strcmp(kind,"box"))f=reduced_fixture(2,1,.25,.025,.0514,.0014,.0014,size*1e-3);
 else if(!strcmp(kind,"ibeam"))f=reduced_fixture(2,2,.25,.03,.06,.002,.002,size*1e-3);
 else if(!strcmp(kind,"channel"))f=reduced_fixture(2,3,.06,.012,.016,.002,.002,size*1e-3);
 else return 2;
 LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.young=69e9;mat.poisson=.33;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 LabReducedMesh mesh={0};double t0=lab_monotonic_seconds();REQUIRE(!lab_reduced_mesh(lab_project(f.editor),f.cad,f.study,&mesh).code);double tm=lab_monotonic_seconds()-t0;
 size_t n=6*mesh.node_count;LabSparse a;t0=lab_monotonic_seconds();REQUIRE(!fem_sparse_connectivity(mesh.node_count,mesh.element_count,4,mesh.elements,sizeof *mesh.elements,6,&a).code);
 unsigned char *fixed=calloc(n,1);for(size_t i=0;i<mesh.node_count;i++)if(fabs(mesh.nodes[i].x)<1e-9)for(unsigned c=0;c<6;c++)fixed[6*i+c]=1;
 double u[24]={0};
 for(size_t e=0;e<mesh.element_count;e++){const LabReducedElement *el=mesh.elements+e;LabVec3 p[4];for(unsigned k=0;k<4;k++)p[k]=mesh.nodes[el->node[k]];
  LabNonlinearShellElement out;REQUIRE(!lab_nonlinear_shell_element(p,el->thickness,mat.young,mat.poisson,u,&out).code);
  for(unsigned i=0;i<24;i++)for(unsigned j=0;j<24;j++)lab_sparse_add(&a,6*el->node[i/6]+i%6,6*el->node[j/6]+j%6,out.tangent[24*i+j]);}
 double ta=lab_monotonic_seconds()-t0;
 LabLdltSymbolic *sym=NULL;LabLdltEstimate est;t0=lab_monotonic_seconds();LabResult st=lab_ldlt_symbolic(&a,fixed,0,&sym,&est);double ts=lab_monotonic_seconds()-t0;REQUIRE(!st.code);
 LabLdlt *fac=NULL;REQUIRE(!lab_ldlt_create(sym,&fac).code);LabLdltInertia in;
 LabResult ff=lab_ldlt_factor(fac,&a,0,&in);REQUIRE(!ff.code);
 double *b=malloc(n*sizeof(double)),*x=malloc(n*sizeof(double));for(size_t i=0;i<n;i++)b[i]=sin(i+1.0);
 t0=lab_monotonic_seconds();REQUIRE(!lab_ldlt_solve(fac,1,b,x).code);double tsolve=lab_monotonic_seconds()-t0;
 double res=0,bn=0;for(size_t i=0;i<n;i++){if(fixed[i])continue;double s=b[i];for(size_t q=a.row[i];q<a.row[i+1];q++)if(!fixed[a.col[q]])s-=a.value[q]*x[a.col[q]];res+=s*s;bn+=b[i]*b[i];}
 printf("%-8s %-8g nodes %7zu elements %7zu dofs %8zu free %8zu | height %6zu profile %11zu (%.1f MiB) | symbolic %.3f s numeric %.3f s (%.2f GMA/s) solve %.3f s | inertia neg %zu pos %zu null %zu growth %.2g min scaled pivot %.2e | residual %.1e | mesh %.2f s assembly %.2f s\n",
  kind,size,mesh.node_count,mesh.element_count,n,est.free_dofs,est.maximum_height,est.profile_entries,est.bytes/1048576.,ts,in.seconds,est.multiply_adds/in.seconds*1e-9,tsolve,in.negative,in.positive,in.quasi_null,in.growth,in.minimum_scaled_pivot,sqrt(res/bn),tm,ta);
 return 0;
}
