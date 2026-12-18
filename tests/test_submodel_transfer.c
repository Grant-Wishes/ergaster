#include "reduced_fixture.h"
#include "lab/submodel.h"
#include "compute_test.h"
#include <unistd.h>
static double norm(LabVec3 v){return sqrt(lab_dot(v,v));}
static void support_mesh(void){
 ReducedFixture f=reduced_fixture(0,0,.06,.01,.004,0,0,.004);LabStructuralStudy settings=*lab_structural_study(lab_project(f.editor),f.study);settings.element_order=2;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=settings});
 LabStructuralBC support={.study=f.study,.region=f.region,.selector=4,.mask=7,.px=.003,.hx=.003,.hy=1,.hz=1,.tolerance=1e-9};LabId id=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=support});LabFemCache *cache=lab_fem_cache_create();REQUIRE(cache);const LabFemMesh *mesh;
 for(unsigned pass=0;pass<2;pass++){
  if(pass){support.px=.0035;support.hx=.0035;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=id,.structural_bc=support});}
  REQUIRE(!lab_fem_cached_mesh(cache,lab_project(f.editor),f.cad,f.study,&mesh).code);REQUIRE(lab_fem_cache_builds(cache)==pass+1);
  LabStructuralResult view={.definition=f.editor,.study=f.study,.mesh=*mesh};unsigned char *selected=calloc(mesh->node_count,1);REQUIRE(selected&&!lab_boundary_select(&view,id,selected).code);double last=0;for(size_t i=0;i<mesh->node_count;i++)if(selected[i])last=fmax(last,mesh->nodes[i].x);REQUIRE(fabs(last-2*support.hx)<1e-12);free(selected);
  REQUIRE(!lab_fem_cached_mesh(cache,lab_project(f.editor),f.cad,f.study,&mesh).code&&lab_fem_cache_builds(cache)==pass+1);
 }
 lab_fem_cache_destroy(cache);reduced_free(&f);puts("PASS support sleeve stations follow physical boundary; cache invalidates when support geometry changes");
}
int main(void){
 support_mesh();
 ReducedFixture f=reduced_fixture(2,0,.06,.01,.004,0,0,.006);reduced_bc(&f,0,0,63);
 LabId force=reduced_load(&f,6,0,0,-10);reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BOUNDARY,.structural_boundary={.source=force,.kind=1,.ox=.06,.my=.2,.zone=.006,.provenance="mixed cut test"}});
 LabStructuralStudy settings=lab_structural_defaults();settings.element_order=2;settings.size=.005;settings.tolerance=1e-9;
 LabId local=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=settings});LabId region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=local,.part=1,.material=f.material,.temperature=293.15}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=local,.region=region,.selector=1,.axis=0,.coordinate=0,.mask=7,.tolerance=1e-9}});
 LabStructuralSubmodel def={.study=local,.region=region,.global_study=f.study,.global_region=f.region,.begin=0,.end=.5,.mapping_tolerance=1e-8,.name="complementary cut"};LabId sub=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel=def});
 LabStructuralResult *g=reduced_solve(&f);
 for(unsigned policy=0;policy<=2;policy++){
  def.cut_policy=policy;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.id=sub,.structural_submodel=def});LabStructuralResult *r=NULL;LabResult st=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,&r);if(st.code)fprintf(stderr,"%s\n",st.message);REQUIRE(!st.code&&r);
  LabId owner=0;REQUIRE(lab_boundary_classify(r,region,(LabVec3){.03,0,0},&owner)==LAB_HOTSPOT_CUT&&owner==sub);
  REQUIRE(lab_boundary_classify(r,region,(LabVec3){.015,0,0},NULL)!=LAB_HOTSPOT_CUT);
  bool edge_owned=false;for(size_t e=0;e<r->mesh.element_count&&!edge_owned;e++){const LabFemTet *t=r->mesh.elements+e;unsigned on=0;LabVec3 center={0};for(unsigned j=0;j<4;j++){LabVec3 x=r->mesh.nodes[t->node[j]];on+=fabs(x.x-.03)<1e-8;center=lab_add(center,lab_mul(x,.25));}if(on==1||on==2){REQUIRE(lab_boundary_classify(r,region,center,&owner)==LAB_HOTSPOT_CUT&&owner==sub);edge_owned=true;}}REQUIRE(edge_owned);
  REQUIRE(r->submodel->cut_policy==policy);if(policy)REQUIRE(r->submodel->released_dofs>0);else REQUIRE(!r->submodel->released_dofs);
  if(policy==2){LabResultant traction=r->submodel->interface_traction[1];REQUIRE(fabs(traction.force.z+10)<1e-7&&fabs(traction.force.x)<1e-9&&norm(traction.moment)<1e-8);REQUIRE(fabs(r->submodel->local_interface[1].force.z+10)<1e-6);}
  char directory[]="tmp/phase18/transfer-XXXXXX",path[256];REQUIRE(mkdtemp(directory));snprintf(path,sizeof path,"%s/result",directory);REQUIRE(!lab_structural_store(r,path).code);LabStructuralResult *copy=NULL;st=lab_structural_load_result(path,&copy);if(st.code)fprintf(stderr,"load %s\n",st.message);REQUIRE(!st.code&&copy&&copy->mesher_version==LAB_FEM_MESHER_VERSION&&copy->submodel->cut_policy==policy&&copy->submodel->released_dofs==r->submodel->released_dofs);REQUIRE(norm(lab_sub(copy->submodel->interface_traction[1].force,r->submodel->interface_traction[1].force))<1e-14);
  if(!policy){char oldpath[256];snprintf(oldpath,sizeof oldpath,"%s/old-version",directory);copy->mesher_version=2;REQUIRE(!lab_structural_store(copy,oldpath).code);LabStructuralResult *old=NULL;REQUIRE(!lab_structural_load_result(oldpath,&old).code&&old&&old->mesher_version==2);lab_structural_result_destroy(old);FILE *meta;char metafile[300];snprintf(metafile,sizeof metafile,"%s/metadata.txt",oldpath);meta=fopen(metafile,"w");REQUIRE(meta);REQUIRE(fputs("LAB_FEM_RESULT 7\nmodel 1 solver 4 mesher 999\n",meta)>=0&&!fclose(meta));REQUIRE(lab_structural_load_result(oldpath,&old).code==LAB_RESULT_FORMAT_UNSUPPORTED&&!old); }
  printf("cut policy %u: released %zu; interface force %.9g %.9g %.9g N; moment discrepancy %.9g; half interface work %.9g J\n",policy,r->submodel->released_dofs,r->submodel->local_interface[1].force.x,r->submodel->local_interface[1].force.y,r->submodel->local_interface[1].force.z,r->submodel->moment_discrepancy[1],r->submodel->interface_work[1]);lab_structural_result_destroy(copy);lab_structural_result_destroy(r);
 }
 def.end=.51;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.id=sub,.structural_submodel=def});LabStructuralResult *bad=NULL;LabResult st=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,&bad);REQUIRE(st.code==LAB_CONFLICT&&!bad&&strstr(st.message,"unloaded global mesh row"));
 def.begin=.2;REQUIRE(lab_apply(f.editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.id=sub,.structural_submodel=def}).code==LAB_INVALID);
 lab_structural_result_destroy(g);reduced_free(&f);puts("PASS bounded directional/mixed cuts, equilibrium, persistence, unsupported cut rejection");return 0;
}
