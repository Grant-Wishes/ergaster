#include "lab/fluid_transfer.h"
#include "../src/fluid/cfd_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef LAB_FAULT_TEST
static long fail_after=-1;
void *__real_malloc(size_t);void *__real_calloc(size_t,size_t);void *__real_realloc(void *,size_t);
static bool fail(void){if(fail_after<0)return false;if(fail_after--==0){fail_after=-1;return true;}return false;}
void *__wrap_malloc(size_t n){return fail()?NULL:__real_malloc(n);}void *__wrap_calloc(size_t n,size_t z){return fail()?NULL:__real_calloc(n,z);}void *__wrap_realloc(void *p,size_t n){return fail()?NULL:__real_realloc(p,n);}
#endif
#define CHECK(x) do{if(!(x)){fprintf(stderr,"TRANSFER FAIL %d %s\n",__LINE__,#x);exit(1);}}while(0)
static void ok(LabResult r){if(r.code){fprintf(stderr,"%s %s\n",lab_code_name(r.code),r.message);exit(1);}}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);ok(r);return r.id;}
static void command(LabEditor *e,const char *s){char out[2048];ok(lab_console(e,s,out,sizeof out));}
static void transfer(unsigned order){
 LabEditor *e=lab_editor_create();CHECK(e);command(e,"part.create Wall");command(e,"sketch.create 1 XY Profile");command(e,"sketch.rect 2 0 0 \"1 m\" \"0.1 m\"");command(e,"feature.extrude 2 \"0.1 m\" Wall");
 LabId base=apply(e,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=1,.name="Synthetic wall"}});
 LabId material=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=base,.young=1e6,.poisson=0,.reference_temperature=300,.provenance="Analytic transfer validation"}});
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_MATERIAL,.thermal_material={.version=1,.material=base,.conductivity=1,.specific_heat=1000,.minimum_temperature=200,.maximum_temperature=1000,.provenance="Analytic transfer validation"}});
 LabStructuralStudy s=lab_structural_defaults();s.element_order=order;s.size=.05;
 LabId structural=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});LabId region=apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=structural,.part=1,.material=material,.temperature=300}});
 apply(e,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=structural,.region=region,.selector=1,.axis=2,.coordinate=.1,.tolerance=1e-9,.mask=7}});
 LabId heat=apply(e,(LabCommand){.kind=LAB_SET_THERMAL_FEM_STUDY,.thermal_fem_study={.version=1,.mesh_study=structural,.steps=1,.iterations=20000,.dt=.01,.initial_temperature=300,.tolerance=1e-10,.name="Wall conduction"}});
 apply(e,(LabCommand){.kind=LAB_SET_THERMAL_FEM_BC,.thermal_fem_bc={.study=heat,.region=region,.selector=1,.axis=2,.coordinate=.1,.tolerance=1e-9,.temperature=300}});
 LabId medium=apply(e,(LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.01,.specific_heat=1000,.conductivity=.1,.temperature=310,.name="Synthetic fluid",.provenance="Analytic validation"}});
 LabFluidStudy f=lab_fluid_defaults();f.medium=medium;f.nx=64;f.ny=16;f.nz=4;f.z=-.1;f.width=1;f.height=f.depth=.1;f.temperature=310;f.dt=1e-5;f.tolerance=1e-11;
 LabId fluid=apply(e,(LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=f});
 for(unsigned face=0;face<6;face++)apply(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.fluid_bc={.study=fluid,.face=face,.type=face<2?2:0,.pressure=1000,.temperature=face==5?300:310,.thermal=face==5?1:0}});
 LabFluidInterface iface={.study=fluid,.target=structural,.region=region,.generator=4,.face=5,.role=0,.pressure=1,.shear=1,.tolerance=1e-9,.name="Fluid wall load"};
 LabId load=apply(e,(LabCommand){.kind=LAB_SET_FLUID_INTERFACE,.fluid_interface=iface});iface.mode=1;iface.target=heat;LabId thermal=apply(e,(LabCommand){.kind=LAB_SET_FLUID_INTERFACE,.fluid_interface=iface});
 LabCfd *c=NULL;ok(lab_cfd_create(lab_project(e),fluid,&c));ok(lab_cfd_run(c,12,NULL));LabCadCache *cad=lab_cad_cache_create();CHECK(cad);
#ifdef LAB_FAULT_TEST
 bool completed=false;unsigned failures=0;uint64_t revision=lab_project_revision(lab_project(e));
 for(long i=0;i<2000&&!completed;i++){LabFluidMappedLoad *trial=NULL;fail_after=i;LabResult status=lab_cfd_map_surface(c,lab_project(e),cad,load,&trial);fail_after=-1;if(status.code){CHECK(!trial);failures++;}else completed=true;lab_fluid_mapped_destroy(trial);CHECK(lab_project_revision(lab_project(e))==revision);}
 CHECK(completed);printf("surface mapping allocation failures rolled back: %u\n",failures);
