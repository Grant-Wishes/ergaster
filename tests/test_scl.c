/* Phase 23E-B: stress classification line (SCL) linearization of a solid result (src/structural/scl.c) against closed forms.
   Synthetic conforming T10-style meshes (a box cut into Kuhn tetrahedra) carry an AFFINE stress field sampled at the four
   quadrature points of every element, exactly what the solver stores, so the membrane / bending / equivalent stresses of a
   line are known analytically. */
#include "lab/structural_metrics.h"
#include "lab/boundary.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {double s0[6],g[3][6];double jump_x,jump[6];} Field;      /* sigma(x) = s0 + sum x_i g_i, plus `jump` added where x > jump_x (NAN: none) */
static void eval(const Field *f,const double x[3],double s[6]){for(unsigned k=0;k<6;k++)s[k]=f->s0[k]+x[0]*f->g[0][k]+x[1]*f->g[1][k]+x[2]*f->g[2][k];}
static LabStructuralResult *build(const Field *f,double lx,double ly,double lz,unsigned nx,unsigned ny,unsigned nz,unsigned order){
 LabStructuralResult *r=calloc(1,sizeof *r);size_t nodes=(size_t)(nx+1)*(ny+1)*(nz+1),elements=(size_t)nx*ny*nz*6;
 r->mesh=(LabFemMesh){.order=order,.nodes=calloc(nodes,sizeof(LabVec3)),.elements=calloc(elements,sizeof(LabFemTet)),.node_count=nodes,.element_count=elements};r->elements=calloc(elements,sizeof(LabFemElementResult));
#define NODE(i,j,k) ((size_t)(i)+(size_t)(nx+1)*((j)+(size_t)(ny+1)*(k)))
 for(unsigned k=0;k<=nz;k++)for(unsigned j=0;j<=ny;j++)for(unsigned i=0;i<=nx;i++)r->mesh.nodes[NODE(i,j,k)]=(LabVec3){lx*i/nx,ly*j/ny,lz*k/nz};
 static const unsigned perms[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};size_t e=0;
 for(unsigned k=0;k<nz;k++)for(unsigned j=0;j<ny;j++)for(unsigned i=0;i<nx;i++)for(unsigned p=0;p<6;p++,e++){
  unsigned c[3]={i,j,k},v[4][3];memcpy(v[0],c,sizeof c);
  for(unsigned s=0;s<3;s++){memcpy(v[s+1],v[s],sizeof c);v[s+1][perms[p][s]]++;}
  LabFemTet *t=r->mesh.elements+e;for(unsigned q=0;q<4;q++)t->node[q]=(uint32_t)NODE(v[q][0],v[q][1],v[q][2]);
  LabVec3 a=r->mesh.nodes[t->node[0]],b=lab_sub(r->mesh.nodes[t->node[1]],a),cc=lab_sub(r->mesh.nodes[t->node[2]],a),d=lab_sub(r->mesh.nodes[t->node[3]],a);
  if(lab_dot(b,lab_cross(cc,d))<0){uint32_t tmp=t->node[0];t->node[0]=t->node[1];t->node[1]=tmp;}
  const double high=.58541019662496845446,low=.13819660112501051518;LabVec3 vx[4];for(unsigned q=0;q<4;q++)vx[q]=r->mesh.nodes[t->node[q]];
  LabVec3 centroid={0,0,0};for(unsigned q=0;q<4;q++)centroid=lab_add(centroid,lab_mul(vx[q],.25));
  for(unsigned ip=0;ip<4;ip++){
   double l[4]={low,low,low,low};l[ip]=high;double x[3]={0,0,0};for(unsigned q=0;q<4;q++){x[0]+=l[q]*vx[q].x;x[1]+=l[q]*vx[q].y;x[2]+=l[q]*vx[q].z;}
   eval(f,x,r->elements[e].integration_stress[ip]);
   if(!isnan(f->jump_x)&&centroid.x>f->jump_x)for(unsigned q=0;q<6;q++)r->elements[e].integration_stress[ip][q]+=f->jump[q];
  }
  double c0[3]={centroid.x,centroid.y,centroid.z};eval(f,c0,r->elements[e].stress);if(!isnan(f->jump_x)&&centroid.x>f->jump_x)for(unsigned q=0;q<6;q++)r->elements[e].stress[q]+=f->jump[q];
 }
 return r;
}
static void destroy(LabStructuralResult *r){free(r->mesh.nodes);free(r->mesh.elements);free(r->elements);free(r);}
static double vm(const double s[6]){return sqrt(.5*(pow(s[0]-s[1],2)+pow(s[1]-s[2],2)+pow(s[2]-s[0],2))+3*(s[3]*s[3]+s[4]*s[4]+s[5]*s[5]));}
#define NEAR(a,b,tol) do{double _a=(a),_b=(b);if(!(fabs(_a-_b)<=(tol))){fprintf(stderr,"%s:%d: %s = %.17g, %s = %.17g\n",__FILE__,__LINE__,#a,_a,#b,_b);abort();}}while(0)
int main(void){
 const double t=.01;                                                    /* wall thickness (m) */
 const double ax[3]={1,0,0},zdir[3]={0,0,1};
 const double start[3]={.0123,.0057,0},end[3]={.0123,.0057,t};
 /* 1. Uniform tension along the axis: membrane exact, no bending. */
 {Field f={.s0={100e6,0,0,0,0,0},.jump_x=NAN};LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSclResult s;assert(!lab_structural_scl(r,start,end,ax,0,&s).code);
  NEAR(s.membrane[0],100e6,1e-6);NEAR(s.membrane_vm,100e6,1e-6);for(unsigned k=0;k<6;k++)NEAR(s.bending[k],0,1e-6);NEAR(s.membrane_bending_vm,100e6,1e-6);NEAR(s.coverage,1,1e-12);
  printf("uniform tension: membrane %.9g Pa (exact 1e8), bending %.2e, %u pieces over %u elements\n",s.membrane[0],s.bending[0],s.pieces,s.elements_crossed);destroy(r);}
 /* 2. Pure bending: sigma_xx = B (2 s - 1) through the thickness (s along z): membrane 0, bending B, faces -B / +B. */
 {double B=80e6;Field f={.s0={-B,0,0,0,0,0},.g={{0},{0},{2*B/t,0,0,0,0,0}},.jump_x=NAN};
  LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSclResult s;assert(!lab_structural_scl(r,start,end,ax,0,&s).code);
  NEAR(s.membrane[0],0,1e-4);NEAR(s.bending[0],B,1e-4);NEAR(s.surface_vm[0],B,1e-4);NEAR(s.surface_vm[1],B,1e-4);NEAR(s.membrane_vm,0,1e-4);NEAR(s.peak_difference,0,1e-3);NEAR(s.peak_tensor,0,1e-3);
  printf("pure bending: sigma_b %.9g Pa (exact 8e7), membrane %.2e, peak %.2e\n",s.bending[0],s.membrane[0],s.peak_tensor);destroy(r);}
 /* 3. Combined membrane + bending + in-plane shear; through-thickness components are membrane-only. */
 {double M=60e6,B=40e6,Y=10e6,T=20e6,Zn=30e6,Zb=12e6,Q=7e6;
  Field f={.s0={M-B,Y-.5*B,Zn-Zb,T-.3*B,Q,0},.g={{0},{0},{(2*B)/t,(B)/t,(2*Zb)/t,.6*B/t,0,0}},.jump_x=NAN};
  LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSclResult s;assert(!lab_structural_scl(r,start,end,ax,0,&s).code);
  /* wall frame: t1 = x, t2 = n x t1 = z x x = y, n = z: (xx, yy, zz, xy, yz, zx) = (t1t1, t2t2, nn, t1t2, t2n, nt1) */
  NEAR(s.membrane[0],M,1e-3);NEAR(s.membrane[1],Y,1e-3);NEAR(s.membrane[2],Zn,1e-3);NEAR(s.membrane[3],T,1e-3);NEAR(s.membrane[4],Q,1e-3);
  NEAR(s.bending[0],B,1e-3);NEAR(s.bending[1],.5*B,1e-3);NEAR(s.bending[3],.3*B,1e-3);
  NEAR(s.bending[2],0,1e-9);NEAR(s.bending[4],0,1e-9);NEAR(s.bending[5],0,1e-9);                                        /* membrane-only components */
  NEAR(s.bending_all6[2],Zb,1e-3);                                                                                   /* the diagnostic variant keeps them */
  double plus[6],minus[6];for(unsigned k=0;k<6;k++){plus[k]=s.membrane[k]+s.bending[k];minus[k]=s.membrane[k]-s.bending[k];}
  NEAR(s.membrane_bending_vm,fmax(vm(plus),vm(minus)),1e-3);NEAR(s.membrane_vm,vm(s.membrane),1e-3);
  printf("combined: membrane vm %.9g, membrane+bending vm %.9g, six-component variant %.9g\n",s.membrane_vm,s.membrane_bending_vm,s.membrane_bending_all6_vm);destroy(r);}
 /* 4. Frame invariance: the same physical stress state and a line rotated about z by 37 degrees gives the same equivalent stresses. */
 {double ang=37*3.14159265358979323846/180,c=cos(ang),sn=sin(ang);double B=50e6;
  Field f={.s0={40e6-B,15e6,0,8e6,0,0},.g={{0},{0},{2*B/t,0,0,0,0,0}},.jump_x=NAN};     /* sigma_xx varies with z */
  LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSclResult a,b;
  assert(!lab_structural_scl(r,start,end,ax,0,&a).code);
  /* a second field = the first one expressed in axes rotated about z: same physics, tilted line direction in the xy plane cannot be a through-thickness line here;
     rotate the AXIAL direction instead: in-plane components then mix, vm of membrane and of membrane+bending is unchanged. */
  double rot[3]={c,sn,0};assert(!lab_structural_scl(r,start,end,rot,0,&b).code);
  NEAR(a.membrane_vm,b.membrane_vm,1e-3);NEAR(a.membrane_bending_vm,b.membrane_bending_vm,1e-3);NEAR(a.peak_tensor,b.peak_tensor,1e-3);
  printf("frame invariance: vm(membrane) %.9g vs %.9g, vm(m+b) %.9g vs %.9g\n",a.membrane_vm,b.membrane_vm,a.membrane_bending_vm,b.membrane_bending_vm);destroy(r);}
 /* 5. A line exactly on a mesh face and through an edge/vertex of the grid: the same result as a line shifted by a vanishing amount. */
 {double B=70e6;Field f={.s0={10e6-B,0,0,0,0,0},.g={{0},{0},{2*B/t,0,0,0,0,0}},.jump_x=NAN};LabStructuralResult *r=build(&f,.05,.02,t,5,4,2,2);LabSclResult exact,shifted;
  const double on_face[3]={.02,.005,0},on_face_end[3]={.02,.005,t};             /* x = 2 dx and y = dy: a grid line */
  assert(!lab_structural_scl(r,on_face,on_face_end,ax,0,&exact).code);
  const double off[3]={.02+1e-7,.005+1e-7,0},off_end[3]={.02+1e-7,.005+1e-7,t};assert(!lab_structural_scl(r,off,off_end,ax,0,&shifted).code);
  NEAR(exact.coverage,1,1e-12);NEAR(exact.membrane[0],shifted.membrane[0],1e-2);NEAR(exact.bending[0],shifted.bending[0],1e-2);NEAR(exact.membrane[0],10e6,1e-3);NEAR(exact.bending[0],B,1e-3);
  printf("line on a grid edge: coverage %.15f, %u pieces over %u elements, membrane %.9g bending %.9g\n",exact.coverage,exact.pieces,exact.elements_crossed,exact.membrane[0],exact.bending[0]);destroy(r);}
 /* 6. Discontinuous field on a shared face: the side AWAY from the discontinuity (the axial direction) owns the line. */
 {Field f={.s0={1e6,0,0,0,0,0},.jump_x=.02,.jump={2e6,0,0,0,0,0}};LabStructuralResult *r=build(&f,.05,.02,t,5,2,2,2);LabSclResult plus,minus;
  const double on[3]={.02,.0071,0},on_end[3]={.02,.0071,t},back[3]={-1,0,0};
  assert(!lab_structural_scl(r,on,on_end,ax,0,&plus).code&&!lab_structural_scl(r,on,on_end,back,0,&minus).code);
  printf("shared face: axial +x gives sigma %.9g, axial -x gives %.9g\n",plus.membrane[0],minus.membrane[0]);
  NEAR(plus.membrane[0],3e6,1e-3);NEAR(minus.membrane[0],1e6,1e-3);NEAR(plus.coverage,1,1e-12);NEAR(minus.coverage,1,1e-12);destroy(r);}
 /* 7. Independence of the number of sampling points: on the affine field Simpson reproduces the exact value for every count (2 to 256). */
 {double B=65e6;Field f={.s0={20e6-B,0,0,0,0,0},.g={{0},{0},{2*B/t,0,0,0,0,0}},.jump_x=NAN};LabStructuralResult *r=build(&f,.05,.02,t,5,3,3,2);
  LabSclResult e;assert(!lab_structural_scl(r,start,end,ax,0,&e).code);
  for(unsigned n=2;n<=256;n*=2){LabSclResult s;assert(!lab_structural_scl(r,start,end,ax,n,&s).code);NEAR(s.membrane[0],e.membrane[0],1e-6);NEAR(s.bending[0],e.bending[0],1e-6);}
  destroy(r);}
 /* 8. A line that leaves the solid is an error, never a silent partial integral. */
 {Field f={.s0={1e6,0,0,0,0,0},.jump_x=NAN};LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSclResult s;const double out0[3]={.01,.005,0},out1[3]={.01,.005,2*t};
  assert(lab_structural_scl(r,out0,out1,ax,0,&s).code==LAB_REFERENCE_MISSING);
  const double bad0[3]={0,0,0};assert(lab_structural_scl(r,bad0,bad0,ax,0,&s).code==LAB_INVALID);assert(lab_structural_scl(r,start,end,zdir,0,&s).code==LAB_INVALID);assert(lab_structural_scl(r,start,end,ax,3,&s).code==LAB_INVALID);
  assert(!lab_boundary_cut_owner(r,0,(LabVec3){.01,.005,t/2}));destroy(r);}
 /* 11. Local element size (Phase 23F): the longest corner edge among the tetrahedra the line crosses and those with a corner within one thickness of it. The Kuhn mesh
    of 5 x 3 x 2 cells of 10 x 6.67 x 5 mm has a body diagonal of sqrt(10^2 + 6.67^2 + 5^2) = 13.4 mm as its longest edge; refining halves it. */
 {Field f={.s0={100e6,0,0,0,0,0},.jump_x=NAN};
  LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSclResult s;assert(!lab_structural_scl(r,start,end,ax,0,&s).code);
  NEAR(s.local_size,sqrt(.01*.01+(.02/3)*(.02/3)+.005*.005),1e-9);assert(s.local_elements>=s.elements_crossed&&s.local_elements<r->mesh.element_count);
  LabStructuralResult *fine=build(&f,.05,.02,t,10,6,4,2);LabSclResult q;assert(!lab_structural_scl(fine,start,end,ax,0,&q).code);
  NEAR(q.local_size,.5*s.local_size,1e-9);assert(q.local_size<s.local_size);
  printf("local size: %.4f mm on the coarse mesh, %.4f mm on the refined mesh (%u / %u elements near the line)\n",s.local_size*1e3,q.local_size*1e3,s.local_elements,q.local_elements);destroy(fine);destroy(r);}
 /* 12. Section resultants (Phase 23F-A5): the stress integral over a complete plane x = c. Uniform tension sigma_xx = 100 MPa over the 20 x 10 mm section: force
    sigma A in x, no moment about the centroid; a linear bending field sigma_xx = B (2 z / t - 1): zero force and the moment about y of B b t^2 / 6, exactly. */
 {const double b=.02,lx=.05;Field f={.s0={100e6,0,0,0,0,0},.jump_x=NAN};LabStructuralResult *r=build(&f,lx,b,t,5,3,2,2);LabSectionResultant sr;const double o[3]={0,b/2,t/2};
  assert(!lab_structural_section_resultant(r,0,.0213,o,&sr).code);NEAR(sr.force[0],100e6*b*t,1e-3);NEAR(sr.force[1],0,1e-3);NEAR(sr.force[2],0,1e-3);NEAR(sr.area,b*t,1e-12);
  NEAR(sr.moment[0],0,1e-3);NEAR(sr.moment[1],0,1e-3);NEAR(sr.moment[2],0,1e-3);
  printf("section: uniform tension force %.6f kN (exact %.6f), area %.9f m2 over %u elements\n",sr.force[0]/1e3,100e6*b*t/1e3,sr.area,sr.elements);destroy(r);}
 {const double b=.02,B=80e6;Field f={.s0={-B,0,0,0,0,0},.g={{0},{0},{2*B/t,0,0,0,0,0}},.jump_x=NAN};LabStructuralResult *r=build(&f,.05,b,t,5,3,2,2);LabSectionResultant sr;const double o[3]={0,b/2,t/2};
  assert(!lab_structural_section_resultant(r,0,.0213,o,&sr).code);NEAR(sr.force[0],0,1e-3);
  /* sigma_xx = B (2 z / t - 1): the moment of the traction (t_x = sigma_xx) about y through the middle of the section is  integral (z - t/2) sigma_xx dA = B b t^2 / 6 */
  NEAR(sr.moment[1],B*b*t*t/6,1e-3);NEAR(sr.moment[0],0,1e-3);NEAR(sr.moment[2],0,1e-3);
  /* a plane that is a mesh plane (x = 20 mm = 2 cells) belongs to the elements on its + side: the same resultant, the area counted once */
  LabSectionResultant on;assert(!lab_structural_section_resultant(r,0,.02,o,&on).code);NEAR(on.force[0],0,1e-3);NEAR(on.area,b*t,1e-12);NEAR(on.moment[1],B*b*t*t/6,1e-3);
  assert(lab_structural_section_resultant(r,0,.2,o,&sr).code==LAB_INVALID&&lab_structural_section_resultant(r,3,.01,o,&sr).code==LAB_INVALID);
  printf("section: pure bending moment %.6f Nm (exact %.6f), on a mesh plane %.6f Nm\n",sr.moment[1],B*b*t*t/6,on.moment[1]);destroy(r);}
 /* a shear traction: sigma_xz = 5 MPa gives the force 5 MPa A in z; sigma_xy gives y */
 {Field f={.s0={0,0,0,3e6,0,5e6},.jump_x=NAN};LabStructuralResult *r=build(&f,.05,.02,t,5,3,2,2);LabSectionResultant sr;const double o[3]={0,.01,t/2};
  assert(!lab_structural_section_resultant(r,0,.0301,o,&sr).code);NEAR(sr.force[1],3e6*.02*t,1e-3);NEAR(sr.force[2],5e6*.02*t,1e-3);NEAR(sr.force[0],0,1e-3);destroy(r);}
 puts("SCL linearization (exact piecewise integration, in-plane bending, frame invariance, shared faces, Simpson convergence, rejection): PASS");return 0;
}
