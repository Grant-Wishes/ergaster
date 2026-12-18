#include "cfd_internal.h"
#include "lab/platform.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
struct LabCfdCache {uint64_t key,hash;LabId study;unsigned char *solid;size_t count,builds;};
LabCfdCache *lab_cfd_cache_create(void){return calloc(1,sizeof(LabCfdCache));}
void lab_cfd_cache_destroy(LabCfdCache *c){if(c){free(c->solid);free(c);}}
size_t lab_cfd_cache_builds(const LabCfdCache *c){return c?c->builds:0;}
static bool fluid(const LabCfd *c,int i,int j){
 int nx=(int)c->s.nx,ny=(int)c->s.ny;if(c->periodic[0]){if(i==0)i=nx;if(i==nx+1)i=1;}if(c->periodic[1]){if(j==0)j=ny;if(j==ny+1)j=1;}
 return i>=1&&i<=nx&&j>=1&&j<=ny&&!c->grid.solid[(size_t)(j-1)*c->s.nx+(unsigned)(i-1)];
}
static bool active_u(const LabCfd *c,int i,int j){return fluid(c,i,j)&&fluid(c,i+1,j);}
static bool active_v(const LabCfd *c,int i,int j){return fluid(c,i,j)&&fluid(c,i,j+1);}
static double get_u(const LabCfd *c,const double *u,int i,int j){int nx=(int)c->s.nx,ny=(int)c->s.ny;if(c->periodic[0]){while(i<0)i+=nx;while(i>=nx)i-=nx;}if(c->periodic[1]){if(j==0)j=ny;if(j==ny+1)j=1;}return u[CFD_AT(c,i,j)];}
static double get_v(const LabCfd *c,const double *v,int i,int j){int nx=(int)c->s.nx,ny=(int)c->s.ny;if(c->periodic[0]){if(i==0)i=nx;if(i==nx+1)i=1;}if(c->periodic[1]){while(j<0)j+=ny;while(j>=ny)j-=ny;}return v[CFD_AT(c,i,j)];}
static void velocity_boundaries(LabCfd *c,double *u,double *v,bool prediction){
 int nx=(int)c->s.nx,ny=(int)c->s.ny;
 for(int j=1;j<=ny;j++){
  if(c->periodic[0]){u[CFD_AT(c,nx,j)]=u[CFD_AT(c,0,j)];v[CFD_AT(c,0,j)]=v[CFD_AT(c,nx,j)];v[CFD_AT(c,nx+1,j)]=v[CFD_AT(c,1,j)];}
  else for(unsigned f=0;f<2;f++){int at=f?nx:0,adj=f?nx-1:1,vg=f?nx+1:0,vi=f?nx:1;const LabFluidBC *b=c->bc+f;
   if(b->type==2){if(prediction)u[CFD_AT(c,at,j)]=u[CFD_AT(c,adj,j)];}else u[CFD_AT(c,at,j)]=b->type==1?b->u:0;
   v[CFD_AT(c,vg,j)]=(b->type==2||b->type==3)?v[CFD_AT(c,vi,j)]:2*b->v-v[CFD_AT(c,vi,j)];
  }
 }
 for(int i=1;i<=nx;i++){
  if(c->periodic[1]){v[CFD_AT(c,i,ny)]=v[CFD_AT(c,i,0)];u[CFD_AT(c,i,0)]=u[CFD_AT(c,i,ny)];u[CFD_AT(c,i,ny+1)]=u[CFD_AT(c,i,1)];}
  else for(unsigned f=2;f<4;f++){int at=f==3?ny:0,adj=f==3?ny-1:1,ug=f==3?ny+1:0,ui=f==3?ny:1;const LabFluidBC *b=c->bc+f;
   if(b->type==2){if(prediction)v[CFD_AT(c,i,at)]=v[CFD_AT(c,i,adj)];}else v[CFD_AT(c,i,at)]=b->type==1?b->v:0;
   u[CFD_AT(c,i,ug)]=(b->type==2||b->type==3)?u[CFD_AT(c,i,ui)]:2*b->u-u[CFD_AT(c,i,ui)];
  }
 }
 /* Periodic face tangential ghost corners are needed by momentum stencils. */
 if(c->periodic[0]){u[CFD_AT(c,0,0)]=u[CFD_AT(c,nx,0)];u[CFD_AT(c,0,ny+1)]=u[CFD_AT(c,nx,ny+1)];}
 if(c->periodic[1]){v[CFD_AT(c,0,0)]=v[CFD_AT(c,0,ny)];v[CFD_AT(c,nx+1,0)]=v[CFD_AT(c,nx+1,ny)];}
 for(int j=1;j<=ny;j++)for(int i=1;i<nx;i++)if(!active_u(c,i,j))u[CFD_AT(c,i,j)]=0;
 for(int j=1;j<ny;j++)for(int i=1;i<=nx;i++)if(!active_v(c,i,j))v[CFD_AT(c,i,j)]=0;
}
static int adjacent(const LabCfd *c,int i,int j,unsigned f){if(f==0)i--;if(f==1)i++;if(f==2)j--;if(f==3)j++;int nx=(int)c->s.nx,ny=(int)c->s.ny;if(c->periodic[0]){if(i==0)i=nx;if(i==nx+1)i=1;}if(c->periodic[1]){if(j==0)j=ny;if(j==ny+1)j=1;}if(i<1||i>nx||j<1||j>ny)return -1;return (j-1)*nx+i-1;}
static LabResult pressure_pattern(LabCfd *c){
 LabSparse *a=&c->matrix;a->n=c->cells;a->row=calloc(a->n+1,sizeof *a->row);a->col=calloc(a->n*5,sizeof *a->col);a->value=calloc(a->n*5,sizeof *a->value);a->diagonal=calloc(a->n,sizeof *a->diagonal);if(!a->row||!a->col||!a->value||!a->diagonal)return lab_result(LAB_OOM,c->s.id,"CFD CSR pressure allocation");
 size_t first=SIZE_MAX;
 for(unsigned j=1;j<=c->s.ny;j++)for(unsigned i=1;i<=c->s.nx;i++){
  size_t row=(j-1)*c->s.nx+i-1;a->row[row]=a->nnz;uint32_t cols[5]={(uint32_t)row};double vals[5]={0};unsigned count=1;
  if(c->grid.solid[row]){c->fixed[row]=1;vals[0]=1;}
  else{if(first==SIZE_MAX)first=row;for(unsigned f=0;f<4;f++){double h=f<2?c->grid.dx:c->grid.dy,w=1/(h*h);int nb=adjacent(c,(int)i,(int)j,f);if(nb>=0&&!c->grid.solid[nb]){vals[0]+=w;cols[count]=(uint32_t)nb;vals[count++]=-w;}else if(nb<0&&c->bc[f].type==2)vals[0]+=2*w;}}
  a->diagonal[row]=vals[0];for(unsigned k=1;k<count;k++)for(unsigned z=k;z>0&&cols[z]<cols[z-1];z--){uint32_t t=cols[z];cols[z]=cols[z-1];cols[z-1]=t;double d=vals[z];vals[z]=vals[z-1];vals[z-1]=d;}
  for(unsigned k=0;k<count;k++){a->col[a->nnz]=cols[k];a->value[a->nnz++]=vals[k];}
 }
 a->row[a->n]=a->nnz;if(first==SIZE_MAX)return lab_result(LAB_CFD_GRID_FAILED,c->s.id,"CFD domain has no fluid cells");
 /* One connected fluid region required. Do not silently pin isolated pockets. */
 unsigned char *seen=calloc(c->cells,1);size_t *queue=malloc(c->cells*sizeof *queue);if(!seen||!queue){free(seen);free(queue);return lab_result(LAB_OOM,0,"CFD connectivity");}size_t used=1;queue[0]=first;seen[first]=1;
 for(size_t k=0;k<used;k++){size_t row=queue[k];for(size_t z=a->row[row];z<a->row[row+1];z++){size_t nb=a->col[z];if(!seen[nb]){seen[nb]=1;queue[used++]=nb;}}}
 bool connected=true;for(size_t i=0;i<c->cells;i++)if(!c->grid.solid[i]&&!seen[i])connected=false;free(queue);free(seen);if(!connected)return lab_result(LAB_CFD_GRID_FAILED,c->s.id,"disconnected fluid pockets: use separate studies");
 if(!c->outlet)c->fixed[first]=1;
 LabResult ic=lab_sparse_ic0(a,c->fixed);if(ic.code)return ic;
 return lab_result(LAB_OK,c->s.id,"connected Cartesian pressure graph");
}
void lab_cfd_destroy(LabCfd *c){if(!c)return;lab_cartesian_destroy(c->cartesian);lab_sparse_execution_free(&c->execution);lab_project_free(&c->definition);lab_rans_destroy(c->rans);lab_compressible_destroy(c->gas);free(c->grid.solid);free(c->w);free(c->wn);free(c->u);free(c->v);free(c->p);free(c->t);free(c->un);free(c->vn);free(c->tn);free(c->temperature_correction);free(c->temperature_trial_correction);free(c->rhs);free(c->solution);free(c->fixed);lab_sparse_free(&c->matrix);free(c);}
LabResult lab_cfd_create_cached(const LabProject *p,LabId study,LabCfdCache *cache,LabCfd **out){
 if(!out||!p)return lab_result(LAB_INVALID,study,"missing CFD definition/output");
 *out=NULL;const LabFluidStudy *s=lab_fluid_study(p,study);if(!s)return lab_result(LAB_NOT_FOUND,study,"CFD study missing");LabResult r=lab_validate(p);if(r.code)return r;
 if(s->flow_model==2)return lab_compressible_create(p,study,out);
 if(s->nz)return lab_cfd3_create(p,study,out);
 LabCfd *c=calloc(1,sizeof *c);if(!c)return lab_result(LAB_OOM,study,"CFD runtime");c->s=*s;c->m=*lab_fluid_medium(p,s->medium);if(!lab_project_clone(&c->definition,p))goto oom;c->definition_hash=lab_cfd_definition_hash(p);if(!c->definition_hash)goto oom;
 for(unsigned f=0;f<4;f++)c->bc[f]=(LabFluidBC){.face=f,.temperature=s->temperature};
 for(size_t i=0;i<p->fluid_bcs_count;i++)if(p->fluid_bcs[i].study==study)c->bc[p->fluid_bcs[i].face]=p->fluid_bcs[i];
 for(unsigned axis=0;axis<2;axis++){unsigned a=2*axis,b=a+1;c->periodic[axis]=c->bc[a].type==4;if(c->periodic[axis]!=(c->bc[b].type==4)){r=lab_result(LAB_CFD_INVALID_BOUNDARY,study,"periodic boundaries require opposite pair");goto fail;}}
 for(unsigned f=0;f<4;f++)if(c->bc[f].type==2)c->outlet=true;
 c->cells=(size_t)s->nx*s->ny;c->pitch=s->nx+2;c->size=c->pitch*(s->ny+2);c->grid=(LabCfdGrid){.nx=s->nx,.ny=s->ny,.x=s->x,.y=s->y,.z=s->z,.dx=s->width/s->nx,.dy=s->height/s->ny,.depth=s->depth};
 c->grid.solid=calloc(c->cells,1);c->fixed=calloc(c->cells,1);if(!c->grid.solid||!c->fixed)goto oom;
#define ALLOC(field,count) c->field=calloc(count,sizeof(double));if(!c->field)goto oom
 ALLOC(u,c->size);ALLOC(v,c->size);ALLOC(p,c->size);ALLOC(t,c->size);ALLOC(un,c->size);ALLOC(vn,c->size);ALLOC(tn,c->size);ALLOC(temperature_correction,c->size);ALLOC(temperature_trial_correction,c->size);ALLOC(rhs,c->cells);ALLOC(solution,c->cells);
#undef ALLOC
 bool cached=cache&&cache->key==c->definition_hash&&cache->study==study&&cache->count==c->cells;
 if(cached){memcpy(c->grid.solid,cache->solid,c->cells);c->grid.hash=cache->hash;}else{r=lab_cfd_classify(c);if(r.code)goto fail;}
 for(unsigned j=0;j<s->ny;j++)for(unsigned i=0;i<s->nx;i++)if(c->grid.solid[j*s->nx+i]){
  bool edge[4]={i==0,i+1==s->nx,j==0,j+1==s->ny};for(unsigned f=0;f<4;f++)if(edge[f]&&c->bc[f].type!=0&&c->bc[f].type!=3){r=lab_result(LAB_CFD_INVALID_BOUNDARY,study,"obstacle touches open/periodic boundary; extend the fluid domain");goto fail;}
 }
 r=pressure_pattern(c);if(r.code)goto fail;
 for(size_t i=0;i<c->size;i++){c->u[i]=s->u;c->v[i]=s->v;c->t[i]=s->temperature;}velocity_boundaries(c,c->u,c->v,true);
 c->d.memory_bytes=sizeof *c+lab_project_bytes(&c->definition)+9*c->size*sizeof(double)+c->cells*(7*sizeof(double)+2+sizeof(size_t))+c->matrix.nnz*(2*sizeof(double)+sizeof(uint32_t));c->d.maximum_temperature=s->temperature;
 if(s->obstacle)c->d.warnings|=2;
 if(cache&&!cached){unsigned char *copy=malloc(c->cells);if(!copy)goto oom;memcpy(copy,c->grid.solid,c->cells);free(cache->solid);cache->solid=copy;cache->key=c->definition_hash;cache->hash=c->grid.hash;cache->study=study;cache->count=c->cells;cache->builds++;}
 r=lab_rans_create(c);if(r.code)goto fail;
 *out=c;return lab_result(LAB_OK,study,"2D staggered Cartesian CFD ready");
 oom:r=lab_result(LAB_OOM,study,"CFD allocation");fail:lab_cfd_destroy(c);return r;
}
static double flux(double speed,double left,double right){return speed*(speed>=0?left:right);}
static double limited(double a,double b){return a*b<=0?0:copysign(fmin(fabs(a),fabs(b)),a);}
static double momentum_flux(const LabCfd *c,const double *field,bool u,int i,int j,unsigned axis,double speed){
 double (*get)(const LabCfd*,const double*,int,int)=u?get_u:get_v;int di=axis==0,dj=axis==1;double l=get(c,field,i,j),r=get(c,field,i+di,j+dj);if(!c->s.advection)return flux(speed,l,r);
 int il=i-di,jl=j-dj,ir=i+2*di,jr=j+2*dj;if(il<0)il=0;if(jl<0)jl=0;if(ir>(int)c->s.nx+1)ir=(int)c->s.nx+1;if(jr>(int)c->s.ny+1)jr=(int)c->s.ny+1;
 return speed*(speed>=0?l+.5*limited(l-get(c,field,il,jl),r-l):r-.5*limited(r-l,get(c,field,ir,jr)-r));
}
static double thermal_slope(const LabCfd *c,int row,unsigned axis){int i=row%(int)c->s.nx+1,j=row/(int)c->s.nx+1,l=adjacent(c,i,j,axis*2),r=adjacent(c,i,j,axis*2+1);if(l<0||r<0||c->grid.solid[l]||c->grid.solid[r])return 0;double value=c->t[CFD_AT(c,i,j)],left=c->t[CFD_AT(c,l%(int)c->s.nx+1,l/(int)c->s.nx+1)],right=c->t[CFD_AT(c,r%(int)c->s.nx+1,r/(int)c->s.nx+1)];return limited(value-left,right-value);}
static void momentum(LabCfd *c,double dt){
 int nx=(int)c->s.nx,ny=(int)c->s.ny;double dx=c->grid.dx,dy=c->grid.dy,nu=c->m.viscosity/c->m.density;memcpy(c->un,c->u,c->size*sizeof(double));memcpy(c->vn,c->v,c->size*sizeof(double));
 for(int j=1;j<=ny;j++)for(int i=c->periodic[0]?0:1;i<nx;i++)if(active_u(c,i,j)){
  double a=get_u(c,c->u,i,j),l=get_u(c,c->u,i-1,j),r=get_u(c,c->u,i+1,j),b=get_u(c,c->u,i,j-1),t=get_u(c,c->u,i,j+1);
  if(j>1&&!active_u(c,i,j-1))b=-a;
  if(j<ny&&!active_u(c,i,j+1))t=-a;
  double top=(get_v(c,c->v,i,j)+get_v(c,c->v,i+1,j))/2,bot=(get_v(c,c->v,i,j-1)+get_v(c,c->v,i+1,j-1))/2;
  double adv=(!c->s.advection||c->s.obstacle)?(flux((a+r)/2,a,r)-flux((a+l)/2,l,a))/dx+(flux(top,a,t)-flux(bot,b,a))/dy:(momentum_flux(c,c->u,true,i,j,0,(a+r)/2)-momentum_flux(c,c->u,true,i-1,j,0,(a+l)/2))/dx+(momentum_flux(c,c->u,true,i,j,1,top)-momentum_flux(c,c->u,true,i,j-1,1,bot))/dy;
  c->un[CFD_AT(c,i,j)]=a+dt*(-adv+nu*((l-2*a+r)/(dx*dx)+(b-2*a+t)/(dy*dy))+c->s.ax);
 }
 for(int j=c->periodic[1]?0:1;j<ny;j++)for(int i=1;i<=nx;i++)if(active_v(c,i,j)){
  double a=get_v(c,c->v,i,j),l=get_v(c,c->v,i-1,j),r=get_v(c,c->v,i+1,j),b=get_v(c,c->v,i,j-1),t=get_v(c,c->v,i,j+1);
  if(i>1&&!active_v(c,i-1,j))l=-a;
  if(i<nx&&!active_v(c,i+1,j))r=-a;
  double right=(get_u(c,c->u,i,j)+get_u(c,c->u,i,j+1))/2,left=(get_u(c,c->u,i-1,j)+get_u(c,c->u,i-1,j+1))/2;
  double adv=(!c->s.advection||c->s.obstacle)?(flux(right,a,r)-flux(left,l,a))/dx+(flux((a+t)/2,a,t)-flux((a+b)/2,b,a))/dy:(momentum_flux(c,c->v,false,i,j,0,right)-momentum_flux(c,c->v,false,i-1,j,0,left))/dx+(momentum_flux(c,c->v,false,i,j,1,(a+t)/2)-momentum_flux(c,c->v,false,i,j-1,1,(a+b)/2))/dy;
  c->vn[CFD_AT(c,i,j)]=a+dt*(-adv+nu*((l-2*a+r)/(dx*dx)+(b-2*a+t)/(dy*dy))+c->s.ay);
 }
 lab_rans_momentum(c,dt);
 velocity_boundaries(c,c->un,c->vn,true);
}
static LabResult project(LabCfd *c,double dt){
 double dx=c->grid.dx,dy=c->grid.dy,total=0,scale=0;unsigned nx=c->s.nx,ny=c->s.ny;
 for(unsigned j=1;j<=ny;j++)for(unsigned i=1;i<=nx;i++){
  size_t row=(j-1)*nx+i-1;c->rhs[row]=0;c->solution[row]=c->fixed[row]?0:c->p[CFD_AT(c,i,j)];if(c->grid.solid[row])continue;
  double div=(c->un[CFD_AT(c,i,j)]-c->un[CFD_AT(c,i-1,j)])/dx+(c->vn[CFD_AT(c,i,j)]-c->vn[CFD_AT(c,i,j-1)])/dy;total+=div;scale+=fabs(div);c->rhs[row]=-c->m.density*div/dt;
  for(unsigned f=0;f<4;f++)if(adjacent(c,(int)i,(int)j,f)<0&&c->bc[f].type==2){double h=f<2?dx:dy;c->rhs[row]+=2*c->bc[f].pressure/(h*h);}
  if(c->fixed[row])c->rhs[row]=0;
 }
 if(!c->outlet&&fabs(total)>1e-9*fmax(1,scale))return lab_result(LAB_CFD_INVALID_BOUNDARY,c->s.id,"closed-domain boundary velocities violate net mass compatibility");
 LabResult r=c->execution.context?lab_sparse_execution_solve(&c->execution,c->rhs,c->solution,c->s.tolerance,c->s.iterations,&c->d.pressure_iterations,&c->d.pressure_residual):lab_sparse_cg(&c->matrix,c->fixed,c->rhs,c->solution,c->s.tolerance,c->s.iterations,&c->d.pressure_iterations,&c->d.pressure_residual);if(r.code&&c->execution.context&&r.code!=LAB_FEM_NONCONVERGENCE&&r.code!=LAB_FEM_SINGULAR)return r;if(r.code)return lab_result(r.code==LAB_OOM?LAB_OOM:LAB_CFD_PRESSURE_NONCONVERGENCE,c->s.id,"CFD pressure CG failed true-residual convergence");
 for(unsigned j=1;j<=ny;j++)for(unsigned i=0;i<=nx;i++){
  if(i==nx&&c->periodic[0])continue;
  int l=adjacent(c,(int)i+1,(int)j,0),rr=adjacent(c,(int)i,(int)j,1);double grad=0;
  if(l>=0&&rr>=0&&!c->grid.solid[l]&&!c->grid.solid[rr])grad=(c->solution[rr]-c->solution[l])/dx;
  else if(i==0&&c->bc[0].type==2)grad=2*(c->solution[(j-1)*nx]-c->bc[0].pressure)/dx;
  else if(i==nx&&c->bc[1].type==2)grad=2*(c->bc[1].pressure-c->solution[j*nx-1])/dx;
  c->un[CFD_AT(c,i,j)]-=dt/c->m.density*grad;
 }
 for(unsigned j=0;j<=ny;j++)for(unsigned i=1;i<=nx;i++){
  if(j==ny&&c->periodic[1])continue;
  int b=adjacent(c,(int)i,(int)j+1,2),t=adjacent(c,(int)i,(int)j,3);double grad=0;
  if(b>=0&&t>=0&&!c->grid.solid[b]&&!c->grid.solid[t])grad=(c->solution[t]-c->solution[b])/dy;
  else if(j==0&&c->bc[2].type==2)grad=2*(c->solution[i-1]-c->bc[2].pressure)/dy;
  else if(j==ny&&c->bc[3].type==2)grad=2*(c->bc[3].pressure-c->solution[(ny-1)*nx+i-1])/dy;
  c->vn[CFD_AT(c,i,j)]-=dt/c->m.density*grad;
 }
 velocity_boundaries(c,c->un,c->vn,false);return r;
}
static LabResult temperature(LabCfd *c,double dt,const LabThermalRuntime *solid,double *exchange){
 double dx=c->grid.dx,dy=c->grid.dy,capacity=c->m.density*c->m.specific_heat,volume=dx*dy*c->s.depth,net=0,stored=0;memcpy(c->tn,c->t,c->size*sizeof(double));
 for(unsigned j=1;j<=c->s.ny;j++)for(unsigned i=1;i<=c->s.nx;i++){
  size_t row=(j-1)*c->s.nx+i-1,at=CFD_AT(c,i,j);if(c->grid.solid[row])continue;double t=c->t[at],power=0;
  for(unsigned f=0;f<4;f++){
   int nb=adjacent(c,(int)i,(int)j,f);double h=f<2?dx:dy,area=(f<2?dy:dx)*c->s.depth;
   double vel=f==0?-c->un[CFD_AT(c,i-1,j)]:f==1?c->un[at]:f==2?-c->vn[CFD_AT(c,i,j-1)]:c->vn[at];double heat=0;
   if(nb>=0){if(c->grid.solid[nb])continue;unsigned x=(unsigned)nb%c->s.nx+1,y=(unsigned)nb/c->s.nx+1;double other=c->t[CFD_AT(c,x,y)];double left=t,right=other;if(c->s.advection){double sign=f%2?1:-1;left+=.5*sign*thermal_slope(c,(int)row,f/2);right-=.5*sign*thermal_slope(c,nb,f/2);}heat=-capacity*area*flux(vel,left,right)+lab_rans_conductivity(c,row,nb)*area*(other-t)/h;}
   else {const LabFluidBC *b=c->bc+f;double tb=b->temperature;heat=-capacity*area*flux(vel,t,tb);
    if(b->thermal==1)heat+=2*c->m.conductivity*area*(tb-t)/h;
    if(b->thermal==2)heat+=b->flux*area;
    if(b->thermal==3){const LabThermalState *s=lab_thermal_state(solid,b->thermal_node);if(!s)return lab_result(LAB_REFERENCE_MISSING,b->thermal_node,"CFD wall solid temperature missing");double q=b->coefficient*area*(s->temperature-t);heat+=q;if(exchange){const LabIndexEntry *idx=lab_index(&c->definition,b->thermal_node);exchange[idx->index]-=dt*q;}}
    net+=dt*heat;
   }
   power+=heat;
  }
  /* Preserve sub-ULP heat increments instead of losing them at each step.
     Trial compensation is published only with accepted temperature fields. */
  double increment=dt*power/(capacity*volume)-c->temperature_correction[at];
  c->tn[at]=t+increment;c->temperature_trial_correction[at]=(c->tn[at]-t)-increment;if(!isfinite(c->tn[at])||c->tn[at]<=0)return lab_result(LAB_CFD_DIVERGED,c->s.id,"CFD nonfinite/nonpositive temperature");stored+=capacity*volume*(c->tn[at]-t);
 }
 c->d.stored_energy+=stored;c->d.boundary_energy+=net;c->d.energy_residual=c->d.stored_energy-c->d.boundary_energy;return lab_result(LAB_OK,c->s.id,"conservative fluid thermal flux step");
}
static void diagnostics(LabCfd *c,double dt){
 double dx=c->grid.dx,dy=c->grid.dy;c->d.pressure_force[0]=c->d.pressure_force[1]=c->d.viscous_force[0]=c->d.viscous_force[1]=0;c->d.divergence=0;c->d.maximum_velocity=0;c->d.maximum_temperature=0;c->d.inflow=c->d.outflow=0;
 for(unsigned j=1;j<=c->s.ny;j++)for(unsigned i=1;i<=c->s.nx;i++)if(fluid(c,(int)i,(int)j)){
  size_t at=CFD_AT(c,i,j);double u=(c->u[at]+c->u[CFD_AT(c,i-1,j)])/2,v=(c->v[at]+c->v[CFD_AT(c,i,j-1)])/2;double div=(c->u[at]-c->u[CFD_AT(c,i-1,j)])/dx+(c->v[at]-c->v[CFD_AT(c,i,j-1)])/dy;c->d.divergence=fmax(c->d.divergence,fabs(div));c->d.maximum_velocity=fmax(c->d.maximum_velocity,hypot(u,v));c->d.maximum_temperature=fmax(c->d.maximum_temperature,c->t[at]);
  for(unsigned f=0;f<4;f++){
   int nb=adjacent(c,(int)i,(int)j,f);bool obstacle=nb>=0&&c->grid.solid[nb],outer=nb<0&&(c->bc[f].type==0||c->bc[f].type==3);
   if(obstacle||(!c->s.obstacle&&outer)){unsigned axis=f<2?0:1,tangent=1-axis;double sign=(f==0||f==2)?-1:1,area=(f<2?dy:dx)*c->s.depth,h=f<2?dx:dy;
    c->d.pressure_force[axis]+=sign*c->p[at]*area;
    if(obstacle||c->bc[f].type==0){double velocity=axis?u:v,wall=obstacle?0:axis?c->bc[f].u:c->bc[f].v;c->d.viscous_force[tangent]+=2*c->m.viscosity*(velocity-wall)*area/h;}
   }
  }
  for(unsigned f=0;f<4;f++)if(adjacent(c,(int)i,(int)j,f)<0){double vel=f==0?-c->u[CFD_AT(c,i-1,j)]:f==1?c->u[at]:f==2?-c->v[CFD_AT(c,i,j-1)]:c->v[at],q=vel*(f<2?dy:dx)*c->s.depth;if(q<0)c->d.inflow-=q;else c->d.outflow+=q;}
 }
 c->d.mass_imbalance=fabs(c->d.inflow-c->d.outflow)*c->m.density;if(c->d.mass_imbalance>fmax(1e-10,1e-6*c->m.density*fmax(c->d.inflow,c->d.outflow)))c->d.warnings|=4;c->d.reynolds=c->m.density*c->d.maximum_velocity*fmin(c->s.width,c->s.height)/c->m.viscosity;if(c->d.reynolds>1000)c->d.warnings|=1;c->d.dt=dt;c->d.time+=dt;c->d.steps++;c->d.steady=c->d.steps>10&&c->d.momentum_change/dt<1e-7;
}
LabResult lab_cfd_step(LabCfd *c,double dt,const LabThermalRuntime *solid,double *solid_energy,size_t count){
 if(c&&c->gas){if(solid||solid_energy)return lab_result(LAB_INVALID,c->s.id,"Euler thermal coupling unsupported");return lab_compressible_step(c,dt);}
 if(c&&c->s.nz)return lab_cfd3_step(c,dt,solid,solid_energy,count);
 if(c&&c->sealed)return lab_result(LAB_CONFLICT,c->s.id,"immutable CFD result");
 if(!c||!isfinite(dt)||dt<=0||dt>c->s.dt*(1+1e-12)||(solid_energy&&count!=c->definition.thermal_nodes_count))return lab_result(LAB_INVALID,0,"invalid CFD interval/energy output");
 double umax=0,vmax=0;for(size_t i=0;i<c->size;i++){umax=fmax(umax,fabs(c->u[i]));vmax=fmax(vmax,fabs(c->v[i]));}double dx=c->grid.dx,dy=c->grid.dy,nu=c->m.viscosity/c->m.density,alpha=c->m.conductivity/(c->m.density*c->m.specific_heat);double cfl=dt*(umax/dx+vmax/dy),diff=2*dt*fmax(nu,alpha)*(1/(dx*dx)+1/(dy*dy));
 for(unsigned f=0;f<4;f++)if(c->bc[f].thermal==3)diff+=dt*c->bc[f].coefficient/(c->m.density*c->m.specific_heat*(f<2?dx:dy));
 diff+=dt*lab_rans_rate(c);
 if(cfl+diff>(c->s.advection?.45:.9))return lab_result(LAB_CFD_CFL_EXCEEDED,c->s.id,"explicit upwind/diffusion bound exceeded; reduce timestep");
 LabResult turbulence=lab_rans_prepare(c,dt);if(turbulence.code)return turbulence;
 double start=lab_monotonic_seconds();momentum(c,dt);double mt=lab_monotonic_seconds()-start;start=lab_monotonic_seconds();LabResult r=project(c,dt);if(r.code)return r;double pt=lab_monotonic_seconds()-start;
 double change=0;for(size_t i=0;i<c->size;i++){if(!isfinite(c->un[i])||!isfinite(c->vn[i])){return lab_result(LAB_CFD_DIVERGED,c->s.id,"nonfinite momentum");}change=fmax(change,fabs(c->un[i]-c->u[i]));change=fmax(change,fabs(c->vn[i]-c->v[i]));}
 /* Temperature uses projected velocities, which a new forcing/outlet pressure
    can increase sharply. Reject before committing fields or exchange joules. */
 umax=vmax=0;for(size_t i=0;i<c->size;i++){umax=fmax(umax,fabs(c->un[i]));vmax=fmax(vmax,fabs(c->vn[i]));}double projected=dt*(umax/dx+vmax/dy);
 if(projected+diff>(c->s.advection?.45:.9))return lab_result(LAB_CFD_CFL_EXCEEDED,c->s.id,"projected thermal-advection bound exceeded; reduce timestep");
 cfl=fmax(cfl,projected);
 double *exchange=NULL;if(count&&solid_energy){exchange=calloc(count,sizeof(double));if(!exchange)return lab_result(LAB_OOM,c->s.id,"CFD exchange scratch");}
 start=lab_monotonic_seconds();r=temperature(c,dt,solid,exchange);double tt=lab_monotonic_seconds()-start;if(r.code){free(exchange);return r;}
 double temperature_change=0;for(size_t i=0;i<c->size;i++)temperature_change=fmax(temperature_change,fabs(c->tn[i]-c->t[i]));
 memcpy(c->u,c->un,c->size*sizeof(double));memcpy(c->v,c->vn,c->size*sizeof(double));memcpy(c->t,c->tn,c->size*sizeof(double));memcpy(c->temperature_correction,c->temperature_trial_correction,c->size*sizeof(double));for(unsigned j=1;j<=c->s.ny;j++)for(unsigned i=1;i<=c->s.nx;i++)c->p[CFD_AT(c,i,j)]=c->solution[(j-1)*c->s.nx+i-1];
 if(exchange){for(size_t i=0;i<count;i++)solid_energy[i]+=exchange[i];free(exchange);}c->d.cfl=cfl;c->d.momentum_change=change;c->d.momentum_seconds+=mt;c->d.pressure_seconds+=pt;c->d.thermal_seconds+=tt;diagnostics(c,dt);c->d.requested_dt=c->s.dt;c->d.temperature_change=temperature_change;c->d.stability_rate=(cfl+diff)/dt;c->d.dt_limiter=dt<c->s.dt*(1-1e-12);c->d.steady=c->d.steady&&temperature_change/dt<1e-7&&c->d.divergence<1e-7&&c->d.pressure_residual<=c->s.tolerance&&c->d.mass_imbalance<1e-8;if(c->sample_count==256){memmove(c->samples,c->samples+1,255*sizeof *c->samples);c->sample_count--;}c->samples[c->sample_count++]=(LabCfdSample){c->d.time,c->d.divergence,c->d.maximum_velocity,c->d.maximum_temperature,c->d.mass_imbalance};lab_rans_commit(c,dt);return lab_result(LAB_OK,c->s.id,"CFD projection step accepted");
}
LabResult lab_cfd_run(LabCfd *c,unsigned steps,const LabThermalRuntime *thermal){if(!c||steps>1000000)return lab_result(LAB_INVALID,0,"CFD run budget <=1M steps");for(unsigned k=0;k<steps;k++){if(c->execution.cancel&&c->execution.cancel(c->execution.cancel_user))return lab_result(LAB_CANCELLED,c->s.id,"CFD cancelled between steps");if(c->gas){double rate=lab_compressible_rate(c),dt=fmin(c->s.dt,c->s.compressible_cfl/fmax(rate,1e-30));LabResult r;unsigned attempts=0;do{r=lab_cfd_step(c,dt,thermal,NULL,0);if(r.code==LAB_COMPRESSIBLE_CFL_EXCEEDED){dt*=.5;c->gas->rejected_steps++;}}while(r.code==LAB_COMPRESSIBLE_CFL_EXCEEDED&&++attempts<24);if(r.code)return r;continue;}if(c->s.nz){double rate=lab_cfd3_rate(c),dt=fmin(c->s.dt,(c->s.advection?.4:.8)/fmax(rate,1e-30));LabResult r;unsigned attempts=0;do{r=lab_cfd3_step(c,dt,thermal,NULL,0);if(r.code==LAB_CFD_CFL_EXCEEDED)dt*=.5;}while(r.code==LAB_CFD_CFL_EXCEEDED&&++attempts<24);if(r.code)return r;continue;}double u=0,v=0;for(size_t i=0;i<c->size;i++){u=fmax(u,fabs(c->u[i]));v=fmax(v,fabs(c->v[i]));}double nu=fmax(c->m.viscosity/c->m.density,c->m.conductivity/(c->m.density*c->m.specific_heat));double rate=u/c->grid.dx+v/c->grid.dy+2*nu*(1/(c->grid.dx*c->grid.dx)+1/(c->grid.dy*c->grid.dy));for(unsigned f=0;f<4;f++)if(c->bc[f].thermal==3)rate+=c->bc[f].coefficient/(c->m.density*c->m.specific_heat*(f<2?c->grid.dx:c->grid.dy));rate+=lab_rans_rate(c);double dt=fmin(c->s.dt,(c->s.advection?.4:.8)/fmax(rate,1e-30));LabResult r;unsigned attempts=0;do{r=lab_cfd_step(c,dt,thermal,NULL,0);if(r.code==LAB_CFD_CFL_EXCEEDED)dt*=.5;}while(r.code==LAB_CFD_CFL_EXCEEDED&&++attempts<24);if(r.code)return r;}return lab_result(LAB_OK,c->s.id,"CFD bounded run complete");}
const LabCfdDiagnostics *lab_cfd_diagnostics(const LabCfd *c){return c?&c->d:NULL;}
const LabCfdGrid *lab_cfd_grid(const LabCfd *c){return c?&c->grid:NULL;}
bool lab_cfd_stale(const LabCfd *c,const LabProject *p){return !c||!p||c->definition_hash!=lab_cfd_definition_hash(p);}
LabResult lab_cfd_probe(const LabCfd *c,unsigned i,unsigned j,LabCfdProbe *o){if(c&&c->gas)return lab_compressible_probe(c,i,j,c->s.nz/2,o);if(c&&c->s.nz)return lab_cfd_probe3(c,i,j,c->s.nz/2,o);if(!c||!o||i>=c->s.nx||j>=c->s.ny)return lab_result(LAB_INVALID,0,"CFD cell index out of range");size_t at=CFD_AT(c,i+1,j+1);*o=(LabCfdProbe){.solid=c->grid.solid[j*c->s.nx+i],.x=c->s.x+(i+.5)*c->grid.dx,.y=c->s.y+(j+.5)*c->grid.dy,.pressure=c->p[at],.u=(c->u[at]+c->u[CFD_AT(c,i,j+1)])/2,.v=(c->v[at]+c->v[CFD_AT(c,i+1,j)])/2,.temperature=c->t[at],.divergence=(c->u[at]-c->u[CFD_AT(c,i,j+1)])/c->grid.dx+(c->v[at]-c->v[CFD_AT(c,i+1,j)])/c->grid.dy};unsigned il=i?i-1:i,ir=i+1<c->s.nx?i+1:i,jb=j?j-1:j,jt=j+1<c->s.ny?j+1:j;
 double vl=(c->v[CFD_AT(c,il+1,j)]+c->v[CFD_AT(c,il+1,j+1)])/2,vr=(c->v[CFD_AT(c,ir+1,j)]+c->v[CFD_AT(c,ir+1,j+1)])/2;
 double ub=(c->u[CFD_AT(c,i,jb+1)]+c->u[CFD_AT(c,i+1,jb+1)])/2,ut=(c->u[CFD_AT(c,i,jt+1)]+c->u[CFD_AT(c,i+1,jt+1)])/2;
 o->vorticity=(vr-vl)/((ir-il)*c->grid.dx)-(ut-ub)/((jt-jb)*c->grid.dy);lab_rans_probe(c,(size_t)j*c->s.nx+i,o);return lab_result(LAB_OK,c->s.id,"raw cell pressure/temperature, face-averaged velocity");}
