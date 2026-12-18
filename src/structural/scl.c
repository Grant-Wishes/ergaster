#include "lab/structural_metrics.h"
#include "lab/boundary.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Stress classification line (SCL) linearization of a solid (T4/T10) result through a wall thickness.
   Method (docs/AUTODESIGN_CERTIFICATION_POLICY.md, "Local linearized stress"):
   - the stress of a T10 element is AFFINE (determined by its four quadrature values; a T4 element is constant), so the
     integrals along a straight line are computed EXACTLY piece by piece: the segment is clipped against every tetrahedron,
     the breakpoints are merged, every sub-interval is assigned to ONE element (a face shared by two elements never counts
     twice) and integrated with the two-point Gauss rule, which is exact for the quadratic integrand of the bending moment;
   - membrane = mean of all six components; bending = linear part with the same moment, for the IN-PLANE components of the
     wall frame (t1t1, t2t2, t1t2) only: the through-thickness components (nn, t2n, nt1) have no moment resultant in shell
     theory and are membrane-only; the six-component variant is reported as a diagnostic and never used for a verdict;
   - sigma_lin(s) = membrane + bending * (2 s - 1), s = 0 at `start`, 1 at `end`. */

#define CLIP_TOL 1e-9        /* barycentric tolerance (as the point sampler of linearize.c) */
#define BREAK_TOL 1e-10      /* breakpoints closer than this (fraction of the segment) are the same breakpoint */
#define COVER_TOL 1e-9

static double vm6(const double s[6]){return sqrt(.5*(pow(s[0]-s[1],2)+pow(s[1]-s[2],2)+pow(s[2]-s[0],2))+3*(s[3]*s[3]+s[4]*s[4]+s[5]*s[5]));}
static void unit3(const double *v,double *u){double n=sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);for(unsigned i=0;i<3;i++)u[i]=v[i]/n;}
static double dot3(const double *a,const double *b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static void cross3(const double *a,const double *b,double *c){c[0]=a[1]*b[2]-a[2]*b[1];c[1]=a[2]*b[0]-a[0]*b[2];c[2]=a[0]*b[1]-a[1]*b[0];}

/* Rotate a symmetric tensor stored (xx,yy,zz,xy,yz,zx) into the frame whose axes are the rows of q (t1, t2, n): s' = q s q^T. */
static void rotate(const double q[3][3],const double s[6],double out[6]){
 double m[3][3]={{s[0],s[3],s[5]},{s[3],s[1],s[4]},{s[5],s[4],s[2]}},t[3][3]={{0}},r[3][3]={{0}};
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)t[i][j]+=q[i][k]*m[k][j];
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)r[i][j]+=t[i][k]*q[j][k];
 out[0]=r[0][0];out[1]=r[1][1];out[2]=r[2][2];out[3]=r[0][1];out[4]=r[1][2];out[5]=r[2][0];
}

typedef struct {
 size_t element;
 double alpha[4],beta[4];                                          /* barycentrics along the segment: alpha + s beta */
 double s0,s1;                                                     /* the part of the segment inside the element */
} Piece;

/* Barycentrics of a point in a tetrahedron (signed volume ratios); the same formulas as the point sampler. */
static void barycentrics(const LabStructuralResult *r,size_t e,const double q[3],double bary[4],double *det_out){
 const LabFemTet *t=r->mesh.elements+e;LabVec3 a=r->mesh.nodes[t->node[0]],b=lab_sub(r->mesh.nodes[t->node[1]],a),c=lab_sub(r->mesh.nodes[t->node[2]],a),d=lab_sub(r->mesh.nodes[t->node[3]],a),p=lab_sub((LabVec3){q[0],q[1],q[2]},a);
 double det=lab_dot(b,lab_cross(c,d));if(det_out)*det_out=det;
 bary[1]=lab_dot(p,lab_cross(c,d))/det;bary[2]=lab_dot(b,lab_cross(p,d))/det;bary[3]=lab_dot(b,lab_cross(c,p))/det;bary[0]=1-bary[1]-bary[2]-bary[3];
}
/* Affine stress field of an element at barycentrics l. */
static void element_stress(const LabStructuralResult *r,size_t e,const double l[4],double s[6]){
 const LabFemElementResult *v=r->elements+e;memset(s,0,6*sizeof(double));
 if(r->mesh.order!=2){memcpy(s,v->stress,6*sizeof(double));return;}
 const double delta=.44721359549995793928;
 for(unsigned j=0;j<4;j++){double w=.25+(l[j]-.25)/delta;for(unsigned k=0;k<6;k++)s[k]+=w*v->integration_stress[j][k];}
}

