#include "lab/format.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24B-D. See format.h. A kind has a ladder of units (the first whose upper bound exceeds the ROUNDED magnitude is used, so 999.96 um is shown as 1 mm, not 1000 um)
   and a maximum number of significant digits. Lengths and masses that come from the definition keep six digits (the kernel works to 1 nm, far below what is read); every response
   computed by a discretization is capped at four: no number of this product is better than that, and a band only lowers it. */
typedef struct {const char *unit;double scale;double below;} Step;
typedef struct {const char *name;unsigned maximum;const Step *steps;unsigned count;unsigned zero;bool attach;} Kind;
static const Step length_steps[]={{"nm",1e-9,1e-7},{"\xC2\xB5m",1e-6,1e-4},{"mm",1e-3,10},{"m",1,1e4},{"km",1e3,INFINITY}};
static const Step mass_steps[]={{"mg",1e-6,1e-3},{"g",1e-3,1},{"kg",1,1e4},{"t",1e3,INFINITY}};
static const Step force_steps[]={{"mN",1e-3,1},{"N",1,1e4},{"kN",1e3,1e7},{"MN",1e6,INFINITY}};
static const Step stress_steps[]={{"Pa",1,1e3},{"kPa",1e3,1e6},{"MPa",1e6,1e9},{"GPa",1e9,INFINITY}};
static const Step frequency_steps[]={{"mHz",1e-3,1},{"Hz",1,1e4},{"kHz",1e3,1e7},{"MHz",1e6,INFINITY}};
static const Step temperature_steps[]={{"K",1,INFINITY}};
static const Step factor_steps[]={{"",1,INFINITY}};
static const Step angle_steps[]={{"\xC2\xB0",LAB_PI/180,INFINITY}};
static const Step time_steps[]={{"ns",1e-9,1e-6},{"\xC2\xB5s",1e-6,1e-3},{"ms",1e-3,1},{"s",1,1e5},{"h",3600,INFINITY}};
static const Step energy_steps[]={{"nJ",1e-9,1e-6},{"\xC2\xB5J",1e-6,1e-3},{"mJ",1e-3,1},{"J",1,1e4},{"kJ",1e3,1e7},{"MJ",1e6,INFINITY}};
#define STEPS(a) a,(unsigned)(sizeof a/sizeof *a)
static const Kind kinds[LAB_FQ_KINDS]={
 [LAB_FQ_LENGTH]={"length",6,STEPS(length_steps),2,false},[LAB_FQ_DISPLACEMENT]={"displacement",4,STEPS(length_steps),2,false},[LAB_FQ_MASS]={"mass",6,STEPS(mass_steps),2,false},
 [LAB_FQ_FORCE]={"force",4,STEPS(force_steps),1,false},[LAB_FQ_STRESS]={"stress",4,STEPS(stress_steps),2,false},[LAB_FQ_FREQUENCY]={"frequency",5,STEPS(frequency_steps),1,false},
 [LAB_FQ_TEMPERATURE]={"temperature",4,STEPS(temperature_steps),0,false},[LAB_FQ_FACTOR]={"factor",4,STEPS(factor_steps),0,false},[LAB_FQ_ANGLE]={"angle",4,STEPS(angle_steps),0,true},
 [LAB_FQ_TIME]={"time",4,STEPS(time_steps),3,false},[LAB_FQ_ENERGY]={"energy",4,STEPS(energy_steps),3,false},
};
const char *lab_format_kind_name(LabFormatKind kind){return (unsigned)kind<LAB_FQ_KINDS?kinds[kind].name:"unknown";}
double lab_round_to_tolerance(double value,double tolerance){
 if(!isfinite(value)||!(tolerance>0)||!isfinite(tolerance))return value;
 double steps=value/tolerance;if(fabs(steps)>9e15)return value;   /* beyond 2^53 steps the double has no finer position than the tolerance: leave it */
 return nearbyint(steps)*tolerance;
}
unsigned lab_format_significant(LabFormatKind kind,double value,double band){
 if((unsigned)kind>=LAB_FQ_KINDS||!isfinite(value))return 0;
 unsigned maximum=kinds[kind].maximum;
 if(!(band>0)||!isfinite(band))return maximum;
 double magnitude=fabs(value);if(!(magnitude>0)||band>=magnitude)return 1;
 double digits=floor(-log10(band/magnitude)+1e-9)+1;   /* the epsilon keeps a band of exactly 0.1 % at four digits, not three */
 return digits<1?1:digits>maximum?maximum:(unsigned)digits;
}
/* value rounded to `significant` digits, in the unit of `scale`; writes the number text and returns the rounded value. */
/* Decimal inputs are not representable in binary: 293.15 is 293.14999999999998 and would read 293.1 with a plain round-to-nearest. A relative nudge of 1e-14 (far below any digit a
   quantity of this product carries) makes a value that is a decimal tie in the user's eyes round the way the user wrote it. */
