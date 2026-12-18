#include "mesh_internal.h"
#include "internal.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
/* Phase 23F-A1 / 23G-C: thin-wall sweep mesh for the local submodels (prismatic walls only).
   Section: a tensor grid over a rectilinear profile (box, I, channel; any axis-aligned polygon with holes). The distinct vertex coordinates cut the section
   into rectangular cells; a cell belongs to the section when its centre is inside the polygon (even-odd on all loops), so no side of the polygon crosses a
   cell and no node is hanging. Every interval of the grid is a THICKNESS (a wall thickness: `layers` equal layers, delta = t / layers) or LONG (along a wall); a cell
   with two LONG intervals would be a block, not a wall, and is refused. Every length scales with delta, so a ladder in `layers` is a family of similar meshes.
   Phase 23G quality rule (scaled Jacobian >= 0.2 in every tetrahedron within two thicknesses of a stress classification line, >= 0.02 elsewhere): the tetrahedra are
   the six orthoscheme (Kuhn) tetrahedra of a box cell, whose smallest scaled Jacobian is a function of the three sides of the cell only; with the thickness side 1 it
   is >= 0.21 when the other two sides are in [0.75, 1.5] (of the layer thickness of the wall) and ~0.05 at an aspect of 1:1.5:5. So:
    * along a wall the cells are UNIFORM, k `layers` of them with k = ceil(length / (min_factor t)) fixed by the geometry, i.e. in [min_factor/2, min_factor] delta (min_factor = 1.5): the
      meshes of a ladder in `layers` are EXACTLY similar there (the cell size is proportional to 1/layers), which makes the nominal size t / layers and the measured local size one coordinate;
    * along the axis the cells are ALSO in that window inside the NEAR ZONES (the free side of a plane of a support or a load over `flat_axial` thicknesses of the
      thickest wall, the sleeve side over `flat_plane`, half a thickness more each; the ends of the zones are forced stations), every segment between two forced stations being cut
      into k `layers` equal cells with k chosen by the geometry alone (the smallest k that makes acceptable tetrahedra with every cell of the section), again exactly similar;
      outside them the size grows by `growth` per cell up to `max_factor` delta (the far field: the aspect is limited by max_factor);
    * forced stations are the planes themselves and, on the free side, the planes of the classification lines, k t_i for k = 1, 3 and every distinct wall thickness t_i
      (thinnest first; a plane closer than 0.75 delta_max to a forced one would need a cell below the window and is not provided: the lines of that wall are then not on
      a mesh plane and the stress integral is the only variant).
   The cells are cut into two triangles each (always the diagonal that puts the right angle at the middle index) and extruded by the existing sweep (prism -> 3
   tetrahedra, ordered vertex indices: the diagonal of a lateral quad depends only on the indices of its edge, so neighbouring prisms agree). T10: straight mid-edge nodes. */