#endif
 LabCfdWallThermal diagnostic;ok(lab_cfd_wall_thermal(c,5,310,.1,1,&diagnostic));CHECK(diagnostic.coefficient_defined&&fabs(diagnostic.area_m2-.1)<1e-12&&fabs(diagnostic.reynolds-10)<1e-12&&fabs(diagnostic.prandtl-100)<1e-12);
 CHECK(fabs(diagnostic.effective_h_w_m2_k-7.99969280811)<1e-7);CHECK(fabs(diagnostic.nusselt-7.99969280811)<1e-7);
 ok(lab_cfd_wall_thermal(c,5,300,.1,1,&diagnostic));CHECK(!diagnostic.coefficient_defined);CHECK(lab_cfd_wall_thermal(c,5,NAN,.1,1,&diagnostic).code==LAB_INVALID);
 LabFluidTransferEvidence evidence;LabStructuralResult *r=NULL;ok(lab_cfd_transfer_structure(c,lab_project(e),cad,load,LAB_COMPUTE_CPU,&r,&evidence));
 CHECK(fabs(evidence.force[2]-100)<1e-6);CHECK(evidence.force_error<1e-10&&evidence.moment_error<1e-10);CHECK(r->diagnostics.equilibrium<1e-8);
 double mean=0;unsigned count=0;for(size_t i=0;i<r->mesh.node_count;i++)if(fabs(r->mesh.nodes[i].z)<1e-10){mean+=r->displacement[3*i+2];count++;}mean/=count;
 printf("T%u mapped force %.12g N moment %.12g %.12g %.12g Nm residual %.3g; mean compression %.9g m vs .0001\n",order==2?10:4,evidence.force[2],evidence.moment[0],evidence.moment[1],evidence.moment[2],evidence.force_error,mean);CHECK(fabs(mean-.0001)<1e-5);char path[160];snprintf(path,sizeof path,"build/transfer-structure-%ld-%u",(long)getpid(),order);ok(lab_structural_store(r,path));LabStructuralResult *restored=NULL;ok(lab_structural_load_result(path,&restored));CHECK(restored->fluid_source.source_grid==evidence.source_grid&&restored->fluid_source.force[2]==evidence.force[2]);lab_structural_result_destroy(restored);lab_structural_result_destroy(r);
 LabThermalFemResult *t=NULL;ok(lab_cfd_transfer_heat(c,lab_project(e),cad,thermal,LAB_COMPUTE_CPU,&t,&evidence));double expected=300+evidence.heat_w*.1/.1;
 printf("T%u mapped heat %.12g W maximum %.9g K vs %.9g K balance %.3g\n",order==2?10:4,evidence.heat_w,t->maximum,expected,t->balance);CHECK(fabs(t->maximum-expected)<.1);CHECK(t->balance<1e-7);snprintf(path,sizeof path,"build/transfer-heat-%ld-%u",(long)getpid(),order);ok(lab_thermal_fem_store(t,path));LabThermalFemResult *restored_heat=NULL;ok(lab_thermal_fem_load(path,&restored_heat));CHECK(restored_heat->fluid_source.heat_w==evidence.heat_w);lab_thermal_fem_destroy(restored_heat);lab_thermal_fem_destroy(t);
 /* Manufactured Couette wall gradient independently checks the transfer
    operator's viscous sign and units; flow integration has separate tests. */
 LabFluidBC bottom=*lab_fluid_bc(lab_project(e),19);bottom.u=.2;apply(e,(LabCommand){.kind=LAB_SET_FLUID_BC,.id=bottom.id,.fluid_bc=bottom});
 iface=*lab_fluid_interface(lab_project(e),load);iface.pressure=0;apply(e,(LabCommand){.kind=LAB_SET_FLUID_INTERFACE,.id=load,.fluid_interface=iface});
 LabCfd *shear=NULL;ok(lab_cfd_create(lab_project(e),fluid,&shear));
 for(unsigned k=0;k<shear->s.nz+2;k++)for(unsigned j=0;j<shear->s.ny+2;j++)for(unsigned i=0;i<shear->s.nx+2;i++){size_t cell=((size_t)k*(shear->s.ny+2)+j)*shear->pitch+i;shear->u[cell]=-2*(shear->s.z+(k-.5)*shear->grid.dz);}
 LabFluidMappedLoad *viscous=NULL;ok(lab_cfd_map_surface(shear,lab_project(e),cad,load,&viscous));printf("manufactured Couette viscous force %.12g N vs .002 N\n",viscous->evidence.force[0]);CHECK(fabs(viscous->evidence.force[0]-.002)<1e-14&&viscous->evidence.force[2]==0);lab_fluid_mapped_destroy(viscous);lab_cfd_destroy(shear);
 iface=*lab_fluid_interface(lab_project(e),load);iface.reference_pressure=100;apply(e,(LabCommand){.kind=LAB_SET_FLUID_INTERFACE,.id=load,.fluid_interface=iface});LabFluidMappedLoad *mapped=NULL;CHECK(lab_cfd_map_surface(c,lab_project(e),cad,load,&mapped).code==LAB_CFD_STALE_RESULT&&!mapped);
 lab_cfd_destroy(c);lab_cad_cache_destroy(cad);lab_editor_destroy(e);
}
int main(void){transfer(0);transfer(2);puts("PASS semantic CFD pressure/shear and thermal FEM load projection");}
