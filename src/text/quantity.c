/* Phase UI-4 (docs/READABLE_MODEL.md, "Numbers and units"): one exact parser and formatter of quantities for the readable model.
   A value is written in the display unit of its kind with the SHORTEST decimal that parses back to exactly the same binary64 SI value. A unit that is a
   power of ten of the SI unit (mm, kN, MPa, ms, ...) is applied to the decimal text itself (8 mm is read as the decimal 8e-3), so the shortest decimal of
   the SI value is also the shortest in that unit and every value has one. A unit with a factor or an offset (deg, degC, in, rpm, ...) is applied in
   binary64; there the formatter searches the decimals near the converted value and falls back to the SI unit when none of 17 digits or fewer maps back.
   The other parsers of the code base (format.c rounds for display, the CAD expression parser multiplies by 0.001) stay as they are for their own uses. */
#include "quantity.h"
#include "lab/cad.h"
#include "lab/parameters.h"
#include <ctype.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {const char *symbol;int exp10;double factor,offset;} Unit;   /* factor 0: SI = number x 10^exp10 on the decimal text; else SI = number*factor+offset */
typedef struct {unsigned unit;double below;} Rung;                           /* the unit of a magnitude below `below` */
typedef struct {const char *name;const Unit *units;unsigned count;unsigned display;const Rung *ladder;unsigned rungs;bool offset;} Kind;
#define D(s,e) {s,e,0,0}
#define F(s,f) {s,0,f,0}
static const Unit none_u[]={D("",0)};
static const Unit length_u[]={D("m",0),D("mm",-3),D("cm",-2),D("µm",-6),D("nm",-9),D("km",3),F("in",0.0254),F("ft",0.3048)};
static const Unit area_u[]={D("m²",0),D("mm²",-6),D("cm²",-4)};
static const Unit volume_u[]={D("m³",0),D("L",-3),D("l",-3),D("cm³",-6),D("mm³",-9)};
static const Unit angle_u[]={D("rad",0),F("deg",LAB_PI/180),F("°",LAB_PI/180)};
static const Unit force_u[]={D("N",0),D("kN",3),D("MN",6),D("mN",-3),F("lbf",4.4482216152605)};
static const Unit moment_u[]={D("N·m",0),D("kN·m",3),D("MN·m",6),D("N·mm",-3)};
static const Unit stress_u[]={D("Pa",0),D("kPa",3),D("MPa",6),D("GPa",9),D("N/mm²",6),D("bar",5),F("psi",6894.757293168361),F("ksi",6894757.293168361)};
static const Unit line_u[]={D("N/m",0),D("kN/m",3),D("N/mm",3)};
static const Unit penalty_u[]={D("Pa/m",0),D("MPa/m",6),D("N/mm³",9)};
static const Unit temperature_u[]={D("K",0),{"°C",0,1,273.15},{"degC",0,1,273.15},{"C",0,1,273.15}};
static const Unit per_kelvin_u[]={D("1/K",0),D("/K",0)};
static const Unit mass_u[]={D("kg",0),D("g",-3),D("mg",-6),D("t",3),F("lb",0.45359237)};
static const Unit density_u[]={D("kg/m³",0),D("g/cm³",3),D("t/m³",3)};
static const Unit inertia_u[]={D("kg·m²",0)};
static const Unit time_u[]={D("s",0),D("ms",-3),D("µs",-6),D("ns",-9),F("min",60),F("h",3600)};
static const Unit frequency_u[]={D("Hz",0),D("kHz",3),D("MHz",6),D("mHz",-3),F("rpm",1.0/60)};
static const Unit per_second_u[]={D("1/s",0),D("/s",0)};
static const Unit velocity_u[]={D("m/s",0),D("mm/s",-3),F("km/h",1/3.6)};
static const Unit acceleration_u[]={D("m/s²",0),D("mm/s²",-3)};
static const Unit angular_u[]={D("rad/s",0),F("rpm",2*LAB_PI/60),F("deg/s",LAB_PI/180)};
static const Unit turbulent_u[]={D("m²/s²",0)};
static const Unit power_u[]={D("W",0),D("kW",3),D("MW",6),D("mW",-3)};
static const Unit heat_flux_u[]={D("W/m²",0),D("kW/m²",3)};
static const Unit volumetric_u[]={D("W/m³",0),D("kW/m³",3),D("MW/m³",6)};
static const Unit conductance_u[]={D("W/K",0)};
static const Unit film_u[]={D("W/(m²·K)",0),D("W/m²K",0),D("W/m²/K",0)};
static const Unit conductivity_u[]={D("W/(m·K)",0),D("W/mK",0),D("W/m/K",0)};
static const Unit specific_heat_u[]={D("J/(kg·K)",0),D("J/kgK",0),D("J/kg/K",0),D("kJ/(kg·K)",3)};
static const Unit capacity_u[]={D("J/K",0),D("kJ/K",3)};
static const Unit specific_energy_u[]={D("J/kg",0),D("kJ/kg",3),D("MJ/kg",6)};
static const Unit viscosity_u[]={D("Pa·s",0),D("mPa·s",-3)};
static const Unit pump_u[]={D("Pa·s²/m⁶",0)};
static const Unit voltage_u[]={D("V",0),D("mV",-3),D("µV",-6),D("kV",3)};
static const Unit current_u[]={D("A",0),D("mA",-3),D("µA",-6),D("nA",-9),D("pA",-12),D("kA",3)};
static const Unit resistance_u[]={D("Ω",0),D("mΩ",-3),D("kΩ",3),D("MΩ",6),D("GΩ",9)};
static const Unit capacitance_u[]={D("F",0),D("mF",-3),D("µF",-6),D("nF",-9),D("pF",-12)};
static const Unit inductance_u[]={D("H",0),D("mH",-3),D("µH",-6),D("nH",-9)};
static const Unit siemens_u[]={D("S",0),D("mS",-3),D("µS",-6),D("nS",-9),D("pS",-12)};
static const Unit charge_u[]={D("C",0),D("mC",-3),D("kC",3),F("A·h",3600),F("mA·h",3.6)};
static const Unit torque_constant_u[]={D("N·m/A",0)};
static const Unit back_emf_u[]={D("V·s/rad",0)};
/* ladders: engineering prefixes by magnitude, so a force reads 250 N or 2 kN; zero takes the `display` unit */
static const Rung force_l[]={{0,1e3},{1,1e6},{2,INFINITY}},moment_l[]={{0,1e3},{1,1e6},{2,INFINITY}},pressure_l[]={{0,1e3},{1,1e6},{2,1e9},{3,INFINITY}};
static const Rung line_l[]={{0,1e3},{1,INFINITY}},mass_l[]={{1,1},{0,INFINITY}},time_l[]={{3,1e-6},{2,1e-3},{1,1},{0,INFINITY}},power_l[]={{0,1e3},{1,1e6},{2,INFINITY}};
static const Rung voltage_l[]={{2,1e-3},{1,1},{0,1e3},{3,INFINITY}},current_l[]={{4,1e-9},{3,1e-6},{2,1e-3},{1,1},{0,1e3},{5,INFINITY}};
static const Rung resistance_l[]={{1,1},{0,1e3},{2,1e6},{3,1e9},{4,INFINITY}},capacitance_l[]={{4,1e-9},{3,1e-6},{2,1e-3},{1,1},{0,INFINITY}};
static const Rung inductance_l[]={{3,1e-6},{2,1e-3},{1,1},{0,INFINITY}},siemens_l[]={{4,1e-9},{3,1e-6},{2,1e-3},{1,1},{0,INFINITY}};
static const Rung modulus_l[]={{2,1e9},{3,INFINITY}};   /* a modulus: MPa below 1 GPa, GPa from 1 GPa (200 GPa, 70 GPa, 800 MPa) */
#define K(name,u,display) {name,u,sizeof u/sizeof *u,display,NULL,0,false}
#define L(name,u,display,l) {name,u,sizeof u/sizeof *u,display,l,sizeof l/sizeof *l,false}
static const Kind kinds[LAB_RU_KINDS]={
 [LAB_RU_NONE]=K("dimensionless",none_u,0),[LAB_RU_SI]=K("SI",none_u,0),[LAB_RU_VARIES]=K("varies",none_u,0),
 [LAB_RU_LENGTH]=K("length",length_u,1),[LAB_RU_AREA]=K("area",area_u,0),[LAB_RU_VOLUME]=K("volume",volume_u,0),[LAB_RU_ANGLE]=K("angle",angle_u,1),
 [LAB_RU_FORCE]=L("force",force_u,0,force_l),[LAB_RU_MOMENT]=L("moment",moment_u,0,moment_l),[LAB_RU_STRESS]=K("stress",stress_u,2),
 [LAB_RU_PRESSURE]=L("pressure",stress_u,0,pressure_l),[LAB_RU_LINE_LOAD]=L("line load",line_u,0,line_l),[LAB_RU_PENALTY]=K("stiffness per area",penalty_u,0),
 [LAB_RU_TEMPERATURE]={"temperature",temperature_u,sizeof temperature_u/sizeof *temperature_u,1,NULL,0,true},[LAB_RU_PER_KELVIN]=K("per kelvin",per_kelvin_u,0),
 [LAB_RU_MASS]=L("mass",mass_u,0,mass_l),[LAB_RU_DENSITY]=K("density",density_u,0),[LAB_RU_INERTIA]=K("moment of inertia",inertia_u,0),
 [LAB_RU_TIME]=L("time",time_u,0,time_l),[LAB_RU_FREQUENCY]=K("frequency",frequency_u,0),[LAB_RU_PER_SECOND]=K("rate",per_second_u,0),
 [LAB_RU_VELOCITY]=K("velocity",velocity_u,0),[LAB_RU_ACCELERATION]=K("acceleration",acceleration_u,0),[LAB_RU_ANGULAR_VELOCITY]=K("angular velocity",angular_u,0),
 [LAB_RU_TURBULENT_ENERGY]=K("turbulent kinetic energy",turbulent_u,0),[LAB_RU_POWER]=L("power",power_u,0,power_l),[LAB_RU_HEAT_FLUX]=K("heat flux",heat_flux_u,0),
 [LAB_RU_VOLUMETRIC_POWER]=K("volumetric heat source",volumetric_u,0),[LAB_RU_THERMAL_CONDUCTANCE]=K("thermal conductance",conductance_u,0),
 [LAB_RU_FILM]=K("heat transfer coefficient",film_u,0),[LAB_RU_CONDUCTIVITY]=K("thermal conductivity",conductivity_u,0),
 [LAB_RU_SPECIFIC_HEAT]=K("specific heat",specific_heat_u,0),[LAB_RU_HEAT_CAPACITY]=K("heat capacity",capacity_u,0),[LAB_RU_SPECIFIC_ENERGY]=K("specific energy",specific_energy_u,0),
 [LAB_RU_VISCOSITY]=K("dynamic viscosity",viscosity_u,0),[LAB_RU_PUMP_CURVE]=K("pump curve coefficient",pump_u,0),
 [LAB_RU_VOLTAGE]=L("voltage",voltage_u,0,voltage_l),[LAB_RU_CURRENT]=L("current",current_u,0,current_l),[LAB_RU_RESISTANCE]=L("resistance",resistance_u,0,resistance_l),
 [LAB_RU_CAPACITANCE]=L("capacitance",capacitance_u,0,capacitance_l),[LAB_RU_INDUCTANCE]=L("inductance",inductance_u,0,inductance_l),
 [LAB_RU_CONDUCTANCE]=L("electrical conductance",siemens_u,0,siemens_l),[LAB_RU_CHARGE]=K("charge",charge_u,0),
 [LAB_RU_TORQUE_CONSTANT]=K("torque constant",torque_constant_u,0),[LAB_RU_BACK_EMF]=K("back-EMF constant",back_emf_u,0),
 [LAB_RU_MODULUS]=L("modulus",stress_u,3,modulus_l),
};
static const Kind *kind_of(LabReadableUnit u){return (unsigned)u<LAB_RU_KINDS&&kinds[u].units?kinds+u:kinds;}
const char *lab_unit_kind_name(LabReadableUnit u){return kind_of(u)->name;}
const char *lab_q_symbol(LabReadableUnit kind,int unit){const Kind *k=kind_of(kind);return unit>=0&&(unsigned)unit<k->count?k->units[unit].symbol:"";}

