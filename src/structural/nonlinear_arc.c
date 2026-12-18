/* Phase 23H: arc-length path following for the corotational shell (CR-MITC4) driver.
   Unknown x = (u, lambda); residual R = lambda F_ref - f_int(u); tangent K = d f_int / du (symmetric).
   Constraint: Riks normal plane through the predicted point, normal = unit tangent of the last converged point (pseudo-arclength),
   so the correction is LINEAR and there is no root selection. Scaled norm (dimensionless):
     <a,b>_s = (1/N_nodes) sum_dof w_dof a_dof b_dof  with w = 1/L^2 (translations) and 1 (rotations),
     <(a,alpha),(b,beta)> = <a,b>_s + alpha beta / Lambda^2,  Lambda = arc_load_scale.
   The sign of the tangent comes from continuity with the previous secant, never from the sign of the determinant.
   Critical points: change of the inertia between two reliable converged points, bisection on the arc length, generalised
   eigenpair K phi = mu W phi (subspace inverse iteration, Rayleigh-Ritz of 3 vectors), three tests that must agree. */
#include "nonlinear_driver.h"
#include "internal.h"
#include "lab/platform.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {ARC_OK,ARC_NEWTON,ARC_DIVERGED,ARC_SINGULAR_BORDER,ARC_QUASI_NULL,ARC_NONFINITE,ARC_BACKWARD,ARC_JUMP,ARC_TURN,ARC_ELEMENT,ARC_STAGNATION};   /* rejection reasons, stored per attempt */
#define JUMP_LIMIT .5            /* ||x_conv - x_pred|| / ds above which a converged step is not trusted */
#define TURN_LIMIT .5            /* cosine between consecutive unit tangents below which the plane is not a good model of the curve */
#define EIGEN_VECTORS 3
#define EIGEN_ITERATIONS 300
#define PROBE_LIMIT 40
typedef struct {double *u,*tu,*phi;double lambda,tl,sigma,mu1,mu2,residual,rho,growth,pivot;int determinant;unsigned negative;bool reliable,eigen,eigen_converged;} End;
typedef struct {bool fixed_lambda;double lambda_fix,tl,offset,ref_l;const double *tu,*ref_u;} Plane;
typedef struct {bool converged;unsigned iterations,reason,line_searches;double residual,schur,bordered,constraint,delta_lambda;} Corr;
typedef struct {bool valid;double *u,*phi,*tu;double lambda,tl,mu,lambda_hi;unsigned negative_lo,negative_hi,index;} Switch;
typedef struct {
    Nonlinear *n;LabStructuralResult *r;LabNonlinearResult *h;
    size_t count,nodes;double length,scale,inv_nodes;
    double *w,*fref,*rhs2,*sol2,*tmp,*tmp2,*ls;           /* metric weights, masked reference load, two right-hand sides, scratch */
    double *cur_u,*cur_tu,*prev_du,*chord_u,cur_l,cur_tl,prev_dl;bool prev_valid;   /* last accepted point of the branch, its unit tangent, previous secant */
    double *anchor_u,*anchor_tu;double anchor_l,anchor_tl,anchor_s;unsigned anchor_negative;size_t anchor_index;bool anchor_valid;
    double *eig_x,*eig_y,*eig_k;                       /* three vectors each */
    End lo,hi,probe,nw;                                /* bracket ends, probe, the new converged point */
    Switch sw;
    double *snap_u,*snap_f,snap_load,snap_work;unsigned snap_negative,snap_branch;   /* last SUCCESSFUL published state: restored when a requested branch fails */
    size_t last_commit;                                /* index of the record of the last committed point (SIZE_MAX: the origin): the history of a plastic run belongs to it */
    double ds,s;unsigned steps,branch;
    double xi;LabNonlinearBranch *report;              /* branch under verification */
    LabNonlinearProgress callback;void *callback_user;
    char message[320];
    unsigned seed;
} Arc;
static bool hard_error(LabCode code){return code==LAB_OOM||code==LAB_CANCELLED||code==LAB_UNSUPPORTED_NONLINEAR_COMBINATION||code==LAB_FEM_INVALID_MATERIAL;}
static double wdot(const Arc *a,const double *x,const double *y){double s=0;for(size_t i=0;i<a->count;i++)s+=a->w[i]*x[i]*y[i];return s;}
static double sdot(const Arc *a,const double *x,const double *y){return a->inv_nodes*wdot(a,x,y);}
static double pdot(const Arc *a,const double *xu,double xl,const double *yu,double yl){return sdot(a,xu,yu)+xl*yl/(a->scale*a->scale);}
/* Dual (force) norm: sqrt(sum v^2 / w) over the free DOFs. */
static double dnorm(const Arc *a,const double *v){double s=0;for(size_t i=0;i<a->count;i++)if(!a->n->fixed[i])s+=v[i]*v[i]/a->w[i];return sqrt(s);}
static void copy(const Arc *a,double *to,const double *from){memcpy(to,from,a->count*sizeof(double));}
static bool end_alloc(End *e,size_t count){e->u=calloc(3*count,sizeof(double));e->tu=e->u+count;e->phi=e->tu+count;return e->u!=NULL;}
static void end_copy(const Arc *a,End *to,const End *from){double *u=to->u,*tu=to->tu,*phi=to->phi;*to=*from;to->u=u;to->tu=tu;to->phi=phi;copy(a,u,from->u);copy(a,tu,from->tu);copy(a,phi,from->phi);}
static void arc_destroy(Arc *a){free(a->snap_u);free(a->w);free(a->cur_u);free(a->anchor_u);free(a->eig_x);free(a->lo.u);free(a->hi.u);free(a->probe.u);free(a->nw.u);free(a->sw.u);}
static LabResult arc_create(Arc *a){
    size_t c=a->count;LabResult oom=lab_result(LAB_OOM,a->r->study,"arc-length workspace");
    a->snap_u=calloc(2*c,sizeof(double));a->snap_f=a->snap_u?a->snap_u+c:NULL;if(!a->snap_u)return oom;
    a->w=calloc(9*c,sizeof(double));a->cur_u=calloc(4*c,sizeof(double));a->anchor_u=calloc(2*c,sizeof(double));a->eig_x=calloc(9*c,sizeof(double));a->sw.u=calloc(3*c,sizeof(double));
    if(!a->w||!a->cur_u||!a->anchor_u||!a->eig_x||!a->sw.u||!end_alloc(&a->lo,c)||!end_alloc(&a->hi,c)||!end_alloc(&a->probe,c)||!end_alloc(&a->nw,c))return oom;
    a->fref=a->w+c;a->rhs2=a->w+2*c;a->sol2=a->w+4*c;a->tmp=a->w+6*c;a->tmp2=a->w+7*c;a->ls=a->w+8*c;
    a->cur_tu=a->cur_u+c;a->prev_du=a->cur_u+2*c;a->chord_u=a->cur_u+3*c;a->anchor_tu=a->anchor_u+c;
    a->eig_y=a->eig_x+3*c;a->eig_k=a->eig_y+3*c;a->sw.phi=a->sw.u+c;a->sw.tu=a->sw.phi+c;
    for(size_t i=0;i<c;i++){a->w[i]=i%6<3?1/(a->length*a->length):1;a->fref[i]=a->n->fixed[i]?0:a->r->force[i];}
    a->anchor_index=SIZE_MAX;a->seed=12345u;
    return lab_result(LAB_OK,a->r->study,"arc-length workspace");
}
/* ---- small dense helpers -------------------------------------------------------------------------------------------- */
static void jacobi(double h[EIGEN_VECTORS][EIGEN_VECTORS],unsigned p,double value[EIGEN_VECTORS],double vec[EIGEN_VECTORS][EIGEN_VECTORS]){
    for(unsigned i=0;i<p;i++)for(unsigned j=0;j<p;j++)vec[i][j]=i==j;
    for(unsigned sweep=0;sweep<60;sweep++){
        double off=0;for(unsigned i=0;i<p;i++)for(unsigned j=i+1;j<p;j++)off+=h[i][j]*h[i][j];
        if(off<1e-300)break;
        for(unsigned i=0;i<p;i++)for(unsigned j=i+1;j<p;j++){
            if(h[i][j]==0)continue;
            double theta=(h[j][j]-h[i][i])/(2*h[i][j]),t=copysign(1,theta)/(fabs(theta)+sqrt(theta*theta+1)),c=1/sqrt(t*t+1),s=t*c;
            for(unsigned k=0;k<p;k++){double x=h[k][i],y=h[k][j];h[k][i]=c*x-s*y;h[k][j]=s*x+c*y;}
            for(unsigned k=0;k<p;k++){double x=h[i][k],y=h[j][k];h[i][k]=c*x-s*y;h[j][k]=s*x+c*y;}
            for(unsigned k=0;k<p;k++){double x=vec[k][i],y=vec[k][j];vec[k][i]=c*x-s*y;vec[k][j]=s*x+c*y;}
        }
    }
    for(unsigned i=0;i<p;i++)value[i]=h[i][i];
}
static double uniform(Arc *a){a->seed=a->seed*1664525u+1013904223u;return (double)(a->seed>>8)/8388608.0-1;}
/* W-orthonormalise p vectors (modified Gram-Schmidt, twice); a collapsed vector is re-seeded. */
static void worthonormalise(Arc *a,double *x,unsigned p){
    size_t c=a->count;
    for(unsigned j=0;j<p;j++){
        double *v=x+j*c;
        for(unsigned attempt=0;attempt<3;attempt++){
            double before=sqrt(wdot(a,v,v));
            for(unsigned pass=0;pass<2;pass++)for(unsigned k=0;k<j;k++){const double *q=x+k*c;double d=wdot(a,v,q);for(size_t i=0;i<c;i++)v[i]-=d*q[i];}
            double norm=sqrt(wdot(a,v,v));
            if(norm>1e-10*before&&norm>0){for(size_t i=0;i<c;i++)v[i]/=norm;break;}
            for(size_t i=0;i<c;i++)v[i]=a->n->fixed[i]?0:uniform(a);
        }
    }
}
/* ---- generalised eigenpairs K phi = mu W phi nearest to zero ---------------------------------------------------------- */
/* Uses the LIVE factorization of the reduced tangent (the last lab_ldlt_factor must belong to the matrix in n->matrix). */
static LabResult eigen_block(Arc *a,End *e){
    Nonlinear *n=a->n;size_t c=a->count;unsigned p=EIGEN_VECTORS;double *x=a->eig_x,*y=a->eig_y,*kx=a->eig_k;
    size_t free_dofs=0;for(size_t i=0;i<c;i++)free_dofs+=!n->fixed[i];if(free_dofs<p)p=(unsigned)free_dofs;
    e->eigen=false;e->eigen_converged=false;if(!p)return lab_result(LAB_OK,a->r->study,"no free DOF");
    for(unsigned j=0;j<p;j++)for(size_t i=0;i<c;i++)x[j*c+i]=n->fixed[i]?0:uniform(a);
    worthonormalise(a,x,p);
    /* scale of K in the W metric: the largest scaled diagonal entry; the residual of an eigenpair of a nearly singular K cannot be below roundoff * scale */
    double kscale=0;for(size_t i=0;i<c;i++)if(!n->fixed[i])kscale=fmax(kscale,fabs(n->matrix->diagonal[i])/a->w[i]);
    double mu[EIGEN_VECTORS]={0},residual=0,previous=INFINITY,previous2=INFINITY;bool converged=false;
    for(unsigned it=0;it<EIGEN_ITERATIONS;it++){
        for(unsigned j=0;j<p;j++)for(size_t i=0;i<c;i++)y[j*c+i]=n->fixed[i]?0:a->w[i]*x[j*c+i];
        LabResult st=lab_ldlt_solve(n->factor,p,y,kx);if(st.code)return st;
        memcpy(y,kx,p*c*sizeof(double));
        for(size_t k=0;k<p*c;k++)if(!isfinite(y[k]))return lab_result(LAB_OK,a->r->study,"eigen solve nonfinite");
        worthonormalise(a,y,p);
        for(unsigned j=0;j<p;j++)lab_sparse_multiply(n->matrix,y+j*c,kx+j*c,n->fixed);
        double h[EIGEN_VECTORS][EIGEN_VECTORS],value[EIGEN_VECTORS],vec[EIGEN_VECTORS][EIGEN_VECTORS];
        for(unsigned i=0;i<p;i++)for(unsigned j=i;j<p;j++){double s=0;for(size_t k=0;k<c;k++)s+=y[i*c+k]*kx[j*c+k];h[i][j]=h[j][i]=s;}
        jacobi(h,p,value,vec);
        unsigned order[EIGEN_VECTORS];for(unsigned i=0;i<p;i++)order[i]=i;
        for(unsigned i=0;i<p;i++)for(unsigned j=i+1;j<p;j++)if(fabs(value[order[j]])<fabs(value[order[i]])){unsigned t=order[i];order[i]=order[j];order[j]=t;}
        for(unsigned m=0;m<p;m++){
            unsigned k=order[m];mu[m]=value[k];double *xm=x+m*c;
            for(size_t i=0;i<c;i++){double s=0;for(unsigned j=0;j<p;j++)s+=vec[j][k]*y[j*c+i];a->tmp[i]=s;}
            copy(a,xm,a->tmp);
        }
        /* residual of the leading Ritz pair K x - mu W x in the dual norm */
        lab_sparse_multiply(n->matrix,x,a->tmp,n->fixed);
        for(size_t i=0;i<c;i++)a->tmp2[i]=n->fixed[i]?0:a->tmp[i]-mu[0]*a->w[i]*x[i];
        residual=dnorm(a,a->tmp2);
        bool second=p<2||fabs(mu[1]-previous2)<=1e-6*fabs(mu[1])+1e-12*kscale;
        if(it>0&&fabs(mu[0]-previous)<=1e-9*fabs(mu[0])+1e-14*kscale&&residual<=1e-7*fabs(mu[0])+1e-11*kscale&&second){converged=true;break;}
        previous=mu[0];previous2=p>1?mu[1]:0;
    }
    /* sign convention: among the components within 1e-8 of the largest scaled modulus the lowest DOF index is made positive */
    double *phi=x,peak=0;for(size_t i=0;i<c;i++)peak=fmax(peak,fabs(phi[i])*sqrt(a->w[i]));
    for(size_t i=0;i<c;i++)if(fabs(phi[i])*sqrt(a->w[i])>=(1-1e-8)*peak){if(phi[i]<0)for(size_t k=0;k<c;k++)phi[k]=-phi[k];break;}
    copy(a,e->phi,phi);e->mu1=mu[0];e->mu2=p>1?mu[1]:INFINITY;e->residual=kscale>0?residual/kscale:residual;e->eigen=true;e->eigen_converged=converged;
    double fn=dnorm(a,a->fref),dotp=0;for(size_t i=0;i<c;i++)dotp+=phi[i]*a->fref[i];
    e->rho=fn>0?fabs(dotp)/fn:0;
    return lab_result(LAB_OK,a->r->study,"critical eigenpair");
}
/* ---- the corrector --------------------------------------------------------------------------------------------------- */
static LabResult corrector(Arc *a,const Plane *pl,double *lambda,Corr *c){
    Nonlinear *n=a->n;LabStructuralResult *r=a->r;size_t count=a->count;const double ftol=n->settings.force_tolerance,dtol=n->settings.displacement_tolerance;
    double previous=INFINITY,correction=1,scale2=a->scale*a->scale;unsigned grow=0;*c=(Corr){0};
    bool assembled=false;   /* a plastic run assembles the accepted trial of its line search: the next iteration starts from it */
    for(unsigned it=0;it<n->settings.iterations;it++){
        if(n->cancel&&n->cancel(n->user))return lab_result(LAB_CANCELLED,r->study,"arc-length corrector cancelled");
        LabResult st=assembled?lab_result(LAB_OK,r->study,"state assembled by the accepted trial"):lab_nl_assemble(n,0);assembled=false;
        if(st.code){if(hard_error(st.code))return st;c->reason=ARC_ELEMENT;return lab_result(LAB_OK,r->study,st.message);}
        double res=lab_nl_residual(n,*lambda);c->residual=res;c->iterations=it+1;
        if(!isfinite(res)){c->reason=ARC_NONFINITE;return lab_result(LAB_OK,r->study,"nonfinite residual");}
        if(it==0&&res<=ftol)correction=0;
        if(res<=ftol&&correction<=dtol){c->converged=true;return lab_result(LAB_OK,r->study,"arc-length corrector converged");}
        if(it>0&&res>previous){if(++grow>=2){c->reason=res<=100*ftol?ARC_STAGNATION:ARC_DIVERGED;return lab_result(LAB_OK,r->study,c->reason==ARC_STAGNATION?"residual stagnates near the tolerance":"residual grows");}}else grow=0;
        previous=res;
        LabLdltInertia pivots;double started=lab_monotonic_seconds();
        st=lab_ldlt_factor(n->factor,n->matrix,0,&pivots);a->h->arc_factorizations++;if(st.code)return st;
        if(pivots.state==LAB_LDLT_QUASI_NULL_PIVOT||pivots.state==LAB_LDLT_NONFINITE){
            c->reason=pivots.state==LAB_LDLT_NONFINITE?ARC_NONFINITE:ARC_QUASI_NULL;
            r->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;return lab_result(LAB_OK,r->study,"quasi-null pivot in the corrector");
        }
        memcpy(a->rhs2,n->rhs,count*sizeof(double));memcpy(a->rhs2+count,a->fref,count*sizeof(double));
        double relative=0;st=lab_ldlt_solve_refined(n->factor,n->matrix,2,a->rhs2,a->sol2,2,&relative);r->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;if(st.code)return st;
        const double *yr=a->sol2,*yf=a->sol2+count;double dl;
        if(pl->fixed_lambda){dl=pl->lambda_fix-*lambda;c->schur=1;}
        else{
            double g=0;for(size_t i=0;i<count;i++)g+=a->w[i]*pl->tu[i]*(r->displacement[i]-pl->ref_u[i]);
            g=g*a->inv_nodes+pl->tl*(*lambda-pl->ref_l)/scale2-pl->offset;
            double ty=sdot(a,pl->tu,yf),tr=sdot(a,pl->tu,yr),denominator=ty+pl->tl/scale2;
            double bound=sqrt(sdot(a,pl->tu,pl->tu)*sdot(a,yf,yf))+fabs(pl->tl)/scale2;
            c->schur=bound>0?fabs(denominator)/bound:0;c->constraint=fabs(g);
            if(!(c->schur>1e-10)||!isfinite(denominator)){c->reason=ARC_SINGULAR_BORDER;return lab_result(LAB_OK,r->study,"bordered system is singular");}
            dl=-(g+tr)/denominator;
        }
        for(size_t i=0;i<count;i++)a->tmp[i]=yr[i]+dl*yf[i];
        /* bordered residual K du - dl F - R; one refinement step when it is not negligible (the two solves can cancel near a fold) */
        lab_sparse_multiply(n->matrix,a->tmp,a->tmp2,n->fixed);
        for(size_t i=0;i<count;i++)a->tmp2[i]=n->fixed[i]?0:a->tmp2[i]-dl*a->fref[i]-n->rhs[i];
        double base=dnorm(a,n->rhs)+fabs(dl)*dnorm(a,a->fref)+1e-300,bordered=dnorm(a,a->tmp2)/base;
        if(bordered>1e-10){
            st=lab_ldlt_solve_refined(n->factor,n->matrix,1,a->tmp2,a->sol2,2,NULL);if(st.code)return st;
            for(size_t i=0;i<count;i++)a->tmp[i]-=a->sol2[i];
            lab_sparse_multiply(n->matrix,a->tmp,a->tmp2,n->fixed);
            for(size_t i=0;i<count;i++)a->tmp2[i]=n->fixed[i]?0:a->tmp2[i]-dl*a->fref[i]-n->rhs[i];
            bordered=dnorm(a,a->tmp2)/base;
        }
        c->bordered=fmax(c->bordered,bordered);
        double alpha=1;
        if(n->plastic){
            /* A plastic response is piecewise smooth: a full Newton step across the boundary between plastic loading and elastic unloading overshoots and the iteration cycles between the two (the soft and the stiff
               branch). Backtracking on the residual (the same Armijo rule as the load-controlled driver) takes the step to the kink instead; the constraint is linear and satisfied, so partial steps keep it. */
            copy(a,a->ls,r->displacement);const double lambda0=*lambda;bool accepted=false;
            for(unsigned search=0;search<20;search++){
                for(size_t i=0;i<count;i++)r->displacement[i]=a->ls[i]+alpha*a->tmp[i];
                *lambda=lambda0+alpha*dl;
                LabResult ta=lab_nl_assemble(n,0);
                if(ta.code){if(hard_error(ta.code))return ta;}
                else{const double trial=lab_nl_residual(n,*lambda);if(isfinite(trial)&&(trial<res*(1-1e-4*alpha)||trial<=ftol)){accepted=true;assembled=true;break;}}
                alpha*=.5;
            }
            if(!accepted){c->reason=ARC_NEWTON;return lab_result(LAB_OK,r->study,"arc-length Newton line search failed");}
            c->line_searches+=(unsigned)round(-log2(alpha));
            copy(a,a->tmp2,a->ls);for(size_t i=0;i<count;i++)a->tmp2[i]=r->displacement[i]-a->tmp2[i];   /* the step actually taken */
            correction=fmax(lab_nl_displacement_norm(n,a->tmp2)/fmax(n->length*1e-6,lab_nl_displacement_norm(n,r->displacement)),fabs(alpha*dl)/fmax(fabs(*lambda),1e-6*a->scale));
            c->delta_lambda=alpha*dl;
            if(!isfinite(*lambda)){c->reason=ARC_NONFINITE;return lab_result(LAB_OK,r->study,"nonfinite load factor");}
            continue;
        }
        for(size_t i=0;i<count;i++)r->displacement[i]+=a->tmp[i];
        *lambda+=dl;c->delta_lambda=dl;
        if(!isfinite(*lambda)){c->reason=ARC_NONFINITE;return lab_result(LAB_OK,r->study,"nonfinite load factor");}
        correction=fmax(lab_nl_displacement_norm(n,a->tmp)/fmax(n->length*1e-6,lab_nl_displacement_norm(n,r->displacement)),fabs(dl)/fmax(fabs(*lambda),1e-6*a->scale));
    }
    c->reason=ARC_NEWTON;return lab_result(LAB_OK,r->study,"arc-length Newton iteration limit");
}
/* ---- tangent --------------------------------------------------------------------------------------------------------- */
/* Unit tangent at the converged state whose factorization is live, K y = F_ref, t = +-(y, 1)/||(y, 1)||. The sign is fixed by continuity:
   <t, ref> > 0 for the reference direction (secant). With no reference the load factor increases. */
