#include "reduced_internal.h"
#include "internal.h"
#include <math.h>
#include <string.h>
/* Composite rectangles give exact centroidal moments for these sharp-corner sections. */
LabResult lab_section_properties(unsigned family,double w,double h,double tw,double tf,LabSectionProperties *s){
 if(!s)return lab_result(LAB_INVALID,0,"section output required");
 memset(s,0,sizeof *s);
 if(family>3||!isfinite(w)||!isfinite(h)||!isfinite(tw)||!isfinite(tf)||w<=0||h<=0||w>1e4||h>1e4||tw<0||tf<0||(family&&(tw<=0||tf<=0||2*tf>=h||2*tw>=w)))return lab_result(LAB_INVALID,0,"invalid section family/dimensions");
 s->ymin=-w/2;s->ymax=w/2;s->zmin=-h/2;s->zmax=h/2;
 if(family==0){
  s->area=w*h;s->iy=w*h*h*h/12;s->iz=h*w*w*w/12;
  double a=fmax(w,h),b=fmin(w,h),sum=0;
  for(unsigned n=1;n<200;n+=2)sum+=tanh(n*LAB_PI*a/(2*b))/pow(n,5);
  s->j=a*b*b*b/3*(1-192*b/(pow(LAB_PI,5)*a)*sum);
  s->ay=s->az=5*s->area/6;
 }else if(family==1){
  s->area=w*h-(w-2*tw)*(h-2*tf);
  s->iy=(w*h*h*h-(w-2*tw)*pow(h-2*tf,3))/12;
  s->iz=(h*w*w*w-(h-2*tf)*pow(w-2*tw,3))/12;
  s->j=4*pow((w-tw)*(h-tf),2)/(2*(w-tw)/tf+2*(h-tf)/tw);
  s->ay=2*w*tf*5/6;s->az=2*(h-2*tf)*tw*5/6;s->torsion_approximation=1;
 }else{
  double aw=tw*(h-2*tf),af=w*tf,yw=family==3?(-w+tw)/2:0;
  s->area=aw+2*af;s->cy=aw*yw/s->area;
  s->iy=tw*pow(h-2*tf,3)/12+2*(w*pow(tf,3)/12+af*pow((h-tf)/2,2));
  s->iz=(h-2*tf)*pow(tw,3)/12+aw*pow(yw-s->cy,2)+2*(tf*pow(w,3)/12+af*s->cy*s->cy);
  s->j=(2*w*pow(tf,3)+(h-2*tf)*pow(tw,3))/3;
  s->ay=2*af*5/6;s->az=aw*5/6;s->ymin-=s->cy;s->ymax-=s->cy;s->torsion_approximation=2;
  /* Vlasov thin-wall closed forms on the wall midlines. I: doubly symmetric, shear centre at the centroid. Channel: the web is at the
     low-y face, flanges extend toward +y; the shear centre lies outside the web, e from the web midline. */
  double hm=h-tf;s->warping_model=1;
  if(family==2){s->cw=tf*w*w*w*hm*hm/24;}
  else{double b=w-tw/2,e=3*b*b*tf/(hm*tw+6*b*tf);s->cw=tf*hm*hm*b*b*b/12*(3*b*tf+2*hm*tw)/(6*b*tf+hm*tw);s->sc_y=(-w/2+tw/2-e)-s->cy;}
 }
 if(!isfinite(s->j)||s->j<=0)return lab_result(LAB_INVALID,0,"invalid section torsion stiffness");
 return lab_result(LAB_OK,0,"section properties; open-section warping is analytic only and not part of the beam element");
}
/* Determinant of the cantilever torsion boundary conditions of  E Cw th'''' - G J th'' - rho Ip w^2 th = 0  with th(0) = th'(0) = 0,
   th''(L) = 0 and G J th'(L) - E Cw th'''(L) = 0, where th = A (cosh ax - cos bx) + B (sinh ax - (a/b) sin bx). Scaled so that sign
   changes locate the roots. */