/* ---- unit spelling: spaces, '*', '.', the middle dot dropped; superscripts as digits; micro as u; ohm sign as ohm; degree as deg ---- */
static size_t normalize(const char *s,size_t n,char *out,size_t capacity){
 size_t k=0;
 for(size_t i=0;i<n&&k+4<capacity;i++){
  unsigned char c=(unsigned char)s[i],d=i+1<n?(unsigned char)s[i+1]:0;
  if(c==' '||c=='\t'||c=='*'||c=='.')continue;
  if(c==0xC2&&d==0xB7){i++;continue;}                                   /* middle dot */
  if(c==0xC2&&(d==0xB2||d==0xB3)){out[k++]=d==0xB2?'2':'3';i++;continue;}   /* superscript two, three */
  if(c==0xE2&&d==0x81&&i+2<n&&(unsigned char)s[i+2]==0xB6){out[k++]='6';i+=2;continue;}   /* superscript six */
  if((c==0xC2&&d==0xB5)||(c==0xCE&&d==0xBC)){out[k++]='u';i++;continue;}  /* micro sign, Greek mu */
  if(c==0xCE&&d==0xA9){memcpy(out+k,"ohm",3);k+=3;i++;continue;}           /* ohm (Greek capital omega) */
  if(c==0xE2&&d==0x84&&i+2<n&&(unsigned char)s[i+2]==0xA6){memcpy(out+k,"ohm",3);k+=3;i+=2;continue;}   /* ohm sign */
  if(c==0xC2&&d==0xB0){memcpy(out+k,"deg",3);k+=3;i++;continue;}           /* degree */
  if((c=='O'||c=='o')&&i+2<n&&s[i+1]=='h'&&s[i+2]=='m'){memcpy(out+k,"ohm",3);k+=3;i+=2;continue;}
  out[k++]=(char)c;
 }
 out[k]=0;return k;
}
int lab_q_find_unit(LabReadableUnit kind,const char *text,size_t length){
 const Kind *k=kind_of(kind);char want[64],have[64];normalize(text,length,want,sizeof want);
 for(unsigned i=0;i<k->count;i++){normalize(k->units[i].symbol,strlen(k->units[i].symbol),have,sizeof have);if(!strcmp(want,have))return (int)i;}
 return -1;
}

