#include "lab/nonlinear.h"
#include "internal.h"
#include <math.h>
#include <string.h>

/* Keast's positive 14-point degree-four tetra rule; weights normalized to V.
   Six edge midpoints and two four-point symmetric barycentric orbits. */
unsigned lab_nonlinear_quadrature(unsigned order,unsigned point,double l[4],double *weight){
    if(!l||!weight||(order!=1&&order!=2)||point>=(order==2?14u:1u))return 0;
    if(order==1){for(unsigned j=0;j<4;j++)l[j]=.25;*weight=1;return 1;}
    if(point<6){
        static const unsigned edges[6][2]={{0,1},{0,2},{0,3},{1,2},{1,3},{2,3}};
        for(unsigned j=0;j<4;j++)l[j]=0;
        l[edges[point][0]]=l[edges[point][1]]=.5;*weight=.019047619047619047619;
    }else{
        double a=point<10?.100526765225204467:.314372873493192196;
        for(unsigned j=0;j<4;j++)l[j]=a;
        l[(point-6)%4]=1-3*a;*weight=point<10?.088589824742980710:.132838746685590714;
    }
    return 14;
}
static double determinant(double f[3][3]){
    return f[0][0]*(f[1][1]*f[2][2]-f[1][2]*f[2][1])-f[0][1]*(f[1][0]*f[2][2]-f[1][2]*f[2][0])+f[0][2]*(f[1][0]*f[2][1]-f[1][1]*f[2][0]);
}
LabResult lab_nonlinear_element(const LabVec3 p[4],unsigned order,bool geometric,const double u[30],const LabConstitutiveProperties *properties,const LabMaterialState *old,LabNonlinearElement *out){
    if(!p||!u||!properties||!old||!out||(order!=1&&order!=2))return lab_result(LAB_INVALID,0,"invalid nonlinear element request");
    LabNonlinearElement r={.minimum_jacobian=INFINITY};unsigned nodes=order==2?10:4,points=order==2?14:1;
    for(unsigned i=0;i<3*nodes;i++)if(!isfinite(u[i]))return lab_result(LAB_INVALID,0,"nonfinite element displacement");
    /* Quadrature alone can miss a T10 corner fold. Check the reference vertices
       as well; neither set certifies every point of a distorted quadratic cell. */
    for(unsigned vertex=0;vertex<(order==2?4u:1u);vertex++){
        double l[4]={0},shape[10],gradient[10][3],volume,f[3][3]={{1,0,0},{0,1,0},{0,0,1}};l[vertex]=1;
        LabResult check=lab_fem_shape(p,order,l,shape,gradient,&volume);if(check.code)return check;
        for(unsigned a=0;a<nodes;a++)for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)f[i][j]+=u[3*a+i]*gradient[a][j];
        double jacobian=determinant(f);r.minimum_jacobian=fmin(r.minimum_jacobian,jacobian);
        if(!isfinite(jacobian)||jacobian<=1e-6)return lab_result(LAB_FEM_BAD_ELEMENT,0,"deformed tetra corner inverted or near zero");
    }
    for(unsigned q=0;q<points;q++){
        if(geometric&&properties[q].plastic)return lab_result(LAB_UNSUPPORTED_NONLINEAR_COMBINATION,0,"UNSUPPORTED_NONLINEAR_COMBINATION: finite-rotation J2 is not implemented");
        double l[4],weight,n[10],g[10][3],f[3][3]={{1,0,0},{0,1,0},{0,0,1}};
        lab_nonlinear_quadrature(order,q,l,&weight);
        LabResult status=lab_fem_shape(p,order,l,n,g,&r.volume);if(status.code)return status;
        weight*=r.volume;
        for(unsigned a=0;a<nodes;a++)for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)f[i][j]+=u[3*a+i]*g[a][j];
        double jacobian=determinant(f);r.minimum_jacobian=fmin(r.minimum_jacobian,jacobian);
        if(!isfinite(jacobian)||jacobian<=1e-6)return lab_result(LAB_FEM_BAD_ELEMENT,0,"deformed tetra Jacobian inverted or near zero");
        static const unsigned pair[6][2]={{0,0},{1,1},{2,2},{0,1},{1,2},{0,2}};
        double b[6][30]={{0}};
        for(unsigned c=0;c<6;c++){
            unsigned i=pair[c][0],j=pair[c][1];double e=0;
            if(geometric){for(unsigned k=0;k<3;k++)e+=f[k][i]*f[k][j];e=.5*(e-(i==j?1:0));}
            else e=.5*(f[i][j]+f[j][i])-(i==j?1:0);
            r.strain[q][c]=(i==j?1:2)*e;r.maximum_strain=fmax(r.maximum_strain,fabs(e));
            for(unsigned a=0;a<nodes;a++)for(unsigned k=0;k<3;k++){
                double fi=geometric?f[k][i]:(k==i?1:0),fj=geometric?f[k][j]:(k==j?1:0);
                b[c][3*a+k]=(i==j?1:2)*.5*(fi*g[a][j]+fj*g[a][i]);
            }
        }
        status=lab_material_trial(properties+q,r.strain[q],old+q,r.integration+q);if(status.code)return status;
        const LabMaterialTrial *material=r.integration+q;
        double stress[3][3]={{material->stress[0],material->stress[3],material->stress[5]},
            {material->stress[3],material->stress[1],material->stress[4]},
            {material->stress[5],material->stress[4],material->stress[2]}};
        for(unsigned c=0;c<6;c++){
            r.cauchy[q][c]=material->stress[c];
            if(geometric){double value=0;unsigned i=pair[c][0],j=pair[c][1];for(unsigned k=0;k<3;k++)for(unsigned m=0;m<3;m++)value+=f[i][k]*stress[k][m]*f[j][m];r.cauchy[q][c]=value/jacobian;}
        }
        double db[6][30]={{0}};
        for(unsigned c=0;c<6;c++)for(unsigned j=0;j<3*nodes;j++)for(unsigned d=0;d<6;d++)db[c][j]+=material->tangent[c][d]*b[d][j];
        for(unsigned i=0;i<3*nodes;i++){
            for(unsigned c=0;c<6;c++)r.force[i]+=weight*b[c][i]*material->stress[c];
            for(unsigned j=0;j<3*nodes;j++)for(unsigned c=0;c<6;c++)r.tangent[i][j]+=weight*b[c][i]*db[c][j];
        }
        if(geometric)for(unsigned a=0;a<nodes;a++)for(unsigned b0=0;b0<nodes;b0++){
            double value=0;for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)value+=g[a][i]*stress[i][j]*g[b0][j];
            for(unsigned k=0;k<3;k++)r.tangent[3*a+k][3*b0+k]+=weight*value;
        }
    }
    for(unsigned i=0;i<3*nodes;i++){
        if(!isfinite(r.force[i]))return lab_result(LAB_EVALUATION,0,"nonfinite nonlinear internal force");
        for(unsigned j=0;j<3*nodes;j++)if(!isfinite(r.tangent[i][j]))return lab_result(LAB_EVALUATION,0,"nonfinite nonlinear tangent");
    }
    *out=r;return lab_result(LAB_OK,0,"nonlinear element trial, reference geometry unchanged");
}
