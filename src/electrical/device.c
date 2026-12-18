#include "device.h"
#include <math.h>
#include <string.h>
#define PI 3.14159265358979323846
static double potential(const double *x,size_t n){return n==SIZE_MAX?0:x[n];}
static void jac(const LabDeviceStamp *s,size_t r,size_t c,double v){if(r!=SIZE_MAX&&c!=SIZE_MAX)s->jacobian(s->context,r,c,v);}
static void residual(const LabDeviceStamp *s,size_t r,double v){if(r!=SIZE_MAX)s->residual(s->context,r,v);}
static void current_stamp(const LabDeviceStamp *s,size_t p,size_t n,double i,double g){
    residual(s,p,i);residual(s,n,-i);jac(s,p,p,g);jac(s,p,n,-g);jac(s,n,p,-g);jac(s,n,n,g);
}
bool lab_device_branch(unsigned t){return t==LAB_E_INDUCTOR||t==LAB_E_VOLTAGE||t==LAB_E_SWITCH||t==LAB_E_BATTERY||t==LAB_E_MOTOR||t==LAB_E_BRIDGE||t==LAB_E_DAC;}
double lab_source_value(const LabElectricalDevice *d,double t){
    const double *w=d->wave;
    switch(d->waveform){
    case LAB_WAVE_STEP:return t<w[2]?w[0]:w[1];
    case LAB_WAVE_PULSE:{
        if(t<w[2])return w[0];
        double phase=fmod(t-w[2],w[4]);
        if(w[5]>0&&phase<w[5])return w[0]+(w[1]-w[0])*phase/w[5];
        if(phase<w[3])return w[1];
        if(w[5]>0&&phase<w[3]+w[5])return w[1]+(w[0]-w[1])*(phase-w[3])/w[5];
        return w[0];
    }
    case LAB_WAVE_SINE:return t<w[4]?w[0]:w[0]+w[1]*sin(2*PI*w[2]*(t-w[4])+w[3]);
    default:return d->parameter[0];
    }
}
double lab_source_breakpoint(const LabElectricalDevice *d,double t){
    const double *w=d->wave;double threshold=t+fmax(1e-15,fabs(t)*1e-13),best=INFINITY;
    if(d->waveform==LAB_WAVE_STEP)return w[2]>threshold?w[2]:INFINITY;
    if(d->waveform==LAB_WAVE_SINE)return w[4]>threshold?w[4]:INFINITY;
    if(d->waveform!=LAB_WAVE_PULSE)return INFINITY;
    double cycle=fmax(0,floor((t-w[2])/w[4]));
    double offsets[]={0,w[5],w[3],w[3]+w[5],w[4]};
    for(unsigned j=0;j<2;j++)for(unsigned k=0;k<5;k++){double b=w[2]+(cycle+j)*w[4]+offsets[k];if(b>threshold)best=fmin(best,b);}
    return best;
}
/* Continuous exponent continuation protects Newton iterates. Outside x<=40
   this deliberately bounded model is not a breakdown/high-injection model. */
