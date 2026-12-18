#include "lab/mode_tracking.h"
#include "lab/boundary.h"
#include "reduced_internal.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define SPAN_CELLS 64
#define BEAM_CELLS 96
#define MAX_WALL_CELLS 128
#define COMPARE_MAX 16 /* modes of one set that tracking compares (modal studies request up to 12) */
typedef struct {uint32_t node[4];double shape[4];double weight,radius,span,offset[3];unsigned count;bool rigid;LabVec3 point,node_offset[4];LabId region;} Location;
void lab_mode_set_free(LabModeSet *s){if(s){free(s->vectors);free(s->weights);free(s->span);free(s->values);free(s->residuals);memset(s,0,sizeof *s);}}
static LabResult grow(Location **list,size_t *capacity,size_t need){
 if(need<=*capacity)return lab_result(LAB_OK,0,"capacity");
 size_t next=*capacity?*capacity:1024;while(next<need)next*=2;if(next>4000000)return lab_result(LAB_LIMIT,0,"mode sampling grid exceeds budget");
 Location *l=realloc(*list,next*sizeof *l);if(!l)return lab_result(LAB_OOM,0,"mode sampling grid");*list=l;*capacity=next;return lab_result(LAB_OK,0,"capacity");
}
/* Finds the element of one region containing P (shell: in-plane bilinear coordinates; beam:
   station). Elements are generated span-slab-major, so projections on the span are sorted. */
