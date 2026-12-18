/* Phase 24B-D1: the display library. Every number the interface or the API suggests as text goes through lab_format_value: digits follow the kind of quantity and the evidence band,
   the data itself is never rounded. Typical cases, the limits (zero, negative, not finite, carries of the rounding, the largest and smallest magnitudes of every unit ladder) and the rule
   "a band of +-0.8 % shows at most three significant digits". */
#include "lab/format.h"
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"format:%d %s\n",__LINE__,#x);exit(1);}}while(0)
#define SAME(kind,value,band,expected) do{LabFormatted f;CHECK(!lab_format_value(kind,value,band,&f).code);if(strcmp(f.text,expected)){fprintf(stderr,"format:%d %s(%g,%g) -> \"%s\", expected \"%s\"\n",__LINE__,lab_format_kind_name(kind),(double)(value),(double)(band),f.text,expected);exit(1);}}while(0)
#define NOBAND (-1.0)
int main(void){
 /* the case that started it: a 20 mm edge measured as 19.999987 mm reads 20 mm to the six digits of a length of the definition */
 SAME(LAB_FQ_LENGTH,0.019999987,NOBAND,"20 mm");
 SAME(LAB_FQ_LENGTH,0.02,NOBAND,"20 mm");
 SAME(LAB_FQ_LENGTH,0.0016,NOBAND,"1.6 mm");
 SAME(LAB_FQ_LENGTH,0.0514,NOBAND,"51.4 mm");
 SAME(LAB_FQ_LENGTH,0.0123456789,NOBAND,"12.3457 mm");            /* six significant digits, the most a length of the definition shows */
 /* a computed displacement is capped at four digits */
 SAME(LAB_FQ_DISPLACEMENT,0.00113701058081,NOBAND,"1.137 mm");
 SAME(LAB_FQ_DISPLACEMENT,0.00351618514625,NOBAND,"3.516 mm");
 /* zero and signs */
 SAME(LAB_FQ_LENGTH,0.0,NOBAND,"0 mm");SAME(LAB_FQ_STRESS,0.0,NOBAND,"0 MPa");SAME(LAB_FQ_FORCE,0.0,NOBAND,"0 N");SAME(LAB_FQ_FACTOR,0.0,NOBAND,"0");
 SAME(LAB_FQ_LENGTH,-0.0016,NOBAND,"-1.6 mm");SAME(LAB_FQ_DISPLACEMENT,-3.2e-5,NOBAND,"-32 \xC2\xB5m");SAME(LAB_FQ_STRESS,-1.84e8,NOBAND,"-184 MPa");
 SAME(LAB_FQ_LENGTH,-0.0,NOBAND,"0 mm");                           /* negative zero is zero */
 /* units of every ladder, at both ends */
 SAME(LAB_FQ_LENGTH,2.5e-9,NOBAND,"2.5 nm");SAME(LAB_FQ_LENGTH,5e-5,NOBAND,"50 \xC2\xB5m");SAME(LAB_FQ_LENGTH,0.00099,NOBAND,"0.99 mm");SAME(LAB_FQ_LENGTH,1.5,NOBAND,"1500 mm");
 SAME(LAB_FQ_LENGTH,12.0,NOBAND,"12 m");SAME(LAB_FQ_LENGTH,2.5e4,NOBAND,"25 km");SAME(LAB_FQ_LENGTH,1e-12,NOBAND,"0.001 nm");
 SAME(LAB_FQ_STRESS,500,NOBAND,"500 Pa");SAME(LAB_FQ_STRESS,5e5,NOBAND,"500 kPa");SAME(LAB_FQ_STRESS,1.84e8,NOBAND,"184 MPa");SAME(LAB_FQ_STRESS,6.9e10,NOBAND,"69 GPa");SAME(LAB_FQ_STRESS,2.76e8,NOBAND,"276 MPa");
 SAME(LAB_FQ_FORCE,0.25,NOBAND,"250 mN");SAME(LAB_FQ_FORCE,1000,NOBAND,"1000 N");SAME(LAB_FQ_FORCE,2.5e4,NOBAND,"25 kN");SAME(LAB_FQ_FORCE,3e8,NOBAND,"300 MN");
 SAME(LAB_FQ_MASS,0.139104,NOBAND,"139.104 g");SAME(LAB_FQ_MASS,2.5,NOBAND,"2.5 kg");SAME(LAB_FQ_MASS,3e-6,NOBAND,"3 mg");SAME(LAB_FQ_MASS,2.5e4,NOBAND,"25 t");
 SAME(LAB_FQ_FREQUENCY,449.754905505,NOBAND,"449.75 Hz");SAME(LAB_FQ_FREQUENCY,0.5,NOBAND,"500 mHz");SAME(LAB_FQ_FREQUENCY,2.5e4,NOBAND,"25 kHz");SAME(LAB_FQ_FREQUENCY,4e7,NOBAND,"40 MHz");
 SAME(LAB_FQ_TEMPERATURE,293.15,NOBAND,"293.2 K");SAME(LAB_FQ_TEMPERATURE,1500,NOBAND,"1500 K");
 SAME(LAB_FQ_FACTOR,15.2544627633,NOBAND,"15.25");SAME(LAB_FQ_FACTOR,2.93598357529,NOBAND,"2.936");SAME(LAB_FQ_FACTOR,3.0,NOBAND,"3");SAME(LAB_FQ_FACTOR,12345.678,NOBAND,"12350");SAME(LAB_FQ_FACTOR,1e-7,NOBAND,"0.0000001");
 SAME(LAB_FQ_ANGLE,LAB_PI/2,NOBAND,"90\xC2\xB0");SAME(LAB_FQ_ANGLE,0.2181661565,NOBAND,"12.5\xC2\xB0");
 SAME(LAB_FQ_TIME,2.5e-3,NOBAND,"2.5 ms");SAME(LAB_FQ_TIME,12.0,NOBAND,"12 s");SAME(LAB_FQ_TIME,7200.0,NOBAND,"7200 s");SAME(LAB_FQ_TIME,3e5,NOBAND,"83.33 h");SAME(LAB_FQ_TIME,4e-8,NOBAND,"40 ns");
 SAME(LAB_FQ_ENERGY,2.5e-3,NOBAND,"2.5 mJ");SAME(LAB_FQ_ENERGY,4e4,NOBAND,"40 kJ");
 /* a rounding that carries chooses the unit of the ROUNDED value: 999.96 um is 1 mm, never "1000 um" */
 SAME(LAB_FQ_DISPLACEMENT,9.9996e-4,NOBAND,"1 mm");SAME(LAB_FQ_STRESS,9.9996e5,NOBAND,"1 MPa");SAME(LAB_FQ_STRESS,9.996e5,NOBAND,"999.6 kPa");SAME(LAB_FQ_FACTOR,9.9996,NOBAND,"10");
 /* the evidence band: the last digit resolves no finer than the band */
 CHECK(lab_format_significant(LAB_FQ_STRESS,1.84237e8,0.008*1.84237e8)==3);                 /* +-0.8 %: three digits */
 CHECK(lab_format_significant(LAB_FQ_STRESS,1.0e8,0.008*1.0e8)==3);                          /* ... also when the value is a round number */
 CHECK(lab_format_significant(LAB_FQ_STRESS,9.99e7,0.008*9.99e7)==3);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,0.008*15.254)==3);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,0.001*15.254)==4);                        /* +-0.1 %: four */
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,0.0001*15.254)==4);                       /* capped at the maximum of the kind */
 CHECK(lab_format_significant(LAB_FQ_LENGTH,0.02,1e-9)==6);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,0.05*15.254)==2);                         /* +-5 %: two */
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,0.5*15.254)==1);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,15.254)==1);                              /* a band as large as the value: one digit */
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,100)==1);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,0.0,0.1)==1);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,0.0)==4);                                 /* no band: the maximum of the kind */
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,-1)==4);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,15.254,NAN)==4);
 CHECK(lab_format_significant(LAB_FQ_FACTOR,NAN,0.1)==0&&lab_format_significant(LAB_FQ_FACTOR,INFINITY,0.1)==0);
 CHECK(lab_format_significant((LabFormatKind)99,1,0.1)==0);
 SAME(LAB_FQ_STRESS,1.84237e8,0.008*1.84237e8,"184 MPa");
 SAME(LAB_FQ_FACTOR,15.2544627633,0.008*15.2544627633,"15.3");
 SAME(LAB_FQ_FACTOR,2.93598357529,0.05*2.93598357529,"2.9");
 SAME(LAB_FQ_FACTOR,3.0,0.05*3.0,"3.0");                                                      /* with a band the zeros that carry the resolution stay: "3.0" is not "3" */
 SAME(LAB_FQ_STRESS,1.0e8,0.008e8,"100 MPa");
 SAME(LAB_FQ_DISPLACEMENT,0.00113701058081,0.012*0.00113701058081,"1.1 mm");   /* +-1.2 %: the third digit would resolve 0.1-1 %, finer than the band */
 SAME(LAB_FQ_FREQUENCY,449.754905505,0.02*449.754905505,"450 Hz");
 SAME(LAB_FQ_FACTOR,15.2544627633,100,"20");                                                   /* one digit: 15.25 -> 20 */
 SAME(LAB_FQ_STRESS,1.84e8,1e9,"200 MPa");
 /* very large and very small numbers keep their order of magnitude and never switch to an exponent */
 SAME(LAB_FQ_STRESS,1.234e15,NOBAND,"1234000 GPa");SAME(LAB_FQ_LENGTH,3.0e9,NOBAND,"3000000 km");SAME(LAB_FQ_FACTOR,1.23e15,NOBAND,"1230000000000000");
 SAME(LAB_FQ_FACTOR,1.23e-12,NOBAND,"0.00000000000123");SAME(LAB_FQ_TIME,1e-12,NOBAND,"0.001 ns");
 /* not finite */
 SAME(LAB_FQ_STRESS,NAN,NOBAND,"n/a");SAME(LAB_FQ_STRESS,INFINITY,0.1,"n/a");SAME(LAB_FQ_STRESS,-INFINITY,NOBAND,"n/a");
 {LabFormatted f;CHECK(!lab_format_value(LAB_FQ_STRESS,NAN,NOBAND,&f).code&&f.significant==0&&isnan(f.rounded));}
 /* the pieces: number, unit, the rounded value back in SI, the significant digits */
 {LabFormatted f;CHECK(!lab_format_value(LAB_FQ_STRESS,1.84237e8,0.008*1.84237e8,&f).code);
  CHECK(!strcmp(f.number,"184")&&!strcmp(f.unit,"MPa")&&f.significant==3&&fabs(f.rounded-1.84e8)<1e-3);}
 {LabFormatted f;CHECK(!lab_format_value(LAB_FQ_FACTOR,15.254,NOBAND,&f).code);CHECK(!strcmp(f.unit,"")&&!strcmp(f.text,f.number)&&f.significant==4);}
 {LabFormatted f;CHECK(!lab_format_value(LAB_FQ_LENGTH,0.019999987,NOBAND,&f).code);CHECK(fabs(f.rounded-0.02)<1e-12);}   /* the data keeps 19.999987 mm; the display is the only thing rounded */
 /* a comma locale must not leak into the text */
 {const char *old=setlocale(LC_NUMERIC,NULL);char saved[64];snprintf(saved,sizeof saved,"%s",old?old:"C");
  if(setlocale(LC_NUMERIC,"de_DE.UTF-8")||setlocale(LC_NUMERIC,"it_IT.UTF-8")||setlocale(LC_NUMERIC,"fr_FR.UTF-8")){SAME(LAB_FQ_LENGTH,0.0016,NOBAND,"1.6 mm");SAME(LAB_FQ_FACTOR,2.936,0.01,"2.94");}
  setlocale(LC_NUMERIC,saved);}
 /* argument errors */
 {LabFormatted f;CHECK(lab_format_value(LAB_FQ_STRESS,1,NOBAND,NULL).code==LAB_INVALID);CHECK(lab_format_value((LabFormatKind)99,1,NOBAND,&f).code==LAB_INVALID&&!f.text[0]);
  CHECK(!strcmp(lab_format_kind_name(LAB_FQ_STRESS),"stress")&&!strcmp(lab_format_kind_name((LabFormatKind)99),"unknown"));}
 /* the text always fits: every kind at the extremes of a double */
 for(unsigned k=0;k<LAB_FQ_KINDS;k++){const double v[]={1e-300,1e300,-1e300,5e-324,1.7976931348623157e308,123456789.123456789};
  for(unsigned i=0;i<sizeof v/sizeof *v;i++){LabFormatted f;CHECK(!lab_format_value((LabFormatKind)k,v[i],NOBAND,&f).code);CHECK(strlen(f.text)<sizeof f.text-1&&f.significant>=1);}}
 /* rounding to the kernel tolerance */
 CHECK(lab_round_to_tolerance(0.019999987,1e-9)==0.019999987);                       /* 13 nm is beyond the tolerance of the kernel: it is a real difference, not noise */
 CHECK(fabs(lab_round_to_tolerance(0.02+1e-12,1e-9)-0.02)<1e-15);
 CHECK(fabs(lab_round_to_tolerance(0.0200000004,1e-9)-0.02)<1e-15);
 CHECK(lab_round_to_tolerance(-0.0200000004,1e-9)<0&&fabs(lab_round_to_tolerance(-0.0200000004,1e-9)+0.02)<1e-15);
 CHECK(lab_round_to_tolerance(1e12,1e-9)==1e12);                                      /* beyond 2^53 tolerance steps there is nothing finer to round to */
 CHECK(isnan(lab_round_to_tolerance(NAN,1e-9))&&lab_round_to_tolerance(0.5,0)==0.5&&lab_round_to_tolerance(0.5,-1)==0.5);
 /* v0.1 (17 Dec 2026): a value next to the limit it is judged against keeps the digits that put it on its own side. Both 1.99982 and 2.000001 used to read "2" next to a
    limit of 2 (the strut of the demo, a buckling factor >= 2): now "1.9998" and "2.000001"; a value far from its limit keeps the digits of its kind. */
