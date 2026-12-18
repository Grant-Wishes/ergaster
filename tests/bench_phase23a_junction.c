/* Bounded diagnostic, not a certification test. Reuses the exact Phase 23 fixture.
   All forces are N, moments Nm, coordinates m. No production field is changed.
   Usage: FAMILY CASE CUT GLOBAL_H LOCAL_H WIDTH HEIGHT WEB FLANGE NU ANALYTIC
   FAMILY: 2 I / 3 Channel; CASE: 0 pure My / 1 Fz + My; ANALYTIC: 0 solved,
   1 manufactured pure bending (nu=0 only, NOT a global equilibrium solution).
   Cuts must coincide with unloaded shell rows, >12 mm and <60 mm.
   --full-channel H runs one matched full-solid reference, with no local sweep. */
#define main phase23_reference_main
#include "bench_phase23_submodel.c"
#undef main
#include "../src/structural/reduced_internal.h"
static void vector(LabVec3 v){printf("[%.17g,%.17g,%.17g]",v.x,v.y,v.z);}
static void resultant(LabResultant v){printf("{\"F\":");vector(v.force);printf(",\"M\":");vector(v.moment);printf("}");}
static LabResultant plus(LabResultant a,LabResultant b){return (LabResultant){lab_add(a.force,b.force),lab_add(a.moment,b.moment)};}
static LabResultant moved(LabResultant a,LabVec3 from,LabVec3 to){a.moment=lab_add(a.moment,lab_cross(lab_sub(from,to),a.force));return a;}
static unsigned owner(double z,double height,double flange){return z<=-height/2+flange+1e-12?0:z>=height/2-flange-1e-12?2:1;}
static LabResultant shell_actions(const LabStructuralResult *g,double cut,LabVec3 ref,LabResultant wall[3],LabVec3 *couple,double geom[5]){
 const LabReducedMesh *m=&g->reduced->mesh;const LabProject *p=lab_project(g->definition);LabResultant total={0};memset(wall,0,3*sizeof *wall);*couple=(LabVec3){0};memset(geom,0,5*sizeof *geom);
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;if(fabs(m->nodes[e->node[1]].x-cut)>1e-10)continue;
  const LabStructuralRegion *reg=lab_structural_region(p,e->region);const LabStructuralMaterial *mat=lab_structural_material(p,reg->material);
  LabVec3 pt[4],frame[3];double k[576],mass[576],u[24];for(unsigned n=0;n<4;n++){pt[n]=m->nodes[e->node[n]];memcpy(u+6*n,g->displacement+6*e->node[n],6*sizeof(double));}
  REQUIRE(!lab_reduced_shell_element(m,e,mat->young,mat->poisson,7800,k,mass).code);memcpy(frame,e->frame,sizeof frame);
  LabVec3 p0=lab_reduced_point(m,e,0),p3=lab_reduced_point(m,e,3);double width=norm(lab_sub(p3,p0)),area=width*e->thickness;LabVec3 center=lab_mul(lab_add(p0,p3),.5);
  geom[0]+=area;geom[1]+=area*center.y;geom[2]+=area*center.z;geom[3]+=area*(center.z*center.z+pow(width*frame[1].z,2)/12+pow(e->thickness*frame[2].z,2)/12);geom[4]+=area*(center.y*center.y+pow(width*frame[1].y,2)/12+pow(e->thickness*frame[2].y,2)/12);
  for(unsigned n=1;n<=2;n++){
   double q[6]={0};for(unsigned c=0;c<6;c++)for(unsigned j=0;j<24;j++)q[c]+=k[(6*n+c)*24+j]*u[j];
   LabVec3 force={q[0],q[1],q[2]},moment={q[3],q[4],q[5]};LabResultant v={force,lab_add(moment,lab_cross(lab_sub(pt[n],ref),force))};wall[e->wall]=plus(wall[e->wall],v);total=plus(total,v);*couple=lab_add(*couple,moment);
  }
 }
 return total;
}
static LabResultant weak_solid(const LabStructuralResult *r,const unsigned char *selected,LabVec3 ref){
 LabResultant out={0};const LabProject *p=lab_project(r->definition);
 for(size_t i=0;i<r->mesh.element_count;i++){
  const LabFemTet *e=r->mesh.elements+i;bool any=false;for(unsigned n=0;n<10;n++)any=any||selected[e->node[n]];if(!any)continue;
  LabVec3 pt[4];for(unsigned n=0;n<4;n++)pt[n]=r->mesh.nodes[e->node[n]];const LabStructuralRegion *reg=lab_structural_region(p,e->region);const LabStructuralMaterial *mat=lab_structural_material(p,reg->material);double k[30][30],thermal[30],mass[10][10];REQUIRE(!lab_fem_quadratic_element(pt,mat->young,mat->poisson,k,thermal,mass).code);
  for(unsigned n=0;n<10;n++)if(selected[e->node[n]]){double f[3]={0};for(unsigned a=0;a<3;a++)for(unsigned b=0;b<30;b++)f[a]+=k[3*n+a][b]*r->displacement[3*e->node[b/3]+b%3];LabVec3 force={f[0],f[1],f[2]};out.force=lab_add(out.force,force);out.moment=lab_add(out.moment,lab_cross(lab_sub(r->mesh.nodes[e->node[n]],ref),force));}
 }
 return out;
}
typedef struct {uint32_t v[3];} Face;
static int face_compare(const void *a,const void *b){const Face *x=a,*y=b;for(unsigned i=0;i<3;i++)if(x->v[i]!=y->v[i])return x->v[i]<y->v[i]?-1:1;return 0;}
static void inspect(const LabStructuralResult *g,const LabStructuralResult *r,double cut,double width,double height,double web,double flange,double gh,unsigned analytic,unsigned family){
 unsigned char *selected=calloc(r->mesh.node_count,1);Face *faces=calloc(r->mesh.facet_count,sizeof *faces);REQUIRE(selected&&faces);size_t nf=0,visits=0,nodes=0;LabVec3 ref={0},center={0};double area=0,iy=0,iz=0,axial_first=0;LabResultant raw={0},raw_wall[3]={0};
 for(size_t i=0;i<r->mesh.facet_count;i++){
  const LabFemFacet *f=r->mesh.facets+i;if(f->reference.role!=LAB_SURFACE_END)continue;
  for(unsigned j=0;j<6;j++){selected[f->node[j]]=1;visits++;}for(unsigned j=0;j<3;j++)faces[nf].v[j]=f->node[j];for(unsigned a=0;a<3;a++)for(unsigned b=a+1;b<3;b++)if(faces[nf].v[b]<faces[nf].v[a]){uint32_t swap=faces[nf].v[a];faces[nf].v[a]=faces[nf].v[b];faces[nf].v[b]=swap;}nf++;
 }
 for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i]){ref=lab_add(ref,r->mesh.nodes[i]);nodes++;}
 REQUIRE(nodes);ref=lab_mul(ref,1./nodes);qsort(faces,nf,sizeof *faces,face_compare);size_t duplicate=0;for(size_t i=1;i<nf;i++)duplicate+=!face_compare(faces+i-1,faces+i);REQUIRE(!duplicate);
 for(size_t i=0;i<r->mesh.facet_count;i++){
  const LabFemFacet *f=r->mesh.facets+i;if(f->reference.role!=LAB_SURFACE_END)continue;const LabFemTet *t=r->mesh.elements+f->element;LabVec3 pt[4];for(unsigned n=0;n<4;n++)pt[n]=r->mesh.nodes[t->node[n]];
  double a=.5*norm(lab_cross(lab_sub(r->mesh.nodes[f->node[1]],r->mesh.nodes[f->node[0]]),lab_sub(r->mesh.nodes[f->node[2]],r->mesh.nodes[f->node[0]])));const LabStructuralRegion *reg=lab_structural_region(lab_project(r->definition),t->region);const LabStructuralMaterial *mat=lab_structural_material(lab_project(r->definition),reg->material);double d[6][6];REQUIRE(!lab_fem_constitutive(mat->young,mat->poisson,d).code);
  for(unsigned q=0;q<3;q++){
   double l[4]={0},n[10],grad[10][3],volume;LabVec3 x={0};for(unsigned j=0;j<3;j++){double v=j==q?2./3:1./6;x=lab_add(x,lab_mul(r->mesh.nodes[f->node[j]],v));unsigned k=0;while(k<4&&t->node[k]!=f->node[j])k++;REQUIRE(k<4);l[k]=v;}REQUIRE(!lab_fem_shape(pt,2,l,n,grad,&volume).code);
   double eps[6]={0},sigma[6]={0},ux=0;for(unsigned j=0;j<10;j++){const double *u=r->displacement+3*t->node[j];ux+=n[j]*u[0];eps[0]+=grad[j][0]*u[0];eps[1]+=grad[j][1]*u[1];eps[2]+=grad[j][2]*u[2];eps[3]+=grad[j][1]*u[0]+grad[j][0]*u[1];eps[4]+=grad[j][2]*u[1]+grad[j][1]*u[2];eps[5]+=grad[j][2]*u[0]+grad[j][0]*u[2];}for(unsigned j=0;j<6;j++)for(unsigned k=0;k<6;k++)sigma[j]+=d[j][k]*eps[k];
   LabVec3 force=lab_mul((LabVec3){sigma[0],sigma[3],sigma[5]},a/3);LabResultant v={force,lab_cross(lab_sub(x,ref),force)};raw=plus(raw,v);unsigned w=owner(x.z,height,flange);raw_wall[w]=plus(raw_wall[w],v);area+=a/3;center=lab_add(center,lab_mul(x,a/3));iy+=a/3*x.z*x.z;iz+=a/3*x.y*x.y;axial_first+=a/3*ux*x.z;
  }
 }
 center=lab_mul(center,1/area);LabResultant reaction=lab_resultant(r->mesh.nodes,r->mesh.node_count,3,r->reaction,selected,ref),applied=lab_resultant(r->mesh.nodes,r->mesh.node_count,3,r->force,selected,ref),local=plus(reaction,applied),weak=weak_solid(r,selected,ref),wall[3],owned[3]={0};LabVec3 couple;double geom[5];LabResultant shell=shell_actions(g,cut,ref,wall,&couple,geom);REQUIRE(norm(lab_sub(shell.moment,r->submodel->global_interface[1].moment))<1e-10);
 for(size_t i=0;i<r->mesh.node_count;i++)if(selected[i]){LabVec3 f={r->reaction[3*i]+r->force[3*i],r->reaction[3*i+1]+r->force[3*i+1],r->reaction[3*i+2]+r->force[3*i+2]};unsigned w=owner(r->mesh.nodes[i].z,height,flange);owned[w]=plus(owned[w],(LabResultant){f,lab_cross(lab_sub(r->mesh.nodes[i],ref),f)});}
 LabVec3 target={cut+.005,.001,-.002};LabResultant shifted=plus(lab_resultant(r->mesh.nodes,r->mesh.node_count,3,r->reaction,selected,target),lab_resultant(r->mesh.nodes,r->mesh.node_count,3,r->force,selected,target)),pw[3];LabVec3 pc;double pg[5];LabResultant ss=shell_actions(g,cut,target,pw,&pc,pg);double solid_shift=norm(lab_sub(shifted.moment,moved(local,ref,target).moment)),shell_shift=norm(lab_sub(ss.moment,moved(shell,ref,target).moment));REQUIRE(solid_shift<1e-10&&shell_shift<1e-10);REQUIRE(norm(lab_sub(weak.force,local.force))<1e-6&&norm(lab_sub(weak.moment,local.moment))<1e-8);
 printf(",\"reference\":");vector(ref);printf(",\"solid_area_centroid\":");vector(center);printf(",\"geometry\":{\"width\":%.17g,\"height\":%.17g,\"flange\":%.17g,\"shell_A\":%.17g,\"shell_cy\":%.17g,\"shell_cz\":%.17g,\"shell_Iy_origin\":%.17g,\"shell_Iz_origin\":%.17g,\"solid_A\":%.17g,\"solid_Iy_origin\":%.17g,\"solid_Iz_origin\":%.17g,\"cut_axial_rotation_fit\":%.17g}",width,height,flange,geom[0],geom[1]/geom[0],geom[2]/geom[0],geom[3],geom[4],area,iy,iz,axial_first/iy);
 printf(",\"shell\":");resultant(shell);printf(",\"shell_nodal_couple\":");vector(couple);printf(",\"shell_walls\":[");for(unsigned w=0;w<3;w++){if(w)printf(",");resultant(wall[w]);}printf("],\"solid\":");resultant(local);printf(",\"solid_reaction\":");resultant(reaction);printf(",\"solid_applied\":");resultant(applied);printf(",\"solid_owned_nodes\":[");for(unsigned w=0;w<3;w++){if(w)printf(",");resultant(owned[w]);}printf("],\"solid_raw_stress_integral\":");resultant(raw);printf(",\"solid_raw_stress_walls\":[");for(unsigned w=0;w<3;w++){if(w)printf(",");resultant(raw_wall[w]);}printf("],\"solid_element_actions\":");resultant(weak);
 printf(",\"delta\":");resultant((LabResultant){lab_sub(local.force,shell.force),lab_sub(local.moment,shell.moment)});printf(",\"moment_error\":%.17g,\"force_error\":%.17g,\"relative_to_force_norm\":%.17g,\"shell_shift_error\":%.17g,\"solid_shift_error\":%.17g,\"unique_cut_nodes\":%zu,\"facet_node_visits\":%zu,\"cut_facets\":%zu,\"duplicate_cut_facets\":%zu,\"dofs\":%zu,\"raw_peak\":%.17g,\"energy\":%.17g",r->submodel->moment_discrepancy[1],r->submodel->force_discrepancy[1],norm(lab_sub(local.force,shell.force))/fmax(norm(shell.force),1),shell_shift,solid_shift,nodes,visits,nf,duplicate,r->diagnostics.dofs,r->diagnostics.maximum_stress,r->diagnostics.strain_energy);
 LabVec3 path_a={.012,.002,height/2-flange},path_b={.012,.002,height/2};LabStressLinearization path;REQUIRE(!lab_structural_linearize(r,path_a,path_b,64,&path).code);LabVec3 probe=sample_u(r,lab_mul(lab_add(path_a,path_b),.5));
 printf(",\"selected_stress\":%.17g,\"selected_u\":",path.linearized_vm);vector(probe);printf(",\"projection_residual\":%.17g,\"projection_correction_m\":%.17g,\"interface_half_work_J\":%.17g",r->submodel->maximum_projection_residual,r->submodel->maximum_projection_correction,r->submodel->interface_work[1]);
 if(analytic){
  /* nu=0, u_x=k*x*z, u_z=-k*x*x/2, theta_y=k*x. Q4 web
     membrane shear is k*(x-x_center). Its drilling residual is half
     that shear; the explicit drilling penalty is 1e-3 G. Thus its
     excess effective Iy is A_web*hx^2/24*(1+1e-3/4). A_web uses
     physical clear height for the offset I representation (Phase 23B).
     The manufactured parent is NOT a global equilibrium solution. */
  double hx=.06/ceil(.06/gh),native_iy=(width*pow(height,3)-(width-web)*pow(height-2*flange,3))/12;
  double shear_iy=web*(height-(family==2?2:1)*flange)*hx*hx/24,drill_iy=shear_iy*1e-3/4,predicted=(geom[3]+shear_iy+drill_iy)/native_iy;
  REQUIRE(fabs(shell.moment.y-predicted)<1e-9);REQUIRE(fabs(local.moment.y-1)<1e-7);
  printf(",\"analytic_shell_My\":%.17g,\"analytic_solid_My\":1,\"analytic_shell_residual\":%.17g,\"analytic_solid_residual\":%.17g,\"web_parasitic_shear_Iy\":%.17g,\"web_drilling_Iy\":%.17g",predicted,shell.moment.y-predicted,local.moment.y-1,shear_iy,drill_iy);
 }
 free(selected);free(faces);
}
int main(int argc,char **argv){
 if(argc==3&&!strcmp(argv[1],"--full-channel")){
  double h=atof(argv[2]);REQUIRE(isfinite(h)&&h>0&&h<=.006);
  ReducedFixture f=reduced_fixture(0,3,.06,.012,.016,.002,.002,h);support(&f,f.study,f.region,7);load(&f,f.study,f.region,-10,.2);
  LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.element_order=2;study.tolerance=1e-9;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});
  double start=lab_monotonic_seconds();LabStructuralResult *r=solve(&f);REQUIRE(r);metric("full",3,1,1,0,0,h,lab_monotonic_seconds()-start,r,NULL);lab_structural_result_destroy(r);reduced_free(&f);return 0;
 }
 setvbuf(stdout,NULL,_IONBF,0);unsigned family=argc>1?strtoul(argv[1],NULL,10):2,kind=argc>2?strtoul(argv[2],NULL,10):1;double cut=argc>3?atof(argv[3]):.018,gh=argc>4?atof(argv[4]):.003,lh=argc>5?atof(argv[5]):.003,width=argc>6?atof(argv[6]):.012,height=argc>7?atof(argv[7]):.016,web=argc>8?atof(argv[8]):.002,flange=argc>9?atof(argv[9]):.002,nu=argc>10?atof(argv[10]):.3;unsigned analytic=argc>11?strtoul(argv[11],NULL,10):0;REQUIRE((family==2||family==3)&&kind<2&&analytic<2&&cut>.012&&cut<.06&&gh>0&&lh>0&&(!analytic||(nu==0&&kind==0)));
 ReducedFixture f=reduced_fixture(2,family,.06,width,height,web,flange,gh);LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.poisson=nu;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});support(&f,f.study,f.region,63);load(&f,f.study,f.region,kind?-10:0,kind?.2:1);
 LabStructuralStudy settings=lab_structural_defaults();settings.element_order=2;settings.tolerance=1e-9;settings.size=lh;LabId local=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=settings});LabId region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=local,.part=1,.material=f.material,.temperature=293.15}});support(&f,local,region,7);
 LabId sub=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel={.study=local,.region=region,.global_study=f.study,.global_region=f.region,.end=cut/.06,.mapping_tolerance=1e-8,.name="Phase 23A component audit",.cut_policy=2}});LabStructuralResult *g=solve(&f);REQUIRE(g);
 if(analytic){double inertia=(width*pow(height,3)-(width-web)*pow(height-2*flange,3))/12,k=1/(mat.young*inertia);for(size_t i=0;i<g->reduced->mesh.node_count;i++){LabVec3 p=g->reduced->mesh.nodes[i];double *u=g->displacement+6*i;memset(u,0,6*sizeof *u);u[0]=k*p.x*p.z;u[2]=-.5*k*p.x*p.x;u[4]=k*p.x;}}
 LabStructuralResult *r=NULL;LabResult status=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,&r);if(status.code)fprintf(stderr,"%s\n",status.message);REQUIRE(!status.code&&r);printf("{\"family\":%u,\"case\":%u,\"cut\":%.17g,\"global_h\":%.17g,\"local_h\":%.17g,\"web\":%.17g,\"nu\":%.17g,\"analytic_parent\":%u",family,kind,cut,gh,lh,web,nu,analytic);inspect(g,r,cut,width,height,web,flange,gh,analytic,family);printf("}\n");lab_structural_result_destroy(r);lab_structural_result_destroy(g);reduced_free(&f);return 0;
}