size_t lab_cfd_streamline(const LabCfd *c,double x,double y,double *xy,size_t capacity){if(!c||!xy||capacity>10000)return 0;size_t n=0;double h=.25*fmin(c->grid.dx,c->grid.dy);while(n<capacity){double ix=(x-c->s.x)/c->grid.dx,jy=(y-c->s.y)/c->grid.dy;if(ix<0||jy<0||ix>=c->s.nx||jy>=c->s.ny)break;LabCfdProbe p;if(lab_cfd_probe(c,(unsigned)ix,(unsigned)jy,&p).code||p.solid)break;xy[2*n]=x;xy[2*n+1]=y;n++;double speed=hypot(p.u,p.v);if(speed<1e-12)break;x+=h*p.u/speed;y+=h*p.v/speed;}return n;}

void lab_cfd_seal(LabCfd *c){if(c){if(!c->execution.stats.precision_bits)c->execution.stats=*lab_cfd_compute(c);c->sealed=true;}}

size_t lab_cfd_sample_count(const LabCfd *c){return c?c->sample_count:0;}
const LabCfdSample *lab_cfd_sample(const LabCfd *c,size_t i){return c&&i<c->sample_count?c->samples+i:NULL;}

LabResult lab_cfd_create(const LabProject *p,LabId study,LabCfd **out){return lab_cfd_create_cached(p,study,NULL,out);}