static void diode(const LabElectricalDevice *d,double voltage,double *i,double *g){
    double nv=d->parameter[1]*d->parameter[2],x=voltage/nv,e=exp(fmin(x,40));
    *i=d->parameter[0]*(x<=40?expm1(x):e*(1+x-40)-1)+d->parameter[3]*voltage;
    *g=d->parameter[0]*e/nv+d->parameter[3];
}
static void derivative(const LabDeviceEquation *d,double dt,unsigned method,double *a0,double *a1,double *a2){
    *a0=1/dt;*a1=-*a0;*a2=0;
    if(method==LAB_E_TRAPEZOIDAL&&d->history.history){*a0=2/dt;*a1=-*a0;}
    if(method==LAB_E_BDF2&&d->history.history&&d->history.previous_dt>0){double r=dt/d->history.previous_dt;*a0=(1+2*r)/(1+r)/dt;*a1=-(1+r)/dt;*a2=r*r/(1+r)/dt;}
}
static double passive_current(const LabDeviceEquation *d,double v,double time,double dt,unsigned method,bool dc,double *g){
    const LabElectricalDevice *def=d->definition;*g=0;
    switch(def->type){
    case LAB_E_RESISTOR:*g=1/(def->parameter[0]*d->resistance_factor);return v*(*g);
    case LAB_E_CURRENT:return lab_source_value(def,time);
    case LAB_E_DIODE:{double i;diode(def,v,&i,g);return i;}
    case LAB_E_CAPACITOR:{
        if(dc)return 0;
        double a,b,c;derivative(d,dt,method,&a,&b,&c);*g=def->parameter[0]*a;
        double i=def->parameter[0]*(a*v+b*d->history.voltage+c*d->history.older_voltage);
        if(method==LAB_E_TRAPEZOIDAL&&d->history.history)i-=d->history.current;
        return i;
    }
    default:return 0;
    }
}
static double branch_equation(const LabDeviceEquation *d,double v,double i,double time,double dt,unsigned method,bool dc,double *di){
    const double *p=d->definition->parameter;unsigned type=d->definition->type;double resistance=0,inductance=0,emf=0;
    if(type==LAB_E_VOLTAGE){*di=0;return v-lab_source_value(d->definition,time);}
    if(type==LAB_E_DAC){*di=0;return v-d->control*p[0];}
    if(type==LAB_E_SWITCH){
        bool on=d->control>=.5;
        if(!on&&p[1]==0){*di=1;return i;}
        resistance=on?p[0]:p[1];
    }
    if(type==LAB_E_BATTERY){resistance=p[5]>=1?p[1]*d->resistance_factor:0;emf=p[5]>=2?p[4]+(p[0]-p[4])*d->history.soc:p[0];}
    if(type==LAB_E_INDUCTOR)inductance=p[0];
    if(type==LAB_E_MOTOR){resistance=p[0]*d->resistance_factor;inductance=p[1];emf=p[3]*d->omega;}
    *di=-resistance;double r=v-resistance*i-emf;
    if(!dc&&inductance>0){
        double a,b,c;derivative(d,dt,method,&a,&b,&c);r-=inductance*(a*i+b*d->history.current+c*d->history.older_current);*di-=inductance*a;
        if(method==LAB_E_TRAPEZOIDAL&&d->history.history)r+=d->history.voltage-resistance*d->history.current-d->history.emf;
    }
    return r;
}
void lab_device_stamp(const LabDeviceEquation *d,const LabDeviceStamp *s,double time,double dt,unsigned method,bool dc){
    unsigned type=d->definition->type;size_t p=d->node[0],n=d->node[1],b=d->branch;
    double v=potential(s->x,p)-potential(s->x,n);
    if(!lab_device_branch(type)){double g,i=passive_current(d,v,time,dt,method,dc,&g);current_stamp(s,p,n,i,g);return;}
    double i=s->x[b];
    if(type==LAB_E_BRIDGE){
        size_t op=d->node[2],on=d->node[3];double ratio=d->control;
        /* Lossless controlled transformer: supply current=-ratio*output branch
           current. In switched mode scheduler supplies 0 or +/-1. */
        current_stamp(s,p,n,-ratio*i,0);jac(s,p,b,-ratio);jac(s,n,b,ratio);
        current_stamp(s,op,on,i,0);jac(s,op,b,1);jac(s,on,b,-1);
        residual(s,b,potential(s->x,op)-potential(s->x,on)-ratio*v);
        jac(s,b,op,1);jac(s,b,on,-1);jac(s,b,p,-ratio);jac(s,b,n,ratio);return;
    }
    current_stamp(s,p,n,i,0);jac(s,p,b,1);jac(s,n,b,-1);
    double di=0,r=branch_equation(d,v,i,time,dt,method,dc,&di);residual(s,b,r);jac(s,b,b,di);
    if(!(type==LAB_E_SWITCH&&d->control<.5&&d->definition->parameter[1]==0)){jac(s,b,p,1);jac(s,b,n,-1);}
}
void lab_device_measure(const LabDeviceEquation *d,const double *x,double time,double dt,unsigned method,bool dc,LabDeviceState *state){
    memset(state,0,sizeof *state);state->id=d->definition->id;state->voltage=potential(x,d->node[0])-potential(x,d->node[1]);
    unsigned type=d->definition->type;const double *p=d->definition->parameter;
    if(lab_device_branch(type))state->current=x[d->branch];else{double g;state->current=passive_current(d,state->voltage,time,dt,method,dc,&g);}
    if(type==LAB_E_BRIDGE){state->voltage=potential(x,d->node[2])-potential(x,d->node[3]);}
    state->power=type==LAB_E_BRIDGE?0:state->voltage*state->current;state->soc=d->history.soc;
    if(type==LAB_E_RESISTOR||type==LAB_E_MOTOR)state->heat=state->current*state->current*p[0]*d->resistance_factor;
    if(type==LAB_E_DIODE)state->heat=state->power;
    if(type==LAB_E_BATTERY&&p[5]>=1)state->heat=state->current*state->current*p[1]*d->resistance_factor;
    if(type==LAB_E_SWITCH)state->heat=state->power;
    if(type==LAB_E_MOTOR){state->back_emf=p[3]*d->omega;state->torque=p[2]*state->current;state->stored_energy=.5*p[1]*state->current*state->current;}
    if(type==LAB_E_CAPACITOR)state->stored_energy=.5*p[0]*state->voltage*state->voltage;
    if(type==LAB_E_INDUCTOR)state->stored_energy=.5*p[0]*state->current*state->current;
}
