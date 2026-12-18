/* Wall-resolved SST-2003m. Runtime fields are cell-centred, independent of
   2D/3D staggered layout. Trial transport is committed only with MAC fields. */
#include "cfd_internal.h"
#include "lab/platform.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static LabResult closure(LabCfd *c);
static unsigned dimensions(const LabCfd *c){return c->s.nz?3:2;}
static int extent(const LabCfd *c,unsigned a){return (int)(a==0?c->s.nx:a==1?c->s.ny:c->s.nz);}
static double spacing(const LabCfd *c,unsigned a){return a==0?c->grid.dx:a==1?c->grid.dy:c->grid.dz;}
static void coords(const LabCfd *c,size_t r,int p[3]){
    p[0]=(int)(r%c->s.nx);r/=c->s.nx;p[1]=(int)(r%c->s.ny);p[2]=(int)(r/c->s.ny);
}
static int cell(const LabCfd *c,const int p[3]){
    int q[3]={p[0],p[1],p[2]};
    for(unsigned a=0;a<dimensions(c);a++){
        int n=extent(c,a);
        if(c->periodic[a]){q[a]=(q[a]%n+n)%n;}
        else if(q[a]<0||q[a]>=n)return -1;
    }
    return (q[2]*(int)c->s.ny+q[1])*(int)c->s.nx+q[0];
}
static int neighbor(const LabCfd *c,const int p[3],unsigned f){
    int q[3]={p[0],p[1],p[2]};q[f/2]+=f%2?1:-1;return cell(c,q);
}
static size_t field(const LabCfd *c,const int p[3]){
    return c->s.nz?((size_t)(p[2]+1)*(c->s.ny+2)+(unsigned)(p[1]+1))*(c->s.nx+2)+(unsigned)(p[0]+1):CFD_AT(c,p[0]+1,p[1]+1);
}
static bool fluid(const LabCfd *c,int r){return r>=0&&!c->grid.solid[r];}
static bool wall(const LabCfd *c,int nb,unsigned f){return nb>=0?c->grid.solid[nb]!=0:c->bc[f].type==0;}
static double face_velocity(const LabCfd *c,const int p[3],unsigned a,bool next){
    double *v[3]={next?c->un:c->u,next?c->vn:c->v,next?c->wn:c->w};
    return v[a][field(c,p)];
}
static double center_velocity(const LabCfd *c,size_t r,unsigned a){
    int p[3],lo[3];coords(c,r,p);memcpy(lo,p,sizeof lo);lo[a]--;
    return .5*(face_velocity(c,p,a,false)+face_velocity(c,lo,a,false));
}
static double scalar_gradient(const LabCfd *c,const double *v,size_t r,unsigned a){
    int p[3];coords(c,r,p);int lo=neighbor(c,p,2*a),hi=neighbor(c,p,2*a+1);
    bool l=fluid(c,lo),h=fluid(c,hi);
    if(!l&&!h)return 0;
    return ((h?v[hi]:v[r])-(l?v[lo]:v[r]))/((l&&h?2:1)*spacing(c,a));
}
static double strain_squared(const LabCfd *c,size_t r){
    double g[3][3]={{0}};int p[3];coords(c,r,p);
    for(unsigned a=0;a<dimensions(c);a++)for(unsigned b=0;b<dimensions(c);b++){
        if(a==b){int lo[3]={p[0],p[1],p[2]};lo[a]--;
            g[a][b]=(face_velocity(c,p,a,false)-face_velocity(c,lo,a,false))/spacing(c,a);
        }else{
            double v=center_velocity(c,r,a),values[2];
            for(unsigned side=0;side<2;side++){
                unsigned f=2*b+side;int n=neighbor(c,p,f);
                if(fluid(c,n))values[side]=center_velocity(c,(size_t)n,a);
                else if(wall(c,n,f)){
                    double w=n<0?(a==0?c->bc[f].u:a==1?c->bc[f].v:c->bc[f].w):0;
                    values[side]=2*w-v;
                }else values[side]=v;
            }
            g[a][b]=(values[1]-values[0])/(2*spacing(c,b));
        }
    }
    double s=0;for(unsigned a=0;a<3;a++)for(unsigned b=0;b<3;b++)s+=.5*(g[a][b]+g[b][a])*(g[a][b]+g[b][a]);
    return s;
}

