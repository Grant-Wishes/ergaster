#include "lab/structural.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
static const unsigned edges[6][2]={{0,1},{1,2},{0,2},{0,3},{1,3},{2,3}};
static uint64_t key(uint32_t a,uint32_t b){return a<b?((uint64_t)a<<32)|b:((uint64_t)b<<32)|a;}
static int compare(const void *a,const void *b){uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;return x<y?-1:x>y;}
static size_t find(const uint64_t *keys,size_t n,uint64_t value){size_t lo=0,hi=n;while(lo<hi){size_t mid=lo+(hi-lo)/2;if(keys[mid]<value)lo=mid+1;else hi=mid;}return lo;}
LabResult lab_fem_quadratic_mesh(LabFemMesh *m){
 if(!m||m->order==2||!m->element_count||m->element_count>LAB_FEM_SANITY_TETS||m->node_count>LAB_FEM_SANITY_NODES)return lab_result(LAB_INVALID,0,"invalid T10 mesh promotion");
 size_t count=m->element_count*6;uint64_t *keys=malloc(count*sizeof *keys);if(!keys)return lab_result(LAB_OOM,0,"T10 edge table");
 for(size_t i=0;i<m->element_count;i++)for(unsigned j=0;j<6;j++)keys[6*i+j]=key(m->elements[i].node[edges[j][0]],m->elements[i].node[edges[j][1]]);
 qsort(keys,count,sizeof *keys,compare);size_t unique=0;for(size_t i=0;i<count;i++)if(!i||keys[i]!=keys[i-1])keys[unique++]=keys[i];
 if(unique>LAB_FEM_SANITY_NODES-m->node_count){free(keys);return lab_result(LAB_INVALID,0,"T10 node count beyond the sanity cap");}
 LabVec3 *nodes=malloc((m->node_count+unique)*sizeof *nodes);if(!nodes){free(keys);return lab_result(LAB_OOM,0,"T10 nodes");}memcpy(nodes,m->nodes,m->node_count*sizeof *nodes);
 for(size_t i=0;i<unique;i++){uint32_t a=(uint32_t)(keys[i]>>32),b=(uint32_t)keys[i];nodes[m->node_count+i]=lab_mul(lab_add(m->nodes[a],m->nodes[b]),.5);}
 for(size_t i=0;i<m->element_count;i++)for(unsigned j=0;j<6;j++)m->elements[i].node[4+j]=(uint32_t)(m->node_count+find(keys,unique,key(m->elements[i].node[edges[j][0]],m->elements[i].node[edges[j][1]])));
 for(size_t i=0;i<m->facet_count;i++)for(unsigned j=0;j<3;j++)m->facets[i].node[3+j]=(uint32_t)(m->node_count+find(keys,unique,key(m->facets[i].node[j],m->facets[i].node[(j+1)%3])));
 free(m->nodes);m->nodes=nodes;m->node_count+=unique;m->order=2;free(keys);return lab_result(LAB_OK,0,"shared deterministic affine T10 edge nodes");
}
LabResult lab_fem_shape(const LabVec3 p[4],unsigned order,const double l[4],double shape[10],double gradient[10][3],double *volume){
 if(!p||!l||!shape||!gradient||!volume||order>2)return lab_result(LAB_INVALID,0,"invalid tetra shape request");
 LabVec3 a=lab_sub(p[1],p[0]),b=lab_sub(p[2],p[0]),c=lab_sub(p[3],p[0]);double det=lab_dot(a,lab_cross(b,c));if(!isfinite(det)||det<=1e-30)return lab_result(LAB_FEM_BAD_ELEMENT,0,"nonpositive affine tetra Jacobian");
 LabVec3 g[4];g[1]=lab_mul(lab_cross(b,c),1/det);g[2]=lab_mul(lab_cross(c,a),1/det);g[3]=lab_mul(lab_cross(a,b),1/det);g[0]=lab_mul(lab_add(lab_add(g[1],g[2]),g[3]),-1);double d[4][3];for(unsigned i=0;i<4;i++){d[i][0]=g[i].x;d[i][1]=g[i].y;d[i][2]=g[i].z;}
 memset(shape,0,10*sizeof *shape);memset(gradient,0,30*sizeof(double));*volume=det/6;
 for(unsigned i=0;i<4;i++){shape[i]=order==2?l[i]*(2*l[i]-1):l[i];for(unsigned j=0;j<3;j++)gradient[i][j]=(order==2?4*l[i]-1:1)*d[i][j];}
 if(order==2)for(unsigned i=0;i<6;i++){unsigned a0=edges[i][0],b0=edges[i][1];shape[4+i]=4*l[a0]*l[b0];for(unsigned j=0;j<3;j++)gradient[4+i][j]=4*(l[a0]*d[b0][j]+l[b0]*d[a0][j]);}
 return lab_result(LAB_OK,0,"affine tetra shape");
}
/* Exact simplex integration of Ni Nj (degree four); V-normalized moments. */
static double moment(const unsigned powers[4]){static const double factorial[]={1,1,2,6,24,120,720,5040};unsigned degree=0;double value=6;for(unsigned i=0;i<4;i++){degree+=powers[i];value*=factorial[powers[i]];}return value/factorial[3+degree];}
LabResult lab_fem_quadratic_element(const LabVec3 p[4],double young,double poisson,double k[30][30],double thermal[30],double mass[10][10]){
 double d[6][6];LabResult result=lab_fem_constitutive(young,poisson,d);if(result.code)return result;memset(k,0,900*sizeof(double));memset(thermal,0,30*sizeof(double));memset(mass,0,100*sizeof(double));double volume=0;
 const double high=.58541019662496845446,low=.13819660112501051518;
 for(unsigned q=0;q<4;q++){double l[4]={low,low,low,low},n[10],g[10][3],b[6][30]={{0}};l[q]=high;result=lab_fem_shape(p,2,l,n,g,&volume);if(result.code)return result;
  for(unsigned i=0;i<10;i++){b[0][3*i]=g[i][0];b[1][3*i+1]=g[i][1];b[2][3*i+2]=g[i][2];b[3][3*i]=g[i][1];b[3][3*i+1]=g[i][0];b[4][3*i+1]=g[i][2];b[4][3*i+2]=g[i][1];b[5][3*i]=g[i][2];b[5][3*i+2]=g[i][0];}
  double db[6][30]={{0}};for(unsigned a=0;a<6;a++)for(unsigned j=0;j<30;j++)for(unsigned c=0;c<6;c++)db[a][j]+=d[a][c]*b[c][j];
  for(unsigned i=0;i<30;i++){for(unsigned a=0;a<6;a++)for(unsigned j=0;j<3;j++)thermal[i]+=volume*.25*b[a][i]*d[a][j];for(unsigned j=0;j<30;j++)for(unsigned a=0;a<6;a++)k[i][j]+=volume*.25*b[a][i]*db[a][j];}
 }
 unsigned power[10][2][4]={{{0}}};double coefficient[10][2]={{0}};
 for(unsigned i=0;i<10;i++)if(i<4){power[i][0][i]=2;coefficient[i][0]=2;power[i][1][i]=1;coefficient[i][1]=-1;}else{power[i][0][edges[i-4][0]]=power[i][0][edges[i-4][1]]=1;coefficient[i][0]=4;}
 for(unsigned i=0;i<10;i++)for(unsigned j=0;j<10;j++)for(unsigned a=0;a<2;a++)for(unsigned b=0;b<2;b++){unsigned powers[4];for(unsigned c=0;c<4;c++)powers[c]=power[i][a][c]+power[j][b][c];mass[i][j]+=volume*coefficient[i][a]*coefficient[j][b]*moment(powers);}
 return result;
}

