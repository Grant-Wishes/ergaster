#include "reduced_fixture.h"
#include "lab/submodel.h"
#include "compute_test.h"
#include <string.h>
static double norm(LabVec3 p){return sqrt(lab_dot(p,p));}
static void prescribe_field(LabStructuralResult *r,unsigned field){
 for(size_t i=0;i<r->reduced->mesh.node_count;i++){
  LabVec3 p=r->reduced->mesh.nodes[i],u={0},theta={0};
  if(field==0){theta=(LabVec3){.02,-.03,.01};u=lab_add((LabVec3){.001,-.002,.003},lab_cross(theta,p));}
  else if(field==1)u=(LabVec3){.001*p.x,-.0003*p.y,-.0003*p.z};
  else{u=(LabVec3){.002*p.x+.001*p.y,-.003*p.y,.004*p.x-.002*p.y};theta=(LabVec3){.03*p.y,-.02*p.x,.01*p.x};}
  double *v=r->displacement+6*i;v[0]=u.x;v[1]=u.y;v[2]=u.z;v[3]=theta.x;v[4]=theta.y;v[5]=theta.z;
 }
}
static LabStructuralResult *closure_solve(ReducedFixture *f){LabStructuralResult *r=NULL;REQUIRE(!lab_structural_solve_compute(lab_project(f->editor),f->cad,f->study,NULL,NULL,test_compute_backend(),&r).code);REQUIRE(r);return r;}
static LabVec3 analytic(LabVec3 p,unsigned field,LabVec3 *theta){
 *theta=(LabVec3){0};
 if(field==0)return (LabVec3){.001,-.002,.003};
 if(field==1||field==2){*theta=(LabVec3){.02,-.03,.01};return lab_add(field==2?(LabVec3){.001,-.002,.003}:(LabVec3){0},lab_cross(*theta,p));}
 if(field==3)return (LabVec3){.001*p.x,-.0003*p.y,-.0003*p.z};
 if(field==4){theta->y=-.1*p.x;return (LabVec3){-.1*p.x*p.z,0,.05*p.x*p.x};}
 if(field==5)return (LabVec3){0,0,.001*p.x};
 theta->x=.1*p.x;return (LabVec3){0,-.1*p.x*p.z,.1*p.x*p.y};
}
static void junction_patches(void){
 double maximum=0,order_error=0;
 for(unsigned family=1;family<=3;family++){
  ReducedFixture f=reduced_fixture(2,family,.06,.012,.016,.002,.002,.003);reduced_bc(&f,0,0,63);reduced_load(&f,6,0,0,-1);LabStructuralResult *g=closure_solve(&f);
  double area=0,iy=0;for(size_t i=0;i<g->reduced->mesh.element_count;i++){const LabReducedElement *e=g->reduced->mesh.elements+i;double a=lab_reduced_point(&g->reduced->mesh,e,0).z,b=lab_reduced_point(&g->reduced->mesh,e,3).z;area+=e->measure*e->thickness/.06;iy+=e->measure*e->thickness/.06*((a*a+a*b+b*b)/3+e->thickness*e->thickness/12*e->frame[2].z*e->frame[2].z);}
  LabSectionProperties physical;REQUIRE(!lab_section_properties(family,.012,.016,.002,.002,&physical).code);printf("family %u shell/native area %.12g / %.12g m2; shell/native Iy %.12g / %.12g m4 (dimensional model difference, not transfer error)\n",family,area,physical.area,iy,physical.iy);
  double y=family==1?.005:family==2?0:-.005;
  for(unsigned field=0;field<7;field++){
   for(size_t i=0;i<g->reduced->mesh.node_count;i++){LabVec3 theta,u=analytic(g->reduced->mesh.nodes[i],field,&theta);double *v=g->displacement+6*i;v[0]=u.x;v[1]=u.y;v[2]=u.z;v[3]=theta.x;v[4]=theta.y;v[5]=theta.z;}
   for(int a=-1;a<=1;a++)for(int b=-1;b<=1;b++){
    LabVec3 point={.03,y+a*.0004,.007+b*.0004},theta,exact=analytic(point,field,&theta),mapped;
    REQUIRE(!lab_submodel_map_point(g,f.region,point,1e-8,&mapped,NULL).code);double error=norm(lab_sub(mapped,exact));maximum=fmax(maximum,error);REQUIRE(error<1e-14);
    LabReducedMesh *m=&g->reduced->mesh;for(size_t i=0;i<m->element_count/2;i++){LabReducedElement e=m->elements[i];m->elements[i]=m->elements[m->element_count-1-i];m->elements[m->element_count-1-i]=e;}
    LabVec3 reordered;REQUIRE(!lab_submodel_map_point(g,f.region,point,1e-8,&reordered,NULL).code);order_error=fmax(order_error,norm(lab_sub(mapped,reordered)));REQUIRE(order_error<1e-14);
   }
  }
  if(family==2){
   /* Non-affine opposite flange jets must retain a nonzero fit residual. */
   for(size_t i=0;i<g->reduced->mesh.node_count;i++){double *v=g->displacement+6*i;memset(v,0,6*sizeof(double));v[1]=.001*fabs(g->reduced->mesh.nodes[i].y);}
   LabJunctionEvidence evidence;LabVec3 projected;REQUIRE(!lab_submodel_junction(g,f.region,(LabVec3){.03,.0004,.0074},(LabVec3){0},&projected,&evidence).code);REQUIRE(evidence.incident_branches==3&&evidence.projection_residual>1e-4);printf("incompatible I flange gradient fit residual %.12g (retained, not certified)\n",evidence.projection_residual);
   /* Coincident geometry without shared source DOFs must be rejected. */
   LabReducedMesh *m=&g->reduced->mesh;size_t n=m->node_count;LabVec3 *nodes=realloc(m->nodes,(n+1)*sizeof *nodes);double *u=realloc(g->displacement,6*(n+1)*sizeof *u);REQUIRE(nodes&&u);m->nodes=nodes;g->displacement=u;
   bool changed=false;for(size_t i=0;i<m->element_count&&!changed;i++)if(m->elements[i].wall==1)for(unsigned k=0;k<4&&!changed;k++){uint32_t old=m->elements[i].node[k];LabVec3 p=m->nodes[old];if(fabs(p.x-.03)<1e-12&&fabs(p.y)<1e-12&&fabs(p.z-.007)<1e-12&&(k==0||k==3)){m->nodes[n]=p;memcpy(u+6*n,u+6*old,6*sizeof(double));m->node_count=n+1;m->elements[i].node[k]=(uint32_t)n;LabResult status=lab_submodel_junction(g,f.region,(LabVec3){.03,.0004,.0074},(LabVec3){0},&projected,&evidence);REQUIRE(status.code==LAB_CONFLICT&&strstr(status.message,"do not share DOFs"));m->elements[i].node[k]=old;changed=true;}}
   REQUIRE(changed);REQUIRE(lab_submodel_junction(NULL,f.region,(LabVec3){0},(LabVec3){0},&projected,&evidence).code==LAB_INVALID);
  }
  lab_structural_result_destroy(g);reduced_free(&f);
 }
 printf("Box/I/Channel junction patch fields: translation, rotation, combined, membrane, bending, shear, torsion-like; max error %.12g m; order error %.12g m\n",maximum,order_error);
}
int main(void){
 junction_patches();
 ReducedFixture f=reduced_fixture(2,1,.06,.012,.016,.002,.002,.006);reduced_bc(&f,0,0,63);reduced_load(&f,6,1,0,0);LabStructuralResult *g=closure_solve(&f);
 prescribe_field(g,0);double worst=0,jump=0;bool junction=false;LabVec3 mapped,point={.03,.0055,.0075},rotation={.02,-.03,.01};
 REQUIRE(!lab_submodel_map_diagnostic(g,f.region,point,1e-8,&mapped,NULL,&jump,&junction).code);worst=norm(lab_sub(mapped,lab_add((LabVec3){.001,-.002,.003},lab_cross(rotation,point))));REQUIRE(junction&&worst<1e-14&&jump<1e-14);
 /* Four noncoplanar points reconstruct a zero-strain rigid field, including a corner. */
 LabVec3 p[4]={{.029,.0052,.0072},{.031,.0052,.0072},{.029,.0058,.0072},{.029,.0052,.0078}};double u[12],n[10],grad[10][3],volume,l[4]={.25,.25,.25,.25};
 for(unsigned i=0;i<4;i++){REQUIRE(!lab_submodel_map_point(g,f.region,p[i],1e-8,&mapped,NULL).code);u[3*i]=mapped.x;u[3*i+1]=mapped.y;u[3*i+2]=mapped.z;}
 REQUIRE(!lab_fem_shape(p,1,l,n,grad,&volume).code);double strain=0;for(unsigned a=0;a<3;a++)for(unsigned b=0;b<3;b++){double e=0;for(unsigned i=0;i<4;i++)e+=.5*(u[3*i+a]*grad[i][b]+u[3*i+b]*grad[i][a]);strain=fmax(strain,fabs(e));}REQUIRE(strain<1e-12);printf("rigid corner mapping error %.12g m; strain %.12g; competing-wall difference %.12g m\n",worst,strain,jump);
 /* Preserve the original competing-wall mismatch, but remove the imposed jump. */
 prescribe_field(g,1);REQUIRE(!lab_submodel_map_diagnostic(g,f.region,point,1e-8,&mapped,NULL,&jump,&junction).code);double expected=sqrt(2.)*.0003*.0005;REQUIRE(junction&&fabs(jump/expected-1)<1e-8);
 LabVec3 left,right;REQUIRE(!lab_submodel_map_point(g,f.region,lab_add(point,(LabVec3){0,-1e-10,1e-10}),1e-8,&left,NULL).code);REQUIRE(!lab_submodel_map_point(g,f.region,lab_add(point,(LabVec3){0,1e-10,-1e-10}),1e-8,&right,NULL).code);double discontinuity=norm(lab_sub(left,right));REQUIRE(discontinuity<1e-12);printf("uniform axial Poisson field: competing-wall difference %.12g m; one-sided jump %.12g m; exact %.12g m; JUNCTION_PROJECTED\n",jump,discontinuity,expected);
 LabVec3 exact_membrane={.001*point.x,-.0003*point.y,-.0003*point.z};REQUIRE(norm(lab_sub(mapped,exact_membrane))<1e-14);
 LabVec3 before=mapped;LabReducedMesh *mesh=&g->reduced->mesh;for(size_t i=0;i<mesh->element_count/2;i++){LabReducedElement temp=mesh->elements[i];mesh->elements[i]=mesh->elements[mesh->element_count-1-i];mesh->elements[mesh->element_count-1-i]=temp;}
 REQUIRE(!lab_submodel_map_point(g,f.region,point,1e-8,&mapped,NULL).code);REQUIRE(norm(lab_sub(before,mapped))<1e-14);
 LabSubmodelEvidence ev={.balanced=true,.junction_nodes=1,.maximum_mapping_disagreement=jump};REQUIRE(!strcmp(lab_submodel_diagnostic_status(&ev),"JUNCTION_MAPPING_UNVERIFIED"));ev.balanced=false;REQUIRE(!strcmp(lab_submodel_diagnostic_status(&ev),"TRANSFER_EQUILIBRIUM_FAILED"));ev.balanced=true;ev.junction_nodes=0;ev.cut_zone_fraction[0]=.1;REQUIRE(!strcmp(lab_submodel_diagnostic_status(&ev),"CUT_LOCATION_SENSITIVE"));
 lab_structural_result_destroy(g);reduced_free(&f);
 f=reduced_fixture(2,0,.06,.01,.004,0,0,.006);reduced_bc(&f,0,0,63);reduced_load(&f,6,0,0,-1);g=closure_solve(&f);prescribe_field(g,2);
 for(int side=-1;side<=1;side++){
  point=(LabVec3){.027,.001,side*.002};LabVec3 mid={.002*point.x+.001*point.y,-.003*point.y,.004*point.x-.002*point.y},theta={.03*point.y,-.02*point.x,.01*point.x};LabVec3 exact=lab_add(mid,lab_cross(theta,(LabVec3){0,0,point.z}));REQUIRE(!lab_submodel_map_point(g,f.region,point,1e-8,&mapped,NULL).code);REQUIRE(norm(lab_sub(mapped,exact))<1e-14);
 }puts("flat translation/bending/combined through-thickness kinematics: PASS");lab_structural_result_destroy(g);reduced_free(&f);puts("Phase 23 closure diagnostics: PASS (original disagreement retained; compatible corner trace)");return 0;
}