static LabResult tangent(Arc *a,double *tu,double *tl,const double *ref_u,double ref_l,bool have_ref){
    size_t count=a->count;double started=lab_monotonic_seconds();
    LabResult st=lab_ldlt_solve_refined(a->n->factor,a->n->matrix,1,a->fref,a->sol2,2,NULL);a->r->nonlinear->linear_seconds+=lab_monotonic_seconds()-started;if(st.code)return st;
    double norm=sqrt(sdot(a,a->sol2,a->sol2)+1/(a->scale*a->scale));
    if(!isfinite(norm)||!(norm>0))return lab_result(LAB_NONLINEAR_NONCONVERGENCE,a->r->study,"tangent is not finite");
    double sign=1;
    if(have_ref){double d=pdot(a,a->sol2,1,ref_u,ref_l);sign=d<0?-1:1;}
    for(size_t i=0;i<count;i++)tu[i]=sign*a->sol2[i]/norm;
    *tl=sign/norm;
    return lab_result(LAB_OK,a->r->study,"unit tangent");
}
/* ---- bookkeeping ----------------------------------------------------------------------------------------------------- */
static void set_current(Arc *a,const double *u,double lambda,const double *tu,double tl){copy(a,a->cur_u,u);copy(a,a->cur_tu,tu);a->cur_l=lambda;a->cur_tl=tl;}
static void set_anchor(Arc *a,const double *u,double lambda,const double *tu,double tl,unsigned negative,size_t index){copy(a,a->anchor_u,u);copy(a,a->anchor_tu,tu);a->anchor_l=lambda;a->anchor_tl=tl;a->anchor_negative=negative;a->anchor_s=a->s;a->anchor_index=index;a->anchor_valid=true;}
/* Close a rejected attempt: the record stays in the history as not accepted. */
static void reject(Arc *a,LabNonlinearIncrement *record,unsigned reason){
    record->reason=reason;record->accepted=0;a->h->rejected++;a->h->arc_cutbacks++;
    if(reason==ARC_JUMP)a->h->arc_jump_rejections++;else if(reason==ARC_TURN||reason==ARC_BACKWARD)a->h->arc_turn_rejections++;
    copy(a,a->r->displacement,a->cur_u);
    if(a->callback)a->callback(a->callback_user,record);
}
static double chord(const Arc *a,const double *u0,double l0,const double *u1,double l1,double *tmp){
    for(size_t i=0;i<a->count;i++)tmp[i]=u1[i]-u0[i];
    return sqrt(pdot(a,tmp,l1-l0,tmp,l1-l0));
}
/* Capture everything at a converged state whose factorization is live: tangent oriented by the secant from `from`, inertia data, eigenpairs. */
static LabResult capture(Arc *a,End *e,const End *from,const LabNonlinearIncrement *rec,const LabLdltInertia *inertia,bool want_eigen){
    copy(a,e->u,a->r->displacement);
    for(size_t i=0;i<a->count;i++)a->tmp2[i]=e->u[i]-from->u[i];
    LabResult st=tangent(a,e->tu,&e->tl,a->tmp2,e->lambda-from->lambda,true);if(st.code)return st;
    e->negative=rec->negative;e->reliable=inertia->state==LAB_LDLT_OK;e->growth=inertia->growth;e->pivot=rec->minimum_scaled_pivot;e->determinant=inertia->determinant_sign;e->eigen=false;
    if(want_eigen&&e->reliable){st=eigen_block(a,e);if(st.code)return st;}
    return lab_result(LAB_OK,a->r->study,"point captured");
}
/* ---- localization and classification of a critical point ------------------------------------------------------------- */
static double hermite(double l0,double d0,double l1,double d1,double h,double t){   /* cubic Hermite lambda(s) on [0,h]; d = dlambda/ds */
    double t2=t*t,t3=t2*t;return (2*t3-3*t2+1)*l0+(t3-2*t2+t)*h*d0+(-2*t3+3*t2)*l1+(t3-t2)*h*d1;
}
/* Bisection between the reliable anchor (a->lo) and the new converged point (a->hi, its factorization live and its eigenpairs captured).
   Probes are never committed. Fills `cp`; stores the first simple-bifurcation candidate for branch switching. */