unsigned lab_cfd_flow_model(const LabCfd *c){return c?c->s.flow_model:0;}

LabResult lab_cfd_clone(const LabCfd *source,LabComputeBackend backend,LabCfd **out){
 if(!source||!out)return lab_result(LAB_INVALID,0,"CFD clone arguments");
 *out=NULL;LabResult status=lab_cfd_compute_sync(source);if(status.code)return status;
 LabCfd *c=NULL;status=lab_cfd_create(&source->definition,source->s.id,&c);if(status.code)return status;
 c->sample_count=source->sample_count;memcpy(c->samples,source->samples,sizeof c->samples);
 if(source->gas){
  double *state=c->gas->state,*trial=c->gas->trial,*rhs=c->gas->rhs;*c->gas=*source->gas;c->gas->state=state;c->gas->trial=trial;c->gas->rhs=rhs;
  memcpy(state,source->gas->state,5*c->cells*sizeof(double));
 }else{
  double *dest[]={c->u,c->v,c->w,c->p,c->t,c->solution,c->temperature_correction};const double *src[]={source->u,source->v,source->w,source->p,source->t,source->solution,source->temperature_correction};
  for(unsigned i=0;i<7;i++)if(dest[i])memcpy(dest[i],src[i],(i==5?c->cells:c->size)*sizeof(double));
  if(source->rans){double *storage=c->rans->storage;LabSstClosure *closure=c->rans->closure;LabRans *r=c->rans;*r=*source->rans;r->storage=storage;r->closure=closure;r->k=storage;r->omega=r->k+c->cells;r->next_k=r->omega+c->cells;r->next_omega=r->next_k+c->cells;r->distance=r->next_omega+c->cells;r->nut=r->distance+c->cells;r->sigma_k=r->nut+c->cells;r->sigma_w=r->sigma_k+c->cells;memcpy(storage,source->rans->storage,8*c->cells*sizeof(double));memcpy(closure,source->rans->closure,c->cells*sizeof *closure);}
 }
 status=lab_cfd_set_compute(c,backend);if(status.code){lab_cfd_destroy(c);return status;}c->d=source->d;*out=c;return lab_result(LAB_OK,c->s.id,"independent continuation of frozen CFD result");
}

LabId lab_cfd_study_id(const LabCfd *c){return c?c->s.id:0;}