/* Monotone fast sweeping of |grad d|=1. Rectangular exterior walls are exact;
   obstacle corners converge under grid refinement. First wall distances h/2
   are pinned. Cache lifetime is the frozen CFD grid/BC identity. */
static LabResult wall_distance(LabCfd *c){
    double *d=c->rans->distance;bool found=false;
    for(size_t r=0;r<c->cells;r++){
        int p[3];coords(c,r,p);d[r]=DBL_MAX;
        if(c->grid.solid[r]){d[r]=0;continue;}
        for(unsigned a=0;a<dimensions(c);a++)for(unsigned side=0;side<2;side++){
            unsigned f=2*a+side;
            if(c->bc[f].type==0){d[r]=fmin(d[r],(side?extent(c,a)-p[a]-.5:p[a]+.5)*spacing(c,a));found=true;}
            int nb=neighbor(c,p,f);if(nb>=0&&c->grid.solid[nb]){d[r]=fmin(d[r],.5*spacing(c,a));found=true;}
        }
    }
    if(!found)return lab_result(LAB_CFD_INVALID_BOUNDARY,c->s.id,"wall-resolved SST needs a no-slip wall");
    for(unsigned pass=0;pass<8;pass++)for(unsigned reverse=0;reverse<2;reverse++){
        for(size_t n=0;n<c->cells;n++){
            size_t r=reverse?c->cells-1-n:n;if(c->grid.solid[r])continue;
            int p[3];coords(c,r,p);double v[3],h[3];unsigned count=0;
            for(unsigned a=0;a<dimensions(c);a++){
                int l=neighbor(c,p,2*a),u=neighbor(c,p,2*a+1);
                double value=fmin(fluid(c,l)?d[l]:DBL_MAX,fluid(c,u)?d[u]:DBL_MAX);
                if(value<DBL_MAX){v[count]=value;h[count++]=spacing(c,a);}
            }
            for(unsigned i=1;i<count;i++)for(unsigned j=i;j&&v[j]<v[j-1];j--){double t=v[j];v[j]=v[j-1];v[j-1]=t;t=h[j];h[j]=h[j-1];h[j-1]=t;}
            double aa=0,bb=0,cc=-1;
            for(unsigned i=0;i<count;i++){
                double w=1/(h[i]*h[i]);aa+=w;bb+=w*v[i];cc+=w*v[i]*v[i];
                double root=(bb+sqrt(fmax(0,bb*bb-aa*cc)))/aa;
                if(i+1==count||root<=v[i+1]){d[r]=fmin(d[r],root);break;}
            }
        }
    }
    return lab_result(LAB_OK,c->s.id,"cached SST wall distance");
}
void lab_rans_destroy(LabRans *r){if(r){free(r->storage);free(r->closure);free(r);}}
LabResult lab_rans_create(LabCfd *c){
    if(c->s.flow_model!=1)return lab_result(LAB_OK,c->s.id,"laminar state");
    LabRans *r=calloc(1,sizeof *r);if(!r)return lab_result(LAB_OOM,c->s.id,"SST runtime");
    c->rans=r;r->storage=calloc(c->cells,8*sizeof(double));r->closure=calloc(c->cells,sizeof *r->closure);
    if(!r->storage||!r->closure)return lab_result(LAB_OOM,c->s.id,"SST fields");
    r->k=r->storage;r->omega=r->k+c->cells;r->next_k=r->omega+c->cells;r->next_omega=r->next_k+c->cells;
    r->distance=r->next_omega+c->cells;r->nut=r->distance+c->cells;r->sigma_k=r->nut+c->cells;r->sigma_w=r->sigma_k+c->cells;
    for(size_t i=0;i<c->cells;i++){r->k[i]=c->s.turbulent_k;r->omega[i]=c->s.turbulent_omega;}
    c->d.memory_bytes+=sizeof *r+c->cells*(8*sizeof(double)+sizeof(LabSstClosure));
    LabResult status=wall_distance(c);return status.code?status:closure(c);
}

