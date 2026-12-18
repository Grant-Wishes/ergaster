#include "lab/material_library.h"
#include "lab/structural.h"
#include "lab/thermal.h"
#include "lab/fluid.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Phase 25B material library, see lab/material_library.h. SI units throughout; temperatures of the validity ranges in K.
   Strengths are the standard's specified minimum for the named product form unless the basis says otherwise. */
#define C(t) ((t)+273.15)
#define MPA 1e6
#define GPA 1e9

/* EN 1993-1-2 Table 3.1: k_E,theta (slope of the linear elastic range) and k_y,theta (effective yield strength) of carbon
   steel at elevated temperature. 1200 C (both zero) is left out: a table value must stay positive. */
static const LabLibraryFactor carbon_steel_fire[]={
 {20,1,1},{100,1,1},{200,.9,1},{300,.8,1},{400,.7,1},{500,.6,.78},{600,.31,.47},{700,.13,.23},{800,.09,.11},{900,.0675,.06},{1000,.045,.04},{1100,.0225,.02}};
#define FIRE carbon_steel_fire,sizeof carbon_steel_fire/sizeof *carbon_steel_fire

static const LabLibraryMaterial library[]={
 /* ---- carbon and alloy steels ---- */
 {"S235JR","Structural steel S235JR, t <= 16 mm","EN 10025-2","EN 10025-2 min; E, nu, alpha EN 1993-1-1 3.2.6; k, cp EN 1993-1-2 at 20 C",
  "Hot-rolled non-alloy structural steel; A is the longitudinal minimum for t >= 3 mm. Temperature factors of EN 1993-1-2 Table 3.1 for nonlinear static studies.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,7850,210*GPA,.3,12e-6,235*MPA,360*MPA,510*MPA,.26,53.3,440,C(-20),C(100),0,FIRE,{.55,.56,.58}},
 {"S355JR","Structural steel S355JR, t <= 16 mm","EN 10025-2","EN 10025-2 min; E, nu, alpha EN 1993-1-1 3.2.6; k, cp EN 1993-1-2 at 20 C",
  "Hot-rolled non-alloy structural steel; A is the longitudinal minimum for t >= 3 mm (Rm 510-680 MPa below 3 mm). Temperature factors of EN 1993-1-2 Table 3.1 for nonlinear static studies.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,7850,210*GPA,.3,12e-6,355*MPA,470*MPA,630*MPA,.22,53.3,440,C(-20),C(100),0,FIRE,{.52,.54,.57}},
 {"42CrMo4+QT","Alloy steel 42CrMo4, quenched and tempered, d <= 16 mm","EN ISO 683-2","EN ISO 683-2 min (+QT, d <= 16 mm); E, alpha, k, cp thyssenkrupp 42CrMo4 datasheet (SEW 310); nu typical",
  "Heat-treated alloy steel for shafts, gears and bolts; properties depend on section size and heat treatment.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,7850,210*GPA,.3,12.1e-6,900*MPA,1100*MPA,1300*MPA,.10,45.1,461,C(-20),C(100),0,NULL,0,{.45,.46,.50}},
 /* ---- stainless steels ---- */
 {"1.4301","Austenitic stainless 1.4301 (X5CrNi18-10, 304), hot-rolled plate","EN 10088-2","EN 10088-2 min (P); E EN 1993-1-4; rho, alpha, k, cp EN 10088-1",
  "The most common austenitic grade. Cold-rolled strip (C) has a higher minimum proof strength than plate (P).",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,7900,200*GPA,.3,16e-6,210*MPA,520*MPA,720*MPA,.45,15,500,C(-20),C(100),0,NULL,0,{.70,.71,.73}},
 {"1.4404","Austenitic stainless 1.4404 (X2CrNiMo17-12-2, 316L), hot-rolled plate","EN 10088-2","EN 10088-2 min (P); E EN 1993-1-4; rho, alpha, k, cp EN 10088-1",
  "Molybdenum-alloyed low-carbon austenitic grade for chloride environments.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,8000,200*GPA,.3,16e-6,220*MPA,520*MPA,670*MPA,.45,15,500,C(-20),C(100),0,NULL,0,{.68,.70,.72}},
 /* ---- aluminium alloys ---- */
 {"EN-AW-6061-T6","Aluminium EN AW-6061-T6 sheet, 3-6 mm","EN 485-2","EN 485-2 min (T6, 3-6 mm); E, nu, alpha EN 1999-1-1; k, cp typical (ASM)",
  "Heat-treatable Al-Mg-Si alloy. Rp0.2 240 and Rm 290 MPa hold to 100 mm; A50 is 6-10 % depending on thickness. Typical (not minimum) values are higher: Rp0.2 276, Rm 310 MPa.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,2700,70*GPA,.3,23e-6,240*MPA,290*MPA,0,.10,167,896,C(-20),C(100),0,NULL,0,{.80,.81,.83}},
 {"EN-AW-6082-T6","Aluminium EN AW-6082-T6 sheet, 3-6 mm","EN 485-2","EN 485-2 min (T6, 0.4-6 mm; A50 at 3-6 mm); E, nu, alpha EN 1999-1-1; k, cp Hydro datasheet",
  "The common European structural Al-Mg-Si alloy. Thicker plate: 255/300 MPa (6-12.5 mm), 240/295 MPa (12.5-100 mm).",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,2700,70*GPA,.3,23e-6,260*MPA,310*MPA,0,.10,172,897,C(-20),C(100),0,NULL,0,{.80,.81,.84}},
 {"EN-AW-7075-T6","Aluminium EN AW-7075-T6 sheet, 1.5-3 mm","EN 485-2","EN 485-2 min (T6, 1.5-3 mm); E, nu, alpha, k, cp typical (ASM)",
  "High-strength Al-Zn-Mg-Cu aerospace alloy; poor weldability and stress-corrosion sensitivity in T6. Specific heat: ASM 960, some datasheets 862 J/(kg K).",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,2810,71.7*GPA,.33,23.6e-6,470*MPA,540*MPA,0,.07,130,960,C(-20),C(100),0,NULL,0,{.78,.79,.82}},
 {"EN-AW-5083-O","Aluminium EN AW-5083-O/H111 sheet, 3-6.3 mm","EN 485-2","EN 485-2 min (O/H111, 0.2-6.3 mm; A50 at 3-6.3 mm); E, nu, alpha EN 1999-1-1; k, cp typical",
  "Non-heat-treatable Al-Mg marine alloy, good weldability. Thicker plate: Rp0.2 115 MPa, Rm 270-345 MPa.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,2660,70*GPA,.3,23e-6,125*MPA,275*MPA,350*MPA,.15,117,900,C(-20),C(100),0,NULL,0,{.79,.80,.82}},
 /* ---- titanium ---- */
 {"Ti-6Al-4V","Titanium Ti-6Al-4V (Grade 5), annealed plate","ASTM B265","ASTM B265 Grade 5 min; E, nu, alpha, k, cp typical (ASM)",
  "Alpha-beta titanium alloy, the most used titanium grade.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,4430,113.8*GPA,.342,8.6e-6,828*MPA,895*MPA,0,.10,6.7,526,C(-20),C(100),0,NULL,0,{.62,.62,.64}},
 {"Ti-Grade-2","Titanium CP Grade 2, annealed","ASTM B265","ASTM B265 Grade 2 min; E, nu, alpha, k, cp typical (ASM)",
  "Commercially pure titanium for corrosion service. ASTM B265 also caps the yield strength at 450 MPa. Poisson: ASM 0.37, some suppliers 0.34.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,4510,105*GPA,.37,8.6e-6,275*MPA,345*MPA,0,.20,16.4,523,C(-20),C(100),0,NULL,0,{.64,.64,.66}},
 /* ---- copper alloys ---- */
 {"Cu-ETP-R220","Copper Cu-ETP (CW004A), annealed R220, 0.2-5 mm","EN 1652","EN 1652 min (R220; A50 for t <= 2.5 mm); E, alpha, k, cp Deutsches Kupferinstitut",
  "Electrolytic tough-pitch copper for conductors and heat exchangers. The standard gives no minimum proof strength for R220 (Rp0.2 <= 140 MPa, informative), so no J2 record is created. Poisson 0.34 is typical, unverified.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,8930,110*GPA,.34,16.8e-6,0,220*MPA,260*MPA,.33,394,386,C(-20),C(100),0,NULL,0,{.72,.45,.20}},
 {"CuZn37-R300","Brass CuZn37 (CW508L), R300, 0.2-5 mm","EN 1652","EN 1652 min (R300; A50 for t <= 2.5 mm); E, k, cp Deutsches Kupferinstitut; alpha Wieland",
  "The standard cold-forming brass. No minimum proof strength for R300 (Rp0.2 <= 180 MPa, informative): no J2 record. alpha is the 20-300 C mean; Poisson 0.34 is typical, unverified.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,8440,110*GPA,.34,20.2e-6,0,300*MPA,370*MPA,.38,120,377,C(-20),C(100),0,NULL,0,{.78,.66,.30}},
 /* ---- cast irons ---- */
 {"EN-GJS-400-15","Ductile cast iron EN-GJS-400-15","EN 1563","EN 1563 min (separately cast samples); E, nu, alpha, k, cp EN 1563 informative annex",
  "Ferritic spheroidal-graphite iron. EN 1563 gives the conductivity at 300 C (36.2 W/(m K)) and the specific heat as a 20-500 C mean (515 J/(kg K)): no 20 C values. alpha is the mean to about 200 C.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,7100,169*GPA,.275,12.5e-6,250*MPA,400*MPA,0,.15,36.2,515,C(-20),C(100),0,NULL,0,{.40,.40,.42}},
 {"EN-GJL-250","Grey cast iron EN-GJL-250","EN 1561","EN 1561 min tensile (separately cast); E, nu, alpha, k, cp EN 1561 informative annex",
  "Brittle flake-graphite iron: no yield point and a nonlinear elastic curve (E 103-118 GPa); linear elastic only, check against the tensile strength. EN 1561 gives k at 100 C, cp and alpha as 20-200 C means.",
  LAB_LIBRARY_METAL,LAB_LIBRARY_MINIMUM,7200,110*GPA,.26,11.7e-6,0,250*MPA,350*MPA,0,48.5,460,C(-20),C(100),0,NULL,0,{.36,.36,.38}},
 /* ---- polymers: resin or powder datasheet values, not a printed part (FDM parts are weaker, less ductile and anisotropic,
    weakest across layers); linear elastic only ---- */
 {"PLA","PLA (polylactide), NatureWorks Ingeo 4043D","datasheet","Ingeo 4043D technical data sheet; alpha, k, cp, nu typical",
  "Indicative. Yield 60 MPa, break 53 MPa, 6 % elongation; HDT 55 C (0.45 MPa). alpha, conductivity (0.11 W/(m K) near 48 C), specific heat and Poisson are typical values the datasheet does not give.",
  LAB_LIBRARY_POLYMER,LAB_LIBRARY_INDICATIVE,1240,3.6*GPA,.36,68e-6,0,60*MPA,0,.06,.11,1590,C(-20),C(45),0,NULL,0,{.85,.85,.80}},
 {"PETG","PETG, Eastman Eastar 6763","datasheet","Eastar 6763 datasheet (ISO); nu typical",
  "Indicative. Yield 50 MPa, 100 % elongation (ISO); alpha from -30 to 40 C; specific heat given at 60 C; HDT 64 C (1.8 MPa). Poisson is typical, unverified.",
  LAB_LIBRARY_POLYMER,LAB_LIBRARY_INDICATIVE,1270,2.1*GPA,.38,51e-6,0,50*MPA,0,1.0,.21,1300,C(-20),C(60),0,NULL,0,{.60,.75,.85}},
 {"ABS","ABS, INEOS Terluran GP-35","datasheet","Terluran GP-35 datasheet (08/2022); cp, nu typical",
  "Indicative. Yield 44 MPa, 12 % nominal elongation, alpha 80-110e-6 1/K; HDT 92 C (annealed). Specific heat and Poisson are typical values the datasheet does not give.",
  LAB_LIBRARY_POLYMER,LAB_LIBRARY_INDICATIVE,1040,2.3*GPA,.35,90e-6,0,44*MPA,0,.12,.17,1400,C(-20),C(80),0,NULL,0,{.90,.88,.80}},
 {"PA12-SLS","PA12 (polyamide 12), laser-sintered, EOS PA 2200","datasheet","EOS PA 2200 material data sheet (Balance 120 um), x-y; alpha, k, cp, nu typical",
  "Indicative, in-plane (x-y). Across layers (z): 42 MPa and 4 % elongation. alpha (120-140e-6 1/K), conductivity, specific heat and Poisson are typical values for moulded PA12; moisture lowers the stiffness.",
  LAB_LIBRARY_POLYMER,LAB_LIBRARY_INDICATIVE,930,1.65*GPA,.39,120e-6,0,48*MPA,0,.18,.23,1200,C(-20),C(60),0,NULL,0,{.92,.92,.90}},
 {"PC","Polycarbonate, Covestro Makrolon 2405","datasheet","Makrolon 2405 ISO datasheet (09/2015); cp, nu typical",
  "Indicative. Yield 65 MPa, nominal elongation at break above 50 %; alpha from 23 to 55 C; Tg 144 C, HDT 124 C (1.8 MPa). Specific heat and Poisson are typical values the datasheet does not give.",
  LAB_LIBRARY_POLYMER,LAB_LIBRARY_INDICATIVE,1200,2.4*GPA,.37,65e-6,0,65*MPA,0,.5,.20,1200,C(-20),C(120),0,NULL,0,{.85,.88,.90}},
 /* ---- minerals: brittle, linear elastic only ---- */
 {"C30/37","Concrete C30/37","EN 1992-1-1","EN 1992-1-1 Tab 3.1 (Ecm, fctm), 3.1.3; EN 1991-1-1; k, cp EN 1992-1-2 at 20 C",
  "Linear elastic, uncracked (Poisson 0.2; 0 once cracked). The strength field is the mean tensile strength fctm 2.9 MPa; fck 30 MPa and fcm 38 MPa are compressive. Density from the unit weight 24 kN/m3 (plain; 25 reinforced). Conductivity is the lower limit of EN 1992-1-2 (upper 1.95); specific heat for dry concrete.",
  LAB_LIBRARY_MINERAL,LAB_LIBRARY_TYPICAL,2450,33*GPA,.2,10e-6,0,2.9*MPA,0,0,1.33,900,C(-20),C(100),0,NULL,0,{.66,.66,.64}},
 {"glass-soda-lime","Soda-lime-silica glass, annealed","EN 572-1","EN 572-1 via AGC Planibel datasheet; strength: characteristic bending strength",
  "Brittle, linear elastic only; the strength field is the characteristic bending strength of annealed glass. alpha is the 20-300 C mean. Conductivity 1.0 W/(m K) is unverified (one manufacturer gives 0.94).",
  LAB_LIBRARY_MINERAL,LAB_LIBRARY_MINIMUM,2500,70*GPA,.2,9e-6,0,45*MPA,0,0,1.0,720,C(-20),C(100),0,NULL,0,{.75,.85,.85}},
 /* ---- fluids at 20 C, 101.325 kPa: constant properties at the reference temperature ---- */
 {"water-20C","Water, liquid, 20 C","IAPWS-95","NIST Chemistry WebBook (IAPWS-95) at 20 C, 101.325 kPa",
  "Constant properties at the reference temperature.",
  LAB_LIBRARY_FLUID,LAB_LIBRARY_TYPICAL,998.21,0,0,0,0,0,0,0,.598,4184.1,C(20),C(20),1.0016e-3,NULL,0,{.2,.4,.9}},
 {"air-20C","Dry air, 20 C, 101.325 kPa","NIST","Lemmon et al. 2000 (state), Lemmon and Jacobsen 2004 (viscosity, conductivity)",
  "Constant properties at the reference temperature; incompressible models only.",
  LAB_LIBRARY_FLUID,LAB_LIBRARY_TYPICAL,1.2043,0,0,0,0,0,0,0,.02587,1006.4,C(20),C(20),1.8206e-5,NULL,0,{.8,.9,1}},
 {"seawater-20C","Seawater, salinity 35 g/kg, 20 C","Sharqawy 2010","Sharqawy, Lienhard and Zubair 2010 correlations at 20 C, 101.325 kPa",
  "Constant properties at the reference temperature; correlation accuracy about 0.1 % (density) to 3 % (conductivity).",
  LAB_LIBRARY_FLUID,LAB_LIBRARY_TYPICAL,1024.9,0,0,0,0,0,0,0,.602,3999,C(20),C(20),1.077e-3,NULL,0,{.1,.35,.7}},
 {"glycol-50-20C","Ethylene glycol and water, 50 % by volume, 20 C","MEGlobal","MEGlobal ethylene glycol guide fits at 20 C (52.7 wt %)",
  "Constant properties at the reference temperature; viscosity interpolated (about 5 %). Freezes near -37 C.",
  LAB_LIBRARY_FLUID,LAB_LIBRARY_TYPICAL,1068,0,0,0,0,0,0,0,.409,3420,C(20),C(20),4.1e-3,NULL,0,{.3,.8,.5}},
};

size_t lab_material_library_count(void){return sizeof library/sizeof *library;}
const LabLibraryMaterial *lab_material_library_at(size_t i){return i<lab_material_library_count()?library+i:NULL;}
const LabLibraryMaterial *lab_material_library_find(const char *key){
 if(!key)return NULL;
 for(size_t i=0;i<lab_material_library_count();i++)if(!strcmp(library[i].key,key))return library+i;
 return NULL;
}
const char *lab_material_library_class_name(LabLibraryClass k){return k==LAB_LIBRARY_METAL?"metal":k==LAB_LIBRARY_POLYMER?"polymer":k==LAB_LIBRARY_MINERAL?"mineral":k==LAB_LIBRARY_FLUID?"fluid":"unknown";}
const char *lab_material_library_basis_name(LabLibraryBasis b){return b==LAB_LIBRARY_MINIMUM?"minimum":b==LAB_LIBRARY_TYPICAL?"typical":b==LAB_LIBRARY_INDICATIVE?"indicative":"unknown";}

static LabId add(LabEditor *e,const LabCommand *c,LabResult *status){if(status->code)return 0;LabResult r=lab_apply(e,c);if(r.code){*status=r;return 0;}return r.id;}
/* The record keeps the short citation; material.library.describe gives the full source. */
static void provenance(char out[96],const LabLibraryMaterial *m){snprintf(out,96,"Library 1 %s: %s, %s values",m->key,m->standard,lab_material_library_basis_name(m->basis));}
LabResult lab_material_library_apply(LabEditor *e,const LabLibraryMaterial *m,LabLibraryApplied *out){
 if(out)memset(out,0,sizeof *out);
 if(!e||!m)return lab_result(LAB_INVALID,0,"editor and library entry required");
 bool own=!lab_in_transaction(e);LabResult status=own?lab_begin(e):lab_result(LAB_OK,0,"");if(status.code)return status;
 LabLibraryApplied made={0};
 if(m->kind==LAB_LIBRARY_FLUID){
  LabCommand c={.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=m->density,.viscosity=m->viscosity,.specific_heat=m->specific_heat,.conductivity=m->conductivity,.temperature=m->minimum_temperature}};
  snprintf(c.fluid_medium.name,sizeof c.fluid_medium.name,"%s",m->name);provenance(c.fluid_medium.provenance,m);
  made.medium=add(e,&c,&status);
 }else{
  LabCommand base={.kind=LAB_SET_MATERIAL,.material={.version=1,.density=m->density,.color={m->color[0],m->color[1],m->color[2]}}};
  snprintf(base.material.name,sizeof base.material.name,"%s",m->name);
  made.material=add(e,&base,&status);
  LabCommand s={.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=made.material,.young=m->young,.poisson=m->poisson,.expansion=m->expansion,.reference_temperature=293.15}};
  provenance(s.structural_material.provenance,m);
  made.structural=add(e,&s,&status);
  if(m->yield>0){
   /* J2 with linear hardening E/100 (the linear strain-hardening model of EN 1993-1-5 C.6) and a calibrated range of 5 %
      equivalent plastic strain (the limit of EN 1993-1-5 C.8), never beyond the minimum elongation. */
   double limit=m->elongation>0&&m->elongation<.05?m->elongation:.05;
   LabCommand pl={.kind=LAB_SET_STRUCTURAL_PLASTIC,.structural_plastic={.material=made.structural,.yield=m->yield,.hardening=m->young/100,.plastic_limit=limit,.heat_fraction=0}};
   made.plastic=add(e,&pl,&status);
  }
  for(size_t i=0;i<m->factor_count;i++){
   double kelvin=C(m->factors[i].celsius);
   LabCommand pe={.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=made.structural,.property=0,.range=0,.temperature=kelvin,.value=m->young*m->factors[i].young}};
   if(add(e,&pe,&status))made.properties++;
   if(m->yield>0){LabCommand py={.kind=LAB_SET_STRUCTURAL_PROPERTY,.structural_property={.material=made.structural,.property=1,.range=0,.temperature=kelvin,.value=m->yield*m->factors[i].yield}};if(add(e,&py,&status))made.properties++;}
  }
  LabCommand t={.kind=LAB_SET_THERMAL_MATERIAL,.thermal_material={.version=1,.material=made.material,.specific_heat=m->specific_heat,.conductivity=m->conductivity,.emissivity=0,.minimum_temperature=m->minimum_temperature,.maximum_temperature=m->maximum_temperature}};
  provenance(t.thermal_material.provenance,m);
  made.thermal=add(e,&t,&status);
 }
 if(status.code)return status;   /* lab_apply has rolled the transaction back */
 if(own){status=lab_commit(e);if(status.code)return status;}
 if(out)*out=made;
 return lab_result(LAB_OK,made.material?made.material:made.medium,"library material applied");
}
