/* Portable double-double reductions and predicates that replace `long double`
   (src/core/compensated.h): exactness against 128-bit integer arithmetic. */
#include "compensated.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"compensated:%d %s\n",__LINE__,#x);exit(1);}}while(0)
__extension__ typedef __int128 i128;
static uint64_t state=88172645463325252ull;
static uint64_t next(void){state^=state<<13;state^=state>>7;state^=state<<17;return state;}
int main(void){
 /* Total cancellation: 1e16 + 1 - 1e16 + 1 - ... is exactly the count of ones. */
 LabSum s={0,0};for(int i=0;i<1000;i++){lab_sum_add(&s,1e16);lab_sum_add(&s,1);lab_sum_add(&s,-1e16);}CHECK(lab_sum_value(&s)==1000);
 /* (1+2^-30)(1-2^-30) - 1 = -2^-60 exactly, invisible to a plain double product. */
 double a=1+ldexp(1,-30),b=1-ldexp(1,-30);LabSum p={0,0};lab_sum_add_product(&p,a,b);lab_sum_add(&p,-1);CHECK(lab_sum_value(&p)==-ldexp(1,-60));
 CHECK(lab_cross_difference(a,b,1,1)==-ldexp(1,-60));
 /* orient2d sign against exact integer arithmetic on near-collinear triples. */
 unsigned wrong=0,zero=0,tested=0;
 for(unsigned t=0;t<200000;t++){
  int64_t x[3],y[3];int64_t base=(int64_t)(next()%(1ull<<40)),dx=(int64_t)(next()%(1ull<<20))+1,dy=(int64_t)(next()%(1ull<<20))+1;
  x[0]=base;y[0]=(int64_t)(next()%(1ull<<40));x[1]=x[0]+dx*3;y[1]=y[0]+dy*3;x[2]=x[0]+dx*7+(int64_t)(next()%3)-1;y[2]=y[0]+dy*7+(int64_t)(next()%3)-1;
  i128 exact=(i128)(x[1]-x[0])*(y[2]-y[0])-(i128)(y[1]-y[0])*(x[2]-x[0]);
  double sc=ldexp(1,-31),value=lab_orient2d(x[0]*sc,y[0]*sc,x[1]*sc,y[1]*sc,x[2]*sc,y[2]*sc);
  int es=exact>0?1:exact<0?-1:0,vs=value>0?1:value<0?-1:0;tested++;if(es==0)zero++;if(es!=vs)wrong++;
  if(es!=0){double ref=(double)exact*ldexp(1,-62);CHECK(fabs(value-ref)<=4e-16*fabs(ref));}
 }
 printf("orient2d: %u near-collinear triples (%u exactly collinear), sign disagreements with exact integers: %u\n",tested,zero,wrong);CHECK(wrong==0);
 /* difference of products to ~1.5 ulp under heavy cancellation. */
 double worst=0;for(unsigned t=0;t<100000;t++){int64_t u=(int64_t)(next()%(1ull<<31)),v=(int64_t)(next()%(1ull<<31)),w=u+(int64_t)(next()%5)-2,z=v+(int64_t)(next()%5)-2;
  i128 exact=(i128)u*v-(i128)w*z;if(!exact)continue;double r=lab_cross_difference((double)u,(double)v,(double)w,(double)z),ref=(double)exact;worst=fmax(worst,fabs(r-ref)/fabs(ref));}
 printf("cross difference worst relative error %.3g (limit 3.4e-16)\n",worst);CHECK(worst<=3.4e-16);
 puts("compensated reductions and predicates: PASS");return 0;
}