/* ---- the shortest decimal of a binary64: digits (no sign, no trailing zero) and the decimal exponent of the first digit ---- */
static void shortest(double v,char *digits,int *exponent){
 char buffer[48];v=fabs(v);
 for(int p=1;p<=17;p++){
  snprintf(buffer,sizeof buffer,"%.*e",p-1,v);
  if(strtod(buffer,NULL)==v)break;
 }
 size_t n=0;const char *c=buffer;
 for(;*c&&*c!='e';c++)if(isdigit((unsigned char)*c))digits[n++]=*c;
 digits[n]=0;while(n>1&&digits[n-1]=='0')digits[--n]=0;
 *exponent=*c=='e'?atoi(c+1):0;
}
/* sign, digits d1 d2 ... and exponent: plain between 1e-5 and 1e16, else d1.d2...e<exponent> */
static bool compose(bool negative,const char *digits,int exponent,char *out,size_t capacity){
 char text[96];size_t k=0,n=strlen(digits);
 if(negative)text[k++]='-';
 if(exponent>=-5&&exponent<16){
  if(exponent>=(int)n-1){memcpy(text+k,digits,n);k+=n;for(int z=0;z<exponent-(int)n+1;z++)text[k++]='0';}
  else if(exponent>=0){memcpy(text+k,digits,(size_t)exponent+1);k+=(size_t)exponent+1;text[k++]='.';memcpy(text+k,digits+exponent+1,n-(size_t)exponent-1);k+=n-(size_t)exponent-1;}
  else{text[k++]='0';text[k++]='.';for(int z=0;z<-exponent-1;z++)text[k++]='0';memcpy(text+k,digits,n);k+=n;}
  text[k]=0;
 }else{
  text[k++]=digits[0];if(n>1){text[k++]='.';memcpy(text+k,digits+1,n-1);k+=n-1;}
  snprintf(text+k,sizeof text-k,"e%d",exponent);
 }
 if(strlen(text)>=capacity)return false;
 strcpy(out,text);return true;
}
static bool same(double a,double b){return !memcmp(&a,&b,sizeof a);}
static double apply_unit(const Unit *u,double number){return u->factor?number*u->factor+u->offset:number;}
/* the exact number text of `si` in unit u, or false */
static bool number_in(double si,const Unit *u,char *out,size_t capacity){
 if(isnan(si)){if(capacity<4)return false;strcpy(out,"nan");return true;}
 if(isinf(si)){if(capacity<5)return false;strcpy(out,si<0?"-inf":"inf");return true;}
 char digits[32];int exponent;
 if(!u->factor){
  if(si==0)return compose(signbit(si),"0",0,out,capacity);
  shortest(si,digits,&exponent);return compose(si<0,digits,exponent-u->exp10,out,capacity);
 }
 /* a factor or an offset: the decimals near the converted value, and the shorter roundings of it */
 double guess=(si-u->offset)/u->factor;if(!isfinite(guess))return false;
 char best[64]="";size_t best_length=SIZE_MAX;
 double candidates[40];unsigned count=0;candidates[count++]=guess;
 double up=guess,down=guess;for(int s=0;s<8;s++){up=nextafter(up,INFINITY);down=nextafter(down,-INFINITY);candidates[count++]=up;candidates[count++]=down;}
 for(int p=1;p<=16;p++){char text[48];snprintf(text,sizeof text,"%.*e",p-1,guess);candidates[count++]=strtod(text,NULL);}
 for(unsigned i=0;i<count;i++){
  double c=candidates[i];if(!same(apply_unit(u,c),si))continue;
  char text[64];
  if(c==0){if(!compose(signbit(c),"0",0,text,sizeof text))continue;}
  else{shortest(c,digits,&exponent);if(!compose(c<0,digits,exponent,text,sizeof text))continue;}
  size_t length=strlen(text);if(length<best_length){best_length=length;strcpy(best,text);}
 }
 if(best_length==SIZE_MAX||best_length>=capacity)return false;
 strcpy(out,best);return true;
}
bool lab_q_number(double si,LabReadableUnit kind,int unit,char *out,size_t capacity){
 const Kind *k=kind_of(kind);if(unit<0||(unsigned)unit>=k->count)unit=0;
 return number_in(si,k->units+unit,out,capacity);
}
static size_t significant(const char *text){
 size_t n=0;bool leading=true;
 for(const char *c=text;*c&&*c!='e';c++){if(!isdigit((unsigned char)*c))continue;if(leading&&*c=='0')continue;leading=false;n++;}
 return n?n:1;
}
static int ladder_unit(const Kind *k,double magnitude){
 if(!k->rungs||!(magnitude>0)||!isfinite(magnitude))return (int)k->display;
 for(unsigned i=0;i<k->rungs;i++)if(magnitude<k->ladder[i].below)return (int)k->ladder[i].unit;
 return (int)k->ladder[k->rungs-1].unit;
}
int lab_q_canonical(LabReadableUnit kind,int unit){
 const Kind *k=kind_of(kind);if(unit<0||(unsigned)unit>=k->count)return -1;
 for(int j=0;j<unit;j++)if(k->units[j].exp10==k->units[unit].exp10&&k->units[j].factor==k->units[unit].factor&&k->units[j].offset==k->units[unit].offset)return j;
 return unit;
}
int lab_q_display_unit(LabReadableUnit kind,const double *values,size_t count,const char *preferred){
 const Kind *k=kind_of(kind);char text[64];
 int chosen=-1;
 if(preferred&&*preferred&&(chosen=lab_q_find_unit(kind,preferred,strlen(preferred)))>=0)chosen=lab_q_canonical(kind,chosen);   /* an alias is written in its canonical spelling: C as degC */
 if(chosen<0){double magnitude=0;for(size_t i=0;i<count;i++)if(isfinite(values[i])&&fabs(values[i])>magnitude)magnitude=fabs(values[i]);chosen=ladder_unit(k,magnitude);}
 /* a unit with a factor or an offset is exact only for some decimals: when its text is more than 3 significant digits longer than the SI text the SI
    unit is written (-0.7 rad, not -40.10704565915762 deg; 250 K, not -23.14999999999998 degC; but 126.85 degC for 400 K); a decimal prefix is always
    exact and kept */
 size_t digits_chosen=0,digits_si=0;
 for(size_t i=0;i<count;i++){
  if(!number_in(values[i],k->units+chosen,text,sizeof text))return 0;
  if(k->units[chosen].factor){digits_chosen+=significant(text);if(number_in(values[i],k->units,text,sizeof text))digits_si+=significant(text);}
 }
 return k->units[chosen].factor&&digits_chosen>digits_si+3?0:chosen;
}

