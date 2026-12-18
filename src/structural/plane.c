#include "lab/structural_metrics.h"
#include "internal.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Phase 23G-B/C: traction components on a conforming mesh plane from the NODAL FORCES of the elements on its + side, and the element quality near the classification lines.

   Nodal forces. The internal force of a T10 element at its node i is f_e,i = integral of B_i^T sigma dV, exact with the four-point rule (the stress is affine, B_i linear). For the
   elements on the + side of a mesh plane x . t1 = c the force on a node of the plane is, by virtual work with the test function N_i,
       f_i = - integral over the plane of N_i (sigma t1) dS + (the integral of N_i div sigma_h over the element, the discrete equilibrium defect),
   so the weighted sums  W0 = sum psi_i f_i  and  W1 = sum psi_i xi_i f_i  are the weak traction moments of the virtual fields psi_h and (psi xi)_h (psi a tent in the coordinate s along
   the wall, xi the coordinate across the thickness from the mid-surface). The traction is sigma t1 = m + b (2 xi / t) in the strip; (m, b) solve the 2 x 2 system
       [ int psi_h     int psi_h (2 xi/t)   ] [m]   [W0]
       [ int (psi xi)_h  int (psi xi)_h (2 xi/t) ] [b] = [W1]           (integrals over the faces of the plane, exact: the shape functions of the 6-node face, a degree-4 rule),
   so that uniform tension, bending and shear that are affine on the plane are reproduced exactly. The sign: f is MINUS the traction, m = - solution. Sum over ALL plane nodes (psi = 1):
   the resultant of the traction, which equals sum over the nodes beyond the plane of (reaction + force) to round-off whatever the tolerance of the solver (K u = reaction + force). */

#define TRIANGLE_POINTS 6
static const double TRIANGLE_RULE[TRIANGLE_POINTS][4]={   /* barycentric (3) and weight (fraction of the area): degree 4 */
 {.445948490915965,.445948490915965,.108103018168070,.223381589678011},{.445948490915965,.108103018168070,.445948490915965,.223381589678011},{.108103018168070,.445948490915965,.445948490915965,.223381589678011},
 {.091576213509771,.091576213509771,.816847572980459,.109951743655322},{.091576213509771,.816847572980459,.091576213509771,.109951743655322},{.816847572980459,.091576213509771,.091576213509771,.109951743655322}};
static const unsigned EDGE_NODE[4][4]={{0,4,6,7},{4,0,5,8},{6,5,0,9},{7,8,9,0}};   /* T10 node between corners i and j */
static const unsigned MID_CORNERS[6][2]={{0,1},{1,2},{0,2},{0,3},{1,3},{2,3}};       /* the corners of T10 node 4 + k */

