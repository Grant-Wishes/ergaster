#include "lab/evaluate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL CAD parts %d %s\n",__LINE__,#x);exit(1);}}while(0)
static void near(double x,double y){CHECK(fabs(x-y)<1e-10*fmax(1e-12,fabs(y)));}
static LabEditor *script(const char *path){LabEditor *e=lab_editor_create();CHECK(e);FILE *f=fopen(path,"r");CHECK(f);char line[2048],out[8192];while(fgets(line,sizeof line,f)){LabResult r=lab_console(e,line,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",line,r.message);CHECK(!r.code);}fclose(f);return e;}
static double mesh_volume(const LabCadMesh *m){double v=0;for(size_t i=0;i<m->count;i++)v+=lab_dot(m->triangles[i].a,lab_cross(m->triangles[i].b,m->triangles[i].c))/6;return v;}
static void files_equal(const char *a,const char *b){FILE *x=fopen(a,"rb"),*y=fopen(b,"rb");CHECK(x&&y);int c,d;do{c=fgetc(x);d=fgetc(y);CHECK(c==d);}while(c!=EOF);fclose(x);fclose(y);}
int main(void){
    const char *scripts[]={"examples/motor-mount.labscript","examples/revolved-wheel.labscript","examples/parametric-bracket.labscript","examples/pattern-part.labscript"};
    double expected[]={(.1*.05-2*LAB_PI*.0025*.0025)*.008,LAB_PI*(.025*.025-.005*.005)*.012,.1*(.05*.008+.04*.008),8*.005*.01*.003};
    for(unsigned test=0;test<4;test++){
        LabEditor *e=script(scripts[test]);LabCadCache *cache=lab_cad_cache_create();CHECK(cache);CHECK(!lab_cad_update(cache,lab_project(e)).code);LabMeasurements m;CHECK(!lab_cad_measure(cache,1,&m).code);near(m.volume,expected[test]);
        for(unsigned quality=0;quality<3;quality++){
            double mesh=0;for(size_t i=0;i<lab_cad_cache_count(cache);i++){const LabEvaluatedFeature *f=lab_cad_cache_at(cache,i);if(!f->terminal||!f->body_count)continue;const LabCadMesh *v;CHECK(!lab_cad_mesh(cache,f->id,quality,&v).code);mesh+=mesh_volume(v);}
            CHECK(fabs(mesh/m.volume-1)<.012);LabMeasurements same;CHECK(!lab_cad_measure(cache,1,&same).code);CHECK(same.volume==m.volume&&same.area==m.area);
        }
        CHECK(!lab_save(e,"build/part-roundtrip.lab").code);LabEditor *loaded=lab_editor_create();CHECK(loaded);CHECK(!lab_load(loaded,"build/part-roundtrip.lab").code);CHECK(!lab_save(loaded,"build/part-roundtrip-copy.lab").code);files_equal("build/part-roundtrip.lab/manifest","build/part-roundtrip-copy.lab/manifest");
        if(test==2){char out[512];const LabFeature *base=lab_feature(lab_project(e),5),*upright=lab_feature(lab_project(e),8);CHECK(base&&upright);LabReference ref={.part=1,.feature=8,.generator=8,.element=7,.side=2,.role=LAB_SURFACE_SIDE};CHECK(!lab_reference_resolve(cache,ref,NULL).code);CHECK(!lab_console(e,"param.set 1 width length \"120 mm\"",out,sizeof out).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_cad_measure(cache,1,&m).code);near(m.volume,.12*(.05*.008+.04*.008));CHECK(!lab_reference_resolve(cache,ref,NULL).code);CHECK(lab_feature(lab_project(e),5)&&lab_feature(lab_project(e),8));
            CHECK(!lab_begin(e).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=8}).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_ELEMENT,.id=7}).code);CHECK(!lab_commit(e).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(lab_reference_resolve(cache,ref,NULL).code==LAB_REFERENCE_MISSING);CHECK(!lab_undo(e).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_reference_resolve(cache,ref,NULL).code);
        }
        if(test==3){
            const LabCadMesh *mesh;CHECK(!lab_cad_mesh(cache,7,0,&mesh).code);LabReference ref={0};
            for(size_t j=0;j<mesh->count;j++)if(mesh->triangles[j].reference.path.copy[0]==1 && mesh->triangles[j].reference.path.copy[2]==1){ref=mesh->triangles[j].reference;break;}
            CHECK(ref.path.depth==3&&!lab_reference_resolve(cache,ref,NULL).code);char out[512];CHECK(!lab_console(e,"feature.set 5 0 3",out,sizeof out).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_reference_resolve(cache,ref,NULL).code);
            CHECK(!lab_console(e,"feature.set 5 0 1",out,sizeof out).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(lab_reference_resolve(cache,ref,NULL).code==LAB_REFERENCE_MISSING);CHECK(!lab_undo(e).code);CHECK(!lab_cad_update(cache,lab_project(e)).code);CHECK(!lab_reference_resolve(cache,ref,NULL).code);
        }
        lab_cad_cache_destroy(cache);lab_editor_destroy(loaded);lab_editor_destroy(e);
    }
    puts("PASS acceptance parts: mounting plate, annular wheel, two-feature parametric bracket, radial/mirror/linear compound; all qualities, STL, deterministic v2 round trips, missing/restored semantic references");
}