LabResult lab_fem_recover_stress(const LabStructuralResult *r,double *out,size_t count){
 if(!r||!out||count!=r->mesh.node_count)return lab_result(LAB_INVALID,0,"recovery needs six stresses per mesh node");
 double *buffer=calloc(count*7,sizeof *buffer);if(!buffer)return lab_result(LAB_OOM,r->study,"nodal recovery buffers");double *weight=buffer+count*6;
 for(size_t e=0;e<r->mesh.element_count;e++){const LabFemTet *t=r->mesh.elements+e;for(unsigned i=0;i<lab_fem_nodes(&r->mesh);i++){size_t node=t->node[i];weight[node]+=t->volume;for(unsigned j=0;j<6;j++)buffer[6*node+j]+=t->volume*r->elements[e].stress[j];}}
 for(size_t i=0;i<count;i++){if(weight[i]<=0){free(buffer);return lab_result(LAB_FEM_BAD_ELEMENT,r->study,"unconnected recovery node");}for(unsigned j=0;j<6;j++)buffer[6*i+j]/=weight[i];}
 memcpy(out,buffer,count*6*sizeof(double));free(buffer);return lab_result(LAB_OK,r->study,"volume-weighted centroid stress recovery; raw quadrature unchanged");
}
LabResult lab_fem_thermal_load(const LabVec3 p[4],unsigned order,double young,double poisson,double alpha,double reference,const double *temperature,double *force,double *self_energy){
 double shape[10],gradient[10][3],volume,constitutive[6][6];LabResult r=lab_fem_constitutive(young,poisson,constitutive);if(r.code)return r;unsigned en=order==2?10:4;memset(force,0,30*sizeof(double));*self_energy=0;
 const double points[]={.1127016653792583,.5,.8872983346207417},weights[]={5./18,4./9,5./18};double modulus=young/(1-2*poisson);
 for(unsigned a=0;a<3;a++)for(unsigned b=0;b<3;b++)for(unsigned c=0;c<3;c++){double x=points[a],y=(1-x)*points[b],z=(1-x)*(1-points[b])*points[c],l[4]={1-x-y-z,x,y,z};r=lab_fem_shape(p,order,l,shape,gradient,&volume);if(r.code)return r;double t=0;for(unsigned i=0;i<en;i++)t+=shape[i]*temperature[i];double weight=6*volume*weights[a]*weights[b]*weights[c]*(1-x)*(1-x)*(1-points[b]);for(unsigned i=0;i<en;i++)for(unsigned axis=0;axis<3;axis++)force[3*i+axis]+=weight*gradient[i][axis]*modulus*alpha*(t-reference);}
 double mass[10][10]={{0}};if(en==10){double k[30][30],thermal[30];r=lab_fem_quadratic_element(p,young,poisson,k,thermal,mass);if(r.code)return r;}else for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)mass[i][j]=volume*(i==j?.1:.05);
 for(unsigned i=0;i<en;i++)for(unsigned j=0;j<en;j++)*self_energy+=1.5*modulus*alpha*alpha*(temperature[i]-reference)*mass[i][j]*(temperature[j]-reference);
 return r;
}
