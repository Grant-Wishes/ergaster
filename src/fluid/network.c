#include "lab/fluid.h"
#include "lab/linear.h"
#include "lab/platform.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define PI 3.14159265358979323846
struct LabFluidNetwork {LabProject p;uint64_t definition_hash;size_t nn,ne,np,n;size_t *map,*a,*b;LabLinearSolver *lu,*thermal_lu;double *matrix,*rhs,*x,*delta,*trial,*residual,*tm,*tr,*tt,*volume,*energy;LabFluidNodeState *nodes;LabFluidBranchState *branches;LabFluidDiagnostics d;};
double lab_fluid_pressure_loss(const LabFluidMedium *m,const LabFluidComponent *c,double q,double *re){
 double area=PI*c->diameter*c->diameter/4,v=q/area,r=m->density*fabs(v)*c->diameter/m->viscosity;
 if(re)*re=r;
 double lam=128*m->viscosity*c->length*q/(PI*pow(c->diameter,4)),pipe=lam;
 if(r>2300){double f=1/pow(-1.8*log10(pow(c->roughness/(3.7*c->diameter),1.11)+6.9/r),2);double turb=f*c->length/c->diameter*m->density*v*fabs(v)/2;double w=fmin(1,(r-2300)/1700);pipe=(1-w)*lam+w*turb;}
 double k=c->loss;if(c->type==2)k/=fmax(c->opening*c->opening,1e-30);
 return pipe+k*m->density*v*fabs(v)/2+(c->type==3?c->curve*q*fabs(q)-c->pressure:0);
}
static size_t node_index(const LabFluidNetwork *n,LabId id){for(size_t i=0;i<n->nn;i++)if(n->nodes[i].id==id)return i;return SIZE_MAX;}
void lab_fluid_network_destroy(LabFluidNetwork *n){if(!n)return;lab_project_free(&n->p);lab_linear_destroy(n->lu);lab_linear_destroy(n->thermal_lu);free(n->map);free(n->a);free(n->b);free(n->matrix);free(n->rhs);free(n->x);free(n->delta);free(n->trial);free(n->residual);free(n->tm);free(n->tr);free(n->tt);free(n->volume);free(n->energy);free(n->nodes);free(n->branches);free(n);}
LabResult lab_fluid_network_create(const LabProject *p,LabFluidNetwork **out){
 if(!out||!p)return lab_result(LAB_INVALID,0,"missing fluid definition/output");
 *out=NULL;LabResult r=lab_validate(p);if(r.code)return r;
 size_t nn=p->fluid_nodes_count,ne=p->fluid_components_count;if(!nn||!ne)return lab_result(LAB_INVALID,0,"fluid network requires nodes/components");
 LabFluidNetwork *n=calloc(1,sizeof *n);if(!n)return lab_result(LAB_OOM,0,"fluid network");n->nn=nn;n->ne=ne;
 if(!lab_project_clone(&n->p,p))goto oom;
 n->definition_hash=lab_definition_hash(p);if(!n->definition_hash)goto oom;
 n->map=calloc(nn,sizeof *n->map);n->a=calloc(ne,sizeof *n->a);n->b=calloc(ne,sizeof *n->b);n->nodes=calloc(nn,sizeof *n->nodes);n->branches=calloc(ne,sizeof *n->branches);
 if(!n->map||!n->a||!n->b||!n->nodes||!n->branches)goto oom;
 for(size_t i=0;i<nn;i++){n->nodes[i].id=p->fluid_nodes[i].id;n->map[i]=p->fluid_nodes[i].type?SIZE_MAX:n->np++;}
 n->n=n->np+ne;if(n->n>2048)goto oom;
 for(size_t i=0;i<ne;i++){n->a[i]=node_index(n,p->fluid_components[i].a);n->b[i]=node_index(n,p->fluid_components[i].b);n->branches[i].id=p->fluid_components[i].id;}
#define ALLOC(field,count) n->field=calloc(count,sizeof(double));if(!n->field)goto oom
 ALLOC(matrix,n->n*n->n);ALLOC(rhs,n->n);ALLOC(x,n->n);ALLOC(delta,n->n);ALLOC(trial,n->n);ALLOC(residual,n->n);ALLOC(tm,nn*nn);ALLOC(tr,nn);ALLOC(tt,nn);ALLOC(volume,nn);ALLOC(energy,nn);
#undef ALLOC
 r=lab_linear_create(n->n,&n->lu);if(r.code)goto fail;r=lab_linear_create(nn,&n->thermal_lu);if(r.code)goto fail;
 n->d.memory_bytes=sizeof *n+lab_project_bytes(&n->p)+(n->n*n->n+5*n->n+nn*nn+4*nn)*sizeof(double)+lab_linear_bytes(n->lu)+lab_linear_bytes(n->thermal_lu)+nn*sizeof *n->nodes+ne*sizeof *n->branches+(nn+2*ne)*sizeof(size_t);
 r=lab_fluid_network_reset(n);if(r.code)goto fail;*out=n;return r;
 oom:r=lab_result(LAB_OOM,0,"fluid network buffers/size limit");
 fail:lab_fluid_network_destroy(n);return r;
}
LabResult lab_fluid_network_reset(LabFluidNetwork *n){if(!n)return lab_result(LAB_INVALID,0,"missing network");size_t bytes=n->d.memory_bytes;n->d=(LabFluidDiagnostics){.memory_bytes=bytes};memset(n->x,0,n->n*sizeof(double));for(size_t i=0;i<n->nn;i++){const LabFluidNode *v=n->p.fluid_nodes+i;n->nodes[i]=(LabFluidNodeState){.id=v->id,.pressure=v->pressure,.temperature=v->temperature,.volume=v->volume,.level=v->volume/v->area};}for(size_t i=0;i<n->ne;i++)n->branches[i]=(LabFluidBranchState){.id=n->p.fluid_components[i].id};return lab_result(LAB_OK,0,"fluid initial state restored");}
static double pressure(const LabFluidNetwork *n,const double *x,size_t i){const LabFluidNode *v=n->p.fluid_nodes+i;const LabFluidMedium *m=lab_fluid_medium(&n->p,v->medium);return n->map[i]!=SIZE_MAX?x[n->map[i]]:v->pressure+(v->type==2?m->density*9.80665*n->nodes[i].volume/v->area:0);}
static double equations(LabFluidNetwork *n,const double *x,double *r,bool jac){
 size_t dim=n->n;memset(r,0,dim*sizeof(double));if(jac)memset(n->matrix,0,dim*dim*sizeof(double));
 for(size_t e=0;e<n->ne;e++){
  const LabFluidComponent *c=n->p.fluid_components+e;size_t a=n->a[e],b=n->b[e],ia=n->map[a],ib=n->map[b],row=n->np+e;const LabFluidMedium *m=lab_fluid_medium(&n->p,n->p.fluid_nodes[a].medium);double q=x[row];
  if(ia!=SIZE_MAX){r[ia]+=q/1e-5;if(jac)n->matrix[ia*dim+row]=1e5;}
  if(ib!=SIZE_MAX){r[ib]-=q/1e-5;if(jac)n->matrix[ib*dim+row]=-1e5;}
  if(c->type==2&&c->opening==0){r[row]=q/1e-5;if(jac)n->matrix[row*dim+row]=1e5;continue;}
  double loss=lab_fluid_pressure_loss(m,c,q,NULL);r[row]=(pressure(n,x,a)-pressure(n,x,b)-m->density*9.80665*(n->p.fluid_nodes[b].elevation-n->p.fluid_nodes[a].elevation)-loss)/1e5;
  if(jac){if(ia!=SIZE_MAX)n->matrix[row*dim+ia]=1e-5;if(ib!=SIZE_MAX)n->matrix[row*dim+ib]=-1e-5;double h=fmax(1e-12,fabs(q)*1e-5),d=(lab_fluid_pressure_loss(m,c,q+h,NULL)-lab_fluid_pressure_loss(m,c,q-h,NULL))/(2*h);n->matrix[row*dim+row]=-d/1e5;}
 }
 double norm=0;for(size_t i=0;i<dim;i++)norm=fmax(norm,fabs(r[i]));return norm;
}
LabResult lab_fluid_network_solve(LabFluidNetwork *n){
 if(!n)return lab_result(LAB_INVALID,0,"missing network");
 double start=lab_monotonic_seconds();memcpy(n->trial,n->x,n->n*sizeof(double));LabResult status=lab_result(LAB_FLUID_NETWORK_NONCONVERGENCE,0,"network Newton limit/line search");unsigned it=0;
 /* trial is private: failed iterations never publish pressures/flows. */
 for(;it<100;it++){
  double norm=equations(n,n->trial,n->rhs,true);n->d.residual=norm;
  if(norm<1e-13){status=lab_linear_solve(n->lu,n->matrix,n->rhs,n->delta);if(status.code)status=lab_result(LAB_FLUID_SINGULAR_NETWORK,status.id,"fluid pressure datum or ideal-source loop missing rank");break;}
  for(size_t i=0;i<n->n;i++)n->rhs[i]=-n->rhs[i];
  status=lab_linear_solve(n->lu,n->matrix,n->rhs,n->delta);if(status.code){status=lab_result(status.code==LAB_OOM?LAB_OOM:LAB_FLUID_SINGULAR_NETWORK,status.id,"fluid network singular: pressure datum/disconnected closed valves/ideal-source loop");break;}
  double scale=1;bool accepted=false;for(unsigned ls=0;ls<30;ls++){for(size_t i=0;i<n->n;i++)n->residual[i]=n->trial[i]+scale*n->delta[i];double next=equations(n,n->residual,n->rhs,false);if(isfinite(next)&&next<norm){memcpy(n->trial,n->residual,n->n*sizeof(double));accepted=true;break;}scale*=.5;}
  status=lab_result(LAB_FLUID_NETWORK_NONCONVERGENCE,0,"fluid Newton failed residual decrease");if(!accepted)break;
 }
 n->d.iterations=it;n->d.seconds=lab_monotonic_seconds()-start;if(status.code)return status;
 memcpy(n->x,n->trial,n->n*sizeof(double));equations(n,n->x,n->rhs,false);n->d.mass_residual=0;n->d.pressure_residual=0;n->d.warnings=0;
 for(size_t i=0;i<n->nn;i++){n->nodes[i].pressure=pressure(n,n->x,i);n->nodes[i].net_flow=0;}
 for(size_t i=0;i<n->np;i++)n->d.mass_residual=fmax(n->d.mass_residual,fabs(n->rhs[i])*1e-5);
 for(size_t e=0;e<n->ne;e++){const LabFluidComponent *c=n->p.fluid_components+e;const LabFluidMedium *m=lab_fluid_medium(&n->p,n->p.fluid_nodes[n->a[e]].medium);LabFluidBranchState *s=n->branches+e;s->flow=n->x[n->np+e];s->mass_flow=s->flow*m->density;s->velocity=4*s->flow/(PI*c->diameter*c->diameter);lab_fluid_pressure_loss(m,c,s->flow,&s->reynolds);s->pressure_drop=n->nodes[n->a[e]].pressure-n->nodes[n->b[e]].pressure;s->pump_power=c->type==3?s->flow*(c->pressure-c->curve*s->flow*fabs(s->flow)):0;n->nodes[n->a[e]].net_flow-=s->flow;n->nodes[n->b[e]].net_flow+=s->flow;if(s->reynolds>2300&&s->reynolds<4000)n->d.warnings|=1;n->d.pressure_residual=fmax(n->d.pressure_residual,fabs(n->rhs[n->np+e])*1e5);}
 return status;
}
LabResult lab_fluid_network_step(LabFluidNetwork *n,double dt,const LabThermalRuntime *solid,double *energy,size_t count){
 if(!n||!isfinite(dt)||dt<=0||(energy&&count!=n->p.thermal_nodes_count))return lab_result(LAB_INVALID,0,"invalid fluid interval/solid energy mapping");
 LabResult r=lab_fluid_network_solve(n);if(r.code)return r;size_t nn=n->nn;memset(n->tm,0,nn*nn*sizeof(double));
 for(size_t i=0;i<nn;i++){
  const LabFluidNode *v=n->p.fluid_nodes+i;const LabFluidMedium *m=lab_fluid_medium(&n->p,v->medium);double vol=n->nodes[i].volume+(v->type==2?dt*n->nodes[i].net_flow:0);if(vol<=1e-12||!isfinite(vol))return lab_result(LAB_EVALUATION,v->id,"tank drained: reduce step or change boundary");n->volume[i]=vol;
  double ts=v->temperature;if(v->thermal_node){const LabThermalState *st=lab_thermal_state(solid,v->thermal_node);if(!st)return lab_result(LAB_REFERENCE_MISSING,v->thermal_node,"solid temperature required for fluid exchange");ts=st->temperature;}
  n->tm[i*nn+i]=m->density*m->specific_heat*vol/dt+v->conductance;n->tr[i]=m->density*m->specific_heat*n->nodes[i].volume*n->nodes[i].temperature/dt+v->power+v->conductance*ts;n->energy[i]=ts;
 }
 for(size_t e=0;e<n->ne;e++){size_t a=n->a[e],b=n->b[e];double q=n->branches[e].flow;if(q<0){size_t t=a;a=b;b=t;q=-q;}const LabFluidMedium *m=lab_fluid_medium(&n->p,n->p.fluid_nodes[a].medium);double adv=q*m->density*m->specific_heat;n->tm[a*nn+a]+=adv;n->tm[b*nn+a]-=adv;}
 for(size_t i=0;i<nn;i++)if(n->p.fluid_nodes[i].type==1){memset(n->tm+i*nn,0,nn*sizeof(double));n->tm[i*nn+i]=1;n->tr[i]=n->p.fluid_nodes[i].temperature;}
 r=lab_linear_solve(n->thermal_lu,n->tm,n->tr,n->tt);if(r.code)return r;
 for(size_t i=0;i<nn;i++)if(!isfinite(n->tt[i])||n->tt[i]<=0)return lab_result(LAB_EVALUATION,n->nodes[i].id,"fluid temperature outside positive Kelvin model");
 double stored=0,source=0,exchange=0,environment=0;
 for(size_t i=0;i<nn;i++){
  const LabFluidNode *v=n->p.fluid_nodes+i;const LabFluidMedium *m=lab_fluid_medium(&n->p,v->medium);double heat=v->conductance*(n->energy[i]-n->tt[i]);
  if(v->type!=1){stored+=m->density*m->specific_heat*(n->volume[i]*n->tt[i]-n->nodes[i].volume*n->nodes[i].temperature);source+=dt*v->power;exchange+=dt*heat;}
  else{heat=0;}
  if(energy&&v->thermal_node&&v->type!=1){const LabIndexEntry *idx=lab_index(&n->p,v->thermal_node);energy[idx->index]-=dt*heat;}
  n->nodes[i].heat=heat;n->nodes[i].temperature=n->tt[i];n->nodes[i].volume=n->volume[i];n->nodes[i].level=n->volume[i]/v->area;
 }
 for(size_t e=0;e<n->ne;e++){size_t a=n->a[e],b=n->b[e];double q=n->branches[e].flow;if(q<0){size_t t=a;a=b;b=t;q=-q;}const LabFluidMedium *m=lab_fluid_medium(&n->p,n->p.fluid_nodes[a].medium);double h=dt*q*m->density*m->specific_heat*n->tt[a];if(n->p.fluid_nodes[a].type==1&&n->p.fluid_nodes[b].type!=1)environment+=h;if(n->p.fluid_nodes[b].type==1&&n->p.fluid_nodes[a].type!=1)environment-=h;}
 n->d.stored_energy+=stored;n->d.source_energy+=source;n->d.solid_energy+=exchange;n->d.reservoir_energy+=environment;n->d.energy_residual=n->d.stored_energy-n->d.source_energy-n->d.solid_energy-n->d.reservoir_energy;n->d.time+=dt;return lab_result(LAB_OK,0,"quasisteady fluid/implicit mixed-volume thermal step");
}
const LabFluidNodeState *lab_fluid_network_node(const LabFluidNetwork *n,LabId id){if(!n)return NULL;size_t i=node_index(n,id);return i<n->nn?n->nodes+i:NULL;}
const LabFluidBranchState *lab_fluid_network_branch(const LabFluidNetwork *n,LabId id){if(n)for(size_t i=0;i<n->ne;i++)if(n->branches[i].id==id)return n->branches+i;return NULL;}
const LabFluidDiagnostics *lab_fluid_network_diagnostics(const LabFluidNetwork *n){return n?&n->d:NULL;}

LabResult lab_fluid_network_copy_state(LabFluidNetwork *d,const LabFluidNetwork *s){if(!d||!s||d->nn!=s->nn||d->ne!=s->ne||d->definition_hash!=s->definition_hash)return lab_result(LAB_INVALID,0,"fluid checkpoint definition mismatch");memcpy(d->nodes,s->nodes,s->nn*sizeof *s->nodes);memcpy(d->branches,s->branches,s->ne*sizeof *s->branches);memcpy(d->x,s->x,s->n*sizeof(double));d->d=s->d;return lab_result(LAB_OK,0,"fluid checkpoint restored");}