static LabResult closure(LabCfd *c){
    LabRans *r=c->rans;r->max_nut=0;
    for(size_t i=0;i<c->cells;i++){
        if(c->grid.solid[i])continue;
        double dot=0;
        for(unsigned a=0;a<dimensions(c);a++)dot+=scalar_gradient(c,r->k,i,a)*scalar_gradient(c,r->omega,i,a);
        LabResult s=lab_sst_evaluate(c->m.density,c->m.viscosity/c->m.density,r->k[i],r->omega[i],r->distance[i],strain_squared(c,i),dot,r->closure+i);
        if(s.code)return lab_result(LAB_TURBULENCE_INVALID_STATE,c->s.id,s.message);
        r->nut[i]=r->closure[i].viscosity;r->sigma_k[i]=r->closure[i].sigma_k;r->sigma_w[i]=r->closure[i].sigma_omega;
        r->max_nut=fmax(r->max_nut,r->nut[i]);
    }
    return lab_result(LAB_OK,c->s.id,"SST closure evaluated");
}
LabResult lab_rans_prepare(LabCfd *c,double dt){
    if(!c->rans)return lab_result(LAB_OK,c->s.id,"laminar predictor");
    double clock_start=lab_monotonic_seconds();LabResult status=closure(c);if(status.code)return status;
    c->rans->closure_seconds+=lab_monotonic_seconds()-clock_start;
    LabRans *r=c->rans;double nu=c->m.viscosity/c->m.density;
    r->trial_k_residual=r->trial_omega_residual=0;r->trial_floored=0;
    for(unsigned variable=0;variable<2;variable++){
        clock_start=lab_monotonic_seconds();
        for(size_t i=0;i<c->cells;i++){
            if(c->grid.solid[i])continue;
            int p[3];coords(c,i,p);
            double *value=variable?r->omega:r->k,*next=variable?r->next_omega:r->next_k,*sigma=variable?r->sigma_w:r->sigma_k;
            double source=variable?r->closure[i].production_omega:r->closure[i].production_k;
            double sink=variable?r->closure[i].destruction_omega:r->closure[i].destruction_k;
            if(variable){double cross=r->closure[i].cross_diffusion;if(cross>=0)source+=cross;else sink-=cross/value[i];}
            for(unsigned f=0;f<2*dimensions(c);f++){
                unsigned a=f/2;int nb=neighbor(c,p,f),fp[3]={p[0],p[1],p[2]};if(!(f%2))fp[a]--;
                double h=spacing(c,a),speed=(f%2?1:-1)*face_velocity(c,fp,a,false);
                if(fluid(c,nb)){
                    double diffusion=(nu+.5*(sigma[i]*r->nut[i]+sigma[nb]*r->nut[nb]))/(h*h);
                    source+=diffusion*value[nb];sink+=diffusion;
                    if(speed>=0)sink+=speed/h;else source-=speed*value[nb]/h;
                }else if(wall(c,nb,f)){
                    double wall_value=variable?60*nu/(.075*.25*h*h):0;
                    double diffusion=2*nu/(h*h);source+=diffusion*wall_value;sink+=diffusion;
                }else {
                    double boundary=variable?c->s.turbulent_omega:c->s.turbulent_k;
                    if(speed>=0)sink+=speed/h;else source-=speed*boundary/h;
                }
            }
            double trial=(value[i]+dt*source)/(1+dt*sink);
            double floor=variable?c->s.omega_floor:c->s.k_floor;
            if(!isfinite(trial)||trial<0)return lab_result(LAB_TURBULENCE_INVALID_STATE,c->s.id,"SST transport produced invalid trial");
            if(trial<floor)r->trial_floored++;
            /* Equation residual before diagonal pseudo-time damping. A small
               dt or relaxation factor must not manufacture convergence. */
            double residual=fabs(source-sink*value[i])/fmax(value[i],variable?c->s.turbulent_omega:c->s.turbulent_k);
            if(variable)r->trial_omega_residual=fmax(r->trial_omega_residual,residual);
            else r->trial_k_residual=fmax(r->trial_k_residual,residual);
            next[i]=value[i]+c->s.turbulence_relaxation*(fmax(floor,trial)-value[i]);
        }
        r->transport_seconds[variable]+=lab_monotonic_seconds()-clock_start;
    }
    return lab_result(LAB_OK,c->s.id,"SST transport trial");
}
/* Additional turbulent symmetric stress on the native MAC dual volumes.
   Normal stresses live at cell centres; shear at four-cell edges. Eddy stress
   vanishes at resolved walls. Molecular stress remains in the laminar kernel. */