static double dot3(const double *a,const double *b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static void cross3(const double *a,const double *b,double *c){c[0]=a[1]*b[2]-a[2]*b[1];c[1]=a[2]*b[0]-a[0]*b[2];c[2]=a[0]*b[1]-a[1]*b[0];}
static double norm3(const double *a){return sqrt(dot3(a,a));}
static void unit3(const double *v,double *u){double n=norm3(v);for(unsigned i=0;i<3;i++)u[i]=v[i]/n;}
static double vm6(const double s[6]){return sqrt(.5*(pow(s[0]-s[1],2)+pow(s[1]-s[2],2)+pow(s[2]-s[0],2))+3*(s[3]*s[3]+s[4]*s[4]+s[5]*s[5]));}
static double coordinate(const LabVec3 *p,const double *dir){return p->x*dir[0]+p->y*dir[1]+p->z*dir[2];}

/* Internal nodal forces of a T10 element: f[node][component]. */
static LabResult element_forces(const LabStructuralResult *r,size_t e,double f[10][3]){
 const LabFemTet *t=r->mesh.elements+e;LabVec3 p[4];for(unsigned j=0;j<4;j++)p[j]=r->mesh.nodes[t->node[j]];
 const double high=.58541019662496845446,low=.13819660112501051518;double volume=0;
 memset(f,0,10*3*sizeof(double));
 for(unsigned ip=0;ip<4;ip++){
  double l[4]={low,low,low,low},shape[10],g[10][3];l[ip]=high;LabResult shaped=lab_fem_shape(p,2,l,shape,g,&volume);if(shaped.code)return shaped;
  const double *s=r->elements[e].integration_stress[ip];double w=volume/4;
  for(unsigned q=0;q<10;q++){
   f[q][0]+=w*(g[q][0]*s[0]+g[q][1]*s[3]+g[q][2]*s[5]);
   f[q][1]+=w*(g[q][1]*s[1]+g[q][0]*s[3]+g[q][2]*s[4]);
   f[q][2]+=w*(g[q][2]*s[2]+g[q][1]*s[4]+g[q][0]*s[5]);
  }
 }
 return lab_result(LAB_OK,r->study,"element forces");
}

/* The mesh plane nearest to `position` along `dir` within `search`: its coordinate c and the tolerance for "on the plane". */
static bool find_plane(const LabStructuralResult *r,const double dir[3],double position,double search,double *c,double *ptol){
 double lo=INFINITY,hi=-INFINITY,best=INFINITY;
 for(size_t i=0;i<r->mesh.node_count;i++){double s=coordinate(r->mesh.nodes+i,dir);lo=fmin(lo,s);hi=fmax(hi,s);if(fabs(s-position)<fabs(best-position))best=s;}
 if(!(hi>lo))return false;
 *ptol=1e-8*(hi-lo);*c=best;return fabs(best-position)<=search;
}

/* Tent of half-width w. */
static double tent(double s,double w){double a=fabs(s)/w;return a<1?1-a:0;}

/* Accumulate the nodal forces of the + elements at the nodes of the plane; force is a node_count array (zeroed by the caller). */
static LabResult accumulate_plane_forces(const LabStructuralResult *r,const double dir[3],double c,double ptol,double (*force)[3],size_t *plus_count,size_t *straddling){
 *plus_count=0;*straddling=0;
 for(size_t e=0;e<r->mesh.element_count;e++){
  const LabFemTet *t=r->mesh.elements+e;unsigned plus=0,minus=0,zero=0;bool on[4];
  for(unsigned j=0;j<4;j++){double d=coordinate(r->mesh.nodes+t->node[j],dir)-c;on[j]=fabs(d)<=ptol;if(d>ptol)plus++;else if(d<-ptol)minus++;else zero++;}
  if(plus&&minus){(*straddling)++;continue;}
  if(!plus||!zero)continue;
  (*plus_count)++;
  double f[10][3];LabResult forced=element_forces(r,e,f);if(forced.code)return forced;
  for(unsigned q=0;q<10;q++){
   bool plane_node=q<4?on[q]:(on[MID_CORNERS[q-4][0]]&&on[MID_CORNERS[q-4][1]]);
   if(plane_node){size_t n=t->node[q];for(unsigned k=0;k<3;k++)force[n][k]+=f[q][k];}
  }
 }
 return lab_result(LAB_OK,r->study,"plane forces");
}

LabResult lab_structural_plane_resultant(const LabStructuralResult *r,unsigned axis,double position,const double origin[3],LabPlaneResultant *out){
 if(!r||r->reduced||r->nonlinear||r->mode_count||r->mesh.order!=2||axis>2||!isfinite(position)||!origin||!out)return lab_result(LAB_INVALID,0,"plane resultant requires a linear T10 result, an axis 0..2, a finite position and an origin");
 memset(out,0,sizeof *out);
 double dir[3]={0,0,0};dir[axis]=1;double c,ptol;
 double lo=INFINITY,hi=-INFINITY;for(size_t i=0;i<r->mesh.node_count;i++){double s=coordinate(r->mesh.nodes+i,dir);lo=fmin(lo,s);hi=fmax(hi,s);}
 if(!(hi>lo))return lab_result(LAB_INVALID,r->study,"empty mesh");
 if(!find_plane(r,dir,position,1e-5*(hi-lo)+1e-12,&c,&ptol)){out->conforming=false;return lab_result(LAB_OK,r->study,"no mesh plane at that position");}
 double (*force)[3]=calloc(r->mesh.node_count,sizeof *force);if(!force)return lab_result(LAB_OOM,r->study,"plane forces");
 size_t plus=0,straddling=0;LabResult status=accumulate_plane_forces(r,dir,c,ptol,force,&plus,&straddling);
 if(status.code){free(force);return status;}
 out->plane=c;out->plus_elements=plus;out->straddling=straddling;out->conforming=straddling==0;
 for(size_t i=0;i<r->mesh.node_count;i++){
  double s=coordinate(r->mesh.nodes+i,dir)-c;double x[3]={r->mesh.nodes[i].x-origin[0],r->mesh.nodes[i].y-origin[1],r->mesh.nodes[i].z-origin[2]};
  if(fabs(s)<=ptol&&(force[i][0]!=0||force[i][1]!=0||force[i][2]!=0)){
   out->plane_nodes++;double m[3];cross3(x,force[i],m);
   for(unsigned k=0;k<3;k++){out->traction_force[k]-=force[i][k];out->traction_moment[k]-=m[k];}
  }else if(s>ptol){
   out->beyond_nodes++;
   double ku[3];for(unsigned k=0;k<3;k++){ku[k]=r->reaction[3*i+k]+r->force[3*i+k];out->reaction_beyond[k]+=r->reaction[3*i+k];out->applied_beyond[k]+=r->force[3*i+k];out->beyond_force[k]+=ku[k];}
   double m[3];cross3(x,ku,m);for(unsigned k=0;k<3;k++)out->beyond_moment[k]+=m[k];
  }
 }
 free(force);
 double fa=norm3(out->traction_force),fb=norm3(out->beyond_force),ma=norm3(out->traction_moment),mb=norm3(out->beyond_moment),df[3],dm[3];
 for(unsigned k=0;k<3;k++){df[k]=out->traction_force[k]-out->beyond_force[k];dm[k]=out->traction_moment[k]-out->beyond_moment[k];}
 out->identity_force=norm3(df)/fmax(fmax(fa,fb),1e-300);out->identity_moment=norm3(dm)/fmax(fmax(ma,mb),1e-300);
 return lab_result(LAB_OK,r->study,"plane resultant");
}

LabResult lab_structural_scl_nodal(const LabStructuralResult *r,const double start[3],const double end[3],const double axial[3],double half_width,LabSclNodal *out){
 if(!r||r->reduced||r->nonlinear||r->mode_count||r->mesh.order!=2||!start||!end||!axial||!out||!(half_width>0))return lab_result(LAB_INVALID,0,"nodal SCL requires a linear T10 result, a start/end/axial vector and a positive half-width");
 memset(out,0,sizeof *out);
 LabSclResult integration;LabResult base=lab_structural_scl(r,start,end,axial,0,&integration);if(base.code)return base;
 double d[3]={end[0]-start[0],end[1]-start[1],end[2]-start[2]},n[3],a[3];unit3(d,n);unit3(axial,a);
 double along=dot3(a,n),t1[3]={a[0]-along*n[0],a[1]-along*n[1],a[2]-along*n[2]},t2[3];unit3(t1,t1);cross3(n,t1,t2);
 double thickness=norm3(d),mid[3]={.5*(start[0]+end[0]),.5*(start[1]+end[1]),.5*(start[2]+end[2])};
 out->half_width=half_width;out->thickness=thickness;memcpy(out->integration_membrane,integration.membrane,sizeof out->integration_membrane);
 out->integration_membrane_vm=integration.membrane_vm;out->integration_membrane_bending_vm=integration.membrane_bending_vm;
 double c,ptol,position=dot3(mid,t1);
 if(!find_plane(r,t1,position,1e-3*thickness,&c,&ptol)){out->conforming=false;return lab_result(LAB_OK,r->study,"the line is not on a mesh plane");}
 out->plane=c;out->plane_offset=c-position;
 double (*force)[3]=calloc(r->mesh.node_count,sizeof *force);if(!force)return lab_result(LAB_OOM,r->study,"plane forces");
 size_t plus=0,straddling=0;LabResult status=accumulate_plane_forces(r,t1,c,ptol,force,&plus,&straddling);
 if(status.code){free(force);return status;}
 out->straddling=straddling;out->conforming=straddling==0&&plus>0;
 if(!out->conforming){free(force);return lab_result(LAB_OK,r->study,"the plane is not conforming");}
 /* strip weights of the plane nodes: tent in s along the wall, nodes within the thickness */
 const double half_t=.5*thickness*(1+1e-5);double W0[3]={0},W1[3]={0};
 #define NODE_COORDS(node,s,xi) do{LabVec3 q_=r->mesh.nodes[node];double v_[3]={q_.x-mid[0],q_.y-mid[1],q_.z-mid[2]};s=dot3(v_,t2);xi=dot3(v_,n);}while(0)
 for(size_t i=0;i<r->mesh.node_count;i++){
  if(force[i][0]==0&&force[i][1]==0&&force[i][2]==0)continue;
  double s,xi;NODE_COORDS(i,s,xi);if(fabs(xi)>half_t)continue;double psi=tent(s,half_width);if(psi<=0)continue;
  out->strip_nodes++;for(unsigned k=0;k<3;k++){W0[k]+=psi*force[i][k];W1[k]+=psi*xi*force[i][k];}
 }
 free(force);
 /* Gram integrals over the faces of the plane that belong to + elements */
 double G00=0,G01=0,G10=0,G11=0;const double scale=2/thickness;
 for(size_t e=0;e<r->mesh.element_count;e++){
  const LabFemTet *t=r->mesh.elements+e;bool on[4];unsigned plus=0,minus=0,zero=0;
  for(unsigned j=0;j<4;j++){double dd=coordinate(r->mesh.nodes+t->node[j],t1)-c;on[j]=fabs(dd)<=ptol;if(dd>ptol)plus++;else if(dd<-ptol)minus++;else zero++;}
  if(zero!=3||plus!=1||minus)continue;
  unsigned corner[3],m=0;for(unsigned j=0;j<4;j++)if(on[j])corner[m++]=j;
  /* the 6 nodes of the face: corners then the mid-edge nodes (01) (12) (02) */
  unsigned node[6]={t->node[corner[0]],t->node[corner[1]],t->node[corner[2]],t->node[EDGE_NODE[corner[0]][corner[1]]],t->node[EDGE_NODE[corner[1]][corner[2]]],t->node[EDGE_NODE[corner[0]][corner[2]]]};
  double psi[6],xi[6];bool any=false;
  for(unsigned k=0;k<6;k++){double s,x;NODE_COORDS(node[k],s,x);xi[k]=x;psi[k]=fabs(x)<=half_t?tent(s,half_width):0;if(psi[k]>0)any=true;}
  if(!any)continue;
  const LabVec3 *P0=r->mesh.nodes+node[0],*P1=r->mesh.nodes+node[1],*P2=r->mesh.nodes+node[2];
  double e1[3]={P1->x-P0->x,P1->y-P0->y,P1->z-P0->z},e2[3]={P2->x-P0->x,P2->y-P0->y,P2->z-P0->z},cr[3];cross3(e1,e2,cr);double area=.5*norm3(cr);
  for(unsigned q=0;q<TRIANGLE_POINTS;q++){
   double l0=TRIANGLE_RULE[q][0],l1=TRIANGLE_RULE[q][1],l2=TRIANGLE_RULE[q][2],w=TRIANGLE_RULE[q][3]*area;
   double N[6]={l0*(2*l0-1),l1*(2*l1-1),l2*(2*l2-1),4*l0*l1,4*l1*l2,4*l0*l2};
   double ph=0,pxh=0,xq=0;for(unsigned k=0;k<6;k++){ph+=psi[k]*N[k];pxh+=psi[k]*xi[k]*N[k];}
   /* xi is linear on the face: its value at the point from the corner values (the mid nodes are on the straight edges) */
   xq=l0*xi[0]+l1*xi[1]+l2*xi[2];
   G00+=w*ph;G01+=w*ph*scale*xq;G10+=w*pxh;G11+=w*pxh*scale*xq;
  }
 }
 #undef NODE_COORDS
 double det=G00*G11-G01*G10;
 if(!(fabs(det)>1e-12*fabs(G00*G11)+DBL_MIN)||!isfinite(det)){out->conforming=false;return lab_result(LAB_OK,r->study,"the strip does not span the thickness");}
 out->gram[0]=G00;out->gram[1]=G01;out->gram[2]=G10;out->gram[3]=G11;
 double m_g[3],b_g[3];                     /* global components of the traction sigma t1 = m + b (2 xi / t): minus the solution */
 for(unsigned k=0;k<3;k++){m_g[k]=-(G11*W0[k]-G01*W1[k])/det;b_g[k]=-(G00*W1[k]-G10*W0[k])/det;}
 out->traction_m[0]=dot3(m_g,t1);out->traction_m[1]=dot3(m_g,t2);out->traction_m[2]=dot3(m_g,n);
 out->traction_b[0]=dot3(b_g,t1);out->traction_b[1]=dot3(b_g,t2);out->traction_b[2]=dot3(b_g,n);
 /* the SCL tensors (t1t1, t2t2, nn, t1t2, t2n, nt1) with the traction components of the plane replaced */
 memcpy(out->membrane,integration.membrane,sizeof out->membrane);memcpy(out->bending,integration.bending,sizeof out->bending);
 out->membrane[0]=out->traction_m[0];out->membrane[3]=out->traction_m[1];out->membrane[5]=out->traction_m[2];
 out->bending[0]=out->traction_b[0];out->bending[3]=out->traction_b[1];out->bending[5]=0;     /* through-thickness shear: membrane-only, as in the integration */
 double lowface[6],highface[6];for(unsigned k=0;k<6;k++){lowface[k]=out->membrane[k]-out->bending[k];highface[k]=out->membrane[k]+out->bending[k];}
 out->membrane_vm=vm6(out->membrane);out->surface_vm[0]=vm6(lowface);out->surface_vm[1]=vm6(highface);out->membrane_bending_vm=fmax(out->surface_vm[0],out->surface_vm[1]);
 return lab_result(LAB_OK,r->study,"nodal SCL");
}

/* ------------------------------------------------------------------------------------------------------------------------- element quality near the lines */
static void sub3(const double *a,const double *b,double *c){for(unsigned i=0;i<3;i++)c[i]=a[i]-b[i];}
/* Squared distance between segments p1q1 and p2q2 (Ericson, Real-Time Collision Detection). */
static double segment_segment_sq(const double p1[3],const double q1[3],const double p2[3],const double q2[3]){
 double d1[3],d2[3],r[3];sub3(q1,p1,d1);sub3(q2,p2,d2);sub3(p1,p2,r);double a=dot3(d1,d1),e=dot3(d2,d2),f=dot3(d2,r),s,t;
 if(a<=1e-30&&e<=1e-30){return dot3(r,r);}
 if(a<=1e-30){s=0;t=f/e;t=t<0?0:t>1?1:t;}
 else{double c=dot3(d1,r);
  if(e<=1e-30){t=0;s=-c/a;s=s<0?0:s>1?1:s;}
  else{double b=dot3(d1,d2),denom=a*e-b*b;s=denom>1e-30?(b*f-c*e)/denom:0;s=s<0?0:s>1?1:s;t=(b*s+f)/e;
   if(t<0){t=0;s=-c/a;s=s<0?0:s>1?1:s;}else if(t>1){t=1;s=(b-c)/a;s=s<0?0:s>1?1:s;}}}
 double c1[3],c2[3];for(unsigned i=0;i<3;i++){c1[i]=p1[i]+d1[i]*s;c2[i]=p2[i]+d2[i]*t;}double dd[3];sub3(c1,c2,dd);return dot3(dd,dd);
}
static double point_triangle_sq(const double p[3],const double a[3],const double b[3],const double c[3]){   /* Ericson closest point on triangle */
 double ab[3],ac[3],ap[3];sub3(b,a,ab);sub3(c,a,ac);sub3(p,a,ap);
 double d1=dot3(ab,ap),d2=dot3(ac,ap);double q[3];
 #define RESULT(...) do{double v_[3]={__VA_ARGS__};double dd_[3];sub3(v_,p,dd_);return dot3(dd_,dd_);}while(0)
 if(d1<=0&&d2<=0)RESULT(a[0],a[1],a[2]);
 double bp[3];sub3(p,b,bp);double d3=dot3(ab,bp),d4=dot3(ac,bp);
 if(d3>=0&&d4<=d3)RESULT(b[0],b[1],b[2]);
 double vc=d1*d4-d3*d2;
 if(vc<=0&&d1>=0&&d3<=0){double v=d1/(d1-d3);RESULT(a[0]+v*ab[0],a[1]+v*ab[1],a[2]+v*ab[2]);}
 double cp[3];sub3(p,c,cp);double d5=dot3(ab,cp),d6=dot3(ac,cp);
 if(d6>=0&&d5<=d6)RESULT(c[0],c[1],c[2]);
 double vb=d5*d2-d1*d6;
 if(vb<=0&&d2>=0&&d6<=0){double w=d2/(d2-d6);RESULT(a[0]+w*ac[0],a[1]+w*ac[1],a[2]+w*ac[2]);}
 double va=d3*d6-d5*d4;
 if(va<=0&&(d4-d3)>=0&&(d5-d6)>=0){double w=(d4-d3)/((d4-d3)+(d5-d6));RESULT(b[0]+w*(c[0]-b[0]),b[1]+w*(c[1]-b[1]),b[2]+w*(c[2]-b[2]));}
 double denom=1/(va+vb+vc),v=vb*denom,w=vc*denom;for(unsigned i=0;i<3;i++)q[i]=a[i]+ab[i]*v+ac[i]*w;
 #undef RESULT
 double dd[3];sub3(q,p,dd);return dot3(dd,dd);
}
/* Does the segment pq pass through the triangle abc (Moller-Trumbore on the segment)? */
static bool segment_hits_triangle(const double p[3],const double q[3],const double a[3],const double b[3],const double c[3]){
 double dir[3],e1[3],e2[3],h[3],s[3],qv[3];sub3(q,p,dir);sub3(b,a,e1);sub3(c,a,e2);cross3(dir,e2,h);double det=dot3(e1,h);if(fabs(det)<1e-30)return false;
 double inv=1/det;sub3(p,a,s);double u=inv*dot3(s,h);if(u<0||u>1)return false;cross3(s,e1,qv);double v=inv*dot3(dir,qv);if(v<0||u+v>1)return false;
 double t=inv*dot3(e2,qv);return t>=0&&t<=1;
}
static bool point_in_tet(const double p[3],double v[4][3]){
 double a[3],b[3],c[3],d[3];sub3(v[1],v[0],a);sub3(v[2],v[0],b);sub3(v[3],v[0],c);sub3(p,v[0],d);
 double bc[3],ca[3],ab[3];cross3(b,c,bc);cross3(c,a,ca);cross3(a,b,ab);double det=dot3(a,bc);if(fabs(det)<1e-300)return false;
 double l1=dot3(d,bc)/det,l2=dot3(d,ca)/det,l3=dot3(d,ab)/det,l0=1-l1-l2-l3;return l0>=0&&l1>=0&&l2>=0&&l3>=0;
}
/* Distance between the segment ab and the tetrahedron v (0 when they touch or the segment crosses it). */
static double segment_tetra_distance(const double a[3],const double b[3],double v[4][3]){
 static const unsigned face[4][3]={{1,2,3},{0,3,2},{0,1,3},{0,2,1}},edge[6][2]={{0,1},{1,2},{0,2},{0,3},{1,3},{2,3}};
 if(point_in_tet(a,v)||point_in_tet(b,v))return 0;
 for(unsigned f=0;f<4;f++)if(segment_hits_triangle(a,b,v[face[f][0]],v[face[f][1]],v[face[f][2]]))return 0;
 double best=INFINITY;
 for(unsigned f=0;f<4;f++){best=fmin(best,point_triangle_sq(a,v[face[f][0]],v[face[f][1]],v[face[f][2]]));best=fmin(best,point_triangle_sq(b,v[face[f][0]],v[face[f][1]],v[face[f][2]]));}
 for(unsigned k=0;k<6;k++)best=fmin(best,segment_segment_sq(a,b,v[edge[k][0]],v[edge[k][1]]));
 return sqrt(best);
}
static double tet_scaled_jacobian(double v[4][3]){
 double best=1;
 for(unsigned c=0;c<4;c++){double e[3][3];unsigned k=0;for(unsigned w=0;w<4;w++)if(w!=c){sub3(v[w],v[c],e[k]);k++;}
  double bc[3];cross3(e[1],e[2],bc);double det=fabs(dot3(e[0],bc)),den=sqrt(dot3(e[0],e[0])*dot3(e[1],e[1])*dot3(e[2],e[2]));best=fmin(best,den>0?det/den:0);}
 return best;
}

LabResult lab_structural_quality_near(const LabFemMesh *m,const double *lines,size_t line_count,double radius,double near_threshold,double far_threshold,LabQualityNear *out){
 if(!m||!m->element_count||!out||(line_count&&!lines)||!(radius>=0)||line_count>4096)return lab_result(LAB_INVALID,0,"quality near the lines: a mesh, at most 4096 lines (start, end: six numbers) and a radius");
 memset(out,0,sizeof *out);out->minimum=1;out->minimum_near=1;out->worst_element=SIZE_MAX;out->worst_near_element=SIZE_MAX;
 for(size_t e=0;e<m->element_count;e++){
  double v[4][3];double lo[3]={INFINITY,INFINITY,INFINITY},hi[3]={-INFINITY,-INFINITY,-INFINITY};
  for(unsigned j=0;j<4;j++){const LabVec3 *p=m->nodes+m->elements[e].node[j];v[j][0]=p->x;v[j][1]=p->y;v[j][2]=p->z;for(unsigned c=0;c<3;c++){lo[c]=fmin(lo[c],v[j][c]);hi[c]=fmax(hi[c],v[j][c]);}}
  double sj=tet_scaled_jacobian(v);if(sj<out->minimum){out->minimum=sj;out->worst_element=e;}
  bool near=false;
  for(size_t k=0;k<line_count&&!near;k++){
   const double *a=lines+6*k,*b=a+3;bool outside=false;
   for(unsigned c=0;c<3;c++){double s0=fmin(a[c],b[c])-radius,s1=fmax(a[c],b[c])+radius;if(hi[c]<s0||lo[c]>s1)outside=true;}
   if(!outside&&segment_tetra_distance(a,b,v)<=radius)near=true;
  }
  if(near){out->near_elements++;if(sj<out->minimum_near){out->minimum_near=sj;out->worst_near_element=e;}if(sj<near_threshold)out->below_near++;}
  if(sj<far_threshold)out->below_far++;       /* the far threshold applies to every element: the near one is the stricter */
 }
 out->elements=m->element_count;
 return lab_result(LAB_OK,0,"quality near the lines");
}