#define MAX_INTERVALS 96
#define MAX_AXIS_NODES 4096
#define SAMPLES 4000
ThinControls thin_controls(const LabStructuralStudy *s){
 /* the defaults are the recipe of the Phase 23G local certification (the cell window of the quality rule, never tuned on an audited design) */
 ThinControls c={.layers=s->thin_layers,.growth=s->thin_growth>0?s->thin_growth:1.2,.min_factor=s->thin_min>0?s->thin_min:1.5,.max_factor=s->thin_max>0?s->thin_max:4.0,
  .flat_axial=s->thin_flat_axial>0?s->thin_flat_axial:5.0,.flat_plane=s->thin_flat_plane>0?s->thin_flat_plane:2.0};
 return c;
}
static int compare_double(const void *a,const void *b){double x=*(const double*)a,y=*(const double*)b;return x<y?-1:x>y;}
static LabResult unsupported(const char *text){char m[192];snprintf(m,sizeof m,"THIN_WALL_UNSUPPORTED: %.150s",text);return lab_result(LAB_MESH_UNSUPPORTED,0,m);}
static double growth_of(const double *x,size_t cells){double worst=1;for(size_t k=1;k<cells;k++){double a=x[k]-x[k-1],b=x[k+1]-x[k],r=a>b?a/b:b/a;if(r>worst)worst=r;}return worst;}
typedef struct {size_t ixa,iya,ixb,iyb;LabId element;unsigned side;} Segment;
/* Index of a coordinate among the sorted distinct values. */
static size_t slot(const double *v,size_t n,double x,double tol){size_t best=0;double d=INFINITY;for(size_t i=0;i<n;i++)if(fabs(v[i]-x)<d){d=fabs(v[i]-x);best=i;}return d<=tol?best:SIZE_MAX;}
static size_t distinct(double *v,size_t n,double tol){qsort(v,n,sizeof *v,compare_double);size_t m=0;for(size_t i=0;i<n;i++){if(!m||v[i]-v[m-1]>tol)v[m++]=v[i];}return m;}
LabResult fem_profile_thin(const LabProfile *p,const ThinControls *c,FemProfile *out,ThinInfo *info){
 memset(out,0,sizeof *out);ThinInfo local;if(!info)info=&local;memset(info,0,sizeof *info);
 if(!p||!c||c->layers<2||c->layers>32)return lab_result(LAB_INVALID,0,"thin-wall layers");
 size_t curves=0;for(size_t l=0;l<p->count;l++)curves+=p->loops[l].count;
 if(!curves||curves>512)return unsupported("profile has no curves or more than 512");
 double *xs=malloc(2*curves*sizeof *xs),*ys=malloc(2*curves*sizeof *ys);Segment *seg=malloc(curves*sizeof *seg);if(!xs||!ys||!seg){free(xs);free(ys);free(seg);return lab_result(LAB_OOM,0,"thin-wall profile");}
 size_t m=0;double extent=0;
 for(size_t l=0;l<p->count;l++)for(size_t k=0;k<p->loops[l].count;k++){const LabCurve *cv=p->loops[l].curves+k;
  if(cv->arc){free(xs);free(ys);free(seg);return unsupported("curved profile edge (only axis-aligned straight walls)");}
  xs[2*m]=cv->a.x;xs[2*m+1]=cv->b.x;ys[2*m]=cv->a.y;ys[2*m+1]=cv->b.y;m++;extent=fmax(extent,fmax(fmax(fabs(cv->a.x),fabs(cv->b.x)),fmax(fabs(cv->a.y),fabs(cv->b.y))));}
 double tol=1e-9*fmax(extent,1e-12);
 double *X=malloc(2*curves*sizeof *X),*Y=malloc(2*curves*sizeof *Y);
 if(!X||!Y){free(xs);free(ys);free(seg);free(X);free(Y);return lab_result(LAB_OOM,0,"thin-wall profile");}
 memcpy(X,xs,2*curves*sizeof *X);memcpy(Y,ys,2*curves*sizeof *Y);
 size_t nxv=distinct(X,2*curves,tol),nyv=distinct(Y,2*curves,tol);
 LabResult result=lab_result(LAB_OK,0,"thin-wall profile");double *lengthx=NULL,*lengthy=NULL;unsigned char *inside=NULL;bool *thick_x=NULL,*thick_y=NULL;
 double **gx=NULL,**gy=NULL;size_t *ncx=NULL,*ncy=NULL;double *GX=NULL,*GY=NULL;uint32_t *id=NULL;size_t *sx=NULL,*sy=NULL,*parent_x=NULL,*parent_y=NULL;
 if(nxv<2||nyv<2||nxv>MAX_INTERVALS+1||nyv>MAX_INTERVALS+1){result=unsupported("profile needs between 1 and 96 grid intervals per axis");goto done;}
 size_t nx=nxv-1,ny=nyv-1;m=0;
 for(size_t l=0;l<p->count;l++)for(size_t k=0;k<p->loops[l].count;k++){const LabCurve *cv=p->loops[l].curves+k;Segment s={slot(X,nxv,cv->a.x,tol),slot(Y,nyv,cv->a.y,tol),slot(X,nxv,cv->b.x,tol),slot(Y,nyv,cv->b.y,tol),cv->element,cv->side};
  if(s.ixa==SIZE_MAX||s.ixb==SIZE_MAX||s.iya==SIZE_MAX||s.iyb==SIZE_MAX||(s.ixa!=s.ixb&&s.iya!=s.iyb)||(s.ixa==s.ixb&&s.iya==s.iyb)){result=unsupported("profile edge is not axis-aligned");goto done;}
  seg[m++]=s;}
 inside=calloc(nx*ny,1);lengthx=malloc(nx*sizeof *lengthx);lengthy=malloc(ny*sizeof *lengthy);thick_x=calloc(nx,sizeof *thick_x);thick_y=calloc(ny,sizeof *thick_y);
 if(!inside||!lengthx||!lengthy||!thick_x||!thick_y){result=lab_result(LAB_OOM,0,"thin-wall grid");goto done;}
 for(size_t i=0;i<nx;i++)lengthx[i]=X[i+1]-X[i];
 for(size_t j=0;j<ny;j++)lengthy[j]=Y[j+1]-Y[j];
 /* a cell is inside when a ray towards +x crosses an odd number of vertical edges (exact in index space) */
 for(size_t i=0;i<nx;i++)for(size_t j=0;j<ny;j++){unsigned crossings=0;for(size_t e=0;e<m;e++)if(seg[e].ixa==seg[e].ixb&&seg[e].ixa>=i+1){size_t lo=seg[e].iya<seg[e].iyb?seg[e].iya:seg[e].iyb,hi=seg[e].iya<seg[e].iyb?seg[e].iyb:seg[e].iya;if(lo<=j&&j<hi)crossings++;}inside[i*ny+j]=crossings&1u;}
 double lmin=INFINITY,lmax=0;bool any=false;
 for(size_t i=0;i<nx;i++){bool used=false;for(size_t j=0;j<ny;j++)used=used||inside[i*ny+j];if(used){lmin=fmin(lmin,lengthx[i]);lmax=fmax(lmax,lengthx[i]);any=true;}}
 for(size_t j=0;j<ny;j++){bool used=false;for(size_t i=0;i<nx;i++)used=used||inside[i*ny+j];if(used){lmin=fmin(lmin,lengthy[j]);lmax=fmax(lmax,lengthy[j]);}}
 if(!any){result=unsupported("profile encloses no cell");goto done;}
 info->compact=lmax<=2.5*lmin;
 double cut=info->compact?INFINITY:sqrt(lmin*lmax);
 for(size_t i=0;i<nx;i++)thick_x[i]=lengthx[i]<=cut;
 for(size_t j=0;j<ny;j++)thick_y[j]=lengthy[j]<=cut;
 for(size_t i=0;i<nx;i++)for(size_t j=0;j<ny;j++)if(inside[i*ny+j]&&!thick_x[i]&&!thick_y[j]){result=unsupported("a cell has two long sides: the section is not made of thin walls");goto done;}
 /* thickness of the walls that use every LONG interval, and the layer size of every interval */
 double *tx=malloc(nx*sizeof *tx),*ty=malloc(ny*sizeof *ty);if(!tx||!ty){free(tx);free(ty);result=lab_result(LAB_OOM,0,"thin-wall grid");goto done;}
 info->wall_min=INFINITY;info->wall_max=0;info->delta_min=INFINITY;info->delta_max=0;
 for(size_t i=0;i<nx;i++){tx[i]=INFINITY;for(size_t j=0;j<ny;j++)if(inside[i*ny+j])tx[i]=fmin(tx[i],thick_x[i]?lengthx[i]:lengthy[j]);}
 for(size_t j=0;j<ny;j++){ty[j]=INFINITY;for(size_t i=0;i<nx;i++)if(inside[i*ny+j])ty[j]=fmin(ty[j],thick_y[j]?lengthy[j]:lengthx[i]);}
 for(size_t i=0;i<nx;i++)if(isfinite(tx[i])){double w=thick_x[i]?lengthx[i]:tx[i];info->wall_min=fmin(info->wall_min,w);info->wall_max=fmax(info->wall_max,w);}
 for(size_t j=0;j<ny;j++)if(isfinite(ty[j])){double w=thick_y[j]?lengthy[j]:ty[j];info->wall_min=fmin(info->wall_min,w);info->wall_max=fmax(info->wall_max,w);}
 {double list[4];unsigned nl=0;   /* distinct wall thicknesses, thinnest first (relative 1e-6): the planes of the classification lines are k t_i */
  for(size_t i=0;i<nx;i++)if(isfinite(tx[i])){double w=thick_x[i]?lengthx[i]:tx[i];unsigned k=0;while(k<nl&&fabs(list[k]-w)>1e-6*w)k++;if(k==nl&&nl<4)list[nl++]=w;}
  for(size_t j=0;j<ny;j++)if(isfinite(ty[j])){double w=thick_y[j]?lengthy[j]:ty[j];unsigned k=0;while(k<nl&&fabs(list[k]-w)>1e-6*w)k++;if(k==nl&&nl<4)list[nl++]=w;}
  qsort(list,nl,sizeof *list,compare_double);memcpy(info->thickness,list,nl*sizeof *list);info->thickness_count=nl;}
 for(size_t i=0;i<nx;i++)if(isfinite(tx[i])&&!thick_x[i]&&lengthx[i]<2*tx[i]){free(tx);free(ty);result=unsupported("a wall is shorter than two thicknesses");goto done;}
 for(size_t j=0;j<ny;j++)if(isfinite(ty[j])&&!thick_y[j]&&lengthy[j]<2*ty[j]){free(tx);free(ty);result=unsupported("a wall is shorter than two thicknesses");goto done;}
 /* nodes of every interval */
 gx=calloc(nx,sizeof *gx);gy=calloc(ny,sizeof *gy);ncx=calloc(nx,sizeof *ncx);ncy=calloc(ny,sizeof *ncy);if(!gx||!gy||!ncx||!ncy){free(tx);free(ty);result=lab_result(LAB_OOM,0,"thin-wall grid");goto done;}
 for(int axis=0;axis<2&&!result.code;axis++){
  size_t n=axis?ny:nx;const double *len=axis?lengthy:lengthx,*wall=axis?ty:tx;const bool *thick=axis?thick_y:thick_x;double **g=axis?gy:gx;size_t *nc=axis?ncy:ncx;
  for(size_t i=0;i<n&&!result.code;i++){
   bool used=false;for(size_t k=0;k<(axis?nx:ny);k++)used=used||(axis?inside[k*ny+i]:inside[i*ny+k]);
   if(!used){nc[i]=1;g[i]=malloc(2*sizeof(double));if(!g[i]){result=lab_result(LAB_OOM,0,"thin-wall grid");break;}g[i][0]=0;g[i][1]=len[i];continue;}
   double delta=(thick[i]?len[i]:wall[i])/c->layers;
   info->delta_min=fmin(info->delta_min,delta);info->delta_max=fmax(info->delta_max,delta);
   size_t cap=thick[i]?c->layers+1:2048;g[i]=malloc(cap*sizeof(double));if(!g[i]){result=lab_result(LAB_OOM,0,"thin-wall grid");break;}
   if(thick[i]){for(unsigned k=0;k<=c->layers;k++)g[i][k]=len[i]*(double)k/c->layers;nc[i]=c->layers;}
   else{size_t per_layer=(size_t)fmax(1,ceil(len[i]/(c->min_factor*wall[i])-1e-9)),n=per_layer*c->layers;   /* k cells per layer count, k fixed by the geometry: the meshes of a ladder are exactly similar along the walls */
    if(n+1>cap){result=lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall section grid too large");break;}for(size_t k=0;k<=n;k++)g[i][k]=len[i]*(double)k/(double)n;nc[i]=n;}   /* uniform cells in [min_factor/2, min_factor] delta (the quality window) */
  }
 }
 free(tx);free(ty);if(result.code)goto done;
 /* flat sub-grid */
 size_t NX=1,NY=1;for(size_t i=0;i<nx;i++)NX+=ncx[i];for(size_t j=0;j<ny;j++)NY+=ncy[j];
 GX=malloc(NX*sizeof *GX);GY=malloc(NY*sizeof *GY);parent_x=malloc((NX-1)*sizeof *parent_x);parent_y=malloc((NY-1)*sizeof *parent_y);sx=malloc(nxv*sizeof *sx);sy=malloc(nyv*sizeof *sy);
 if(!GX||!GY||!parent_x||!parent_y||!sx||!sy){result=lab_result(LAB_OOM,0,"thin-wall grid");goto done;}
 {size_t a=0;GX[0]=X[0];sx[0]=0;for(size_t i=0;i<nx;i++){for(size_t k=1;k<=ncx[i];k++){GX[a+k]=X[i]+gx[i][k];parent_x[a+k-1]=i;}a+=ncx[i];GX[a]=X[i+1];sx[i+1]=a;}}
 {size_t b=0;GY[0]=Y[0];sy[0]=0;for(size_t j=0;j<ny;j++){for(size_t k=1;k<=ncy[j];k++){GY[b+k]=Y[j]+gy[j][k];parent_y[b+k-1]=j;}b+=ncy[j];GY[b]=Y[j+1];sy[j+1]=b;}}
 if(NX>20000||NY>20000||(NX-1)*(NY-1)>4000000){result=lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall section grid too large");goto done;}
 id=malloc(NX*NY*sizeof *id);if(!id){result=lab_result(LAB_OOM,0,"thin-wall grid");goto done;}
 for(size_t k=0;k<NX*NY;k++)id[k]=UINT32_MAX;
 #define CELL(a,b) (inside[parent_x[a]*ny+parent_y[b]])
 size_t cells=0,nodes=0;
 for(size_t b=0;b+1<NY;b++)for(size_t a=0;a+1<NX;a++)if(CELL(a,b))cells++;
 for(size_t b=0;b<NY;b++)for(size_t a=0;a<NX;a++){bool used=false;for(int db=0;db<2;db++)for(int da=0;da<2;da++){long ca=(long)a-1+da,cb=(long)b-1+db;if(ca>=0&&cb>=0&&(size_t)ca+1<NX&&(size_t)cb+1<NY&&CELL((size_t)ca,(size_t)cb))used=true;}if(used)id[b*NX+a]=(uint32_t)nodes++;}
 info->cells=cells;info->nodes=nodes;
 for(size_t i=0;i<nx;i++)for(size_t j=0;j<ny;j++)if(inside[i*ny+j]){   /* the distinct (width, height) of the cells of the section: the tetrahedra of a cell are fixed by these two and the axial size */
  double u=lengthx[i]/(double)ncx[i],v=lengthy[j]/(double)ncy[j];unsigned k=0;
  while(k<info->cell_uv_count&&!(fabs(info->cell_uv[k][0]-u)<=1e-9*u&&fabs(info->cell_uv[k][1]-v)<=1e-9*v))k++;
  if(k==info->cell_uv_count){if(k<128){info->cell_uv[k][0]=u;info->cell_uv[k][1]=v;info->cell_uv_count++;}else info->cell_uv_overflow=true;}
 }
 out->points=malloc(nodes*sizeof *out->points);out->triangles=malloc(2*cells*sizeof *out->triangles);out->edges=malloc((2*(NX+NY)*4+16)*sizeof *out->edges);size_t edge_cap=2*(NX+NY)*4+16;
 if(!out->points||!out->triangles||!out->edges){result=lab_result(LAB_OOM,0,"thin-wall profile");goto done;}
 out->count=nodes;
 for(size_t b=0;b<NY;b++)for(size_t a=0;a<NX;a++)if(id[b*NX+a]!=UINT32_MAX)out->points[id[b*NX+a]]=(LabVec2){GX[a],GY[b]};
 for(size_t b=0;b+1<NY;b++)for(size_t a=0;a+1<NX;a++)if(CELL(a,b)){
  uint32_t n00=id[b*NX+a],n10=id[b*NX+a+1],n01=id[(b+1)*NX+a],n11=id[(b+1)*NX+a+1];
  /* Always the diagonal n00-n11. The node numbers grow along the rows (n00 < n10 < n01 < n11), so in both triangles the right angle is at the middle index and the
     sorted-index split of the extruded prism gives orthoschemes (every dihedral angle <= 90 degrees); the other diagonal puts the right angle at the first or the
     last index, which produces obtuse tetrahedra. */
  out->triangles[out->triangle_count++]=(FemTriangle){{n00,n10,n11}};out->triangles[out->triangle_count++]=(FemTriangle){{n00,n11,n01}};
 }
 /* boundary edges with the CAD element and side of the curve they lie on */
 for(size_t b=0;b+1<NY;b++)for(size_t a=0;a+1<NX;a++)if(CELL(a,b)){
  for(int side=0;side<4;side++){ /* 0 left, 1 right, 2 bottom, 3 top */
   long na=(long)a+(side==0?-1:side==1?1:0),nb=(long)b+(side==2?-1:side==3?1:0);
   bool neighbour=na>=0&&nb>=0&&(size_t)na+1<NX&&(size_t)nb+1<NY&&CELL((size_t)na,(size_t)nb);if(neighbour)continue;
   uint32_t u,v;bool vertical=side<2;size_t line=0,cross=0;
   if(side==0){u=id[b*NX+a];v=id[(b+1)*NX+a];line=a;cross=parent_y[b];}
   else if(side==1){u=id[b*NX+a+1];v=id[(b+1)*NX+a+1];line=a+1;cross=parent_y[b];}
   else if(side==2){u=id[b*NX+a];v=id[b*NX+a+1];line=b;cross=parent_x[a];}
   else{u=id[(b+1)*NX+a];v=id[(b+1)*NX+a+1];line=b+1;cross=parent_x[a];}
   size_t grid=SIZE_MAX;const size_t *map=vertical?sx:sy;size_t count=vertical?nxv:nyv;for(size_t k=0;k<count;k++)if(map[k]==line)grid=k;
   if(grid==SIZE_MAX){result=lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall boundary edge off the grid");goto done;}
   bool found=false;
   for(size_t e=0;e<m&&!found;e++){
    if(vertical){if(seg[e].ixa!=grid||seg[e].ixb!=grid)continue;size_t lo=seg[e].iya<seg[e].iyb?seg[e].iya:seg[e].iyb,hi=seg[e].iya<seg[e].iyb?seg[e].iyb:seg[e].iya;if(!(lo<=cross&&cross<hi))continue;}
    else{if(seg[e].iya!=grid||seg[e].iyb!=grid)continue;size_t lo=seg[e].ixa<seg[e].ixb?seg[e].ixa:seg[e].ixb,hi=seg[e].ixa<seg[e].ixb?seg[e].ixb:seg[e].ixa;if(!(lo<=cross&&cross<hi))continue;}
    if(out->edge_count>=edge_cap){result=lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall boundary edge budget");goto done;}
    out->edges[out->edge_count++]=(FemEdge){u,v,seg[e].element,seg[e].side};found=true;
   }
   if(!found){result=lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall boundary edge without a profile curve");goto done;}
  }
 }
 #undef CELL
 info->nx=NX-1;info->ny=NY-1;
done:
 for(size_t i=0;gx&&i<(nxv>0?nxv-1:0);i++)free(gx[i]);
 for(size_t j=0;gy&&j<(nyv>0?nyv-1:0);j++)free(gy[j]);
 free(gx);free(gy);free(ncx);free(ncy);free(GX);free(GY);free(id);free(sx);free(sy);free(parent_x);free(parent_y);free(inside);free(lengthx);free(lengthy);free(thick_x);free(thick_y);
 free(xs);free(ys);free(X);free(Y);free(seg);
 if(result.code)fem_profile_free(out);
 return result;
}
/* Axial stations (fractions of the extrusion). The size field is hn = min_factor delta_min inside the NEAR ZONES of the planes of the supports and the loads (the free
   side over flat_axial thicknesses of the thickest wall, the sleeve side over flat_plane, one cell more each; a plane at an end of the body keeps no sleeve side) and
   grows with the distance from the zone (`growth` per hn) outside, up to max_factor delta_min. The nodes between two forced stations (the planes, and on the free side of a plane the planes
   k t_i, k = 1 and 3, of the classification lines of every distinct wall thickness) are placed by inverting the integral of 1/size and are ceil(integral) in number, so
   the realised size never exceeds the field and, where the field is hn, a segment of at least hn is cut into cells of [hn/2, hn]. Forced stations closer than
   0.75 delta_max to another one are dropped (the cell would be below the quality window); thinner walls are served first. */
/* Smallest scaled Jacobian (over the four corners) of the six orthoscheme tetrahedra of a box cell a x b x c: the quality of the tetrahedra the sweep makes of that cell. */
static double tet_jacobian(double p[4][3]){
 double best=1;
 for(unsigned v=0;v<4;v++){double e[3][3];unsigned k=0;for(unsigned w=0;w<4;w++)if(w!=v){for(unsigned i=0;i<3;i++)e[k][i]=p[w][i]-p[v][i];k++;}
  double det=e[0][0]*(e[1][1]*e[2][2]-e[1][2]*e[2][1])-e[0][1]*(e[1][0]*e[2][2]-e[1][2]*e[2][0])+e[0][2]*(e[1][0]*e[2][1]-e[1][1]*e[2][0]);
  double den=sqrt((e[0][0]*e[0][0]+e[0][1]*e[0][1]+e[0][2]*e[0][2])*(e[1][0]*e[1][0]+e[1][1]*e[1][1]+e[1][2]*e[1][2])*(e[2][0]*e[2][0]+e[2][1]*e[2][1]+e[2][2]*e[2][2]));
  best=fmin(best,fabs(det)/den);}
 return best;
}
static double cell_jacobian(double a,double b,double c){
 static const unsigned order[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};double d[3]={a,b,c},best=1;
 for(unsigned o=0;o<6;o++){double p[4][3]={{0,0,0},{0,0,0},{0,0,0},{0,0,0}};for(unsigned k=0;k<3;k++){for(unsigned i=0;i<3;i++)p[k+1][i]=p[k][i];p[k+1][order[o][k]]+=d[order[o][k]];}best=fmin(best,tet_jacobian(p));}
 return best;
}
#define NEAR_JACOBIAN 0.21   /* construction target for the cells of a near zone (the gate is 0.2: a margin for the rounding of the node positions) */
/* Does an axial cell of size b make acceptable tetrahedra with every cell of the section? */
static bool axial_size_ok(const ThinInfo *info,double b){
 if(info->cell_uv_overflow||!info->cell_uv_count)return false;
 for(unsigned k=0;k<info->cell_uv_count;k++)if(cell_jacobian(info->cell_uv[k][0],info->cell_uv[k][1],b)<NEAR_JACOBIAN)return false;
 return true;
}
typedef struct {double a,b;} Zone;
static double field_size(double x,const Zone *z,size_t nz,double hn,double hmax,double g){
 double d=INFINITY;for(size_t i=0;i<nz;i++){if(x>=z[i].a&&x<=z[i].b)return hn;d=fmin(d,x<z[i].a?z[i].a-x:x-z[i].b);}
 return isfinite(d)?fmin(hmax,hn+(g-1)*d):hmax;
}
static bool inside_zone(double a,double b,const Zone *z,size_t nz){double mid=.5*(a+b);for(size_t q=0;q<nz;q++)if(mid>=z[q].a&&mid<=z[q].b)return true;return false;}
/* Cells of a segment of a near zone: k `layers` equal cells, k fixed by the geometry alone. Start from k0 = ceil(length / (min_factor t_min)) (cells of at most min_factor
   delta_min) and take the first of k0, k0 + 1, k0 - 1, k0 + 2, k0 - 2 whose cell makes acceptable tetrahedra with every cell of the section (axial_size_ok depends on ratios only,
   so the choice is the same at every level). 0: none. */
static size_t near_cells(double length,const ThinInfo *info,unsigned layers,double min_factor){
 long k0=(long)fmax(1,ceil(length/(min_factor*info->wall_min)-1e-9)),candidates[5]={k0,k0+1,k0-1,k0+2,k0-2};
 for(unsigned i=0;i<5;i++)if(candidates[i]>=1&&axial_size_ok(info,length/((double)candidates[i]*layers)))return (size_t)candidates[i]*layers;
 return 0;
}
/* The integral of 1/size over a segment (graded part): its cumulative values at the samples. */
#define SAMPLES_PER_SEGMENT 2000
static double segment_integral(double x0,double x1,const Zone *z,size_t nz,double hn,double hmax,double g,double *cumulative){
 double len=x1-x0;cumulative[0]=0;
 for(int i=0;i<SAMPLES_PER_SEGMENT;i++)cumulative[i+1]=cumulative[i]+len/SAMPLES_PER_SEGMENT/field_size(x0+(i+.5)*len/SAMPLES_PER_SEGMENT,z,nz,hn,hmax,g);
 return cumulative[SAMPLES_PER_SEGMENT];
}
static bool segment_ok(double a,double b,const Zone *z,size_t nz,const ThinInfo *info,unsigned layers,double min_factor){
 return !inside_zone(a,b,z,nz)||near_cells(b-a,info,layers,min_factor)!=0;
}
static LabResult segment_nodes(double x0,double x1,const Zone *z,size_t nz,double hn,double hmax,double g,const ThinInfo *info,unsigned layers,double min_factor,double *x,size_t *n,size_t cap){
 double len=x1-x0;if(!(len>0))return lab_result(LAB_OK,0,"empty segment");
 double cumulative[SAMPLES_PER_SEGMENT+1];size_t m;double integral=0;
 if(inside_zone(x0,x1,z,nz)){m=near_cells(len,info,layers,min_factor);if(!m)m=(size_t)fmax(1,ceil(len/hn-1e-9));   /* no acceptable count: the default, the quality gate reports it */
  if(*n+m+1>cap)return lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall axial station budget");
  for(size_t k=1;k<m;k++){x[(*n)++]=x0+len*(double)k/(double)m;}
  x[(*n)++]=x1;return lab_result(LAB_OK,0,"near segment");}
 integral=segment_integral(x0,x1,z,nz,hn,hmax,g,cumulative);m=(size_t)fmax(1,ceil(integral-1e-9));
 if(*n+m+1>cap)return lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall axial station budget");
 int j=0;for(size_t k=1;k<m;k++){double target=integral*(double)k/(double)m;while(j<SAMPLES_PER_SEGMENT-1&&cumulative[j+1]<target)j++;double f=(target-cumulative[j])/(cumulative[j+1]-cumulative[j]);x[(*n)++]=x0+((double)j+f)*len/SAMPLES_PER_SEGMENT;}
 x[(*n)++]=x1;return lab_result(LAB_OK,0,"graded segment");
}
LabResult thin_stations(double length,const ThinSource *sources,size_t count,const ThinControls *c,const ThinInfo *info,double station[4097],unsigned *steps,double *max_growth){
 if(!(length>0)||!c||!info||!(info->delta_min>0)||!(info->delta_max>=info->delta_min))return lab_result(LAB_INVALID,0,"thin-wall axial input");
 double hn=c->min_factor*info->delta_min,hmax=fmax(c->max_factor*info->delta_min,hn),tmax=info->wall_max,merge=.75*info->delta_max,tol=1e-9*length;
 double fl_free=(c->flat_axial+.5)*tmax,fl_sleeve=(c->flat_plane+.5)*tmax;       /* half a thickness beyond the radius of the neighbourhoods */
 typedef struct {double x,left,right;int sleeve;} Plane;Plane planes[72];size_t np=0;
 ThinSource sorted[64];size_t ns=count>64?64:count;memcpy(sorted,sources,ns*sizeof *sorted);
 for(size_t i=0;i<ns;i++)for(size_t j=i+1;j<ns;j++)if(sorted[j].x<sorted[i].x){ThinSource t=sorted[i];sorted[i]=sorted[j];sorted[j]=t;}
 for(size_t i=0;i<ns;i++){
  double x=fmin(fmax(sorted[i].x,0),length);if(x<merge)x=0;if(length-x<merge)x=length;
  if(sorted[i].x<-tol||sorted[i].x>length+tol)continue;
  double left=fl_free,right=fl_free;if(sorted[i].sleeve>0)right=fl_sleeve;else if(sorted[i].sleeve<0)left=fl_sleeve;
  if(sorted[i].sleeve>0&&x<=tol){right=0;}
  if(sorted[i].sleeve<0&&x>=length-tol){left=0;}     /* the body ends where the sleeve does: nothing to keep fine inside it */
  if(np&&fabs(x-planes[np-1].x)<=merge){Plane *q=&planes[np-1];q->left=fmax(q->left,left);q->right=fmax(q->right,right);if(q->sleeve!=sorted[i].sleeve)q->sleeve=0;continue;}
  if(np+1>=72)return lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall axial planes");
  planes[np++]=(Plane){x,left,right,sorted[i].sleeve};
 }
 double forced[300];bool soft[300];size_t nf=0;
 #define INSERT_FORCED(X,SOFT) do{size_t pos_=0;while(pos_<nf&&forced[pos_]<(X))pos_++;memmove(forced+pos_+1,forced+pos_,(nf-pos_)*sizeof *forced);memmove(soft+pos_+1,soft+pos_,(nf-pos_)*sizeof *soft);forced[pos_]=(X);soft[pos_]=(SOFT);nf++;}while(0)
 INSERT_FORCED(0.0,false);INSERT_FORCED(length,false);
 for(size_t i=0;i<np;i++){bool dup=false;for(size_t k=0;k<nf;k++)if(fabs(forced[k]-planes[i].x)<=tol)dup=true;if(!dup)INSERT_FORCED(planes[i].x,false);}
 Zone zones[72];size_t nz=0;for(size_t i=0;i<np;i++)if(planes[i].left>0||planes[i].right>0)zones[nz++]=(Zone){planes[i].x-planes[i].left,planes[i].x+planes[i].right};
 for(size_t i=0;i<nz;i++)for(size_t j=i+1;j<nz;j++)if(zones[j].a<zones[i].a){Zone t=zones[i];zones[i]=zones[j];zones[j]=t;}
 {size_t u=0;for(size_t i=0;i<nz;i++){if(u&&zones[i].a<=zones[u-1].b)zones[u-1].b=fmax(zones[u-1].b,zones[i].b);else zones[u++]=zones[i];}nz=u;}      /* the union: the zones of two planes that overlap are one */
 for(size_t q=0;q<nz;q++)for(unsigned side=0;side<2;side++){        /* the ends of the union of the near zones are forced stations, SOFT: a plane of a classification line replaces one that is too close */
  double xz=side?zones[q].b:zones[q].a;if(!(xz>tol&&xz<length-tol))continue;bool near=false;for(size_t k=0;k<nf;k++)if(fabs(forced[k]-xz)<merge)near=true;
  if(!near&&nf<290)INSERT_FORCED(xz,true);}
 /* the planes of the classification lines: k t_i from every plane, on the free side (both sides for a symmetric plane), thinnest wall first */
 for(size_t i=0;i<np;i++)for(int dir=-1;dir<=1;dir+=2){
  if((planes[i].sleeve>0&&dir>0)||(planes[i].sleeve<0&&dir<0))continue;
  for(unsigned w=0;w<info->thickness_count;w++)for(int k=1;k<=3;k+=2){
   double xr=planes[i].x+dir*k*info->thickness[w];if(!(xr>tol&&xr<length-tol)||nf>=290)continue;
   bool near=false;for(size_t q=0;q<nf;q++)if(!soft[q]&&fabs(forced[q]-xr)<merge)near=true;
   if(near)continue;
   double trial[300];bool trial_soft[300];size_t nt=0;                      /* try with the soft stations that are too close removed */
   for(size_t q=0;q<nf;q++)if(!(soft[q]&&fabs(forced[q]-xr)<merge)){trial[nt]=forced[q];trial_soft[nt]=soft[q];nt++;}
   size_t pos=0;while(pos<nt&&trial[pos]<xr)pos++;                           /* trial[pos-1] < xr < trial[pos] (the ends are forced, so both exist) */
   if(!segment_ok(trial[pos-1],xr,zones,nz,info,c->layers,c->min_factor)||!segment_ok(xr,trial[pos],zones,nz,info,c->layers,c->min_factor))continue;
   memcpy(forced,trial,nt*sizeof *forced);memcpy(soft,trial_soft,nt*sizeof *soft);nf=nt;INSERT_FORCED(xr,false);
  }
 }
 #undef INSERT_FORCED
 double *x=malloc(MAX_AXIS_NODES*sizeof *x);if(!x)return lab_result(LAB_OOM,0,"thin-wall stations");
 size_t total=1;x[0]=0;LabResult r=lab_result(LAB_OK,0,"stations");
 for(size_t k=0;k+1<nf&&!r.code;k++)r=segment_nodes(forced[k],forced[k+1],zones,nz,hn,hmax,c->growth,info,c->layers,c->min_factor,x,&total,MAX_AXIS_NODES);
 if(!r.code){size_t cells=total-1;if(cells>4096)r=lab_result(LAB_FEM_MESH_FAILED,0,"FEM_MESH_FAILED: thin-wall axial station budget");
  else{x[cells]=length;double worst=growth_of(x,cells);for(size_t i=0;i<=cells;i++)station[i]=x[i]/length;station[0]=0;station[cells]=1;*steps=(unsigned)cells;if(max_growth)*max_growth=worst;}}
 free(x);return r;
}
/* Per-tetrahedron quality of the corner nodes: the quantities the thin-wall design documents (aspect ratio = longest edge / smallest altitude, dihedral angles, scaled Jacobian). */
LabResult lab_fem_mesh_quality(const LabFemMesh *m,LabFemQuality *q){
 if(!m||!q||!m->element_count)return lab_result(LAB_INVALID,0,"mesh quality input");
 memset(q,0,sizeof *q);q->minimum_dihedral=180;q->maximum_dihedral=0;q->minimum_jacobian=1;q->minimum_altitude=INFINITY;
 static const unsigned face[4][3]={{1,2,3},{0,3,2},{0,1,3},{0,2,1}};
 for(size_t i=0;i<m->element_count;i++){
  LabVec3 p[4];for(unsigned j=0;j<4;j++)p[j]=m->nodes[m->elements[i].node[j]];
  double longest=0,shortest=INFINITY;for(unsigned a=0;a<4;a++)for(unsigned b=a+1;b<4;b++){LabVec3 d=lab_sub(p[a],p[b]);double l=sqrt(lab_dot(d,d));longest=fmax(longest,l);shortest=fmin(shortest,l);}
  LabVec3 normal[4];double area[4];
  for(unsigned f=0;f<4;f++){LabVec3 u=lab_sub(p[face[f][1]],p[face[f][0]]),v=lab_sub(p[face[f][2]],p[face[f][0]]),n=lab_cross(u,v);double len=sqrt(lab_dot(n,n));area[f]=.5*len;normal[f]=lab_mul(n,1/len);
   /* outward: away from the opposite vertex */ LabVec3 toward=lab_sub(p[f],p[face[f][0]]);if(lab_dot(normal[f],toward)>0)normal[f]=lab_mul(normal[f],-1);}
  double volume=m->elements[i].volume,maxarea=fmax(fmax(area[0],area[1]),fmax(area[2],area[3])),altitude=3*volume/maxarea;
  double aspect=longest/altitude;q->minimum_altitude=fmin(q->minimum_altitude,altitude);
  if(aspect>q->maximum_aspect){q->maximum_aspect=aspect;q->worst_aspect_element=i;}
  q->mean_aspect+=aspect;
  for(unsigned a=0;a<4;a++)for(unsigned b=a+1;b<4;b++){double cosine=-lab_dot(normal[a],normal[b]);cosine=fmin(1,fmax(-1,cosine));double deg=acos(cosine)*180/LAB_PI;q->minimum_dihedral=fmin(q->minimum_dihedral,deg);q->maximum_dihedral=fmax(q->maximum_dihedral,deg);}
  for(unsigned v=0;v<4;v++){LabVec3 e[3];unsigned k=0;for(unsigned w=0;w<4;w++)if(w!=v)e[k++]=lab_sub(p[w],p[v]);double det=lab_dot(e[0],lab_cross(e[1],e[2])),den=sqrt(lab_dot(e[0],e[0])*lab_dot(e[1],e[1])*lab_dot(e[2],e[2]));double sj=fabs(det)/den;q->minimum_jacobian=fmin(q->minimum_jacobian,sj);}
  unsigned bin=aspect<2?0:aspect<4?1:aspect<8?2:aspect<16?3:4;q->aspect_histogram[bin]++;
 }
 q->mean_aspect/=(double)m->element_count;q->elements=m->element_count;return lab_result(LAB_OK,0,"mesh quality");
}