static bool locate(const LabReducedMesh *m,size_t first,size_t count,const double *x0,const double *x1,double x,double tol,LabVec3 P,bool beam,Location *out){
 size_t lo=0,hi=count;while(lo<hi){size_t mid=(lo+hi)/2;if(x1[mid]<x-tol)lo=mid+1;else hi=mid;}
 for(size_t k=lo;k<count&&x0[k]<=x+tol;k++){
  const LabReducedElement *e=m->elements+first+k;LabVec3 n0=lab_reduced_point(m,e,0);
  if(beam){LabVec3 a=lab_sub(m->nodes[e->node[1]],n0);double aa=lab_dot(a,a),xi=lab_dot(lab_sub(P,n0),a)/aa;if(xi<-1e-9||xi>1+1e-9)continue;
   *out=(Location){.node={e->node[0],e->node[1]},.shape={1-xi,xi},.count=2};return true;}
  LabVec3 a=lab_sub(lab_reduced_point(m,e,1),n0),b=lab_sub(lab_reduced_point(m,e,3),n0),d=lab_sub(P,n0);
  double xi=lab_dot(d,a)/lab_dot(a,a),eta=lab_dot(d,b)/lab_dot(b,b),off=fabs(lab_dot(d,e->frame[2]));
  if(off>1e-7*sqrt(lab_dot(a,a))||xi<-1e-9||xi>1+1e-9||eta<-1e-9||eta>1+1e-9)continue;
  *out=(Location){.node={e->node[0],e->node[1],e->node[2],e->node[3]},.shape={(1-xi)*(1-eta),xi*(1-eta),xi*eta,(1-xi)*eta},.count=4};memcpy(out->node_offset,e->offset,sizeof e->offset);return true;
 }
 return false;
}
static LabResult region_grid(const LabProject *p,const LabReducedMesh *m,const LabStructuralRegion *region,bool walls,Location **list,size_t *capacity,size_t *used){
 const LabStructuralIdealization *d=lab_region_idealization(p,region->id);if(!d)return lab_result(LAB_REFERENCE_MISSING,region->id,"mode sampling needs the explicit idealization");
 LabSectionProperties props;double dims[4],length;LabResult r=lab_structural_section_evaluate(p,d->section,&props,dims);if(r.code)return r;
 r=lab_idealization_length(p,d,&length);if(r.code)return r;
 LabVec3 f[3];r=lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},f);if(r.code)return r;
 LabVec3 O={d->ox,d->oy,d->oz};
 size_t first=SIZE_MAX,count=0;for(size_t i=0;i<m->element_count;i++)if(m->elements[i].region==region->id){if(first==SIZE_MAX)first=i;count++;}
 if(!count)return lab_result(LAB_REFERENCE_MISSING,region->id,"region has no reduced elements");
 double *x0=malloc(count*sizeof *x0),*x1=malloc(count*sizeof *x1);if(!x0||!x1){free(x0);free(x1);return lab_result(LAB_OOM,region->id,"mode sampling projections");}
 bool beam=m->representation==1;double tol=1e-9*length;
 for(size_t k=0;k<count;k++){const LabReducedElement *e=m->elements+first+k;x0[k]=lab_dot(lab_sub(m->nodes[e->node[0]],O),f[0]);x1[k]=lab_dot(lab_sub(m->nodes[e->node[1]],O),f[0]);if(k&&(x0[k]<x0[k-1]-tol||x1[k]<x1[k-1]-tol)){free(x0);free(x1);return lab_result(LAB_INVALID,region->id,"mode sampling requires span-ordered elements");}}
 r=lab_result(LAB_OK,region->id,"mode grid");
 if(beam&&!walls){
  r=grow(list,capacity,*used+BEAM_CELLS);
  for(unsigned k=0;k<BEAM_CELLS&&!r.code;k++){
   double x=(k+.5)*length/BEAM_CELLS;LabVec3 P=lab_add(O,lab_add(lab_mul(f[0],x),lab_add(lab_mul(f[1],props.cy),lab_mul(f[2],props.cz))));
   Location l={0};if(!locate(m,first,count,x0,x1,x,tol,P,true,&l))r=lab_result(LAB_INVALID,region->id,"beam mode sample could not be located");else{l.point=P;l.region=region->id;l.span=x/length;l.weight=length/BEAM_CELLS;l.radius=.5*hypot(props.ymax-props.ymin,props.zmax-props.zmin);(*list)[(*used)++]=l;}
  }
 }else{
  LabReducedWall walls[5];unsigned family=lab_structural_section(p,d->section)->family,nw=lab_reduced_walls(family,dims,walls);
  if(family==2)for(unsigned w=0;w<nw;w++)if(walls[w].wall==1){walls[w].az=-(dims[1]-2*dims[3])/2;walls[w].bz=-walls[w].az;}
  for(unsigned w=0;w<nw&&!r.code;w++){
   double ell=hypot(walls[w].by-walls[w].ay,walls[w].bz-walls[w].az);unsigned ns=(unsigned)fmin(MAX_WALL_CELLS,fmax(3,ceil(ell/(length/SPAN_CELLS))));
   r=grow(list,capacity,*used+(size_t)SPAN_CELLS*ns);if(r.code)break;
   for(unsigned k=0;k<SPAN_CELLS&&!r.code;k++)for(unsigned j=0;j<ns;j++){
    double x=(k+.5)*length/SPAN_CELLS,s=(j+.5)/ns,y=walls[w].ay+(walls[w].by-walls[w].ay)*s,z=walls[w].az+(walls[w].bz-walls[w].az)*s;
    LabVec3 P=lab_add(O,lab_add(lab_mul(f[0],x),lab_add(lab_mul(f[1],y),lab_mul(f[2],z))));
    Location l={0};if(!locate(m,first,count,x0,x1,x,tol,P,beam,&l)){r=lab_result(LAB_INVALID,region->id,"mode sample could not be located");break;}
    if(beam){ /* beam compared on the wall grid: rigid section kinematics, u(P) = u_axis + theta x (P - axis point) */
     LabVec3 a0=m->nodes[l.node[0]],a1=m->nodes[l.node[1]],axis_point=lab_add(a0,lab_mul(lab_sub(a1,a0),l.shape[1])),off=lab_sub(P,axis_point);
     l.rigid=true;l.offset[0]=off.x;l.offset[1]=off.y;l.offset[2]=off.z;
    }
    l.point=P;l.region=region->id;l.span=x/length;l.weight=(length/SPAN_CELLS)*(ell/ns);(*list)[(*used)++]=l;
   }
  }
 }
 free(x0);free(x1);return r;
}
static LabResult sample_modes(const LabStructuralResult *r,LabModeSet *out,bool walls){
 if(!out)return lab_result(LAB_INVALID,0,"missing mode set output");
 memset(out,0,sizeof *out);
 if(!r||!r->reduced||!r->modes||!r->mode_count||!r->definition)return lab_result(LAB_INVALID,0,"mode sampling requires a beam/shell modal or buckling result");
 const LabProject *p=lab_project(r->definition);const LabReducedMesh *m=&r->reduced->mesh;
 Location *list=NULL;size_t capacity=0,used=0;LabResult status=lab_result(LAB_OK,0,"mode grid");double zone=0;
 for(size_t i=0;i<lab_structural_region_count(p)&&!status.code;i++){const LabStructuralRegion *region=lab_structural_region_at(p,i);if(region->study==r->study){status=region_grid(p,m,region,walls,&list,&capacity,&used);
  const LabStructuralIdealization *d=lab_region_idealization(p,region->id);LabSectionProperties props;double dims[4],length;
  if(!status.code&&d&&!lab_structural_section_evaluate(p,d->section,&props,dims).code&&!lab_idealization_length(p,d,&length).code&&length>0)zone=fmax(zone,1-fmin(1,fmax(dims[0],dims[1])/length));}}
 if(status.code||!used){free(list);return status.code?status:lab_result(LAB_INVALID,r->study,"no mode sample points");}
 LabModeSet s={.modes=r->mode_count,.samples=used,.buckling=r->reduced->buckling,.components=m->representation==1&&!walls?6:3,.zone_start=zone};
 s.vectors=calloc((size_t)s.modes*s.components*used,sizeof(double));s.weights=calloc(used,sizeof(double));s.span=calloc(used,sizeof(double));s.values=calloc(s.modes,sizeof(double));s.residuals=calloc(s.modes,sizeof(double));
 if(!s.vectors||!s.weights||!s.span||!s.values||!s.residuals){lab_mode_set_free(&s);free(list);return lab_result(LAB_OOM,r->study,"mode set");}
 size_t stride=6*m->node_count;
 for(size_t k=0;k<used;k++){s.weights[k]=list[k].weight;s.span[k]=list[k].span;}
 for(unsigned j=0;j<s.modes;j++){
  s.values[j]=s.buckling?r->reduced->factors[j]:r->frequencies[j];s.residuals[j]=r->mode_residuals[j];
  const double *u=r->modes+stride*j;
  for(size_t k=0;k<used;k++){
   double rot[3]={0,0,0};
   if(list[k].rigid)for(unsigned a=0;a<list[k].count;a++)for(unsigned c=0;c<3;c++)rot[c]+=list[k].shape[a]*u[6*list[k].node[a]+3+c];
   const double *o=list[k].offset;double cross[3]={rot[1]*o[2]-rot[2]*o[1],rot[2]*o[0]-rot[0]*o[2],rot[0]*o[1]-rot[1]*o[0]};
   for(unsigned c=0;c<s.components;c++){double v=0;for(unsigned a=0;a<list[k].count;a++)v+=list[k].shape[a]*u[6*list[k].node[a]+c];if(c<3)for(unsigned a=0;a<list[k].count;a++){const double *node=u+6*list[k].node[a];LabVec3 shift=lab_cross((LabVec3){node[3],node[4],node[5]},list[k].node_offset[a]);v+=list[k].shape[a]*(c==0?shift.x:c==1?shift.y:shift.z);}if(list[k].rigid&&c<3)v+=cross[c];s.vectors[((size_t)j*used+k)*s.components+c]=c<3?v:v*list[k].radius;}
  }
 }
 size_t zone_capacity=lab_structural_boundary_count(p),zone_count=0;
 if(zone_capacity){LabBoundaryZone *zones=calloc(zone_capacity,sizeof *zones);unsigned char *tags=calloc(used,1);if(!zones||!tags){free(zones);free(tags);lab_mode_set_free(&s);free(list);return lab_result(LAB_OOM,r->study,"mode region evidence");}
  status=lab_boundary_zones(r,zones,zone_capacity,&zone_count);if(status.code){free(zones);free(tags);lab_mode_set_free(&s);free(list);return status;}s.explicit_regions=zone_count>0;
  for(size_t k=0;k<used;k++)tags[k]=(unsigned char)lab_boundary_zone_at(zones,zone_count,list[k].region,list[k].point);
  for(unsigned j=0;j<s.modes;j++){LabSum total={0,0},load={0,0},support={0,0};for(size_t k=0;k<used;k++){double a=0;for(unsigned c=0;c<s.components;c++){double v=s.vectors[((size_t)j*used+k)*s.components+c];a+=v*v;}a*=s.weights[k];lab_sum_add(&total,a);if(tags[k]==1)lab_sum_add(&load,a);if(tags[k]==2)lab_sum_add(&support,a);}if(lab_sum_value(&total)>0){s.load_fraction[j]=lab_sum_ratio(&load,&total);s.support_fraction[j]=lab_sum_ratio(&support,&total);}}
  if(s.components==3&&s.explicit_regions){
   LabVec3 *points=malloc(used*sizeof *points);double *weights=malloc(used*sizeof *weights),*field=malloc(3*used*sizeof *field);
   if(!points||!weights||!field){free(points);free(weights);free(field);free(zones);free(tags);lab_mode_set_free(&s);free(list);return lab_result(LAB_OOM,r->study,"section mode fit");}
   for(unsigned mode=0;mode<s.modes;mode++){LabSum residual={0,0},total={0,0};
    for(size_t ri=0;ri<lab_structural_region_count(p);ri++){LabId region=lab_structural_region_at(p,ri)->id;
     for(unsigned station=0;station<SPAN_CELLS;station++){size_t n=0;LabSum energy={0,0};
      for(size_t k=0;k<used;k++)if(list[k].region==region&&(unsigned)(list[k].span*SPAN_CELLS)==station){points[n]=list[k].point;weights[n]=s.weights[k];for(unsigned c=0;c<3;c++){double value=s.vectors[3*(mode*used+k)+c];field[3*n+c]=value;lab_sum_add(&energy,weights[n]*value*value);}n++;}
      if(n&&lab_sum_value(&energy)>0){double ratio=lab_boundary_rigid_residual(points,weights,field,n);if(!isfinite(ratio)){free(points);free(weights);free(field);free(zones);free(tags);lab_mode_set_free(&s);free(list);return lab_result(LAB_INVALID,r->study,"mode section projection failed");}lab_sum_add_product(&residual,lab_sum_value(&energy),ratio);lab_sum_add(&total,lab_sum_value(&energy));}
     }
    }s.distortion_fraction[mode]=lab_sum_value(&total)>0?lab_sum_ratio(&residual,&total):0;
   }free(points);free(weights);free(field);
  }
  free(zones);free(tags);
 }
 free(list);*out=s;return lab_result(LAB_OK,r->study,"modes sampled on the canonical physical grid");
}
LabResult lab_mode_sample(const LabStructuralResult *r,LabModeSet *out){return sample_modes(r,out,false);}
LabResult lab_mode_sample_walls(const LabStructuralResult *r,LabModeSet *out){return sample_modes(r,out,true);}
double lab_mode_span_centroid(const LabModeSet *set,unsigned mode){
 if(!set||mode>=set->modes||!set->span)return 0;
 const unsigned n=set->components;const double *u=set->vectors+(size_t)mode*n*set->samples;LabSum total={0,0},moment={0,0};
 for(size_t k=0;k<set->samples;k++){double a=0;for(unsigned c=0;c<n;c++)a+=u[n*k+c]*u[n*k+c];lab_sum_add(&total,set->weights[k]*a);lab_sum_add(&moment,set->weights[k]*a*set->span[k]);}
 return lab_sum_value(&total)>0?lab_sum_ratio(&moment,&total):0;
}
double lab_mode_mac(const LabModeSet *a,unsigned i,const LabModeSet *b,unsigned j){
 if(!a||!b||a->samples!=b->samples||a->components!=b->components||i>=a->modes||j>=b->modes)return 0;
 const unsigned n=a->components;const double *x=a->vectors+(size_t)i*n*a->samples,*y=b->vectors+(size_t)j*n*b->samples;LabSum xy={0,0},xx={0,0},yy={0,0};
 for(size_t k=0;k<a->samples;k++){double w=a->weights[k];for(unsigned c=0;c<n;c++){double u=x[n*k+c],v=y[n*k+c];lab_sum_add(&xy,w*u*v);lab_sum_add(&xx,w*u*u);lab_sum_add(&yy,w*v*v);}}
 double cross=lab_sum_value(&xy),first=lab_sum_value(&xx),second=lab_sum_value(&yy);
 if(!(first>0)||!(second>0))return 0;
 double mac=cross*cross/(first*second);return mac>1?1:mac;
}
double lab_mode_zone_energy(const LabModeSet *set,unsigned mode){
 if(set&&mode<set->modes&&set->explicit_regions)return set->load_fraction[mode];
 if(!set||mode>=set->modes||!(set->zone_start>0)||!set->span)return 0;
 const unsigned n=set->components;const double *u=set->vectors+(size_t)mode*n*set->samples;LabSum total={0,0},zone={0,0};
 for(size_t k=0;k<set->samples;k++){double a=0;for(unsigned c=0;c<n;c++)a+=u[n*k+c]*u[n*k+c];a*=set->weights[k];lab_sum_add(&total,a);if(set->span[k]>=set->zone_start)lab_sum_add(&zone,a);}
 return lab_sum_value(&total)>0?lab_sum_ratio(&zone,&total):0;
}
/* ---- subspace correlation: tiny dense symmetric eigenproblems, project-owned (no LAPACK) ---- */
typedef double Small[LAB_CLUSTER_MAX][LAB_CLUSTER_MAX];
static void jacobi(unsigned n,Small a,Small v){
 memset(v,0,sizeof(Small));for(unsigned i=0;i<n;i++)v[i][i]=1;
 for(unsigned sweep=0;sweep<60;sweep++){
  double off=0,scale=0;for(unsigned i=0;i<n;i++){scale=fmax(scale,fabs(a[i][i]));for(unsigned j=i+1;j<n;j++)off=fmax(off,fabs(a[i][j]));}
  if(off<=1e-15*fmax(scale,1e-300))break;
  for(unsigned p=0;p<n;p++)for(unsigned q=p+1;q<n;q++){
   if(fabs(a[p][q])<=1e-18*fmax(scale,1e-300))continue;
   double angle=.5*atan2(2*a[p][q],a[q][q]-a[p][p]),c=cos(angle),s=sin(angle),pp=a[p][p],qq=a[q][q],pq=a[p][q];
   a[p][p]=c*c*pp-2*c*s*pq+s*s*qq;a[q][q]=s*s*pp+2*c*s*pq+c*c*qq;a[p][q]=a[q][p]=0;
   for(unsigned i=0;i<n;i++){if(i!=p&&i!=q){double x=a[i][p],y=a[i][q];a[i][p]=a[p][i]=c*x-s*y;a[i][q]=a[q][i]=s*x+c*y;}double x=v[i][p],y=v[i][q];v[i][p]=c*x-s*y;v[i][q]=s*x+c*y;}
  }
 }
}
static double wdot(const LabModeSet *a,unsigned i,const LabModeSet *b,unsigned j){
 const unsigned n=a->components;const double *x=a->vectors+(size_t)i*n*a->samples,*y=b->vectors+(size_t)j*n*b->samples;LabSum s={0,0};
 for(size_t k=0;k<a->samples;k++){double w=a->weights[k];for(unsigned c=0;c<n;c++)lab_sum_add(&s,w*x[n*k+c]*y[n*k+c]);}
 return lab_sum_value(&s);
}
#define DEPENDENT 1e-2 /* a direction that carries less than 1 % of a unit vector is dependent (MAC noise floor of a converged mesh) */
/* Unit-normalised Gram matrix of the listed modes, its eigenpairs, and the number of independent directions (ascending order is not assumed). */
static unsigned gram(const LabModeSet *s,const unsigned *index,unsigned count,Small g,Small v,double norm[LAB_CLUSTER_MAX]){
 for(unsigned i=0;i<count;i++){norm[i]=sqrt(wdot(s,index[i],s,index[i]));if(!(norm[i]>0))return 0;}
 for(unsigned i=0;i<count;i++)for(unsigned j=0;j<count;j++)g[i][j]=wdot(s,index[i],s,index[j])/(norm[i]*norm[j]);
 jacobi(count,g,v);unsigned rank=0;for(unsigned i=0;i<count;i++)rank+=g[i][i]>=DEPENDENT;return rank;
}
double lab_mode_capture(const LabModeSet *coarse,const unsigned *index,unsigned count,const LabModeSet *fine,unsigned t){
 if(!coarse||!fine||!index||!count||count>LAB_CLUSTER_MAX||coarse->samples!=fine->samples||coarse->components!=fine->components||t>=fine->modes)return 0;
 for(unsigned i=0;i<count;i++)if(index[i]>=coarse->modes)return 0;
 Small g,v;double norm[LAB_CLUSTER_MAX];if(!gram(coarse,index,count,g,v,norm))return 0;
 double phi=sqrt(wdot(fine,t,fine,t));if(!(phi>0))return 0;
 double b[LAB_CLUSTER_MAX];for(unsigned i=0;i<count;i++)b[i]=wdot(coarse,index[i],fine,t)/(norm[i]*phi);
 double c=0;for(unsigned p=0;p<count;p++){if(g[p][p]<DEPENDENT)continue;double proj=0;for(unsigned i=0;i<count;i++)proj+=v[i][p]*b[i];c+=proj*proj/g[p][p];}
 return c>1?1:c;
}
LabResult lab_mode_subspace(const LabModeSet *a,const unsigned *ia,unsigned na,const LabModeSet *b,const unsigned *ib,unsigned nb,double *minimum,double *mean,unsigned *rank_a,unsigned *rank_b){
 if(minimum){*minimum=0;}
 if(mean){*mean=0;}
 if(rank_a){*rank_a=0;}
 if(rank_b){*rank_b=0;}
 if(!a||!b||!ia||!ib||!na||!nb||na>LAB_CLUSTER_MAX||nb>LAB_CLUSTER_MAX||a->samples!=b->samples||a->components!=b->components)return lab_result(LAB_INVALID,0,"subspace comparison needs identical canonical grids and 1..8 modes");
 for(unsigned i=0;i<na;i++)if(ia[i]>=a->modes)return lab_result(LAB_INVALID,0,"subspace mode index");
 for(unsigned i=0;i<nb;i++)if(ib[i]>=b->modes)return lab_result(LAB_INVALID,0,"subspace mode index");
 Small ga,va,gb,vb;double na_[LAB_CLUSTER_MAX],nb_[LAB_CLUSTER_MAX];unsigned ra=gram(a,ia,na,ga,va,na_),rb=gram(b,ib,nb,gb,vb,nb_);
 if(rank_a){*rank_a=ra;}
 if(rank_b){*rank_b=rb;}
 if(!ra||!rb)return lab_result(LAB_OK,0,"degenerate subspace");
 /* Orthonormal coordinates: Q = U_unit V Lambda^{-1/2} over the independent eigen-directions. Cross matrix C = Qa^T W Qb. */
 unsigned pa[LAB_CLUSTER_MAX],pb[LAB_CLUSTER_MAX],ka=0,kb=0;for(unsigned p=0;p<na;p++)if(ga[p][p]>=DEPENDENT)pa[ka++]=p;for(unsigned p=0;p<nb;p++)if(gb[p][p]>=DEPENDENT)pb[kb++]=p;
 Small cross={{0}};
 for(unsigned i=0;i<ka;i++)for(unsigned j=0;j<kb;j++){
  LabSum s={0,0};
  for(unsigned x=0;x<na;x++)for(unsigned y=0;y<nb;y++)lab_sum_add(&s,va[x][pa[i]]*vb[y][pb[j]]*wdot(a,ia[x],b,ib[y])/(na_[x]*nb_[y]));
  cross[i][j]=lab_sum_value(&s)/sqrt(ga[pa[i]][pa[i]]*gb[pb[j]][pb[j]]);
 }
 Small cct={{0}},vec;for(unsigned i=0;i<ka;i++)for(unsigned j=0;j<ka;j++){double s=0;for(unsigned k=0;k<kb;k++)s+=cross[i][k]*cross[j][k];cct[i][j]=s;}
 jacobi(ka,cct,vec);double sigma[LAB_CLUSTER_MAX];for(unsigned i=0;i<ka;i++)sigma[i]=fmin(1,fmax(0,cct[i][i]));
 for(unsigned i=0;i<ka;i++)for(unsigned j=i+1;j<ka;j++)if(sigma[j]>sigma[i]){double x=sigma[i];sigma[i]=sigma[j];sigma[j]=x;}
 unsigned k=ka<kb?ka:kb;double low=1,sum=0;for(unsigned i=0;i<k;i++){low=fmin(low,sigma[i]);sum+=sigma[i];}
 if(minimum){*minimum=low;}
 if(mean){*mean=sum/k;}
 return lab_result(LAB_OK,0,"principal angles between mode subspaces");
}
/* Relative window of a cluster, from the identity-free series of lowest factors: twice the last relative change, the
   geometric tail of a slowly decaying sequence, never below 1 % and never above the 25 % band the certification accepts. */