static double turbulent_stress(const LabCfd *c,const int p[3],unsigned q,unsigned a){
    LabRans *r=c->rans;double *v[3]={c->u,c->v,c->w};
    if(q==a){int index=cell(c,p);if(!fluid(c,index))return 0;int lo[3]={p[0],p[1],p[2]};lo[q]--;
        int center[3];coords(c,(size_t)index,center);memcpy(lo,center,sizeof lo);lo[q]--;
        return 2*r->nut[index]*(v[q][field(c,center)]-v[q][field(c,lo)])/spacing(c,q);
    }
    int base[3]={p[0],p[1],p[2]};double eddy=0;
    for(unsigned i=0;i<2;i++)for(unsigned j=0;j<2;j++){
        int n[3]={base[0],base[1],base[2]};n[q]+=(int)i;n[a]+=(int)j;int row=cell(c,n);
        if(!fluid(c,row))return 0;
        eddy+=.25*r->nut[row];
    }
    int hi[3]={p[0],p[1],p[2]},right[3]={p[0],p[1],p[2]};hi[a]++;right[q]++;
    /* p can be -1 at a periodic seam; wrap the face lattice before lookup. */
    int pts[3][3]={{p[0],p[1],p[2]},{hi[0],hi[1],hi[2]},{right[0],right[1],right[2]}};
    double vv[2][3];
    for(unsigned component=0;component<2;component++)for(unsigned j=0;j<3;j++){
        unsigned axis=component?a:q;int t[3]={pts[j][0],pts[j][1],pts[j][2]};
        for(unsigned b=0;b<dimensions(c);b++)if(c->periodic[b]){int low=b==axis?-1:0,n=extent(c,b);while(t[b]<low)t[b]+=n;while(t[b]>=low+n)t[b]-=n;}
        vv[component][j]=v[axis][field(c,t)];
    }
    return eddy*((vv[0][1]-vv[0][0])/spacing(c,a)+(vv[1][2]-vv[1][0])/spacing(c,q));
}
void lab_rans_momentum(LabCfd *c,double dt){
    if(!c->rans)return;
    double *next[3]={c->un,c->vn,c->wn};
    for(unsigned q=0;q<dimensions(c);q++)for(size_t r=0;r<c->cells;r++){
        int p[3];coords(c,r,p);if(c->periodic[q]&&p[q]==extent(c,q)-1)p[q]=-1;
        int right[3]={p[0],p[1],p[2]};right[q]++;
        if(!fluid(c,cell(c,p))||!fluid(c,cell(c,right)))continue;
        double div=0;
        for(unsigned a=0;a<dimensions(c);a++){
            int high[3]={p[0],p[1],p[2]},low[3]={p[0],p[1],p[2]};
            if(a==q)high[a]++;else low[a]--;
            div+=(turbulent_stress(c,high,q,a)-turbulent_stress(c,low,q,a))/spacing(c,a);
        }
        next[q][field(c,p)]+=dt*div;
    }
}
double lab_rans_rate(const LabCfd *c){
    if(!c->rans)return 0;
    double rate=0;
    /* Four covers the symmetric-stress operator as well as scalar diffusion. */
    double nu=c->rans->max_nut*fmax(1,1/c->s.turbulent_prandtl);
    for(unsigned a=0;a<dimensions(c);a++){double h=spacing(c,a);rate+=4*nu/(h*h);}
    return rate;
}
double lab_rans_conductivity(const LabCfd *c,size_t row,int neighbor){
    if(!c->rans||neighbor<0)return c->m.conductivity;
    return c->m.conductivity+c->m.density*c->m.specific_heat*.5*(c->rans->nut[row]+c->rans->nut[neighbor])/c->s.turbulent_prandtl;
}
void lab_rans_commit(LabCfd *c,double dt){
    if(!c->rans)return;
    LabRans *r=c->rans;
    (void)dt;r->k_residual=r->trial_k_residual;r->omega_residual=r->trial_omega_residual;r->floored+=r->trial_floored;r->yplus_min=DBL_MAX;r->yplus_max=r->yplus_mean=r->wall_area=r->wall_valid_area=r->wall_shear_max=0;
    double nu=c->m.viscosity/c->m.density;
    for(size_t i=0;i<c->cells;i++){
        if(c->grid.solid[i])continue;
        r->k[i]=r->next_k[i];r->omega[i]=r->next_omega[i];
        int p[3];coords(c,i,p);
        for(unsigned f=0;f<2*dimensions(c);f++){
            int nb=neighbor(c,p,f);if(!wall(c,nb,f))continue;unsigned a=f/2;
            double speed2=0;
            for(unsigned b=0;b<dimensions(c);b++)if(a!=b){double wallv=nb<0?(b==0?c->bc[f].u:b==1?c->bc[f].v:c->bc[f].w):0;double v=center_velocity(c,i,b)-wallv;speed2+=v*v;}
            double d=.5*spacing(c,a),tau=c->m.viscosity*sqrt(speed2)/d,yp=d*sqrt(tau/c->m.density)/nu;
            double area=c->grid.dx*c->grid.dy*(c->s.nz?c->grid.dz:c->s.depth)/spacing(c,a);
            r->yplus_min=fmin(r->yplus_min,yp);r->yplus_max=fmax(r->yplus_max,yp);r->yplus_mean+=area*yp;r->wall_area+=area;
            if(yp<=c->s.yplus_limit)r->wall_valid_area+=area;
            r->wall_shear_max=fmax(r->wall_shear_max,tau);
        }
    }
    if(r->wall_area)r->yplus_mean/=r->wall_area;else r->yplus_min=0;
    c->d.warnings&=~(1u|8u|16u|32u|128u|1024u);
    if(r->yplus_max>c->s.yplus_limit)c->d.warnings|=8;
    if(r->floored)c->d.warnings|=16;
    if(r->max_nut/nu>1e5)c->d.warnings|=32;
    bool transport=r->k_residual<c->s.turbulence_tolerance&&r->omega_residual<c->s.turbulence_tolerance;
    if(!transport)c->d.warnings|=128;
    /* Empirical validation currently covers a narrow plane-channel family.
       Numerical convergence elsewhere must not masquerade as model validation. */
    double half_height=.5*c->s.height;
    double retau=c->s.ax>0?sqrt(c->s.ax*half_height)*half_height/nu:0;
    bool channel=c->periodic[0]&&c->bc[2].type==0&&c->bc[3].type==0&&!c->s.obstacle&&c->s.ay==0&&c->s.az==0&&(!c->s.nz||(c->bc[4].type==3&&c->bc[5].type==3));
    if(!channel||retau<150||retau>185)c->d.warnings|=1024;
    c->d.steady=c->d.steady&&transport;
}
bool lab_cfd_sst_diagnostics(const LabCfd *c,LabSstDiagnostics *out){
    if(!c||!c->rans||!out)return false;
    const LabRans *r=c->rans;
    *out=(LabSstDiagnostics){.k_residual=r->k_residual,.omega_residual=r->omega_residual,
        .maximum_viscosity_ratio=r->max_nut*c->m.density/c->m.viscosity,
        .yplus_min=r->yplus_min,.yplus_mean=r->yplus_mean,.yplus_max=r->yplus_max,
        .valid_wall_area_fraction=r->wall_area?r->wall_valid_area/r->wall_area:0,
        .maximum_wall_shear=r->wall_shear_max,.floor_events=r->floored,
        .transport_converged=c->d.steps>10&&r->k_residual<c->s.turbulence_tolerance&&r->omega_residual<c->s.turbulence_tolerance,
        .wall_valid=r->wall_area>0&&r->yplus_max<=c->s.yplus_limit};
    return true;
}
void lab_rans_probe(const LabCfd *c,size_t row,LabCfdProbe *out){
    if(!c->rans)return;
    const LabRans *r=c->rans;out->turbulent_k=r->k[row];out->turbulent_omega=r->omega[row];out->turbulent_viscosity=r->nut[row];out->wall_distance=r->distance[row];
    int p[3];coords(c,row,p);
    for(unsigned f=0;f<2*dimensions(c);f++){
        int nb=neighbor(c,p,f);if(!wall(c,nb,f))continue;
        double speed2=0;for(unsigned a=0;a<dimensions(c);a++)if(a!=f/2){double w=nb<0?(a==0?c->bc[f].u:a==1?c->bc[f].v:c->bc[f].w):0;double delta=center_velocity(c,row,a)-w;speed2+=delta*delta;}
        double d=.5*spacing(c,f/2),tau=c->m.viscosity*sqrt(speed2)/d;
        out->wall_shear=fmax(out->wall_shear,tau);out->yplus=fmax(out->yplus,d*sqrt(tau/c->m.density)*c->m.density/c->m.viscosity);
    }
}