static double torsion_determinant(double gj,double ecw,double rho_ip,double length,double w){
 double s=sqrt(gj*gj+4*ecw*rho_ip*w*w),a2=(gj+s)/(2*ecw),b2=(s-gj)/(2*ecw),a=sqrt(a2),b=sqrt(b2);
 if(a*length>300)return 0; /* beyond the range of cosh: far above the frequencies of interest */
 double ch=cosh(a*length),sh=sinh(a*length),cs=cos(b*length),sn=sin(b*length);
 double t1a=a*sh+b*sn,t1b=a*ch-a*cs,t2a=a2*ch+b2*cs,t2b=a2*sh+a*b*sn,t3a=a2*a*sh-b2*b*sn,t3b=a2*a*ch+a*b2*cs;
 double m10=t2a,m11=t2b,m20=gj*t1a-ecw*t3a,m21=gj*t1b-ecw*t3b;
 double scale=(fabs(m10)+fabs(m11))*(fabs(m20)+fabs(m21));return scale>0?(m10*m21-m11*m20)/scale:0;
}
LabResult lab_open_section_torsion(const LabSectionProperties *s,double young,double poisson,double density,double length,LabOpenTorsion *out){
 if(!out)return lab_result(LAB_INVALID,0,"open torsion output required");
 memset(out,0,sizeof *out);
 if(!s||!s->warping_model||!(s->cw>0)||!(s->j>0)||!(young>0)||!(poisson>-1)||!(poisson<.5)||!(density>0)||!(length>0)||!isfinite(young+poisson+density+length))return lab_result(LAB_INVALID,0,"open-section torsion needs an I or channel section with warping data and valid material and length");
 double g=young/(2*(1+poisson)),gj=g*s->j,ecw=young*s->cw,d=hypot(s->sc_y,s->sc_z),ip=density*(s->iy+s->iz+s->area*d*d);
 out->warping_length=sqrt(ecw/gj);out->length_over_warping=length/out->warping_length;
 out->twist_per_torque=(length-out->warping_length*tanh(out->length_over_warping))/gj;
 out->saint_venant_hz=sqrt(gj/ip)/(4*length);
 /* Scan from 20 Hz in 2 Hz steps (the roots of a boom of this size are well separated), refine by bisection. */
 double w=2*LAB_PI*20,previous=torsion_determinant(gj,ecw,ip,length,w);const double step=2*LAB_PI*2;
 while(out->warping_roots<4&&w<2*LAB_PI*30000){
  double next=w+step,value=torsion_determinant(gj,ecw,ip,length,next);
  if(previous*value<0){
   double lo=w,hi=next,flo=previous;
   for(unsigned i=0;i<100;i++){double mid=.5*(lo+hi),fm=torsion_determinant(gj,ecw,ip,length,mid);if(flo*fm<=0){hi=mid;}else{lo=mid;flo=fm;}}
   out->warping_hz[out->warping_roots++]=.5*(lo+hi)/(2*LAB_PI);
  }
  w=next;previous=value;
 }
 /* Bending-torsion coupling of a monosymmetric section: the shear centre is offset from the centroid by d (in y for the channel), the
    coupled bending is the one along z (inertia Iy); r0^2 = (Iy + Iz)/A + d^2 is the polar radius of gyration about the shear centre. */
 if(d>1e-9*sqrt(s->area)&&out->warping_roots){
  double bend_inertia=fabs(s->sc_y)>=fabs(s->sc_z)?s->iy:s->iz,wb=pow(1.8751040687,2)/(length*length)*sqrt(young*bend_inertia/(density*s->area)),wt=2*LAB_PI*out->warping_hz[0];
  double r0sq=(s->iy+s->iz)/s->area+d*d,k=1-d*d/r0sq,sum=wb*wb+wt*wt,disc=sum*sum-4*k*wb*wb*wt*wt;
  if(k>0&&disc>=0){out->bending_hz=wb/(2*LAB_PI);out->coupled_hz[0]=sqrt((sum-sqrt(disc))/(2*k))/(2*LAB_PI);out->coupled_hz[1]=sqrt((sum+sqrt(disc))/(2*k))/(2*LAB_PI);out->coupled=1;}
 }
 return lab_result(LAB_OK,0,"Vlasov cantilever torsion; closed form, thin-wall; coupled with bending for a monosymmetric section by the two-mode estimate");
}
LabResult lab_element_frame(LabVec3 axis,LabVec3 orientation,LabVec3 f[3]){
 double n=sqrt(lab_dot(axis,axis)),o=sqrt(lab_dot(orientation,orientation));
 if(!isfinite(n)||!isfinite(o)||n<1e-12||o<1e-12)return lab_result(LAB_INVALID,0,"invalid beam/shell frame");
 f[0]=lab_mul(axis,1/n);LabVec3 y=lab_sub(orientation,lab_mul(f[0],lab_dot(orientation,f[0])));double yn=sqrt(lab_dot(y,y));
 if(yn<1e-8*o)return lab_result(LAB_INVALID,0,"section orientation parallel to element axis");
 f[1]=lab_mul(y,1/yn);f[2]=lab_cross(f[0],f[1]);return lab_result(LAB_OK,0,"right-handed local frame");
}
void lab_element_local_vector(unsigned nodes,const LabVec3 f[3],const double *g,double *l){
 for(unsigned b=0;b<nodes*2;b++)for(unsigned i=0;i<3;i++)l[3*b+i]=lab_dot(f[i],lab_vec(g[3*b],g[3*b+1],g[3*b+2]));
}
void lab_element_transform(unsigned nodes,const LabVec3 f[3],const double *l,double *g){
 unsigned n=6*nodes;double t[3][3]={{f[0].x,f[0].y,f[0].z},{f[1].x,f[1].y,f[1].z},{f[2].x,f[2].y,f[2].z}};
 memset(g,0,n*n*sizeof *g);
 for(unsigned a=0;a<n/3;a++)for(unsigned b=0;b<n/3;b++)for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)for(unsigned k=0;k<3;k++)for(unsigned q=0;q<3;q++)g[(3*a+i)*n+3*b+j]+=t[k][i]*l[(3*a+k)*n+3*b+q]*t[q][j];
}

LabResult lab_structural_section_evaluate(const LabProject *p,LabId id,LabSectionProperties *out,double dimensions[4]){
 const LabStructuralSection *v=lab_structural_section(p,id);if(!v)return lab_result(LAB_NOT_FOUND,id,"section missing");
 double d[4]={v->width,v->height,v->web,v->flange};LabId parameters[4]={v->width_parameter,v->height_parameter,v->web_parameter,v->flange_parameter};
 for(unsigned i=0;i<4;i++)if(parameters[i]){LabQuantity q;LabResult r=lab_parameter_value(p,parameters[i],&q);if(r.code)return r;if(!lab_dimension_equal(q.dimension,lab_dimension(LAB_LENGTH)))return lab_result(LAB_INVALID,id,"section parameter must have length units");d[i]=q.value;}
 if(dimensions)memcpy(dimensions,d,sizeof d);
 return lab_section_properties(v->family,d[0],d[1],d[2],d[3],out);
}
