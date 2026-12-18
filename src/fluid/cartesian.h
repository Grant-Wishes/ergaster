#ifndef LAB_CARTESIAN_H
#define LAB_CARTESIAN_H
/* Shared pointwise discretization; CPU and CUDA execute these equations.
   LAB_CART_FN is supplied only by the compute translation unit. */
#include <math.h>
#ifndef LAB_CART_FN
#define LAB_CART_FN static inline
#endif
#ifndef LAB_CART_TYPE
#define LAB_CART_TYPE LabCartesian
#endif
#ifndef LAB_CART_CONDUCTIVITY
#define LAB_CART_CONDUCTIVITY(c,r,n) ((c)->m.conductivity)
#endif
LAB_CART_FN int extent(const LAB_CART_TYPE *c,unsigned a){return (int)(a==0?c->s.nx:a==1?c->s.ny:c->s.nz);}
LAB_CART_FN double spacing(const LAB_CART_TYPE *c,unsigned a){return a==0?c->grid.dx:a==1?c->grid.dy:c->grid.dz;}
LAB_CART_FN size_t at(const LAB_CART_TYPE *c,const int p[3]){return ((size_t)p[2]*(c->s.ny+2)+(unsigned)p[1])*(c->s.nx+2)+(unsigned)p[0];}
LAB_CART_FN size_t row(const LAB_CART_TYPE *c,const int p[3]){return ((size_t)(p[2]-1)*c->s.ny+(unsigned)(p[1]-1))*c->s.nx+(unsigned)(p[0]-1);}
LAB_CART_FN void coords(const LAB_CART_TYPE *c,size_t r,int p[3]){p[0]=(int)(r%c->s.nx)+1;r/=c->s.nx;p[1]=(int)(r%c->s.ny)+1;p[2]=(int)(r/c->s.ny)+1;}
LAB_CART_FN int cell(const LAB_CART_TYPE *c,const int p[3]){int q[3];for(unsigned a=0;a<3;a++){q[a]=p[a];int n=extent(c,a);if(c->periodic[a]){while(q[a]<1)q[a]+=n;while(q[a]>n)q[a]-=n;}else if(q[a]<1||q[a]>n)return -1;}return (int)row(c,q);}
LAB_CART_FN int neighbor(const LAB_CART_TYPE *c,const int p[3],unsigned face){int q[3]={p[0],p[1],p[2]};q[face/2]+=face%2?1:-1;return cell(c,q);}
LAB_CART_FN bool active(const LAB_CART_TYPE *c,const int p[3],unsigned component){int q[3]={p[0],p[1],p[2]},a=cell(c,p);q[component]++;int b=cell(c,q);return a>=0&&b>=0&&!c->grid.solid[a]&&!c->grid.solid[b];}
LAB_CART_FN double sample(const LAB_CART_TYPE *c,const double *v,const int p[3],unsigned component){int q[3];for(unsigned a=0;a<3;a++){int n=extent(c,a);q[a]=p[a];if(c->periodic[a]){int low=a==component?0:1;while(q[a]<low)q[a]+=n;while(q[a]>=low+n)q[a]-=n;}else{if(q[a]<0)q[a]=0;if(q[a]>n+1)q[a]=n+1;}}return v[at(c,q)];}
LAB_CART_FN double boundary_velocity(const LabFluidBC *b,unsigned a){return a==0?b->u:a==1?b->v:b->w;}
LAB_CART_FN double minmod(double a,double b){return a*b<=0?0:copysign(fmin(fabs(a),fabs(b)),a);}
LAB_CART_FN double transport(const LAB_CART_TYPE *c,const double *v,int p[3],unsigned component,unsigned axis,double speed){int q[3]={p[0],p[1],p[2]};q[axis]++;double l=sample(c,v,p,component),r=sample(c,v,q,component);if(!c->s.advection)return speed*(speed>=0?l:r);int ll[3]={p[0],p[1],p[2]},rr[3]={q[0],q[1],q[2]};ll[axis]--;rr[axis]++;double sl=minmod(l-sample(c,v,ll,component),r-l),sr=minmod(r-l,sample(c,v,rr,component)-r);return speed*(speed>=0?l+.5*sl:r-.5*sr);}
LAB_CART_FN void cart_momentum(const LAB_CART_TYPE *c,double dt,unsigned q,size_t r,double *const v[3],double *const next[3]){double accel[3]={c->s.ax,c->s.ay,c->s.az},nu=c->m.viscosity/c->m.density;int p[3];coords(c,r,p);if(c->periodic[q]&&p[q]==extent(c,q))p[q]=0;if(!active(c,p,q))return;double center=sample(c,v[q],p,q),adv=0,lap=0;
 for(unsigned a=0;a<3;a++){int l[3]={p[0],p[1],p[2]},right[3]={p[0],p[1],p[2]};l[a]--;right[a]++;double left=sample(c,v[q],l,q),rv=sample(c,v[q],right,q);if(a!=q){int ci=cell(c,l);if(ci>=0&&!active(c,l,q))left=-center;ci=cell(c,right);if(ci>=0&&!active(c,right,q))rv=-center;}
 double low,high;if(a==q){low=.5*(center+left);high=.5*(center+rv);}else{int qp[3]={p[0],p[1],p[2]},ql[3]={l[0],l[1],l[2]};qp[q]++;ql[q]++;high=.5*(sample(c,v[a],p,a)+sample(c,v[a],qp,a));low=.5*(sample(c,v[a],l,a)+sample(c,v[a],ql,a));}double h=spacing(c,a);adv+=(transport(c,v[q],p,q,a,high)-transport(c,v[q],l,q,a,low))/h;lap+=(left-2*center+rv)/(h*h);}
 next[q][at(c,p)]=center+dt*(accel[q]-adv+nu*lap);
}
LAB_CART_FN void cart_boundary(const LAB_CART_TYPE *c,unsigned a,unsigned component,int p[3],double *v,bool predict){
 int n=extent(c,a);if(p[a]!=0&&p[a]!=n+(a==component?0:1))return;
 unsigned side=p[a]!=0;int q[3]={p[0],p[1],p[2]};const LabFluidBC *b=&c->bc[2*a+side];
 if(c->periodic[a]){if(a==component&&!side)return;q[a]=side?(a==component?0:1):n;v[at(c,p)]=sample(c,v,q,component);}
 else if(a==component){q[a]=side?n-1:1;if(b->type==2){if(predict)v[at(c,p)]=sample(c,v,q,component);}else v[at(c,p)]=b->type==1?boundary_velocity(b,component):0;}
 else {q[a]=side?n:1;double value=sample(c,v,q,component);v[at(c,p)]=(b->type==2||b->type==3)?value:2*boundary_velocity(b,component)-value;}
}
LAB_CART_FN double cart_rhs(const LAB_CART_TYPE *c,size_t r,double dt,double *const v[3],const double *pressure,const unsigned char *fixed,double *rhs,double *solution){
 int p[3];coords(c,r,p);rhs[r]=0;if(c->grid.solid[r]){solution[r]=0;return 0;}double div=0;
 for(unsigned a=0;a<3;a++){int lo[3]={p[0],p[1],p[2]};lo[a]--;div+=(sample(c,v[a],p,a)-sample(c,v[a],lo,a))/spacing(c,a);}
 rhs[r]=-c->m.density*div/dt;for(unsigned f=0;f<6;f++)if(neighbor(c,p,f)<0&&c->bc[f].type==2){double h=spacing(c,f/2);rhs[r]+=2*c->bc[f].pressure/(h*h);}if(fixed[r]){rhs[r]=0;solution[r]=0;}else solution[r]=pressure[at(c,p)];return div;
}
LAB_CART_FN void cart_correct(const LAB_CART_TYPE *c,size_t r,unsigned a,double dt,const double *solution,double *v){
 int p[3];coords(c,r,p);for(unsigned side=0;side<(p[a]==1?2u:1u);side++){int face[3]={p[0],p[1],p[2]};if(side)face[a]=0;if(c->periodic[a]&&face[a]==extent(c,a))continue;int right[3]={face[0],face[1],face[2]};right[a]++;int l=cell(c,face),ri=cell(c,right);double gradient=0,h=spacing(c,a);if(l>=0&&ri>=0&&!c->grid.solid[l]&&!c->grid.solid[ri])gradient=(solution[ri]-solution[l])/h;else if(l<0&&ri>=0&&c->bc[2*a].type==2)gradient=2*(solution[ri]-c->bc[2*a].pressure)/h;else if(ri<0&&l>=0&&c->bc[2*a+1].type==2)gradient=2*(c->bc[2*a+1].pressure-solution[l])/h;v[at(c,face)]-=dt*gradient/c->m.density;}
}
/* Metrics: boundary J, stored J, velocity delta, temperature delta,
 divergence, speed, max T, inflow, outflow, invalid; then six solid exchanges. */