/* ---- parsing ---- */
static void say(char *message,size_t capacity,const char *text){if(message&&capacity)snprintf(message,capacity,"%s",text);}
typedef struct {const LabProject *p;} Resolve;
static bool resolve_parameter(void *context,const char *name,LabQuantity *value){
 const LabProject *p=((Resolve*)context)->p;if(!p)return false;
 LabId found=0;
 for(size_t i=0;i<lab_parameter_count(p);i++){const LabParameter *v=lab_parameter_at(p,i);if(!strcmp(v->name,name)){if(found)return false;found=v->id;}}
 return found&&!lab_parameter_value(p,found,value).code;
}
static bool expression(const char *s,size_t n,LabReadableUnit kind,const LabProject *p,double *si,char *message,size_t capacity){
 if(kind!=LAB_RU_LENGTH&&kind!=LAB_RU_ANGLE&&kind!=LAB_RU_NONE)return false;
 char text[LAB_EXPR_CAP];if(n>=sizeof text){say(message,capacity,"expression longer than 127 bytes");return false;}
 memcpy(text,s,n);text[n]=0;Resolve r={p};
 LabExpressionResult e=lab_expression_as(text,kind==LAB_RU_LENGTH?LAB_LENGTH:kind==LAB_RU_ANGLE?LAB_ANGLE:LAB_SCALAR,resolve_parameter,&r);
 if(!e.ok){snprintf(message,capacity,"%s (at byte %zu)",e.message,e.offset+1);return false;}
 *si=e.quantity.value;return true;
}
bool lab_q_parse(const char *s,size_t n,LabReadableUnit kind,int fallback,const LabProject *p,double *si,char *message,size_t capacity){
 const Kind *k=kind_of(kind);if(message&&capacity)message[0]=0;
 while(n&&isspace((unsigned char)*s)){s++;n--;}
 while(n&&isspace((unsigned char)s[n-1]))n--;
 if(!n){say(message,capacity,"a value is missing");return false;}
 if((n==3&&!memcmp(s,"nan",3))||(n==3&&!memcmp(s,"inf",3))||(n==4&&(!memcmp(s,"-inf",4)||!memcmp(s,"+inf",4)))){*si=s[0]=='n'?NAN:s[0]=='-'?-INFINITY:INFINITY;return true;}
 /* a decimal: sign, digits, point, digits, exponent */
 size_t i=0,mantissa_digits=0;bool zero=true;
 if(s[i]=='+'||s[i]=='-')i++;
 while(i<n&&isdigit((unsigned char)s[i])){if(s[i]!='0')zero=false;i++;mantissa_digits++;}
 if(i<n&&s[i]=='.'){i++;while(i<n&&isdigit((unsigned char)s[i])){if(s[i]!='0')zero=false;i++;mantissa_digits++;}}
 size_t mantissa_end=i;long exponent=0;
 if(mantissa_digits&&i<n&&(s[i]=='e'||s[i]=='E')){
  size_t j=i+1;bool negative=false;if(j<n&&(s[j]=='+'||s[j]=='-')){negative=s[j]=='-';j++;}
  if(j<n&&isdigit((unsigned char)s[j])){long e=0;while(j<n&&isdigit((unsigned char)s[j])){if(e<100000)e=e*10+(s[j]-'0');j++;}exponent=negative?-e:e;i=j;}
 }
 if(!mantissa_digits){if(expression(s,n,kind,p,si,message,capacity))return true;if(message&&!*message)say(message,capacity,"expected a number");return false;}
 size_t u=i;while(u<n&&isspace((unsigned char)s[u]))u++;
 int unit=fallback;
 if(u<n){
  unit=lab_q_find_unit(kind,s+u,n-u);
  if(unit<0){
   char m[160]="";if(expression(s,n,kind,p,si,m,sizeof m))return true;
   char list[160]="";size_t used=0;
   for(unsigned j=0;j<k->count&&used+16<sizeof list;j++)if(*k->units[j].symbol)used+=(size_t)snprintf(list+used,sizeof list-used,"%s%s",used?", ":"",k->units[j].symbol);
   if(!k->units[0].symbol[0])snprintf(message,capacity,"\"%.*s\": write this %s value without a unit",(int)(n-u),s+u,k->name);
   else snprintf(message,capacity,"unit \"%.*s\" is not a unit of %s; use %s",(int)(n-u),s+u,k->name,list);
   return false;
  }
 }else if(unit<0){
  if(!k->units[0].symbol[0])unit=0;
  else if(zero&&!k->offset)unit=0;
  else{snprintf(message,capacity,"a unit is needed: %s, for example %s",k->name,k->units[k->display].symbol);return false;}
 }
 const Unit *x=k->units+unit;
 char text[96];if(mantissa_end>=sizeof text-24){say(message,capacity,"number too long");return false;}
 double value;
 if(!x->factor){memcpy(text,s,mantissa_end);snprintf(text+mantissa_end,sizeof text-mantissa_end,"e%ld",exponent+x->exp10);value=strtod(text,NULL);}
 else{memcpy(text,s,mantissa_end);snprintf(text+mantissa_end,sizeof text-mantissa_end,"e%ld",exponent);value=apply_unit(x,strtod(text,NULL));}
 if(!isfinite(value)){say(message,capacity,"number out of the binary64 range");return false;}
 *si=value;return true;
}