static double cluster_window(const LabModeSet *sets,size_t levels){
 double w=.01;if(levels<2)return w;
 double f=sets[levels-1].values[0],d=f-sets[levels-2].values[0];if(!(f>0))return w;
 w=fmax(w,2*fabs(d)/f);
 if(levels>=3){double p=sets[levels-2].values[0]-sets[levels-3].values[0];if(d*p>0){double r=fabs(d/p);if(r>=.8)w=.25;else if(r>2./3)w=fmax(w,1.25*fabs(d)/f*r/(1-r));}}
 return fmin(w,.25);
}
/* Contiguous run of modes around `center` whose factors lie within relative `window` of the centre factor, nearest first, capped. */
static unsigned members(const LabModeSet *s,unsigned center,double window,unsigned cap,unsigned *out){
 unsigned lo=center,hi=center;double f=s->values[center];
 while(hi-lo+1<cap){
  double below=lo>0?fabs(s->values[lo-1]-f):INFINITY,above=hi+1<s->modes?fabs(s->values[hi+1]-f):INFINITY;
  if(fmin(below,above)>window*f)break;
  if(below<=above)lo--;else hi++;
 }
 for(unsigned i=lo;i<=hi;i++){out[i-lo]=i;}
 return hi-lo+1;
}
LabResult lab_mode_track(const LabModeSet *sets,size_t levels,LabModeTrack *out){
 if(!sets||!out||levels<1||levels>LAB_MODE_TRACK_LEVELS)return lab_result(LAB_INVALID,0,"mode tracking needs 1..16 levels");
 for(size_t k=0;k<levels;k++)if(!sets[k].modes||sets[k].modes>COMPARE_MAX||sets[k].samples!=sets[0].samples||sets[k].components!=sets[0].components||sets[k].buckling!=sets[0].buckling)return lab_result(LAB_INVALID,0,"mode tracking needs identical canonical grids");
 memset(out,0,sizeof *out);out->levels=levels;size_t finest=levels-1;unsigned tracked[LAB_MODE_TRACK_LEVELS]={0};
 out->window=cluster_window(sets,levels);
 out->rank[finest]=0;out->vrank[finest]=0;out->value[finest]=sets[finest].values[0];out->lowest[finest]=sets[finest].values[0];out->mac_previous[finest]=1;out->mac_finest[finest]=1;out->span[finest]=1;
 unsigned fm[COMPARE_MAX];out->finest_cluster=members(sets+finest,0,out->window,COMPARE_MAX,fm);out->cluster[finest]=out->finest_cluster;
 out->complete=out->finest_cluster<sets[finest].modes;
 for(size_t k=finest;k>0;k--){
  const LabModeSet *fine=sets+k,*coarse=sets+k-1;const unsigned nc=coarse->modes,nf=fine->modes;
  double mac[COMPARE_MAX]={0};unsigned best=0;for(unsigned j=0;j<nc;j++){mac[j]=lab_mode_mac(fine,tracked[k],coarse,j);if(mac[j]>mac[best])best=j;}
  double bm=mac[best],sm=0;for(unsigned j=0;j<nc;j++)if(j!=best&&mac[j]>sm)sm=mac[j];
  out->mac_previous[k]=bm;out->mac_second[k]=sm;
  /* Identity span: the coarse modes within the window of the best match (nearest first, at most LAB_CLUSTER_MAX_SPAN). The window is the
     uncertainty of the lowest factor on the FINEST levels, not the larger error of a coarse level: two coarse modes whose factors differ by more
     than that are two candidates with different values, never one cluster. A coarse link that is not clean is trimmed (verification_run.c). */
  unsigned span[LAB_CLUSTER_MAX_SPAN],ns=0;unsigned reach_last=0;
  {unsigned run[COMPARE_MAX];unsigned nr=members(coarse,best,out->window,LAB_CLUSTER_MAX_SPAN,run);for(unsigned i=0;i<nr;i++)span[ns++]=run[i];
   unsigned full[COMPARE_MAX];unsigned nf2=members(coarse,best,out->window,COMPARE_MAX,full);reach_last=full[nf2-1];}
  /* Competitors: coarse modes that resemble the finer mode above max(0.70, best - 0.2) and have no better partner among the
     finer modes. A near-parallel neighbour that a finer neighbour explains is not ambiguity (non-orthogonal K/Kg modes). Inside the
     identity span an unexplained competitor belongs to the cluster; outside it the candidates have different factors: ambiguous. */
  const double threshold=fmax(.70,bm-.2);bool inside[COMPARE_MAX]={0},unexplained[COMPARE_MAX]={0};
  for(unsigned i=0;i<ns;i++)inside[span[i]]=true;
  unsigned outside=0,parallel=0;
  /* Decisive preference only: a finer neighbour explains a runner-up when it correlates better by more than DECISIVE; a near tie is noise. */
  const double DECISIVE=.05;
  /* Reciprocity of the best match: its own best partner among the finer modes must be the tracked one (up to DECISIVE). */
  bool reciprocal=true;for(unsigned q=0;q<nf&&reciprocal;q++)if(q!=tracked[k]&&lab_mode_mac(coarse,best,fine,q)>bm+DECISIVE)reciprocal=false;
  /* A coarse set whose window cluster reaches its last computed mode may have lost members (partial spectrum, dense cluster): competitors cannot be excluded. */
  const bool coarse_truncated=reach_last+1>=nc;
  for(unsigned j=0;j<nc;j++){
   if(j==best||mac[j]<=threshold)continue;
   bool explained=false;for(unsigned q=0;q<nf&&!explained;q++)if(q!=tracked[k]&&lab_mode_mac(coarse,j,fine,q)>mac[j]+DECISIVE)explained=true;
   if(explained)continue;
   unexplained[j]=true;if(inside[j])parallel++;else outside++;
  }
  double value=coarse->values[best];unsigned flags=0,used=1,value_mode=best;
  if(!reciprocal||coarse_truncated)flags|=LAB_MODE_FLAG_AMBIGUOUS;
  if(bm>=.90){
   if(outside)flags|=LAB_MODE_FLAG_AMBIGUOUS;
   else if(parallel){flags|=LAB_MODE_FLAG_CLUSTER;for(unsigned j=0;j<nc;j++)if(unexplained[j]&&inside[j]&&coarse->values[j]<value){value=coarse->values[j];value_mode=j;}used=1+parallel;}
  }else{
   double capture=lab_mode_capture(coarse,span,ns,fine,tracked[k]);
   if(!outside&&ns>1&&capture>=.80){flags|=LAB_MODE_FLAG_CLUSTER;for(unsigned i=0;i<ns;i++)if(coarse->values[span[i]]<value){value=coarse->values[span[i]];value_mode=span[i];}used=ns;out->mac_previous[k]=capture;}
   else if(bm>=.80&&!outside){/* accepted for continuity; mac_previous below 0.90 makes the study uncertain */}
   else if(bm>=.80)flags|=LAB_MODE_FLAG_AMBIGUOUS;
   else{out->first=k;break;}
  }
  out->span[k-1]=used;out->vrank[k-1]=value_mode;
  tracked[k-1]=best;out->rank[k-1]=best;out->value[k-1]=value;out->lowest[k-1]=coarse->values[0];out->flags[k]|=flags;
  if(best!=tracked[k])out->flags[k-1]|=LAB_MODE_FLAG_SWITCHED;
  if(k==1)out->first=0;
 }
 if(finest==0)out->first=0;
 /* Cluster of each retained level and its principal angles against the next finer one; size changes are events, not failures. */
 unsigned previous[COMPARE_MAX],np=0,current[COMPARE_MAX];
 for(size_t k=out->first;k<=finest;k++){
  unsigned nc=members(sets+k,tracked[k],out->window,COMPARE_MAX,current);out->cluster[k]=nc;
  if(k>out->first){
   if(np&&nc&&np<=LAB_CLUSTER_MAX&&nc<=LAB_CLUSTER_MAX){LabResult st=lab_mode_subspace(sets+k-1,previous,np,sets+k,current,nc,&out->subspace_min[k],&out->subspace_mean[k],NULL,NULL);(void)st;}
   if(nc<np){out->flags[k]|=LAB_MODE_FLAG_SPLIT;out->splits++;}else if(nc>np){out->flags[k]|=LAB_MODE_FLAG_MERGED;out->merges++;}
  }
  memcpy(previous,current,sizeof current);np=nc;
 }
 /* The chain must not drift: every kept level is also correlated with the finest tracked mode (single modes) or its cluster. */
 for(size_t k=out->first;k<finest;k++){
  double direct=lab_mode_mac(sets+finest,tracked[finest],sets+k,tracked[k]);
  if(out->flags[k+1]&LAB_MODE_FLAG_CLUSTER||out->cluster[k]>1){unsigned run[COMPARE_MAX];unsigned nr=members(sets+k,tracked[k],out->window,LAB_CLUSTER_MAX_SPAN,run);direct=fmax(direct,lab_mode_capture(sets+k,run,nr,sets+finest,tracked[finest]));}
  out->mac_finest[k]=direct;if(direct<.80)out->flags[k]|=LAB_MODE_FLAG_DRIFT;
 }
 out->mac_previous[out->first]=1;
 return lab_result(LAB_OK,0,"physical mode or cluster tracked backwards from the finest level");
}
