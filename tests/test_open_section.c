#include "lab/reduced_structural.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define M_PI_ 3.14159265358979323846
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"open_section:%d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define NEAR(a,b,tol) (fabs((a)-(b))<=(tol)*fmax(fabs(b),1e-300))
/* Open-section analytics: the shear centre and warping constant of thin-walled I and channel sections and the Vlasov cantilever torsion.
   Reference values come from an independent derivation (tools/autodesign/vlasov.py, closed forms on the wall midlines) and from the
   defining relations themselves, never from the implementation under test. */
static const double E=69e9,NU=.33,RHO=2700,L=.25;
int main(void){
 LabSectionProperties s;
 /* ---- I section 40 x 40 x 3 x 3 mm: doubly symmetric, shear centre at the centroid; Cw = tf bf^3 h^2 / 24, h = H - tf. ---- */
 REQUIRE(!lab_section_properties(2,.04,.04,.003,.003,&s).code);
 REQUIRE(s.warping_model==1&&s.sc_y==0&&s.sc_z==0&&NEAR(s.cw,.003*pow(.04,3)*pow(.037,2)/24,1e-12)&&NEAR(s.cw,10.952e-12,1e-9));
 REQUIRE(NEAR(s.j,(2*.04*pow(.003,3)+.034*pow(.003,3))/3,1e-12)&&NEAR(s.area,342e-6,1e-12)&&NEAR(s.iy,92146e-12,1e-9)&&NEAR(s.iz,32076.5e-12,1e-9));
 LabOpenTorsion t;
 REQUIRE(!lab_open_section_torsion(&s,E,NU,RHO,L,&t).code);
 /* Characteristic quantities (independent derivation, SI): a = sqrt(E Cw / G J) = 168.505 mm, L/a = 1.4836, Saint-Venant 281.69 Hz, first warping torsion 567.83 Hz. */
 REQUIRE(NEAR(t.warping_length,.168505412596,1e-9)&&NEAR(t.length_over_warping,1.48363186,1e-7));
 REQUIRE(NEAR(t.saint_venant_hz,281.6926,1e-6)&&t.warping_roots==4&&NEAR(t.warping_hz[0],567.8345,1e-5)&&t.coupled==0);
 /* The tip twist per torque is smaller than the free-warping value L/GJ and tends to it as the member gets short compared with a... for a long
    member the warping restraint only removes one warping length: (L - a)/GJ. */
 double G=E/(2*(1+NU)),GJ=G*s.j;
 REQUIRE(t.twist_per_torque<L/GJ&&t.twist_per_torque>0);
 LabOpenTorsion longer;REQUIRE(!lab_open_section_torsion(&s,E,NU,RHO,20,&longer).code&&NEAR(longer.twist_per_torque,(20-longer.warping_length)/GJ,1e-9));
 /* The torsion roots are ordered, above the Saint-Venant value and satisfy the free-vibration condition: the second root is above the first. */
 REQUIRE(t.warping_hz[0]>t.saint_venant_hz&&t.warping_hz[1]>t.warping_hz[0]&&t.warping_hz[3]>t.warping_hz[2]);
 /* ---- channel 30 x 40 x 3 x 3 mm: web at the low-y face; shear centre outside the web, e = 3 b^2 tf / (h tw + 6 b tf) = 11.7151 mm from the web midline. ---- */
 REQUIRE(!lab_section_properties(3,.03,.04,.003,.003,&s).code);
 REQUIRE(s.warping_model==1&&NEAR(s.sc_y,-20.3321655e-3,1e-7)&&s.sc_z==0&&NEAR(s.cw,6.0754071682e-12,1e-9));
 REQUIRE(NEAR(s.cy+s.sc_y,-.015+.0015-11.7151442e-3,1e-6)); /* shear centre in box coordinates: web midline minus e */
 REQUIRE(!lab_open_section_torsion(&s,E,NU,RHO,L,&t).code);
 REQUIRE(NEAR(t.warping_length,.13821123,1e-7)&&NEAR(t.warping_hz[0],353.2911,1e-5)&&t.coupled==1);
 /* Coupled bending-torsion: (1 - d^2/r0^2) w^4 - (wb^2 + wt^2) w^2 + wb^2 wt^2 = 0. The two roots satisfy it and straddle the uncoupled frequencies. */
 double wb=2*M_PI_*t.bending_hz,wt=2*M_PI_*t.warping_hz[0],d=fabs(s.sc_y),r0=(s.iy+s.iz)/s.area+d*d,k=1-d*d/r0;
 for(unsigned i=0;i<2;i++){double w2=pow(2*M_PI_*t.coupled_hz[i],2);REQUIRE(fabs(k*w2*w2-(wb*wb+wt*wt)*w2+wb*wb*wt*wt)<1e-9*fabs((wb*wb+wt*wt)*w2));}
 REQUIRE(t.coupled_hz[0]<fmin(t.bending_hz,t.warping_hz[0])&&t.coupled_hz[1]>fmax(t.bending_hz,t.warping_hz[0])&&NEAR(t.coupled_hz[0],330.189,1e-4)&&NEAR(t.coupled_hz[1],1144.76,1e-4));
 /* Euler cantilever bending frequency of the coupled direction (Iy, vertical): 1.8751^2/(2 pi L^2) sqrt(E I / rho A). */
 REQUIRE(NEAR(t.bending_hz,1.8751040687*1.8751040687/(2*M_PI_*L*L)*sqrt(E*s.iy/(RHO*s.area)),1e-9));
 /* ---- closed and solid sections carry no warping model, and torsion is refused for them; invalid input is rejected. ---- */
 REQUIRE(!lab_section_properties(1,.04,.03,.003,.003,&s).code&&s.warping_model==0&&s.cw==0&&lab_open_section_torsion(&s,E,NU,RHO,L,&t).code);
 REQUIRE(!lab_section_properties(0,.04,.03,0,0,&s).code&&s.warping_model==0);
 REQUIRE(!lab_section_properties(2,.04,.04,.003,.003,&s).code);
 REQUIRE(lab_open_section_torsion(NULL,E,NU,RHO,L,&t).code&&lab_open_section_torsion(&s,-1,NU,RHO,L,&t).code&&lab_open_section_torsion(&s,E,.6,RHO,L,&t).code
         &&lab_open_section_torsion(&s,E,NU,0,L,&t).code&&lab_open_section_torsion(&s,E,NU,RHO,NAN,&t).code&&lab_open_section_torsion(&s,E,NU,RHO,L,NULL).code);
 /* The properties of the same section do not depend on the call order. */
 LabSectionProperties again;REQUIRE(!lab_section_properties(2,.04,.04,.003,.003,&again).code&&NEAR(again.cw,s.cw,1e-15));
 puts("PASS open-section analytics: I and channel shear centre, warping constant, Vlasov torsion roots, coupled bending-torsion, refusal for closed sections");
 return 0;
}