static LabResult locate(Arc *a,double step_arc,LabNonlinearCriticalPoint *cp){
    Nonlinear *n=a->n;LabStructuralResult *r=a->r;LabNonlinearResult *h=a->h;End *lo=&a->lo,*hi=&a->hi,*probe=&a->probe;LabResult status;
    const double tolerance=n->settings.arc_localization>0?n->settings.arc_localization:1e-5;
    *cp=(LabNonlinearCriticalPoint){.branch=a->branch,.negative_lo=lo->negative,.negative_hi=hi->negative,.step_arc=step_arc,.mode_index=UINT_MAX,.flip=-1,.s_second=INFINITY,.predicted_distance=INFINITY};
    lo->sigma=0;hi->sigma=chord(a,lo->u,lo->lambda,hi->u,hi->lambda,a->tmp);
    const double detected=hi->sigma;unsigned unknown_streak=0;
    /* baseline of the second eigenvalue over the whole detecting step: the final bracket is too short for a slope */
    const double mu2_hi0=hi->eigen?hi->mu2:NAN;double mu2_lo0=NAN;
    {   copy(a,r->displacement,lo->u);LabResult s2=lab_nl_assemble_stability(n,0);
        if(!s2.code){LabLdltInertia inertia;s2=lab_ldlt_factor(n->factor,n->matrix,0,&inertia);h->arc_factorizations++;if(!s2.code&&inertia.state==LAB_LDLT_OK){s2=eigen_block(a,lo);if(!s2.code&&lo->eigen)mu2_lo0=lo->mu2;}}
        if(s2.code&&hard_error(s2.code))return s2;
    }
    while(cp->probes<PROBE_LIMIT){
        double width=hi->sigma-lo->sigma;
        if(width<=tolerance*detected||fabs(hi->lambda-lo->lambda)<=1e-13*fmax(fabs(hi->lambda),1e-300))break;
        if(n->cancel&&n->cancel(n->user))return lab_result(LAB_CANCELLED,r->study,"critical point search cancelled");
        /* The plane of a probe is normal to the CHORD of the bracket, not to the tangent of its lower end: close to a singular tangent the tangent turns
           over (it follows the null mode) and can have a negative product with the chord, which would end the search; the chord always points from lo to hi. */
        for(size_t i=0;i<a->count;i++)a->chord_u[i]=hi->u[i]-lo->u[i];
        const double chord_l=hi->lambda-lo->lambda,chord_norm=sqrt(pdot(a,a->chord_u,chord_l,a->chord_u,chord_l));
        if(!(chord_norm>0))break;
        for(size_t i=0;i<a->count;i++)a->chord_u[i]/=chord_norm;
        const double normal_l=chord_l/chord_norm;
        double fraction=unknown_streak==0?.5:unknown_streak==1?1./3:2./3;
        Plane pl={.tu=a->chord_u,.tl=normal_l,.offset=fraction*chord_norm,.ref_u=lo->u,.ref_l=lo->lambda};
        double lambda=lo->lambda+pl.offset*normal_l;
        for(size_t i=0;i<a->count;i++)r->displacement[i]=lo->u[i]+pl.offset*a->chord_u[i];
        cp->probes++;h->arc_probes++;
        Corr c;status=corrector(a,&pl,&lambda,&c);if(status.code)return status;
        if(!c.converged){cp->unconverged_probes++;break;}
        LabNonlinearIncrement rec={0};LabLdltInertia inertia;lab_nl_classify(n,&rec,&inertia);h->arc_factorizations++;
        if(inertia.state!=LAB_LDLT_OK){cp->unknown_probes++;if(++unknown_streak>2)break;continue;}
        unknown_streak=0;probe->lambda=lambda;
        status=capture(a,probe,lo,&rec,&inertia,false);if(status.code)return status;
        probe->sigma=lo->sigma+chord(a,lo->u,lo->lambda,probe->u,probe->lambda,a->tmp);
        if(probe->negative==lo->negative)end_copy(a,lo,probe);
        else{end_copy(a,hi,probe);}
    }
    /* eigenpairs at the final ends of the bracket (probes carry none): the state is re-assembled and re-factored */
    for(int side=0;side<2;side++){
        End *e=side?hi:lo;if(e->eigen)continue;
        copy(a,r->displacement,e->u);LabResult s2=lab_nl_assemble_stability(n,0);
        if(!s2.code){LabLdltInertia inertia;s2=lab_ldlt_factor(n->factor,n->matrix,0,&inertia);h->arc_factorizations++;if(!s2.code&&inertia.state==LAB_LDLT_OK)s2=eigen_block(a,e);}
        if(s2.code&&hard_error(s2.code))return s2;
    }
    cp->negative_lo=lo->negative;cp->negative_hi=hi->negative;cp->s_lo=a->anchor_s+lo->sigma;cp->s_hi=a->anchor_s+hi->sigma;cp->lambda_lo=lo->lambda;cp->lambda_hi=hi->lambda;
    const double width=hi->sigma-lo->sigma;
    cp->relative_width=detected>0?width/detected:0;cp->tolerance_met=cp->relative_width<=tolerance;
    cp->tangent_load_lo=lo->tl/a->scale;cp->tangent_load_hi=hi->tl/a->scale;cp->growth_lo=lo->growth;cp->growth_hi=hi->growth;
    cp->index_lo=a->anchor_index==SIZE_MAX?UINT_MAX:(unsigned)a->anchor_index;
    double weight=.5;
    if(lo->eigen&&hi->eigen){
        cp->mu_lo=lo->mu1;cp->mu_hi=hi->mu1;cp->mu_second_lo=mu2_lo0;cp->mu_second_hi=mu2_hi0;cp->rho_lo=lo->rho;cp->rho_hi=hi->rho;
        if(lo->mu1*hi->mu1<0)weight=lo->mu1/(lo->mu1-hi->mu1);
        cp->ritz_residual=fmax(lo->residual,hi->residual);cp->degeneracy_unknown=!(lo->eigen_converged&&hi->eigen_converged);
    }else{cp->degeneracy_unknown=true;cp->mu_lo=cp->mu_hi=cp->mu_second_lo=cp->mu_second_hi=cp->rho_lo=cp->rho_hi=NAN;}
    cp->s_critical=cp->s_lo+weight*width;
    {   /* cubic Hermite of lambda(s): the value at the root of mu, and the stationary value (the load of a limit point) */
        const double l0=lo->lambda,l1=hi->lambda,d0=lo->tl*width,d1=hi->tl*width;
        cp->lambda_critical=hermite(l0,lo->tl,l1,hi->tl,width,weight);cp->lambda_extremum=cp->lambda_critical;
        double A=6*l0+3*d0-6*l1+3*d1,B=-6*l0-4*d0+6*l1-2*d1,C=d0,root=NAN;
        if(fabs(A)>1e-300){double disc=B*B-4*A*C;if(disc>=0){double q=-.5*(B+copysign(sqrt(disc),B)),t1=q/A,t2=q!=0?C/q:NAN;root=(t1>=0&&t1<=1)?t1:(t2>=0&&t2<=1)?t2:NAN;}}
        else if(fabs(B)>1e-300){double t1=-C/B;if(t1>=0&&t1<=1)root=t1;}
        if(isfinite(root))cp->lambda_extremum=hermite(l0,lo->tl,l1,hi->tl,width,root);
    }
    /* near-degeneracy of the second eigenvalue, measured in the arc length */
    if(isfinite(mu2_lo0)&&isfinite(mu2_hi0)&&step_arc>0&&detected>0){
        const double slope=(mu2_hi0-mu2_lo0)/detected,at=lo->sigma+weight*width,mu2c=mu2_lo0+(mu2_hi0-mu2_lo0)*at/detected;
        if(mu2_lo0*mu2_hi0<0)cp->predicted_distance=0;
        else if(fabs(slope)>1e-300)cp->predicted_distance=fabs(mu2c/slope)/step_arc;
        if(isfinite(cp->predicted_distance))cp->s_second=cp->s_critical+cp->predicted_distance*step_arc;
        cp->near_degenerate=cp->predicted_distance<2;
        cp->mu_second_lo=mu2_lo0;cp->mu_second_hi=mu2_hi0;
    }else cp->degeneracy_unknown=true;
    /* tests and classification: inertia, geometry (sign of dlambda/ds), algebra (rho) */
    const unsigned dn=cp->negative_hi>cp->negative_lo?cp->negative_hi-cp->negative_lo:cp->negative_lo-cp->negative_hi;
    const End *near=lo->eigen&&hi->eigen?(fabs(lo->mu1)<=fabs(hi->mu1)?lo:hi):NULL;
    const double rho=near?near->rho:NAN;
    if(fabs(lo->tl)/a->scale<1e-9||fabs(hi->tl)/a->scale<1e-9)cp->flip=-1;else cp->flip=lo->tl*hi->tl<0?1:0;
    if(dn>1)cp->kind=LAB_CRITICAL_MULTIPLE_BIFURCATION;
    else if(cp->flip<0||!near)cp->kind=LAB_CRITICAL_INDETERMINATE;
    else if(cp->flip==1&&rho>LAB_CRITICAL_RHO_THRESHOLD)cp->kind=LAB_CRITICAL_LIMIT_POINT;
    else if(cp->flip==0&&rho<=LAB_CRITICAL_RHO_THRESHOLD)cp->kind=cp->near_degenerate?LAB_CRITICAL_MULTIPLE_BIFURCATION:cp->degeneracy_unknown?LAB_CRITICAL_INDETERMINATE:LAB_CRITICAL_SIMPLE_BIFURCATION;
    else cp->kind=LAB_CRITICAL_INDETERMINATE;
    cp->tests_agree=cp->kind!=LAB_CRITICAL_INDETERMINATE;
    if(near&&h->modes&&h->mode_count<LAB_CRITICAL_MODE_LIMIT){copy(a,h->modes+h->mode_count*a->count,near->phi);cp->mode_index=(unsigned)h->mode_count++;cp->mode_stored=true;}
    if(cp->kind==LAB_CRITICAL_SIMPLE_BIFURCATION&&near){
        /* second-order coefficient of the branching equation, a diagnostic: phi^T [f(u + e phi) - 2 f(u) + f(u - e phi)] / e^2, normalised by |F| */
        const double eps=1e-3/sqrt(a->inv_nodes);double value[3]={0};bool ok=true;
        for(int k=-1;k<=1&&ok;k++){
            for(size_t i=0;i<a->count;i++)r->displacement[i]=lo->u[i]+k*eps*near->phi[i];
            LabResult s2=lab_nl_assemble(n,0);if(s2.code){if(hard_error(s2.code))return s2;ok=false;break;}
            for(size_t i=0;i<a->count;i++)if(!n->fixed[i])value[k+1]+=near->phi[i]*n->internal[i];
        }
        double fn=dnorm(a,a->fref);cp->quadratic_coefficient=ok&&fn>0?(value[2]-2*value[1]+value[0])/(eps*eps)/fn:NAN;
        if(!a->sw.valid&&n->settings.arc_branch_switch&&a->branch==0){
            Switch *sw=&a->sw;sw->valid=true;copy(a,sw->u,lo->u);copy(a,sw->phi,near->phi);copy(a,sw->tu,lo->tu);
            sw->lambda=lo->lambda;sw->tl=lo->tl;sw->mu=near->mu1;sw->lambda_hi=hi->lambda;sw->negative_lo=lo->negative;sw->negative_hi=hi->negative;sw->index=(unsigned)h->critical_point_count;
        }
    }
    return lab_result(LAB_OK,r->study,"critical point located");
}
/* ---- one branch ------------------------------------------------------------------------------------------------------ */
static unsigned termination_for(Arc *a,const LabNonlinearIncrement *record){
    const LabStructuralNonlinear *s=&a->n->settings;
    if(s->arc_max_critical&&a->h->critical_point_count>=s->arc_max_critical)return LAB_NONLINEAR_TERMINATION_MAX_CRITICAL_POINTS;
    if(!s->arc_allow_negative&&record->load<=0)return LAB_NONLINEAR_TERMINATION_LAMBDA_NONPOSITIVE;
    if(s->arc_max_displacement>0&&record->maximum_displacement>=s->arc_max_displacement)return LAB_NONLINEAR_TERMINATION_MAX_DISPLACEMENT;
    if(s->arc_max_path>0&&a->s>=s->arc_max_path)return LAB_NONLINEAR_TERMINATION_MAX_PATH_LENGTH;
    if(s->arc_max_steps&&a->steps>=s->arc_max_steps)return LAB_NONLINEAR_TERMINATION_MAX_STEPS;
    return LAB_NONLINEAR_TERMINATION_COMPLETE;
}
/* Distance of an accepted secondary point to the linearised fundamental path at the same load factor, in the scaled norm. */
static double fundamental_distance(Arc *a,const double *u,double lambda){
    const Switch *sw=&a->sw;if(!(fabs(sw->tl)>0))return NAN;
    for(size_t i=0;i<a->count;i++)a->tmp[i]=u[i]-(sw->u[i]+(lambda-sw->lambda)*sw->tu[i]/sw->tl);
    return sqrt(sdot(a,a->tmp,a->tmp));
}
/* Follow the branch from the current point until a termination criterion. Returns LAB_OK with *termination and a->message set. */
static LabResult follow(Arc *a,unsigned branch,unsigned *termination,double s0){
    Nonlinear *n=a->n;LabStructuralResult *r=a->r;LabNonlinearResult *h=a->h;const LabStructuralNonlinear *cfg=&n->settings;
    const double minimum=cfg->arc_minimum?cfg->arc_minimum:LAB_ARC_MINIMUM_DEFAULT,maximum=cfg->arc_maximum?cfg->arc_maximum:LAB_ARC_MAXIMUM_DEFAULT,target=cfg->arc_lambda_target;
    const unsigned goal=cfg->arc_iterations?cfg->arc_iterations:LAB_ARC_ITERATIONS_DEFAULT;
    a->branch=branch;a->steps=0;a->s=s0;*termination=LAB_NONLINEAR_TERMINATION_COMPLETE;
    double ds=a->ds;unsigned stagnations=0,failures=0;
    for(;;){
        if(n->cancel&&n->cancel(n->user))return lab_result(LAB_CANCELLED,r->study,"arc-length path cancelled");
        if(h->increment_count>=cfg->increments){*termination=LAB_NONLINEAR_TERMINATION_ARC_CAPACITY;snprintf(a->message,sizeof a->message,"attempted-increment capacity (%u) reached at load factor %.9g",cfg->increments,a->cur_l);break;}
        ds=fmin(fmax(ds,minimum),maximum);
        LabNonlinearIncrement *record=h->increments+h->increment_count++;
        *record=(LabNonlinearIncrement){.branch=branch,.arc_step=ds,.arc_length=a->s,.increment=ds,.load=a->cur_l};
        for(size_t i=0;i<a->count;i++)r->displacement[i]=a->cur_u[i]+ds*a->cur_tu[i];
        double lambda=a->cur_l+ds*a->cur_tl;
        Plane pl={.tu=a->cur_tu,.tl=a->cur_tl,.offset=ds,.ref_u=a->cur_u,.ref_l=a->cur_l};
        /* A plastic path can turn by more than 90 degrees at a corner (the load maximum of an elastic-perfectly plastic structure at the onset of yielding): the plane normal to the old tangent then does not
           meet the new branch at all, whatever the step, and Newton fails at every length. After three failures in a row the step is tried once with a plane normal to the DISPLACEMENT part of the tangent
           (no load component): it meets a branch along which the displacement keeps growing, rising or falling in load. Same predictor, same offset along the displacement. */
        const bool displacement_plane=n->plastic&&(failures>=3||(failures>=1&&ds<2e-3*maximum));   /* repeated failures, or a failure of an already tiny step (the successes in between only creep towards the corner) */
        if(displacement_plane){pl.tl=0;pl.offset=ds*sdot(a,a->cur_tu,a->cur_tu);h->plastic_displacement_planes++;}
        Corr c;LabResult status=corrector(a,&pl,&lambda,&c);if(status.code)return status;
        record->iterations=c.iterations;record->residual=c.residual;record->schur=c.schur;record->bordered_residual=c.bordered;record->constraint_residual=c.constraint;record->load=lambda;
        unsigned reason=c.converged?ARC_OK:c.reason;double shrink=.5;
        LabNonlinearIncrement scratch={0};LabLdltInertia inertia={0};End *nw=&a->nw;nw->lambda=lambda;
        /* A plastic path has CORNERS: where the yielding spreads, the tangent of the path turns by a finite angle however short the step (a roof-shaped load maximum). A step across such a corner fails the three
           geometric tests below (jump, backward, turn) at every step length, and those tests exist to catch a jump to another branch. In a plastic run they are therefore only provisional: a point that fails
           them is classified anyway, and if its inertia differs from the reliable anchor's the failure is overridden - the sharp turn is the critical point, and the localization brackets it. */
        unsigned geometric=ARC_OK;
        if(reason==ARC_OK){
            const double dl=lambda-(a->cur_l+ds*a->cur_tl);
            for(size_t i=0;i<a->count;i++)a->tmp[i]=r->displacement[i]-(a->cur_u[i]+ds*a->cur_tu[i]);
            record->jump=sqrt(pdot(a,a->tmp,dl,a->tmp,dl))/ds;
            for(size_t i=0;i<a->count;i++)a->tmp2[i]=r->displacement[i]-a->cur_u[i];
            double along=pdot(a,a->cur_tu,a->cur_tl,a->tmp2,lambda-a->cur_l);
            if(record->jump>JUMP_LIMIT)geometric=ARC_JUMP;
            else if(!(along>0))geometric=ARC_BACKWARD;
            else if(a->prev_valid&&pdot(a,a->tmp2,lambda-a->cur_l,a->prev_du,a->prev_dl)<=0)geometric=ARC_BACKWARD;
            if(geometric&&!n->plastic){reason=geometric;geometric=ARC_OK;}
        }
        if(reason==ARC_OK){
            lab_nl_classify(n,&scratch,&inertia);h->arc_factorizations++;
            if(inertia.state==LAB_LDLT_QUASI_NULL_PIVOT||inertia.state==LAB_LDLT_NONFINITE)reason=ARC_QUASI_NULL;
            else{
                End from={.u=a->cur_u,.lambda=a->cur_l,.tl=a->cur_tl};
                status=capture(a,nw,&from,&scratch,&inertia,false);if(status.code)return status;
                record->tangent_load=nw->tl/a->scale;record->turn_cosine=pdot(a,nw->tu,nw->tl,a->cur_tu,a->cur_tl);
                if(geometric==ARC_OK&&record->turn_cosine<TURN_LIMIT&&ds>2*minimum)geometric=ARC_TURN;
                const bool critical=nw->reliable&&a->anchor_valid&&nw->negative!=a->anchor_negative;
                if(geometric&&!(n->plastic&&critical))reason=geometric;
                else if(geometric)h->plastic_corner_points++;
            }
        }
        if(reason!=ARC_OK){
            if(reason==ARC_QUASI_NULL){shrink=.9;h->arc_pivot_step_changes++;}
            failures++;
            reject(a,record,reason);
            /* The noise floor of the residual does not depend on the step: three stagnations in a row end the run with the real cause. */
            if(reason==ARC_STAGNATION&&++stagnations>=3){
                *termination=LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE;
                snprintf(a->message,sizeof a->message,"the force residual stagnates at %.2g above the tolerance %.2g at load factor %.9g: the tolerance is below the numerical noise floor of this model",record->residual,cfg->force_tolerance,a->cur_l);break;
            }
            if(reason!=ARC_STAGNATION)stagnations=0;
            if(ds<=minimum*(1+1e-12)){
                *termination=(reason==ARC_NEWTON||reason==ARC_DIVERGED||reason==ARC_SINGULAR_BORDER)?LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE:LAB_NONLINEAR_TERMINATION_ARC_STEP_TOO_SMALL;
                snprintf(a->message,sizeof a->message,"arc length reached its minimum %.3g at load factor %.9g (last rejection reason %u)",minimum,a->cur_l,reason);break;
            }
            ds*=shrink;continue;
        }
        /* The point is acceptable. Inertia first: compare with the reliable anchor and bracket a change BEFORE anything is committed. */
        record->stability=scratch.stability;record->negative=scratch.negative;record->quasi_null=scratch.quasi_null;record->minimum_scaled_pivot=scratch.minimum_scaled_pivot;record->growth=inertia.growth;
        record->determinant_sign=inertia.determinant_sign;record->bordered_sign=inertia.determinant_sign*(nw->tl>=0?1:-1);
        const double step=chord(a,a->cur_u,a->cur_l,r->displacement,lambda,a->tmp);
        bool reassemble=false;
        if(!nw->reliable)h->arc_unknown_points++;
        if(nw->reliable&&a->anchor_valid&&nw->negative!=a->anchor_negative&&n->plastic&&a->anchor_index!=a->last_commit){
            /* The probes of the localization are one-step responses from the history of the LAST committed point. When the reliable anchor is an earlier point (an unreliable one was accepted since), a probe between
               the anchor and the committed point would be evaluated behind its own history: spurious elastic unloading and a wrong tangent. A plastic run does not localize then: it records the crossing as
               INDETERMINATE between the anchor and this point, with the tolerance not met, and goes on. */
            if(h->critical_point_count>=LAB_CRITICAL_POINT_LIMIT){*termination=LAB_NONLINEAR_TERMINATION_ARC_CAPACITY;snprintf(a->message,sizeof a->message,"critical point list is full (%d)",LAB_CRITICAL_POINT_LIMIT);h->increment_count--;copy(a,r->displacement,a->cur_u);break;}
            LabNonlinearCriticalPoint *cp=h->critical_points+h->critical_point_count++;
            *cp=(LabNonlinearCriticalPoint){.branch=a->branch,.kind=LAB_CRITICAL_INDETERMINATE,.negative_lo=a->anchor_negative,.negative_hi=nw->negative,.step_arc=step,.mode_index=UINT_MAX,.flip=-1,.s_second=INFINITY,.predicted_distance=INFINITY,
                .index_lo=(unsigned)(a->anchor_index==SIZE_MAX?0:a->anchor_index),.index_hi=(unsigned)(h->increment_count-1),.lambda_lo=a->anchor_l,.lambda_hi=lambda,.lambda_critical=a->anchor_l,.lambda_extremum=a->anchor_l,.s_lo=a->anchor_s,.s_hi=a->s+step,
                .s_critical=a->anchor_s,.relative_width=fabs(lambda-a->anchor_l)/fmax(fabs(lambda),1e-300),.mu_lo=NAN,.mu_hi=NAN,.mu_second_lo=NAN,.mu_second_hi=NAN,.degeneracy_unknown=true};
            reassemble=false;
        }else if(nw->reliable&&a->anchor_valid&&nw->negative!=a->anchor_negative){
            LabResult e=eigen_block(a,nw);if(e.code)return e;
            copy(a,a->lo.u,a->anchor_u);copy(a,a->lo.tu,a->anchor_tu);a->lo.lambda=a->anchor_l;a->lo.tl=a->anchor_tl;a->lo.negative=a->anchor_negative;a->lo.reliable=true;a->lo.eigen=false;a->lo.growth=0;
            /* One step may cross several critical points (two close modes of a thin wall): each located crossing ends at an upper bracket end whose inertia may still differ from
               that of the new point; the search then goes on from that end, and every crossing is recorded. */
            const double base_s=a->anchor_s;bool full=false;
            for(unsigned guard=0;guard<LAB_CRITICAL_POINT_LIMIT;guard++){
                if(h->critical_point_count>=LAB_CRITICAL_POINT_LIMIT){full=true;break;}
                end_copy(a,&a->hi,nw);
                LabNonlinearCriticalPoint *cp=h->critical_points+h->critical_point_count;
                status=locate(a,step,cp);if(status.code)return status;
                cp->index_hi=(unsigned)(h->increment_count-1);h->critical_point_count++;
                if(a->hi.negative==nw->negative||!a->hi.reliable)break;
                a->anchor_s+=a->hi.sigma;end_copy(a,&a->lo,&a->hi);
            }
            a->anchor_s=base_s;
            if(full){*termination=LAB_NONLINEAR_TERMINATION_ARC_CAPACITY;snprintf(a->message,sizeof a->message,"critical point list is full (%d)",LAB_CRITICAL_POINT_LIMIT);h->increment_count--;copy(a,r->displacement,a->cur_u);break;}
            reassemble=true;
        }
        /* load factor target: an exact last state when the segment is monotone in lambda */
        bool hit=false;
        if(target>0&&a->cur_l<target&&lambda>=target){
            bool monotone=a->cur_tl>0&&nw->tl>0;
            if(monotone){
                double theta=(target-a->cur_l)/(lambda-a->cur_l);
                for(size_t i=0;i<a->count;i++)a->tmp[i]=a->cur_u[i]+theta*(nw->u[i]-a->cur_u[i]);   /* the interpolant, kept in nw->phi-free scratch below */
                copy(a,a->probe.u,a->tmp);copy(a,r->displacement,a->tmp);
                Plane fixed={.fixed_lambda=true,.lambda_fix=target};double l2=target;Corr c2;
                status=corrector(a,&fixed,&l2,&c2);if(status.code)return status;
                h->arc_target_probes++;
                if(c2.converged){
                    for(size_t i=0;i<a->count;i++)a->tmp[i]=r->displacement[i]-a->probe.u[i];
                    double move=sqrt(pdot(a,a->tmp,0,a->tmp,0));
                    if(move<=JUMP_LIMIT*step){
                        LabNonlinearIncrement fresh={0};LabLdltInertia pivots;lab_nl_classify(n,&fresh,&pivots);h->arc_factorizations++;
                        if(pivots.state!=LAB_LDLT_QUASI_NULL_PIVOT&&pivots.state!=LAB_LDLT_NONFINITE){
                            nw->lambda=target;End from={.u=a->cur_u,.lambda=a->cur_l,.tl=a->cur_tl};
                            status=capture(a,nw,&from,&fresh,&pivots,false);if(status.code)return status;
                            record->stability=fresh.stability;record->negative=fresh.negative;record->quasi_null=fresh.quasi_null;record->minimum_scaled_pivot=fresh.minimum_scaled_pivot;record->growth=pivots.growth;
                            record->determinant_sign=pivots.determinant_sign;record->bordered_sign=pivots.determinant_sign*(nw->tl>=0?1:-1);record->tangent_load=nw->tl/a->scale;
                            record->load=target;record->iterations=c2.iterations;record->residual=c2.residual;lambda=target;hit=true;reassemble=false;
                        }
                    }
                }
                if(!hit){copy(a,r->displacement,nw->u);reassemble=true;}
            }
        }
        if(reassemble){copy(a,r->displacement,nw->u);status=lab_nl_assemble(n,0);if(status.code)return status;}
        record->progress=a->s+chord(a,a->cur_u,a->cur_l,r->displacement,lambda,a->tmp);
        record->increment=chord(a,a->cur_u,a->cur_l,r->displacement,lambda,a->tmp);
        record->load=lambda;
        lab_nl_commit(n,record,record->increment);a->last_commit=h->increment_count-1;failures=0;
        /* path bookkeeping */
        for(size_t i=0;i<a->count;i++)a->prev_du[i]=r->displacement[i]-a->cur_u[i];
        a->prev_dl=lambda-a->cur_l;a->prev_valid=true;
        a->s+=record->increment;record->arc_length=a->s;a->steps++;
        set_current(a,r->displacement,lambda,nw->tu,nw->tl);
        if(nw->reliable)set_anchor(a,r->displacement,lambda,nw->tu,nw->tl,nw->negative,h->increment_count-1);
        if(a->callback)a->callback(a->callback_user,record);
        /* verification of a secondary branch from its second point on */
        if(a->report&&a->steps==1){
            a->report->distance=fundamental_distance(a,r->displacement,lambda);
            if(!(a->report->distance>=.25*a->xi)){
                a->report->status=3;*termination=LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE;
                snprintf(a->message,sizeof a->message,"secondary branch rejected: its second point is only %.3g from the fundamental path (xi %.3g)",a->report->distance,a->xi);break;
            }
        }
        /* termination */
        if(hit||(target>0&&lambda>=target)){
            *termination=LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET;h->arc_target_error=lambda-target;
            snprintf(a->message,sizeof a->message,hit?"load factor target %.9g reached":"load factor target %.9g passed without an exact last state (%.3g over)",target,lambda-target);break;
        }
        unsigned stop=termination_for(a,record);
        if(stop){*termination=stop;snprintf(a->message,sizeof a->message,"%s at load factor %.9g",lab_nonlinear_termination_name(stop),lambda);break;}
        double factor=sqrt((double)goal/fmax(1,(double)record->iterations));ds*=fmin(2,fmax(.5,factor));
        a->ds=ds;
    }
    a->ds=ds;
    return lab_result(LAB_OK,r->study,"branch followed");
}
/* The state that `lab_nl_restore` publishes is the last committed one: keep a copy of the last successful branch end and put it back when a branch fails. */
static void snapshot(Arc *a){Nonlinear *n=a->n;copy(a,a->snap_u,n->previous);copy(a,a->snap_f,n->old_force);a->snap_load=n->committed_load;a->snap_work=a->h->external_work;a->snap_negative=n->accepted_negative;a->snap_branch=a->h->final_branch;}
static void rollback(Arc *a){Nonlinear *n=a->n;copy(a,n->previous,a->snap_u);copy(a,n->old_force,a->snap_f);n->committed_load=a->snap_load;a->h->external_work=a->snap_work;n->accepted_negative=a->snap_negative;a->h->final_branch=a->snap_branch;}
/* ---- branch switching at a simple bifurcation ------------------------------------------------------------------------ */
static LabResult switch_branch(Arc *a,unsigned branch,LabNonlinearProgress callback,void *callback_user){
    Nonlinear *n=a->n;LabStructuralResult *r=a->r;LabNonlinearResult *h=a->h;Switch *sw=&a->sw;LabNonlinearBranch *report=h->branches+branch;
    const LabStructuralNonlinear *cfg=&n->settings;(void)callback;(void)callback_user;
    const double sign=branch==1?1:-1,xi0=cfg->arc_initial?cfg->arc_initial:LAB_ARC_INITIAL_DEFAULT;
    *report=(LabNonlinearBranch){.status=3,.negative_expected=UINT_MAX};
    /* plane normal d = phi - <phi, t> t (renormalised in the pair metric): the secondary tangent need not be orthogonal to the fundamental one */
    double along=pdot(a,sw->phi,0,sw->tu,sw->tl);
    double *du=a->cur_tu;double dl=-along*sw->tl;
    for(size_t i=0;i<a->count;i++)du[i]=sw->phi[i]-along*sw->tu[i];
    double norm=sqrt(pdot(a,du,dl,du,dl));
    if(!(norm>0))return lab_result(LAB_OK,r->study,"degenerate branch direction");
    for(size_t i=0;i<a->count;i++)du[i]*=sign/norm;
    dl*=sign/norm;
    for(unsigned attempt=0;attempt<3;attempt++){
        const double xi=xi0/(1<<attempt);report->attempts=attempt+1;report->xi=xi;a->xi=xi;
        /* re-base the committed baseline on the lower end of the bracket: previous state, external force, external work */
        copy(a,r->displacement,sw->u);LabResult st=lab_nl_assemble(n,0);if(st.code)return st;
        copy(a,n->previous,sw->u);
        for(size_t i=0;i<a->count;i++)n->old_force[i]=n->fixed[i]?n->internal[i]:sw->lambda*r->force[i];
        h->external_work=r->diagnostics.strain_energy;n->committed_load=sw->lambda;n->accepted_negative=sw->negative_lo;
        double lambda=sw->lambda+xi*dl;
        for(size_t i=0;i<a->count;i++)r->displacement[i]=sw->u[i]+xi*du[i];
        Plane pl={.tu=du,.tl=dl,.offset=xi,.ref_u=sw->u,.ref_l=sw->lambda};
        Corr c;st=corrector(a,&pl,&lambda,&c);if(st.code)return st;
        if(h->increment_count>=cfg->increments)return lab_result(LAB_OK,r->study,"increment capacity before the branch");
        LabNonlinearIncrement *record=h->increments+h->increment_count++;
        *record=(LabNonlinearIncrement){.branch=branch,.arc_step=xi,.increment=xi,.load=lambda,.iterations=c.iterations,.residual=c.residual,.schur=c.schur,.bordered_residual=c.bordered,.constraint_residual=c.constraint};
        if(!c.converged){record->reason=c.reason;h->rejected++;h->arc_cutbacks++;continue;}
        LabNonlinearIncrement scratch={0};LabLdltInertia inertia;lab_nl_classify(n,&scratch,&inertia);h->arc_factorizations++;
        if(inertia.state==LAB_LDLT_QUASI_NULL_PIVOT||inertia.state==LAB_LDLT_NONFINITE){record->reason=ARC_QUASI_NULL;h->rejected++;h->arc_cutbacks++;continue;}
        End *nw=&a->nw;nw->lambda=lambda;End from={.u=sw->u,.lambda=sw->lambda,.tl=sw->tl};
        st=capture(a,nw,&from,&scratch,&inertia,false);if(st.code)return st;
        record->stability=scratch.stability;record->negative=scratch.negative;record->quasi_null=scratch.quasi_null;record->minimum_scaled_pivot=scratch.minimum_scaled_pivot;record->growth=inertia.growth;
        record->determinant_sign=inertia.determinant_sign;record->bordered_sign=inertia.determinant_sign*(nw->tl>=0?1:-1);record->tangent_load=nw->tl/a->scale;
        record->increment=chord(a,sw->u,sw->lambda,r->displacement,lambda,a->tmp);record->progress=record->arc_length=record->increment;
        /* checks of the first secondary point: inertia coherent with the bracket, stability exchange prediction, modal amplitude */
        unsigned observed=scratch.negative;bool coherent=inertia.state==LAB_LDLT_OK&&(observed==sw->negative_lo||observed==sw->negative_hi);
        double side=(lambda-sw->lambda)*(sw->lambda_hi-sw->lambda);
        const double bracket=fabs(sw->lambda_hi-sw->lambda);
        unsigned expected=fabs(lambda-sw->lambda)<=3*bracket?UINT_MAX:side>0?sw->negative_lo:sw->negative_hi;
        report->negative_expected=expected;report->negative_observed=inertia.state==LAB_LDLT_OK?observed:UINT_MAX;report->lambda_start=sw->lambda;
        report->amplitude=record->increment/xi;report->distance=fundamental_distance(a,r->displacement,lambda);
        report->status=!coherent&&inertia.state==LAB_LDLT_OK?3:(expected!=UINT_MAX&&inertia.state==LAB_LDLT_OK&&expected!=observed)||inertia.state!=LAB_LDLT_OK?2:1;
        if(report->status==3){record->reason=ARC_OK;h->rejected++;record->accepted=0;continue;}
        lab_nl_commit(n,record,record->increment);
        for(size_t i=0;i<a->count;i++)a->prev_du[i]=r->displacement[i]-sw->u[i];
        a->prev_dl=lambda-sw->lambda;a->prev_valid=true;a->s=record->increment;a->steps=0;
        set_current(a,r->displacement,lambda,nw->tu,nw->tl);
        a->anchor_valid=false;
        if(nw->reliable)set_anchor(a,r->displacement,lambda,nw->tu,nw->tl,nw->negative,h->increment_count-1);
        if(a->callback)a->callback(a->callback_user,record);
        return lab_result(LAB_OK,r->study,"secondary branch started");
    }
    return lab_result(LAB_OK,r->study,"secondary branch could not be started");
}
/* ---- entry point ----------------------------------------------------------------------------------------------------- */
LabResult lab_nl_arc_run(Nonlinear *n,LabNonlinearProgress progress,void *progress_user,LabArcOutcome *outcome){
    LabStructuralResult *r=n->result;LabNonlinearResult *h=r->nonlinear;const LabStructuralNonlinear *cfg=&n->settings;
    *outcome=(LabArcOutcome){0};
    if(!n->direct)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->study,"arc_length control needs the direct LDLT solver: the memory budget refused it or it was not selected");
    for(size_t i=0;i<n->matrix->n;i++)if(n->prescribed[i]!=0)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->study,"arc_length control does not support prescribed non-zero displacements (the load factor is the only controlled quantity)");
    Arc a={.n=n,.r=r,.h=h,.count=n->matrix->n,.nodes=n->nodes,.length=n->length,.callback=progress,.callback_user=progress_user};
    a.inv_nodes=n->nodes?1./(double)n->nodes:1;
    a.scale=cfg->arc_load_scale>0?cfg->arc_load_scale:cfg->arc_lambda_target>0?cfg->arc_lambda_target:1;
    LabResult status=arc_create(&a);if(status.code){arc_destroy(&a);return status;}
    double fn=dnorm(&a,a.fref);
    if(!(fn>0)){arc_destroy(&a);return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,r->study,"arc_length control needs a non-zero reference load");}
    h->control=LAB_NONLINEAR_CONTROL_ARC_LENGTH;h->arc_load_scale=a.scale;h->branch_count=1;
    h->modes=calloc(LAB_CRITICAL_MODE_LIMIT*a.count,sizeof(double));h->mode_size=a.count;
    if(!h->modes){arc_destroy(&a);return lab_result(LAB_OOM,r->study,"critical mode storage");}
    n->slope=n->old_force+a.count;memset(n->slope,0,a.count*sizeof(double));
    /* origin: the unloaded state, SPD (checked by the caller); tangent from its factorization */
    memset(r->displacement,0,a.count*sizeof(double));
    status=lab_nl_assemble(n,0);if(status.code)goto done;
    {LabLdltInertia start;status=lab_ldlt_factor(n->factor,n->matrix,0,&start);h->arc_factorizations++;if(status.code)goto done;
     if(start.state!=LAB_LDLT_OK||start.negative){status=lab_result(LAB_FEM_SINGULAR,r->study,"initial tangent is not positive definite");goto done;}}
    double tl;status=tangent(&a,a.cur_tu,&tl,NULL,0,false);if(status.code)goto done;
    set_current(&a,r->displacement,0,a.cur_tu,tl);a.prev_valid=false;
    set_anchor(&a,r->displacement,0,a.cur_tu,tl,0,SIZE_MAX);a.last_commit=SIZE_MAX;
    const double minimum=cfg->arc_minimum?cfg->arc_minimum:LAB_ARC_MINIMUM_DEFAULT,maximum=cfg->arc_maximum?cfg->arc_maximum:LAB_ARC_MAXIMUM_DEFAULT;
    a.ds=fmin(fmax(cfg->arc_initial?cfg->arc_initial:LAB_ARC_INITIAL_DEFAULT,minimum),maximum);
    n->accepted_negative=0;
    unsigned termination=LAB_NONLINEAR_TERMINATION_COMPLETE;
    h->branches[0]=(LabNonlinearBranch){.status=1};
    status=follow(&a,0,&termination,0);if(status.code)goto done;
    h->branches[0].termination=termination;h->branches[0].points=a.steps;h->branches[0].arc_length=a.s;
    unsigned last_termination=termination;char last_message[sizeof a.message];snprintf(last_message,sizeof last_message,"%s",a.message);
    bool branch_failed=false;
    if(h->accepted==0){status=lab_result(LAB_NONLINEAR_STEP_TOO_SMALL,r->study,a.message[0]?a.message:"no equilibrium could be accepted");goto done;}
    /* Close critical points of the fundamental path: the eigenvalues beyond the first can be hidden behind the soft modes of a shell (the drilling rotations have an artificial stiffness
       far below that of any buckling mode), so the near-degeneracy estimate cannot see a neighbour that is not in the same step. Two bifurcation-type points within a relative
       load window are a cluster whatever the individual tests said, and a branch switch at one of them is withdrawn. */
    for(unsigned k=1;k<h->critical_point_count;k++){
        LabNonlinearCriticalPoint *p0=h->critical_points+k-1,*p1=h->critical_points+k;
        if(p0->branch!=0||p1->branch!=0||p0->kind==LAB_CRITICAL_LIMIT_POINT||p1->kind==LAB_CRITICAL_LIMIT_POINT)continue;
        const double scale=fmax(fabs(p0->lambda_critical),fabs(p1->lambda_critical));
        if(!(scale>0)||fabs(p1->lambda_critical-p0->lambda_critical)>LAB_CRITICAL_CLUSTER_WINDOW*scale)continue;
        LabNonlinearCriticalPoint *pair[2]={p0,p1};
        for(unsigned q=0;q<2;q++){LabNonlinearCriticalPoint *c=pair[q];c->near_degenerate=true;if(c->kind==LAB_CRITICAL_SIMPLE_BIFURCATION)c->kind=LAB_CRITICAL_MULTIPLE_BIFURCATION;
            if(a.sw.valid&&a.sw.index==(unsigned)(c-h->critical_points))a.sw.valid=false;}
    }
    snapshot(&a);
    if(cfg->arc_branch_switch&&a.sw.valid&&h->branches[0].termination!=LAB_NONLINEAR_TERMINATION_ARC_CAPACITY){
        for(unsigned branch=1;branch<=2;branch++){
            if(!(cfg->arc_branch_switch==3||cfg->arc_branch_switch==branch))continue;
            h->branch_count=branch+1;
            a.report=h->branches+branch;
            status=switch_branch(&a,branch,progress,progress_user);if(status.code)goto done;
            if(h->branches[branch].status==3){branch_failed=true;rollback(&a);continue;}
            /* the report is also checked at the second point of the branch (distance from the fundamental path) */
            unsigned bterm;a.ds=fmin(fmax(cfg->arc_initial?cfg->arc_initial:LAB_ARC_INITIAL_DEFAULT,minimum),maximum);
            status=follow(&a,branch,&bterm,a.s);if(status.code)goto done;
            h->branches[branch].termination=bterm;h->branches[branch].points=a.steps+1;h->branches[branch].arc_length=a.s;
            a.report=NULL;
            if(h->branches[branch].status==3){branch_failed=true;rollback(&a);continue;}
            last_termination=bterm;snprintf(last_message,sizeof last_message,"%s",a.message);
            h->final_branch=branch;snapshot(&a);
        }
    }
    /* The first critical point also fills the load-control bracket record, so that the stability summary and the verification evidence
       (which read `critical_found` / `critical`) see it. */
    if(h->critical_point_count){
        const LabNonlinearCriticalPoint *c=h->critical_points;h->critical_found=true;
        h->critical=(LabNonlinearCritical){.segment=0,.negative_lo=c->negative_lo,.negative_hi=c->negative_hi,.probes=c->probes,.unconverged_probes=c->unconverged_probes,.tolerance_met=c->tolerance_met,
            .progress_lo=c->s_lo,.progress_hi=c->s_hi,.load_lo=c->lambda_lo,.load_hi=c->lambda_hi,.relative_width=c->relative_width,.tolerance=cfg->arc_localization>0?cfg->arc_localization:1e-5};
    }
    h->arc_length_total=0;for(unsigned b=0;b<h->branch_count;b++)h->arc_length_total+=h->branches[b].arc_length;
    /* trailing rejected attempts are not part of the published history */
    while(h->increment_count&&!h->increments[h->increment_count-1].accepted){h->increment_count--;if(h->rejected)h->rejected--;}
    status=lab_nl_restore(n);if(status.code)goto done;
    outcome->termination=last_termination;outcome->final_load=n->committed_load;outcome->branch_failed=branch_failed;
    snprintf(outcome->message,sizeof outcome->message,"%s",last_message);
    status=lab_result(LAB_OK,r->study,"arc-length path followed");
 done:
    arc_destroy(&a);return status;
}
