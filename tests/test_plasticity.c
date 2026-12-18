#include "lab/nonlinear.h"
#include "lab/platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"plasticity:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabMaterialTrial trial(const LabConstitutiveProperties *p,const double e[6],const LabMaterialState *old){
    LabMaterialTrial r;LabResult status=lab_material_trial(p,e,old,&r);if(status.code)fprintf(stderr,"%s\n",status.message);CHECK(!status.code);return r;
}
static void tables(void){
    LabPropertyPoint points[]={{200,1e-5},{300,2e-5},{500,3e-5}};
    LabPropertyTable table={points,3,LAB_PROPERTY_REJECT};double v=42;bool clamp=true;
    CHECK(!lab_property_value(&table,400,&v,&clamp).code&&fabs(v-2.5e-5)<1e-19&&!clamp);
    CHECK(!lab_property_integral(&table,200,500,&v,&clamp).code&&fabs(v-.0065)<1e-16);
    CHECK(!lab_property_integral(&table,500,200,&v,&clamp).code&&fabs(v+.0065)<1e-16);
    CHECK(lab_property_value(&table,600,&v,&clamp).code==LAB_FEM_INVALID_MATERIAL);
    table.range=LAB_PROPERTY_CLAMP;
    CHECK(!lab_property_integral(&table,100,600,&v,&clamp).code&&fabs(v-.0105)<1e-16&&clamp);
    points[1].temperature=200;CHECK(lab_property_validate(&table).code);points[1].temperature=300;
    points[1].value=NAN;CHECK(lab_property_validate(&table).code);points[1].value=2e-5;
    table.count=LAB_PROPERTY_TABLE_LIMIT+1;CHECK(lab_property_validate(&table).code);
}
static void uniaxial(double hardening){
    LabConstitutiveProperties p={.young=200e9,.poisson=.3,.yield=250e6,.hardening=hardening,.plastic=true,.plastic_limit=.2};
    LabMaterialState old={0};double worst=0;
    for(unsigned step=0;step<=40;step++){
        double axial=.01*step/40,ep=fmax(0,(p.young*axial-p.yield)/(p.young+hardening)),stress=p.young*(axial-ep);
        double e[6]={axial,-p.poisson*stress/p.young-.5*ep,-p.poisson*stress/p.young-.5*ep,0,0,0};
        LabMaterialState saved=old;LabMaterialTrial r=trial(&p,e,&old);
        CHECK(!memcmp(&saved,&old,sizeof old));
        worst=fmax(worst,fabs(r.stress[0]-stress)/p.yield);
        CHECK(fabs(r.stress[1])/p.yield<1e-12&&fabs(r.stress[2])/p.yield<1e-12);
        CHECK(fabs(r.state.equivalent_plastic_strain-ep)<1e-14);
        CHECK(r.consistency_residual/p.yield<1e-13);old=r.state;
    }
    double plastic=old.equivalent_plastic_strain,yield=p.yield+hardening*plastic;
    for(unsigned step=1;step<=20;step++){
        double stress=yield*(1-step/20.),axial=plastic+stress/p.young;
        double e[6]={axial,-.5*plastic-p.poisson*stress/p.young,-.5*plastic-p.poisson*stress/p.young,0,0,0};
        LabMaterialTrial r=trial(&p,e,&old);worst=fmax(worst,fabs(r.stress[0]-stress)/p.yield);
        CHECK(fabs(r.state.equivalent_plastic_strain-plastic)<1e-14);old=r.state;
    }
    CHECK(worst<1e-12&&plastic>0);
    CHECK(fabs(old.dissipation-p.yield*plastic)/fmax(1,old.dissipation)<1e-13);
    CHECK(fabs(old.plastic_work-(p.yield*plastic+.5*hardening*plastic*plastic))/old.plastic_work<1e-13);
    printf("J2 uniaxial H=%.6g Pa: elastic/yield/hardening/unload max normalized error %.9g; permanent strain %.9g\n",hardening,worst,plastic);
}
static void multiaxial_tangent(void){
    LabConstitutiveProperties p={.young=210e9,.poisson=.29,.yield=300e6,.hardening=2e9,.plastic=true};
    LabMaterialState old={0};double worst=0,consistency=0;
    for(unsigned step=0;step<30;step++){
        double e[6]={.002+.0002*step,-.001+.0001*sin(step),.0003*cos(step),.006*sin(.3+step*.2),.002*cos(step*.3),-.003*cos(step*.1)};
        LabMaterialTrial r=trial(&p,e,&old);consistency=fmax(consistency,r.consistency_residual/p.yield);
        for(unsigned j=0;j<6;j++){
            double plus[6],minus[6];memcpy(plus,e,sizeof e);memcpy(minus,e,sizeof e);plus[j]+=1e-8;minus[j]-=1e-8;
            LabMaterialTrial a=trial(&p,plus,&old),b=trial(&p,minus,&old);
            for(unsigned i=0;i<6;i++){
                double fd=(a.stress[i]-b.stress[i])/2e-8;
                worst=fmax(worst,fabs(fd-r.tangent[i][j])/p.young);
                CHECK(fabs(r.tangent[i][j]-r.tangent[j][i])/p.young<1e-14);
            }
        }
        old=r.state;
    }
    CHECK(worst<1e-8&&consistency<1e-12);
    printf("J2 multiaxial: tangent FD / E error %.9g; consistency / yield %.9g\n",worst,consistency);
    LabMaterialTrial sentinel;memset(&sentinel,0x5a,sizeof sentinel);LabMaterialTrial output=sentinel;
    double invalid[6]={NAN};LabMaterialState saved=old;
    CHECK(lab_material_trial(&p,invalid,&old,&output).code&& !memcmp(&output,&sentinel,sizeof output)&&!memcmp(&old,&saved,sizeof old));
    p.yield=-1;double zero[6]={0};CHECK(lab_material_trial(&p,zero,&old,&output).code);
}
static void thermal(void){
    LabConstitutiveProperties p={.young=200e9,.poisson=.3,.thermal_strain=.001};LabMaterialState old={0};
    double free_strain[6]={.001,.001,.001};LabMaterialTrial r=trial(&p,free_strain,&old);CHECK(r.elastic_energy==0);
    double zero[6]={0};r=trial(&p,zero,&old);CHECK(fabs(r.stress[0]+p.young*.001/(1-2*p.poisson))<1e-6);
    p.plastic=true;p.thermal_strain=0;p.yield=300e6;
    double shear[6]={0,0,0,.01,0,0};r=trial(&p,shear,&old);double cold=r.equivalent_stress;
    p.young=150e9;p.yield=150e6;r=trial(&p,shear,&old);CHECK(fabs(cold-300e6)<1e-6&&fabs(r.equivalent_stress-150e6)<1e-6);
}
static void element(void){
    LabVec3 p[10]={{0,0,0},{2,0,0},{0,3,0},{0,0,4}};
    const unsigned edges[6][2]={{0,1},{1,2},{0,2},{0,3},{1,3},{2,3}};
    for(unsigned i=0;i<6;i++)p[4+i]=lab_mul(lab_add(p[edges[i][0]],p[edges[i][1]]),.5);
    LabConstitutiveProperties properties[14];LabMaterialState old[14]={0};
    for(unsigned i=0;i<14;i++)properties[i]=(LabConstitutiveProperties){.young=200e9,.poisson=.3};
    for(unsigned order=1;order<=2;order++){
        unsigned nodes=order==2?10:4;double u[30]={0};LabNonlinearElement r;
        for(unsigned i=0;i<nodes;i++){
            double x=p[i].x,y=p[i].y;
            u[3*i]=cos(1.2)*x-sin(1.2)*y-x+.12;
            u[3*i+1]=sin(1.2)*x+cos(1.2)*y-y-.3;u[3*i+2]=.7;
        }
        CHECK(!lab_nonlinear_element(p,order,true,u,properties,old,&r).code);
        CHECK(r.maximum_strain<2e-15&&fabs(r.minimum_jacobian-1)<2e-15);
        printf("T%u rigid rotation strain %.9g / Jacobian %.9g\n",nodes,r.maximum_strain,r.minimum_jacobian);
        for(unsigned i=0;i<nodes*3;i++)u[i]=.02*sin(i*.7);
        CHECK(!lab_nonlinear_element(p,order,true,u,properties,old,&r).code);
        double worst=0;
        for(unsigned j=0;j<nodes*3;j++){
            double plus[30],minus[30];memcpy(plus,u,sizeof u);memcpy(minus,u,sizeof u);plus[j]+=1e-6;minus[j]-=1e-6;
            LabNonlinearElement a,b;CHECK(!lab_nonlinear_element(p,order,true,plus,properties,old,&a).code);CHECK(!lab_nonlinear_element(p,order,true,minus,properties,old,&b).code);
            for(unsigned i=0;i<nodes*3;i++)worst=fmax(worst,fabs((a.force[i]-b.force[i])/2e-6-r.tangent[i][j])/properties[0].young);
        }
        CHECK(worst<2e-9);printf("T%u total Lagrangian tangent FD/E %.9g\n",nodes,worst);
        memset(u,0,sizeof u);CHECK(!lab_nonlinear_element(p,order,true,u,properties,old,&r).code);
        double k[30][30]={{0}},thermal[30],mass[10][10];
        if(order==2)CHECK(!lab_fem_quadratic_element(p,properties[0].young,.3,k,thermal,mass).code);
        else {double b[6][12],small[12][12],volume;CHECK(!lab_fem_element(p,properties[0].young,.3,b,small,&volume).code);for(unsigned i=0;i<12;i++)for(unsigned j=0;j<12;j++)k[i][j]=small[i][j];}
        worst=0;for(unsigned i=0;i<3*nodes;i++)for(unsigned j=0;j<3*nodes;j++)worst=fmax(worst,fabs(r.tangent[i][j]-k[i][j])/properties[0].young);
        CHECK(worst<1e-14);printf("T%u zero-load linear tangent delta/E %.9g\n",nodes,worst);
        for(unsigned i=0;i<nodes;i++)u[3*i]=-2*p[i].x;
        CHECK(lab_nonlinear_element(p,order,true,u,properties,old,&r).code==LAB_FEM_BAD_ELEMENT);
        memset(u,0,sizeof u);properties[0].plastic=true;properties[0].yield=250e6;
        CHECK(lab_nonlinear_element(p,order,true,u,properties,old,&r).code);properties[0].plastic=false;
        if(order==2){memset(u,0,sizeof u);u[12]=-.6;CHECK(lab_nonlinear_element(p,order,true,u,properties,old,&r).code==LAB_FEM_BAD_ELEMENT);}
    }
}
int main(int argc,char **argv){(void)argv;if(argc>1){LabConstitutiveProperties p={.young=200e9,.poisson=.3,.yield=250e6,.hardening=3e9,.plastic_limit=.1,.plastic=true};LabMaterialState old={0};double checksum=0,start=lab_monotonic_seconds();for(unsigned i=0;i<1000000;i++){double strain[6]={.003,.001,-.002,.004*(i%17)/16.,.002,-.001};LabMaterialTrial trial;CHECK(!lab_material_trial(&p,strain,&old,&trial).code);checksum+=trial.state.equivalent_plastic_strain;}double seconds=lab_monotonic_seconds()-start;printf("J2 material 1000000 updates: %.9g s, %.9g ns/update, checksum %.9g\n",seconds,seconds*1000,checksum);return 0;}element();tables();uniaxial(0);uniaxial(3e9);multiaxial_tangent();thermal();puts("constitutive and property tables: PASS");}
