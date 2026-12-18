#include "lab/evaluate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}return r.id;}
static void near(double a,double b){CHECK(fabs(a-b)<1e-10*fmax(fabs(b),1e-12));}
static bool point_equal(LabVec3 a,LabVec3 b){return hypot(hypot(a.x-b.x,a.y-b.y),a.z-b.z)<1e-11;}
static double meshvolume(const LabCadMesh *m){double v=0;for(size_t i=0;i<m->count;i++)v+=lab_dot(m->triangles[i].a,lab_cross(m->triangles[i].b,m->triangles[i].c))/6;return v;}
static void watertight(const LabCadMesh *m){
    for(size_t i=0;i<m->count;i++){LabVec3 p[3]={m->triangles[i].a,m->triangles[i].b,m->triangles[i].c};for(unsigned e=0;e<3;e++){unsigned matches=0;for(size_t j=0;j<m->count;j++){LabVec3 q[3]={m->triangles[j].a,m->triangles[j].b,m->triangles[j].c};for(unsigned f=0;f<3;f++)if(point_equal(p[e],q[(f+1)%3])&&point_equal(p[(e+1)%3],q[f]))matches++;}CHECK(matches==1);}}
}
int main(void){
    LabEditor *e=lab_editor_create();LabCadCache *cache=lab_cad_cache_create();CHECK(e&&cache);
    LabId p=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Motor Mount"});
    LabId width=apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.parameter={.part=p,.name="width",.kind=LAB_LENGTH,.expression="80 mm"}});
    LabId s=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_SKETCH,.version=1,.name="Plate profile"}});
    LabId rect=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","width","50 mm"}}});
    LabId hole=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"width / 4","25 mm","2.5 mm"}}});
    apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"width * 3 / 4","25 mm","2.5 mm"}}});
    LabId ext=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.input=s,.type=LAB_FEATURE_EXTRUDE,.version=1,.name="Plate",.expression={"8 mm"}}});
    CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_cad_feature(cache,ext)->status.code);LabMeasurements m;CHECK(!lab_cad_measure(cache,p,&m).code);
    near(m.volume,(.08*.05-2*LAB_PI*.0025*.0025)*.008);near(m.centroid.x,.04);near(m.centroid.y,.025);near(m.centroid.z,.004);
    const LabCadMesh *mesh;CHECK(!lab_cad_mesh(cache,ext,0,&mesh).code);CHECK(mesh->count>100);watertight(mesh);CHECK(fabs(meshvolume(mesh)/m.volume-1)<.001);
    double coarse=fabs(meshvolume(mesh)-m.volume);CHECK(!lab_cad_mesh(cache,ext,2,&mesh).code);CHECK(fabs(meshvolume(mesh)-m.volume)<coarse);LabMeasurements fine;CHECK(!lab_cad_measure(cache,p,&fine).code);CHECK(fine.volume==m.volume&&fine.area==m.area);
    LabReference ref={.part=p,.feature=ext,.generator=ext,.element=hole,.role=LAB_SURFACE_SIDE};CHECK(!lab_reference_resolve(cache,ref,NULL).code);
    size_t builds=lab_cad_evaluation_count(cache);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(builds==lab_cad_evaluation_count(cache));
    LabId shaft=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Shaft"});LabId ss=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=shaft,.type=LAB_FEATURE_SKETCH,.plane=LAB_XZ,.version=1,.name="Shaft profile"}});
    apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=ss,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","10 mm","40 mm"}}});
    LabId rev=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=shaft,.input=ss,.type=LAB_FEATURE_REVOLVE,.axis=LAB_AXIS_Z,.version=1,.name="Turn",.expression={"360 deg"}}});
    CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_cad_measure(cache,shaft,&m).code);near(m.volume,LAB_PI*.01*.01*.04);near(m.area,2*LAB_PI*.01*(.01+.04));near(m.centroid.z,.02);
    CHECK(!lab_cad_mesh(cache,rev,0,&mesh).code);watertight(mesh);CHECK(meshvolume(mesh)>0);CHECK(fabs(meshvolume(mesh)/m.volume-1)<.02);
    uint64_t generation=lab_cad_feature(cache,rev)->generation;builds=lab_cad_evaluation_count(cache);
    apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.id=width,.parameter={.part=p,.name="width",.kind=LAB_LENGTH,.expression="100 mm"}});
    CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(lab_cad_feature(cache,rev)->generation==generation);CHECK(lab_cad_evaluation_count(cache)==builds+2);CHECK(!lab_cad_measure(cache,p,&m).code);near(m.maximum.x,.1);CHECK(!lab_reference_resolve(cache,ref,NULL).code);CHECK(lab_element(lab_project(e),rect));
    LabId pattern=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.input=ext,.type=LAB_FEATURE_LINEAR,.axis=LAB_AXIS_X,.version=1,.name="Three plates",.expression={"3","120 mm"}}});
    CHECK(!lab_cad_update(cache,lab_project(e)).code);LabMeasurements pm;CHECK(!lab_cad_measure(cache,p,&pm).code);near(pm.volume,3*m.volume);near(pm.maximum.x,.34);CHECK(pm.bodies==3);
    ref.feature=pattern;CHECK(lab_reference_resolve(cache,ref,NULL).code==LAB_REFERENCE_AMBIGUOUS);ref.path=(LabInstancePath){.feature={pattern},.copy={1},.depth=1};CHECK(!lab_reference_resolve(cache,ref,NULL).code);
    CHECK(!lab_cad_mesh(cache,pattern,0,&mesh).code);CHECK(fabs(meshvolume(mesh)/pm.volume-1)<.001);
    CHECK(!lab_stl_export(cache,p,1,1000,"build/mounting-plate.stl").code);
    FILE *stl=fopen("build/mounting-plate.stl","rb");CHECK(stl);
    const char expected[80]="Ergaster evaluated mesh; 1000 units/metre; evaluator 1";
    char header[80];CHECK(fread(header,1,sizeof header,stl)==sizeof header&&!fclose(stl));
    CHECK(!memcmp(header,expected,sizeof header));
    char first[128],second[128];
    CHECK(!lab_stl_export_new(cache,p,1,1000,"build/part-export",first,sizeof first).code);
    CHECK(!lab_stl_export_new(cache,p,1,1000,"build/part-export",second,sizeof second).code);
    CHECK(strcmp(first,second)&&!remove(first)&&!remove(second));
    CHECK(!lab_undo(e).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_cad_measure(cache,p,&pm).code);near(pm.volume,m.volume);
    CHECK(!lab_redo(e).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_cad_measure(cache,p,&pm).code);near(pm.volume,3*m.volume);
    LabFeature feature=*lab_feature(lab_project(e),rev);strcpy(feature.expression[0],"180 deg");apply(e,(LabCommand){.kind=LAB_EDIT_FEATURE,.id=rev,.feature=feature});CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_cad_measure(cache,shaft,&m).code);near(m.volume,LAB_PI*.01*.01*.04/2);
    CHECK(!lab_cad_mesh(cache,rev,0,&mesh).code);watertight(mesh);CHECK(meshvolume(mesh)>0);
    lab_cad_cache_destroy(cache);lab_editor_destroy(e);puts("PASS CAD geometry: analytic plate/shaft, cap holes, watertight meshes, quality independence, selective reevaluation, semantic references, patterns, undo/redo, STL, partial revolve");
}
