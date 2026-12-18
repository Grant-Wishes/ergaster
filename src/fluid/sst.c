#include "lab/sst.h"
#include "internal.h"
#include <math.h>

LabResult lab_sst_initialize(double speed,double intensity,double length,
                             double *k,double *omega) {
    if(!k||!omega||!isfinite(speed)||speed<=0||!isfinite(intensity)||
       intensity<=0||intensity>1||!isfinite(length)||length<=0)
        return lab_result(LAB_INVALID,0,"SST inlet requires positive speed/length and intensity in (0,1]");
    double value=1.5*(speed*intensity)*(speed*intensity);
    double rate=sqrt(value)/(sqrt(.3)*length);
    if(!isfinite(value)||!isfinite(rate)||value<=0||rate<=0)
        return lab_result(LAB_INVALID,0,"SST inlet conversion outside finite range");
    *k=value;*omega=rate;
    return lab_result(LAB_OK,0,"SST inlet converted");
}

LabResult lab_sst_evaluate(double rho,double nu,double k,double omega,
    double distance,double strain2,double gradient_dot,LabSstClosure *out) {
    if(!out||!isfinite(rho)||rho<=0||!isfinite(nu)||nu<=0||
       !isfinite(k)||k<0||!isfinite(omega)||omega<=0||
       !isfinite(distance)||distance<=0||!isfinite(strain2)||strain2<0||
       !isfinite(gradient_dot))
        return lab_result(LAB_INVALID,0,"invalid SST point state");
    const double beta_star=.09,a1=.31,sigma_w2=.856;
    double d2=distance*distance;
    double cross=2*sigma_w2*gradient_dot/omega;
    double cd=fmax(rho*cross,1e-10);
    double a=sqrt(k)/(beta_star*omega*distance),b=500*nu/(d2*omega);
    double arg1=fmin(fmax(a,b),4*rho*sigma_w2*k/(cd*d2));
    double arg2=fmax(2*a,b);
    /* Saturate tanh's argument, not physical k/omega or eddy viscosity. */
    arg1=fmin(arg1,10);arg2=fmin(arg2,10);
    LabSstClosure q={0};
    q.f1=tanh(arg1*arg1*arg1*arg1);q.f2=tanh(arg2*arg2);
    q.viscosity=a1*k/fmax(a1*omega,sqrt(strain2)*q.f2);
    q.sigma_k=q.f1*.85+(1-q.f1);
    q.sigma_omega=q.f1*.5+(1-q.f1)*sigma_w2;
    double beta=q.f1*.075+(1-q.f1)*.0828;
    double gamma=q.f1*(5.0/9)+(1-q.f1)*.44;
    q.production_k=fmin(q.viscosity*strain2,10*beta_star*k*omega);
    /* Algebraic cancellation avoids P/nu_t at k=0. */
    q.production_omega=gamma*fmin(strain2,
        10*beta_star*omega*fmax(a1*omega,sqrt(strain2)*q.f2)/a1);
    q.destruction_k=beta_star*omega;
    q.destruction_omega=beta*omega;
    q.cross_diffusion=(1-q.f1)*cross;
    if(!isfinite(q.viscosity)||!isfinite(q.production_k)||
       !isfinite(q.production_omega)||!isfinite(q.cross_diffusion))
        return lab_result(LAB_INVALID,0,"nonfinite SST closure");
    *out=q;
    return lab_result(LAB_OK,0,"SST-2003m closure");
}
