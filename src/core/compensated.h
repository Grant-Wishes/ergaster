#ifndef LAB_COMPENSATED_H
#define LAB_COMPENSATED_H
#include <math.h>
/* Portable extended-precision reductions and predicates built from error-free
   transformations (Knuth TwoSum, FMA TwoProduct, Kahan's difference of
   products). They replace `long double`, whose width differs by platform
   (binary128 on aarch64 Linux, binary64 on Apple Silicon, x87 on x86): the
   results below depend only on IEEE-754 binary64 and the correctly rounded
   fma(), never on a wider native type. A LabSum is an unevaluated pair hi+lo
   carrying about 106 bits; its rounding error is far below one double ulp of
   any realistic partial sum. Requires -ffp-contract=off semantics inside the
   transformations (C17 default; the products use fma explicitly). */
typedef struct {double hi,lo;} LabSum;
static inline void lab_two_sum(double a,double b,double *sum,double *error){
 double s=a+b,bb=s-a;*sum=s;*error=(a-(s-bb))+(b-bb);
}
static inline void lab_sum_add(LabSum *s,double x){
 double t,e;lab_two_sum(s->hi,x,&t,&e);e+=s->lo;s->hi=t+e;s->lo=e-(s->hi-t);
}
/* s += a*b with the exact product. */
static inline void lab_sum_add_product(LabSum *s,double a,double b){
 double p=a*b,e=fma(a,b,-p);lab_sum_add(s,p);lab_sum_add(s,e);
}
static inline double lab_sum_value(const LabSum *s){return s->hi+s->lo;}
static inline double lab_sum_ratio(const LabSum *numerator,const LabSum *denominator){return lab_sum_value(numerator)/lab_sum_value(denominator);}
/* a*b - c*d to about 1.5 ulp even under total cancellation (Kahan). */
static inline double lab_cross_difference(double a,double b,double c,double d){
 double w=c*d,e=fma(-c,d,w),f=fma(a,b,-w);return f+e;
}
/* (bx-ax)(cy-ay) - (by-ay)(cx-ax): exact differences (TwoDiff), double-double
   products; the sign is correct unless the result is below ~2^-100 of the
   product magnitude. Replaces the extended-precision orientation predicate. */
static inline double lab_orient2d(double ax,double ay,double bx,double by,double cx,double cy){
 double h[4],l[4],in[8]={bx,ax,cy,ay,by,ay,cx,ax};
 for(unsigned i=0;i<4;i++)lab_two_sum(in[2*i],-in[2*i+1],h+i,l+i);
 LabSum s={0,0};
 lab_sum_add_product(&s,h[0],h[1]);lab_sum_add_product(&s,h[0],l[1]);lab_sum_add_product(&s,l[0],h[1]);lab_sum_add_product(&s,l[0],l[1]);
 lab_sum_add_product(&s,-h[2],h[3]);lab_sum_add_product(&s,-h[2],l[3]);lab_sum_add_product(&s,-l[2],h[3]);lab_sum_add_product(&s,-l[2],l[3]);
 return lab_sum_value(&s);
}
#endif