LAB_CART_FN void cart_thermal(const LAB_CART_TYPE *c,size_t r,double dt,double *const v[3],double *const old[3],const double *t,double *tn,const double wall[6],double m[16]){
 for(unsigned i=0;i<16;i++)m[i]=0;
 if(c->grid.solid[r])return;
 int p[3];coords(c,r,p);size_t index=at(c,p);double temperature=t[index],power=0,div=0,speed2=0;
 double volume=c->grid.dx*c->grid.dy*c->grid.dz,capacity=c->m.density*c->m.specific_heat;
 for(unsigned a=0;a<3;a++){int lo[3]={p[0],p[1],p[2]};lo[a]--;double low=sample(c,v[a],lo,a),high=sample(c,v[a],p,a),h=spacing(c,a),area=volume/h;div+=(high-low)/h;speed2+=.25*(high+low)*(high+low);m[2]=fmax(m[2],fabs(v[a][index]-old[a][index]));
 for(unsigned side=0;side<2;side++){unsigned f=2*a+side;int nb=neighbor(c,p,f),base[3]={p[0],p[1],p[2]};if(!side)base[a]--;double normal=side?high:-low,flux=0;
 if(nb>=0&&!c->grid.solid[nb]){int np[3];coords(c,(size_t)nb,np);double temp=t[at(c,np)];flux=LAB_CART_CONDUCTIVITY(c,r,nb)*area*(temp-temperature)/h;flux-=capacity*area*(side?1:-1)*transport(c,t,base,3,a,side?high:low);}
 else if(nb<0){const LabFluidBC *b=&c->bc[f];flux=-capacity*area*normal*(normal<0?b->temperature:temperature);if(normal<0)m[7]-=normal*area;else m[8]+=normal*area;if(b->thermal==1)flux+=2*c->m.conductivity*area*(b->temperature-temperature)/h;else if(b->thermal==2)flux+=b->flux*area;else if(b->thermal==3){double q=b->coefficient*area*(wall[f]-temperature);flux+=q;m[10+f]-=dt*q;}m[0]+=dt*flux;}
 power+=flux;
 }}tn[index]=temperature+dt*power/(capacity*volume);m[1]=capacity*volume*(tn[index]-temperature);m[3]=fabs(tn[index]-temperature);m[4]=fabs(div);m[5]=sqrt(speed2);m[6]=tn[index];if(!isfinite(tn[index])||tn[index]<=0)m[9]=1;
}
#endif