typedef struct {double s;size_t element;} Interval;

LabResult lab_structural_scl(const LabStructuralResult *r,const double start[3],const double end[3],const double axial[3],unsigned samples,LabSclResult *out){
 if(!r||r->reduced||r->nonlinear||r->mode_count||!start||!end||!axial||!out||(samples&&(samples<2||samples>4096||samples%2)))return lab_result(LAB_INVALID,0,"SCL linearization requires a linear solid result, a start/end/axial vector and 0 or an even 2..4096 sample count");
 for(unsigned i=0;i<3;i++)if(!isfinite(start[i])||!isfinite(end[i])||!isfinite(axial[i]))return lab_result(LAB_INVALID,r->study,"nonfinite SCL definition");
 double d[3]={end[0]-start[0],end[1]-start[1],end[2]-start[2]};double t=sqrt(dot3(d,d));
 if(!(t>1e-9))return lab_result(LAB_INVALID,r->study,"nonzero SCL thickness required");
 double n[3];unit3(d,n);
 /* Wall frame from the GEOMETRY of the line: n along the thickness, t1 the axial direction projected normal to n, t2 = n x t1. */
 double a[3];unit3(axial,a);double along=dot3(a,n),t1[3]={a[0]-along*n[0],a[1]-along*n[1],a[2]-along*n[2]};
 if(sqrt(dot3(t1,t1))<1e-6)return lab_result(LAB_INVALID,r->study,"the axial direction is parallel to the SCL");
 unit3(t1,t1);double t2[3];cross3(n,t1,t2);
 const double frame[3][3]={{t1[0],t1[1],t1[2]},{t2[0],t2[1],t2[2]},{n[0],n[1],n[2]}};
 LabSclResult v={.thickness=t,.method=samples?samples:0};memcpy(v.normal,n,sizeof n);memcpy(v.axial,t1,sizeof t1);memcpy(v.tangent,t2,sizeof t2);
 const size_t elements=r->mesh.element_count;
 /* Pieces of the segment: (s0,s1) per element (exact method) or the Simpson nodes (sampled method). */
 size_t capacity=64,count=0;Piece *pieces=malloc(capacity*sizeof *pieces);if(!pieces)return lab_result(LAB_OOM,r->study,"SCL pieces");
 double Mx[6]={0},Bx[6]={0};            /* global-frame membrane and bending integrals */
 double *pt_s=NULL,*pt_stress=NULL;size_t points=0,point_capacity=0;       /* stress at the ends of every integrated piece, for the peak */
 LabResult status=lab_result(LAB_OK,r->study,"SCL linearized");
#define PUSH_POINT(S,STRESS) do{ if(points==point_capacity){size_t nc=point_capacity?2*point_capacity:128;double *ns=realloc(pt_s,nc*sizeof(double)),*nt=realloc(pt_stress,6*nc*sizeof(double));if(!ns||!nt){pt_s=ns?ns:pt_s;pt_stress=nt?nt:pt_stress;status=lab_result(LAB_OOM,r->study,"SCL points");goto done;}pt_s=ns;pt_stress=nt;point_capacity=nc;} pt_s[points]=(S);memcpy(pt_stress+6*points,(STRESS),6*sizeof(double));points++; }while(0)
 if(samples){
  /* Composite Simpson on the first element that contains each node (diagnostic; the exact method is the production one). */
  for(unsigned i=0;i<=samples;i++){
   double s=(double)i/samples,w=(i==0||i==samples?1:i%2?4:2)/(3.0*samples),q[3]={start[0]+s*d[0],start[1]+s*d[1],start[2]+s*d[2]},stress[6];bool found=false;
   /* A node on a shared face belongs to the element that contains it after a vanishing shift along the axial direction. */
   double p[3]={q[0]+1e-6*t*t1[0]+1e-9*t*t2[0],q[1]+1e-6*t*t1[1]+1e-9*t*t2[1],q[2]+1e-6*t*t1[2]+1e-9*t*t2[2]};
   double best=-INFINITY;size_t owner=0;
   for(size_t e=0;e<elements;e++){double l[4],det;barycentrics(r,e,p,l,&det);if(!(fabs(det)>0))continue;double m=fmin(fmin(l[0],l[1]),fmin(l[2],l[3]));if(m>best){best=m;owner=e;}}
   if(best>=-CLIP_TOL){double l[4],det;barycentrics(r,owner,q,l,&det);element_stress(r,owner,l,stress);found=true;}
   if(!found){status=lab_result(LAB_REFERENCE_MISSING,r->study,"SCL leaves the solid");goto done;}
   for(unsigned k=0;k<6;k++){Mx[k]+=w*stress[k];Bx[k]+=6*w*(s-.5)*stress[k];}
   PUSH_POINT(s,stress);
  }
  v.pieces=samples;v.elements_crossed=0;v.coverage=1;
 }else{
  /* Clip the segment against every tetrahedron. */
  double lo[3],hi[3];for(unsigned i=0;i<3;i++){lo[i]=fmin(start[i],end[i]);hi[i]=fmax(start[i],end[i]);}
  for(size_t e=0;e<elements;e++){
   const LabFemTet *tet=r->mesh.elements+e;LabVec3 vtx[4]={r->mesh.nodes[tet->node[0]],r->mesh.nodes[tet->node[1]],r->mesh.nodes[tet->node[2]],r->mesh.nodes[tet->node[3]]};
   double blo[3]={INFINITY,INFINITY,INFINITY},bhi[3]={-INFINITY,-INFINITY,-INFINITY},size=0;
   for(unsigned j=0;j<4;j++){const double c[3]={vtx[j].x,vtx[j].y,vtx[j].z};for(unsigned i=0;i<3;i++){blo[i]=fmin(blo[i],c[i]);bhi[i]=fmax(bhi[i],c[i]);}}
   for(unsigned i=0;i<3;i++)size=fmax(size,bhi[i]-blo[i]);
   bool apart=false;for(unsigned i=0;i<3;i++)apart=apart||hi[i]<blo[i]-1e-6*size||lo[i]>bhi[i]+1e-6*size;if(apart)continue;
   double b0[4],b1[4],det;barycentrics(r,e,start,b0,&det);barycentrics(r,e,end,b1,NULL);if(!(fabs(det)>0))continue;
   double s0=0,s1=1;bool empty=false;
   for(unsigned j=0;j<4&&!empty;j++){
    double alpha=b0[j],beta=b1[j]-b0[j];                         /* lambda_j(s) = alpha + beta s >= -CLIP_TOL */
    if(fabs(beta)<1e-14){if(alpha<-CLIP_TOL)empty=true;}
    else if(beta>0)s0=fmax(s0,(-CLIP_TOL-alpha)/beta);
    else s1=fmin(s1,(-CLIP_TOL-alpha)/beta);
   }
   if(empty||!(s1-s0>BREAK_TOL))continue;
   if(count==capacity){capacity*=2;Piece *np=realloc(pieces,capacity*sizeof *pieces);if(!np){status=lab_result(LAB_OOM,r->study,"SCL pieces");goto done;}pieces=np;}
   pieces[count]=(Piece){.element=e,.s0=s0,.s1=s1};for(unsigned j=0;j<4;j++){pieces[count].alpha[j]=b0[j];pieces[count].beta[j]=b1[j]-b0[j];}count++;
  }
  /* Merge the breakpoints. */
  size_t nb=2*count+2;double *brk=malloc(nb*sizeof *brk);if(!brk){status=lab_result(LAB_OOM,r->study,"SCL breakpoints");goto done;}
  size_t m=0;brk[m++]=0;brk[m++]=1;for(size_t i=0;i<count;i++){brk[m++]=pieces[i].s0;brk[m++]=pieces[i].s1;}
  for(size_t i=1;i<m;i++){double x=brk[i];size_t j=i;while(j>0&&brk[j-1]>x){brk[j]=brk[j-1];j--;}brk[j]=x;}   /* insertion sort: m is small (a few pieces) */
  size_t u=0;for(size_t i=1;i<m;i++)if(brk[i]-brk[u]>BREAK_TOL)brk[++u]=brk[i];
  m=u+1;
  double covered=0;size_t crossed=0;unsigned char *used=count?calloc(count,1):NULL;if(count&&!used){free(brk);status=lab_result(LAB_OOM,r->study,"SCL ownership");goto done;}
  const double g=1/sqrt(3.0);
  for(size_t k=0;k+1<m;k++){
   double u0=brk[k],u1=brk[k+1],mid=.5*(u0+u1);
   /* Owner: among the elements covering the interval, the one that contains the midpoint after a vanishing shift away from the
      discontinuity (axial) and across the wall (t2): the largest minimum barycentric coordinate. */
   double p[3]={start[0]+mid*d[0]+1e-6*t*t1[0]+1e-9*t*t2[0],start[1]+mid*d[1]+1e-6*t*t1[1]+1e-9*t*t2[1],start[2]+mid*d[2]+1e-6*t*t1[2]+1e-9*t*t2[2]};
   double best=-INFINITY;size_t owner=SIZE_MAX;
   for(size_t i=0;i<count;i++){
    if(pieces[i].s0>u0+BREAK_TOL||pieces[i].s1<u1-BREAK_TOL)continue;
    double l[4],det;barycentrics(r,pieces[i].element,p,l,&det);double mn=fmin(fmin(l[0],l[1]),fmin(l[2],l[3]));
    if(mn>best){best=mn;owner=i;}
   }
   if(owner==SIZE_MAX){free(brk);free(used);status=lab_result(LAB_REFERENCE_MISSING,r->study,"SCL leaves the solid");goto done;}
   if(!used[owner]){used[owner]=1;crossed++;}
   const Piece *pc=pieces+owner;double len=u1-u0;covered+=len;
   for(unsigned gp=0;gp<2;gp++){
    double s=mid+(gp?g:-g)*.5*len,l[4],stress[6];
    for(unsigned j=0;j<4;j++)l[j]=pc->alpha[j]+s*pc->beta[j];
    element_stress(r,pc->element,l,stress);
    double w=.5*len;
    for(unsigned q=0;q<6;q++){Mx[q]+=w*stress[q];Bx[q]+=6*w*(s-.5)*stress[q];}
   }
   for(unsigned side=0;side<2;side++){
    double s=side?u1:u0,l[4],stress[6];for(unsigned j=0;j<4;j++)l[j]=pc->alpha[j]+s*pc->beta[j];
    element_stress(r,pc->element,l,stress);PUSH_POINT(s,stress);
   }
   {double s=mid,l[4],stress[6];for(unsigned j=0;j<4;j++)l[j]=pc->alpha[j]+s*pc->beta[j];element_stress(r,pc->element,l,stress);PUSH_POINT(s,stress);}
   /* The piece may be CUT-owned (a tetrahedron that carries a node of the artificial boundary of a submodel). */
   {double c[3]={start[0]+mid*d[0],start[1]+mid*d[1],start[2]+mid*d[2]};if(lab_boundary_cut_owner(r,0,(LabVec3){c[0],c[1],c[2]}))v.cut_pieces++;}
  }
  free(brk);free(used);
  if(fabs(covered-1)>COVER_TOL){status=lab_result(LAB_REFERENCE_MISSING,r->study,"SCL leaves the solid: the elements do not cover the line");goto done;}
  v.pieces=(unsigned)(m-1);v.elements_crossed=(unsigned)crossed;v.coverage=covered;
 }
 /* Wall-frame tensors. */
 {
  double Mw[6],Bw[6];rotate(frame,Mx,Mw);rotate(frame,Bx,Bw);
  memcpy(v.bending_all6,Bw,sizeof Bw);
  memcpy(v.membrane,Mw,sizeof Mw);
  for(unsigned k=0;k<6;k++)v.bending[k]=(k==0||k==1||k==3)?Bw[k]:0;           /* in-plane components only: t1t1, t2t2, t1t2 */
  v.membrane_vm=vm6(Mw);
  double start_face[6],end_face[6],start6[6],end6[6];
  for(unsigned k=0;k<6;k++){start_face[k]=Mw[k]-v.bending[k];end_face[k]=Mw[k]+v.bending[k];start6[k]=Mw[k]-Bw[k];end6[k]=Mw[k]+Bw[k];}
  v.surface_vm[0]=vm6(start_face);v.surface_vm[1]=vm6(end_face);v.membrane_bending_vm=fmax(v.surface_vm[0],v.surface_vm[1]);
  v.membrane_bending_all6_vm=fmax(vm6(start6),vm6(end6));
  /* Peak: the part of the total stress that is neither membrane nor linear bending. Reported only. */
  v.peak_difference=-INFINITY;
  for(size_t i=0;i<points;i++){
   double total[6],lin[6],diff[6],sw=2*pt_s[i]-1;rotate(frame,pt_stress+6*i,total);
   for(unsigned k=0;k<6;k++){lin[k]=Mw[k]+v.bending[k]*sw;diff[k]=total[k]-lin[k];}
   double vt=vm6(total);v.total_vm_maximum=fmax(v.total_vm_maximum,vt);
   v.peak_difference=fmax(v.peak_difference,vt-vm6(lin));
   v.peak_tensor=fmax(v.peak_tensor,vm6(diff));
  }
  v.linearized_vm_maximum=v.membrane_bending_vm;
 }
 /* local element size (Phase 23F): tetrahedra crossed by the line or with a corner within one thickness of it */
 {
  double longest=0;unsigned near=0;unsigned char *mark=calloc(elements,1);
  if(mark){
   if(!samples)for(size_t k=0;k<count;k++)mark[pieces[k].element]=1;
   for(size_t e=0;e<elements;e++){
    const LabFemTet *tet=r->mesh.elements+e;LabVec3 corner[4];
    for(unsigned j=0;j<4&&!mark[e];j++){
     corner[j]=r->mesh.nodes[tet->node[j]];
     double w[3]={corner[j].x-start[0],corner[j].y-start[1],corner[j].z-start[2]},u=dot3(w,d)/(t*t);u=u<0?0:u>1?1:u;
     double dx=w[0]-u*d[0],dy=w[1]-u*d[1],dz=w[2]-u*d[2];if(dx*dx+dy*dy+dz*dz<=t*t)mark[e]=1;
    }
    if(!mark[e])continue;
    near++;for(unsigned j=0;j<4;j++)corner[j]=r->mesh.nodes[tet->node[j]];
    for(unsigned j=0;j<4;j++)for(unsigned k=j+1;k<4;k++){LabVec3 edge=lab_sub(corner[j],corner[k]);longest=fmax(longest,sqrt(lab_dot(edge,edge)));}
   }
   free(mark);
  }
  v.local_size=longest;v.local_elements=near;
 }
 *out=v;
done:
 free(pieces);free(pt_s);free(pt_stress);
 return status;
#undef PUSH_POINT
}