/* ---- the public entry points set the C numeric locale (the decimal point) for the call ---- */
typedef struct {locale_t c,old;} Locale;
static Locale c_numeric(void){Locale l={0};l.c=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);if(l.c)l.old=uselocale(l.c);return l;}
static void restore(Locale l){if(l.c){uselocale(l.old);freelocale(l.c);}}
bool lab_quantity_format(double si,LabReadableUnit unit,const char *preferred,char *out,size_t capacity){
 Locale l=c_numeric();
 int chosen=lab_q_display_unit(unit,&si,1,preferred);char number[64];
 bool ok=lab_q_number(si,unit,chosen,number,sizeof number);
 const char *symbol=lab_q_symbol(unit,chosen);
 if(ok){size_t need=strlen(number)+(*symbol?1+strlen(symbol):0);ok=need<capacity;if(ok)snprintf(out,capacity,"%s%s%s",number,*symbol?" ":"",symbol);}
 restore(l);return ok;
}
bool lab_quantity_parse(const char *text,LabReadableUnit unit,const LabProject *project,double *si,char *message,size_t capacity){
 if(message&&capacity)message[0]=0;
 if(!text||!si){say(message,capacity,"no text");return false;}
 Locale l=c_numeric();bool ok=lab_q_parse(text,strlen(text),unit,-1,project,si,message,capacity);restore(l);return ok;
}