#define AGAINST(kind,value,band,limit,expected,expected_limit) do{LabFormatted v,l;CHECK(!lab_format_against(kind,value,band,limit,&v,&l).code);if(strcmp(v.text,expected)||strcmp(l.text,expected_limit)){fprintf(stderr,"format:%d against(%.17g, limit %.17g) -> \"%s\" / \"%s\", expected \"%s\" / \"%s\"\n",__LINE__,(double)(value),(double)(limit),v.text,l.text,expected,expected_limit);exit(1);}}while(0)
 AGAINST(LAB_FQ_FACTOR,1.99982,NOBAND,2,"1.9998","2");
 AGAINST(LAB_FQ_FACTOR,2.000001,NOBAND,2,"2.000001","2");
 AGAINST(LAB_FQ_FACTOR,2.0000012,NOBAND,2,"2.000001","2");
 AGAINST(LAB_FQ_FACTOR,1.6,NOBAND,2,"1.6","2");                        /* far from the limit: the digits of the kind */
 AGAINST(LAB_FQ_FACTOR,2,NOBAND,2,"2","2");                            /* equal is equal */
 AGAINST(LAB_FQ_FACTOR,1.0000005,NOBAND,1,"1.000001","1");             /* a margin against 1 */
 AGAINST(LAB_FQ_FACTOR,0.9999996,NOBAND,1,"0.9999996","1");            /* rounding up would read it equal: one more digit */
 AGAINST(LAB_FQ_DISPLACEMENT,4.9995e-4,NOBAND,5e-4,"0.49995 mm","0.5 mm");   /* four digits round it to the limit (0.5000 mm): a fifth digit, never a truncation */
 AGAINST(LAB_FQ_DISPLACEMENT,-2e-9,NOBAND,0,"-2 nm","0 mm");           /* a margin of difference against 0 */
 AGAINST(LAB_FQ_FACTOR,1.99982,0.01,2,"1.9998","2");                    /* a band of 0.5 % allows three digits; the limit asks for more and gets them (trailing zeros kept, as with a band) */
 {LabFormatted v;CHECK(!lab_format_against(LAB_FQ_FACTOR,2.000001,NOBAND,NAN,&v,NULL).code&&!strcmp(v.text,"2"));}   /* no limit: lab_format_value */
 {LabFormatted v;CHECK(!lab_format_against(LAB_FQ_FACTOR,NAN,NOBAND,2,&v,NULL).code&&!strcmp(v.text,"n/a"));}
 {LabFormatted v,l;CHECK(!lab_format_against(LAB_FQ_FACTOR,nextafter(2,3),NOBAND,2,&v,&l).code&&v.significant==17&&strtod(v.number,NULL)>2);}   /* one ulp above: all 17 digits */
 CHECK(lab_format_precision_apart(1.99982,2,4)==5&&lab_format_precision_apart(2.000001,2,4)==7&&lab_format_precision_apart(1.6,2,4)==4&&lab_format_precision_apart(2,2,4)==4);
 CHECK(lab_format_precision_apart(0.00049995,0.0005,4)==4&&lab_format_precision_apart(0.00049996,0.0005,4)==5&&lab_format_precision_apart(nextafter(2,3),2,4)==17&&lab_format_precision_apart(NAN,2,4)==4&&lab_format_precision_apart(1,2,0)==1&&lab_format_precision_apart(1,2,40)==17);
 printf("PASS display formatting: kinds, units, band rule, carries, limits, locale, a value against its limit\n");
 return 0;
}