static double nudge(double value){return value*(1+1e-14);}
static double write_number(char *out,size_t capacity,double scaled,unsigned significant,bool strip){
 if(scaled==0){snprintf(out,capacity,"0");return 0;}
 char probe[48];snprintf(probe,sizeof probe,"%.*e",(int)significant-1,scaled);
 const char *e=strchr(probe,'e');int exponent=e?atoi(e+1):0;
 int decimals=(int)significant-1-exponent;double rounded;
 if(decimals<0){double quantum=pow(10,-decimals);rounded=nearbyint(scaled/quantum)*quantum;snprintf(out,capacity,"%.0f",rounded);}
 else{snprintf(out,capacity,"%.*f",decimals,scaled);rounded=strtod(probe,NULL);}   /* the %e probe rounds to the same digit as %f */
 for(char *c=out;*c;c++)if(*c==',')*c='.';
 if(strip&&strchr(out,'.')){size_t n=strlen(out);while(n&&out[n-1]=='0')out[--n]=0;if(n&&out[n-1]=='.')out[--n]=0;}
 return rounded;
}
/* value with `significant` digits in the unit of its kind; trailing zeros stripped when `strip` (no band) */
static LabResult format_digits(LabFormatKind kind,double value,unsigned significant,bool strip,LabFormatted *out){
 if(!out)return lab_result(LAB_INVALID,0,"missing output");
 memset(out,0,sizeof *out);
 if((unsigned)kind>=LAB_FQ_KINDS)return lab_result(LAB_INVALID,0,"unknown quantity kind");
 if(!isfinite(value)){snprintf(out->number,sizeof out->number,"n/a");snprintf(out->text,sizeof out->text,"n/a");out->rounded=NAN;return lab_result(LAB_OK,0,"not finite");}
 const Kind *k=kinds+kind;if(significant<=13)value=nudge(value);   /* past 13 digits the nudge would be read: a value next to its limit is shown as it is */
 /* choose the unit from the value as it will be shown */
 double magnitude=fabs(value);
 if(magnitude>0){char probe[48];snprintf(probe,sizeof probe,"%.*e",(int)significant-1,magnitude);magnitude=strtod(probe,NULL);}
 unsigned step=0;while(step+1<k->count&&magnitude>=k->steps[step].below)step++;
 if(magnitude==0)step=k->zero;   /* zero is shown in the everyday unit of the kind: 0 mm, 0 MPa */
 const Step *s=k->steps+step;
 double rounded=write_number(out->number,sizeof out->number,value/s->scale,significant,strip);
 snprintf(out->unit,sizeof out->unit,"%s",s->unit);out->rounded=rounded*s->scale;out->significant=significant;
 snprintf(out->text,sizeof out->text,"%s%s%s",out->number,*s->unit&&!k->attach?" ":"",s->unit);
 return lab_result(LAB_OK,0,"formatted");
}
LabResult lab_format_value(LabFormatKind kind,double value,double band,LabFormatted *out){
 if((unsigned)kind>=LAB_FQ_KINDS||!isfinite(value))return format_digits(kind,value,0,true,out);
 return format_digits(kind,value,lab_format_significant(kind,value,band),!(band>0)||!isfinite(band),out);
}
/* v0.1. Next to its limit a value takes the digits that keep it on its own side: the digits of lab_format_value, one more at a time while the shown value would read
   equal to the shown limit, or on the other side of it (both rounded the same way), up to 17 (every double is apart from another one at 17). */
static bool apart(double value,double limit,double shown_value,double shown_limit){
 return value==limit||(value>limit?shown_value>shown_limit:shown_value<shown_limit);
}
LabResult lab_format_against(LabFormatKind kind,double value,double band,double limit,LabFormatted *value_out,LabFormatted *limit_out){
 LabFormatted v={0},l={0};
 if((unsigned)kind>=LAB_FQ_KINDS||!isfinite(value)||!isfinite(limit)){
  LabResult r=lab_format_value(kind,value,band,&v);if(!r.code)r=lab_format_value(kind,limit,-1,&l);
  if(value_out)*value_out=v;if(limit_out)*limit_out=l;return r;
 }
 bool strip=!(band>0)||!isfinite(band);unsigned significant=lab_format_significant(kind,value,band),floor_limit=kinds[kind].maximum;
 for(;;significant++){
  format_digits(kind,value,significant,strip,&v);format_digits(kind,limit,significant>floor_limit?significant:floor_limit,true,&l);
  if(apart(value,limit,v.rounded,l.rounded)||significant>=17)break;
 }
 if(value_out)*value_out=v;if(limit_out)*limit_out=l;
 return lab_result(LAB_OK,0,"formatted apart from the limit");
}
int lab_format_precision_apart(double value,double limit,int minimum){
 int precision=minimum<1?1:minimum>17?17:minimum;if(!isfinite(value)||!isfinite(limit))return precision;
 for(;precision<17;precision++){char a[40],b[40];snprintf(a,sizeof a,"%.*g",precision,value);snprintf(b,sizeof b,"%.*g",precision,limit);if(apart(value,limit,strtod(a,NULL),strtod(b,NULL)))break;}
 return precision;
}