/* ------------------------------------------------------------------------------------------------------------------ section resultant (Phase 23F-A5) */
typedef struct {double p[3];double angle;} Corner;
static int compare_corner(const void *a,const void *b){double x=((const Corner*)a)->angle,y=((const Corner*)b)->angle;return x<y?-1:x>y;}
LabResult lab_structural_section_resultant(const LabStructuralResult *r,unsigned axis,double position,const double origin[3],LabSectionResultant *out){
 if(!r||r->reduced||r->nonlinear||r->mode_count||axis>2||!isfinite(position)||!origin||!out)return lab_result(LAB_INVALID,0,"section resultant requires a linear solid result, an axis 0..2, a finite position and an origin");
 double lo=INFINITY,hi=-INFINITY;for(size_t i=0;i<r->mesh.node_count;i++){double c=axis==0?r->mesh.nodes[i].x:axis==1?r->mesh.nodes[i].y:r->mesh.nodes[i].z;lo=fmin(lo,c);hi=fmax(hi,c);}
 if(!(hi>lo)||position<lo-1e-12||position>hi+1e-12)return lab_result(LAB_INVALID,r->study,"the section plane is outside the mesh");
 const double tol=1e-9*(hi-lo);const unsigned u=(axis+1)%3,v=(axis+2)%3;
 LabSectionResultant acc={0};
 for(size_t e=0;e<r->mesh.element_count;e++){
  const LabFemTet *tet=r->mesh.elements+e;double q[4][3],dist[4];int sign[4];unsigned plus=0,minus=0,zero=0;
  for(unsigned j=0;j<4;j++){LabVec3 n=r->mesh.nodes[tet->node[j]];q[j][0]=n.x;q[j][1]=n.y;q[j][2]=n.z;dist[j]=q[j][axis]-position;sign[j]=dist[j]>tol?1:dist[j]<-tol?-1:0;plus+=sign[j]>0;minus+=sign[j]<0;zero+=sign[j]==0;}
  if(plus==0&&zero<3)continue;
  if(minus==0&&zero<3)continue;
  if(zero==3&&minus==1)continue;                 /* a face in the plane belongs to the element on the + side */
  if(zero==3&&plus==0)continue;
  Corner pts[6];unsigned np=0;
  for(unsigned j=0;j<4;j++)if(sign[j]==0&&np<6){memcpy(pts[np].p,q[j],sizeof q[j]);np++;}
  for(unsigned j=0;j<4;j++)for(unsigned k=j+1;k<4;k++)if(sign[j]*sign[k]<0&&np<6){double s=dist[j]/(dist[j]-dist[k]);for(unsigned c=0;c<3;c++)pts[np].p[c]=q[j][c]+s*(q[k][c]-q[j][c]);pts[np].p[axis]=position;np++;}
  if(np<3)continue;
  double cu=0,cv=0;for(unsigned k=0;k<np;k++){cu+=pts[k].p[u];cv+=pts[k].p[v];}cu/=np;cv/=np;
  for(unsigned k=0;k<np;k++)pts[k].angle=atan2(pts[k].p[v]-cv,pts[k].p[u]-cu);
  qsort(pts,np,sizeof *pts,compare_corner);
  bool used=false;
  for(unsigned k=1;k+1<np;k++){
   const double *A=pts[0].p,*B=pts[k].p,*C=pts[k+1].p;
   double area=.5*fabs((B[u]-A[u])*(C[v]-A[v])-(C[u]-A[u])*(B[v]-A[v]));if(!(area>0))continue;
   const double *edge[3][2]={{A,B},{B,C},{C,A}};
   for(unsigned m=0;m<3;m++){
    double x[3];for(unsigned c=0;c<3;c++)x[c]=.5*(edge[m][0][c]+edge[m][1][c]);
    double bary[4],stress[6];barycentrics(r,e,x,bary,NULL);element_stress(r,e,bary,stress);
    const double S[3][3]={{stress[0],stress[3],stress[5]},{stress[3],stress[1],stress[4]},{stress[5],stress[4],stress[2]}};
    double t[3]={S[0][axis],S[1][axis],S[2][axis]},arm[3]={x[0]-origin[0],x[1]-origin[1],x[2]-origin[2]},w=area/3;
    for(unsigned c=0;c<3;c++)acc.force[c]+=w*t[c];
    acc.moment[0]+=w*(arm[1]*t[2]-arm[2]*t[1]);acc.moment[1]+=w*(arm[2]*t[0]-arm[0]*t[2]);acc.moment[2]+=w*(arm[0]*t[1]-arm[1]*t[0]);
   }
   acc.area+=area;used=true;
  }
  if(used)acc.elements++;
 }
 *out=acc;return lab_result(LAB_OK,r->study,"section resultant of the T10 stress");
}
