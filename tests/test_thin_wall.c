/* Phase 23F-A1/A4, 23G-C: the thin-wall sweep mesh (src/structural/thin_wall.c), its quality (scaled Jacobian >= 0.2 within two thicknesses of the classification lines, >= 0.02 everywhere),
   the planes of the classification lines, determinism, rejections, persistence and the memory budget.
   Box and I sections, nominal and with unequal wall thicknesses; synthetic geometry only (no audit design). */
#include "lab/structural.h"
#include "lab/structural_metrics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"thin wall:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void command(LabEditor *e,const char *line){char out[4096];LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",line,r.message);CHECK(!r.code);}
typedef struct {LabEditor *e;LabId study,region;} Model;
static Model model_box(double W,double H,double tw,double tf,double span){
 LabEditor *e=lab_editor_create();char t[256];command(e,"part.create Boom");
 snprintf(t,sizeof t,"param.set 1 L length \"%.12g mm\"",span);command(e,t);
 snprintf(t,sizeof t,"param.set 1 W length \"%.12g mm\"",W);command(e,t);snprintf(t,sizeof t,"param.set 1 H length \"%.12g mm\"",H);command(e,t);
 snprintf(t,sizeof t,"param.set 1 tw length \"%.12g mm\"",tw);command(e,t);snprintf(t,sizeof t,"param.set 1 tf length \"%.12g mm\"",tf);command(e,t);
 command(e,"sketch.create 1 YZ \"Box section\"");command(e,"sketch.rect 7 \"-W/2\" \"-H/2\" \"W\" \"H\"");command(e,"sketch.rect 7 \"-W/2+tw\" \"-H/2+tf\" \"W-2*tw\" \"H-2*tf\"");command(e,"feature.extrude 7 L \"Boom\"");
 return (Model){e,0,0};
}
static Model model_ibeam(double bf,double H,double tw,double tf,double span){
 LabEditor *e=lab_editor_create();char t[256];command(e,"part.create Boom");
 snprintf(t,sizeof t,"param.set 1 L length \"%.12g mm\"",span);command(e,t);
 snprintf(t,sizeof t,"param.set 1 bf length \"%.12g mm\"",bf);command(e,t);snprintf(t,sizeof t,"param.set 1 H length \"%.12g mm\"",H);command(e,t);
 snprintf(t,sizeof t,"param.set 1 tw length \"%.12g mm\"",tw);command(e,t);snprintf(t,sizeof t,"param.set 1 tf length \"%.12g mm\"",tf);command(e,t);
 command(e,"sketch.create 1 YZ \"I section\"");
 const char *pts[12][2]={{"-bf/2","-H/2"},{"bf/2","-H/2"},{"bf/2","-H/2+tf"},{"tw/2","-H/2+tf"},{"tw/2","H/2-tf"},{"bf/2","H/2-tf"},{"bf/2","H/2"},{"-bf/2","H/2"},{"-bf/2","H/2-tf"},{"-tw/2","H/2-tf"},{"-tw/2","-H/2+tf"},{"-bf/2","-H/2+tf"}};
 for(int i=0;i<12;i++){snprintf(t,sizeof t,"sketch.point 7 \"%s\" \"%s\"",pts[i][0],pts[i][1]);command(e,t);}
 command(e,"sketch.polygon 7 8 9 10 11 12 13 14 15 16 17 18 19");command(e,"feature.extrude 7 L \"Boom\"");
 return (Model){e,0,0};
}
static void study(Model *m,unsigned layers,unsigned order,bool sleeve){
 LabId mat=apply(m->e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=2700,.name="Al"}});
 LabId elastic=apply(m->e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=mat,.young=70e9,.poisson=.33,.expansion=2.3e-5,.reference_temperature=293.15,.provenance="thin wall test"}});
 LabStructuralStudy def=lab_structural_defaults();def.size=.012;def.element_order=order;def.thin_layers=layers;
 m->study=apply(m->e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=def});
 m->region=apply(m->e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=m->study,.part=1,.material=elastic,.temperature=293.15}});
 if(sleeve)apply(m->e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=m->study,.region=m->region,.selector=4,.axis=0,.px=.005,.hx=.005+1e-7,.hy=1,.hz=1,.mask=7,.tolerance=1e-6}});
}
static LabResult mesh(Model *m,LabFemMesh *out){LabCadCache *cad=lab_cad_cache_create();LabResult r=lab_fem_mesh(lab_project(m->e),cad,m->study,out);lab_cad_cache_destroy(cad);return r;}
static int cmp(const void *a,const void *b){double x=*(const double*)a,y=*(const double*)b;return x<y?-1:x>y;}
static size_t distinct_axial(const LabFemMesh *m,double *planes,size_t cap){size_t n=0;for(size_t i=0;i<m->node_count&&n<cap;i++){double x=m->nodes[i].x;size_t j=0;while(j<n&&fabs(planes[j]-x)>1e-9)j++;if(j==n)planes[n++]=x;}qsort(planes,n,sizeof *planes,cmp);return n;}
static double total_volume(const LabFemMesh *m){double v=0;for(size_t i=0;i<m->element_count;i++)v+=m->elements[i].volume;return v;}
/* The classification lines of a box support zone: across every wall at pad + t_wall and pad + 3 t_wall, a few positions along it (the lines of the audit are 9 equispaced). */
static size_t box_lines(double W,double H,double tw,double tf,double *lines){
 size_t n=0;const double pad=.010;
 for(unsigned k=0;k<2;k++)for(int side=-1;side<=1;side+=2)for(unsigned i=0;i<5;i++){
  double xw=pad+(k?3:1)*tw*1e-3,xf=pad+(k?3:1)*tf*1e-3;
  double z=(-0.5+0.25*i)*(H-2*tf)*1e-3*.9,y=(-0.5+0.25*i)*(W-2*tw)*1e-3*.9,wy=side*(W-2*tw)*5e-4,fz=side*(H-2*tf)*5e-4;
  double web[6]={xw,wy,z,xw,wy+side*tw*1e-3,z},flange[6]={xf,y,fz,xf,y,fz+side*tf*1e-3};
  memcpy(lines+6*n,web,sizeof web);n++;memcpy(lines+6*n,flange,sizeof flange);n++;}
 return n;
}
static void box_mesh(double W,double H,double tw,double tf,unsigned layers,bool equal_walls){
 Model m=model_box(W,H,tw,tf,30);study(&m,layers,1,true);LabFemMesh a={0},b={0};CHECK(!mesh(&m,&a).code);CHECK(!mesh(&m,&b).code);
 CHECK(a.hash==b.hash&&a.node_count==b.node_count&&a.element_count==b.element_count);                       /* deterministic */
 double area=(W*H-(W-2*tw)*(H-2*tf))*1e-6,expected=area*30e-3;CHECK(fabs(total_volume(&a)/expected-1)<1e-9);   /* conforming: the tetrahedra fill the section exactly */
 LabFemQuality q;CHECK(!lab_fem_mesh_quality(&a,&q).code);
 /* orthoschemes: every dihedral angle is at most 90 degrees; the quality rule of Phase 23G: scaled Jacobian >= 0.2 within 2 t_max of every classification line, >= 0.02 everywhere */
 double lines[6*40];size_t nl=box_lines(W,H,tw,tf,lines);LabQualityNear n;CHECK(!lab_structural_quality_near(&a,lines,nl,2*fmax(tw,tf)*1e-3,0.2,0.02,&n).code);
 printf("   quality: dihedral %.2f..%.2f aspect max %.2f scaled Jacobian min %.4f (near the lines %.4f over %zu elements), %zu tetrahedra\n",q.minimum_dihedral,q.maximum_dihedral,q.maximum_aspect,q.minimum_jacobian,n.minimum_near,n.near_elements,q.elements);
 CHECK(q.maximum_dihedral<=90+1e-6&&q.minimum_dihedral>=5&&q.minimum_jacobian>=0.02&&n.near_elements>0&&n.below_near==0&&n.below_far==0);
 /* layers across the thickness: nodes at mid-width of the lower flange */
 double zs[64];size_t nz=0;
 for(size_t i=0;i<a.node_count;i++){double z=a.nodes[i].z;if(a.nodes[i].x<1e-9&&z>=-H*5e-4-1e-9&&z<=-H*5e-4+tf*1e-3+1e-9){size_t j=0;while(j<nz&&fabs(zs[j]-z)>1e-9)j++;if(j==nz&&nz<64)zs[nz++]=z;}}
 CHECK(nz==layers+1);                                                                                           /* the lower flange has `layers` layers, whatever the grading along it */
 /* axial stations: a plane at the sleeve edge and the planes of the lines k t (k = 1, 3) of the thinnest wall on the free side */
 double planes[4096];size_t np=distinct_axial(&a,planes,4096);bool sleeve_plane=false;for(size_t i=0;i<np;i++)if(fabs(planes[i]-.010)<2e-7)sleeve_plane=true;CHECK(sleeve_plane);
 double tmin=fmin(tw,tf)*1e-3;
 for(unsigned k=1;k<=3;k+=2){bool found=false;for(size_t i=0;i<np;i++)if(fabs(planes[i]-(.010+k*tmin))<2e-7)found=true;CHECK(found);}
 if(equal_walls)for(size_t i=0;i<np;i++)if(planes[i]>.010-1e-9&&planes[i]<.010+5*tmin){   /* near zone: the cells of equal walls are in [0.75, 1.5] layer thicknesses */
  double delta=tmin/layers;size_t j=i+1;if(j<np){double cell=planes[j]-planes[i];CHECK(cell<=1.5*delta*(1+1e-9)&&cell>=0.75*delta*(1-1e-9));}}
 lab_fem_mesh_free(&a);lab_fem_mesh_free(&b);lab_editor_destroy(m.e);
}
static void ibeam_mesh(void){
 /* mesh only, no matrix: the solve estimate of this 306 k node quadratic mesh (5.1 GiB) exceeds the default budget of a 16 GB machine (half of the physical memory on non-Linux hosts),
    which is a statement about the host, not about the mesher; the explicit budget below is the one this check needs */
 lab_structural_set_memory_budget_mb(8192);
 Model m=model_ibeam(52,70,2.3,2.2,30);study(&m,4,2,true);LabFemMesh a={0};{LabResult r=mesh(&m,&a);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}CHECK(a.order==2);
 double area=(2*52*2.2+(70-4.4)*2.3)*1e-6;CHECK(fabs(total_volume(&a)/(area*30e-3)-1)<1e-9);
 LabFemQuality q;CHECK(!lab_fem_mesh_quality(&a,&q).code);CHECK(q.maximum_dihedral<=90+1e-6&&q.minimum_dihedral>=5);
 for(size_t i=0;i<a.element_count;i++)for(unsigned j=4;j<10;j++){ /* straight mid-edge nodes */
  static const unsigned edge[6][2]={{0,1},{1,2},{0,2},{0,3},{1,3},{2,3}};LabVec3 p=a.nodes[a.elements[i].node[edge[j-4][0]]],r=a.nodes[a.elements[i].node[edge[j-4][1]]],q2=a.nodes[a.elements[i].node[j]];
  CHECK(fabs(q2.x-.5*(p.x+r.x))<1e-12&&fabs(q2.y-.5*(p.y+r.y))<1e-12&&fabs(q2.z-.5*(p.z+r.z))<1e-12);}
 lab_fem_mesh_free(&a);lab_editor_destroy(m.e);lab_structural_set_memory_budget_mb(0);
}
static void similarity_and_loads(void){
 /* a ladder in layers: every size scales with the layer thickness, so the number of elements grows about as layers^3; the planes of a box load are meshed */
 size_t count[3];unsigned layers[3]={2,3,4};
 for(unsigned i=0;i<3;i++){Model m=model_box(25,51.4,1.4,1.4,30);study(&m,layers[i],1,false);
  apply(m.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=m.study,.region=m.region,.selector=4,.type=6,.tolerance=1e-6,.px=.025,.hx=.005+1e-7,.hy=1,.hz=1,.z=-1}});
  LabFemMesh a={0};CHECK(!mesh(&m,&a).code);count[i]=a.element_count;
  double planes[2048];size_t np=distinct_axial(&a,planes,2048);bool edge=false;for(size_t k=0;k<np;k++)if(fabs(planes[k]-.020)<2e-7)edge=true;CHECK(edge);  /* x = 20 mm: the pad starts */
  lab_fem_mesh_free(&a);lab_editor_destroy(m.e);}
 CHECK(count[1]>count[0]&&count[2]>count[1]);
 double growth=(double)count[2]/(double)count[0];CHECK(growth>4&&growth<14);                                         /* (4/2)^3 = 8 up to the integer rounding */
}
static void rejections(void){
 { /* a round section: no wall */
  LabEditor *e=lab_editor_create();command(e,"part.create Rod");command(e,"sketch.create 1 YZ Round");command(e,"sketch.circle 2 0 0 \"10 mm\"");command(e,"feature.extrude 2 \"20 mm\" Rod");
  Model m={e,0,0};study(&m,3,1,false);LabFemMesh a={0};LabResult r=mesh(&m,&a);CHECK(r.code==LAB_MESH_UNSUPPORTED&&strstr(r.message,"THIN_WALL_UNSUPPORTED"));lab_editor_destroy(e);}
 { /* a section with a cell that is long in both directions: a thick plate with a small hole is not a thin wall */
  LabEditor *e=lab_editor_create();command(e,"part.create Block");command(e,"sketch.create 1 YZ Block");command(e,"sketch.rect 2 0 0 \"100 mm\" \"100 mm\"");command(e,"sketch.rect 2 \"49 mm\" \"49 mm\" \"2 mm\" \"2 mm\"");command(e,"feature.extrude 2 \"20 mm\" Block");
  Model m={e,0,0};study(&m,3,1,false);LabFemMesh a={0};LabResult r=mesh(&m,&a);CHECK(r.code==LAB_MESH_UNSUPPORTED&&strstr(r.message,"two long sides"));lab_editor_destroy(e);}
 { /* validation: one layer is not allowed, and a growth below 1.05 either */
  Model m=model_box(25,51.4,1.4,1.4,30);study(&m,3,1,false);LabStructuralStudy s=*lab_structural_study(lab_project(m.e),m.study);
  s.thin_layers=1;LabResult r=lab_apply(m.e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=m.study,.structural_study=s});CHECK(r.code);
  s.thin_layers=3;s.thin_growth=1.01;r=lab_apply(m.e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=m.study,.structural_study=s});CHECK(r.code);lab_editor_destroy(m.e);}
}
static void budget_and_persistence(void){
 Model m=model_box(25,51.4,1.4,1.4,30);study(&m,6,2,false);
 /* the same 3 layers fit a generous budget; an explicit tiny budget refuses before anything is allocated, with a message that names the numbers */
 lab_structural_set_memory_budget_mb(1);LabFemMesh a={0};LabResult r=mesh(&m,&a);CHECK(r.code==LAB_OOM&&strstr(r.message,"MEMORY_BUDGET_EXCEEDED")&&strstr(r.message,"GiB"));
 lab_structural_set_memory_budget_mb(0);
 LabSolveBudget info;double b=lab_structural_memory_budget(&info);CHECK(b>0&&info.available_bytes>0&&b<=info.available_bytes);
 lab_structural_set_memory_budget_mb(2048);b=lab_structural_memory_budget(&info);CHECK(fabs(b-2048.0*1048576.0)<1&&!strcmp(info.source,"api"));
 CHECK(lab_structural_estimate_bytes(100000,60000,25000000,3)>lab_structural_estimate_bytes(50000,30000,12000000,3));
 CHECK(!lab_structural_check_budget(1000,4000,500000,3,&info).code&&info.estimate_bytes>0);
 CHECK(lab_structural_check_budget(100000000,4000,500000,3,&info).code==LAB_OOM);                                  /* sanity cap */
 lab_structural_set_memory_budget_mb(0);
 /* the thin-wall controls survive a save and a load */
 LabStructuralStudy s=*lab_structural_study(lab_project(m.e),m.study);s.thin_layers=4;s.thin_growth=1.25;s.thin_min=1.5;s.thin_max=8;s.thin_flat_axial=2;s.thin_flat_plane=1;
 apply(m.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=m.study,.structural_study=s});
 CHECK(!lab_save(m.e,"build/thin-wall-roundtrip.lab").code);LabEditor *copy=lab_editor_create();CHECK(!lab_load(copy,"build/thin-wall-roundtrip.lab").code);
 const LabStructuralStudy *t=lab_structural_study(lab_project(copy),m.study);CHECK(t&&t->thin_layers==4&&t->thin_growth==1.25&&t->thin_min==1.5&&t->thin_max==8&&t->thin_flat_axial==2&&t->thin_flat_plane==1);
 lab_editor_destroy(copy);lab_editor_destroy(m.e);
}
static void solve_budget(void){
 /* the solve itself is gated before the matrix is allocated (the exact pattern of the mesh): the legacy sweep mesh has no pre-check, so this reaches the solver */
 Model m=model_box(25,51.4,1.4,1.4,30);study(&m,0,1,false);
 apply(m.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=m.study,.region=m.region,.selector=1,.axis=0,.coordinate=0,.mask=7,.tolerance=1e-9}});
 apply(m.e,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=m.study,.region=m.region,.selector=1,.axis=0,.coordinate=.03,.type=1,.tolerance=1e-9,.z=-1e6}});
 LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;
 lab_structural_set_memory_budget_mb(1);LabResult st=lab_structural_solve(lab_project(m.e),cad,m.study,NULL,&r);
 CHECK(st.code==LAB_OOM&&strstr(st.message,"MEMORY_BUDGET_EXCEEDED")&&!r);
 lab_structural_set_memory_budget_mb(0);setenv("LAB_SOLVE_MEMORY_MB","16384",1);st=lab_structural_solve(lab_project(m.e),cad,m.study,NULL,&r);unsetenv("LAB_SOLVE_MEMORY_MB");CHECK(!st.code&&r);
 CHECK(r->diagnostics.nonzeros>0&&lab_structural_estimate_bytes(r->mesh.node_count,r->mesh.element_count,r->diagnostics.nonzeros,3)<lab_structural_memory_budget(NULL));
 /* Phase 24A: the budget a result reports is the one in force when the solve started, frozen with the result. test_nonlinear_agent failed on the DGX about two times out of three because
    structural.result.summary recomputed it from MemAvailable at every call, so the summary of an immutable result differed from the solve response of a moment before. */
 CHECK(r->memory_budget_bytes==16384.0*1048576.0);lab_structural_set_memory_budget_mb(123);CHECK(r->memory_budget_bytes==16384.0*1048576.0);lab_structural_set_memory_budget_mb(0);
 lab_structural_result_destroy(r);lab_cad_cache_destroy(cad);lab_editor_destroy(m.e);
}
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);
 box_mesh(25,51.4,1.4,1.4,3,true);box_mesh(25,51.4,1.4,1.4,6,true);box_mesh(25.6,59.5,1.465,2.111,4,false);box_mesh(25.6,59.5,1.465,2.111,2,false);
 ibeam_mesh();similarity_and_loads();rejections();budget_and_persistence();solve_budget();
 puts("PASS thin wall: conforming tensor-grid sweep (volume exact, deterministic), orthoscheme quality (dihedral <= 90, >= 5), layers across the wall, exact stations next to the sleeve and the load planes, near-zone cell window, scaled Jacobian >= 0.2 near the lines and >= 0.02 everywhere, T10 straight edges, rejections, controls validated and persisted, memory budget refuses explicitly (at the mesh and at the solve)");
 return 0;
}
