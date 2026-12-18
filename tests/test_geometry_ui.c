#include "../src/app/app.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
static void geometry(void) {
    LabEditor *e=lab_editor_create(); CHECK(e);
    LabResult root=lab_apply(e,&(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_ASSEMBLY,.name="Root"}); CHECK(!root.code);
    LabResult child=lab_apply(e,&(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="Box",.parent=root.id,.box={{2,4,6}}});CHECK(!child.code);
    LabEvaluatedBox b; CHECK(!lab_evaluate_box(lab_project(e),child.id,&b).code);
    CHECK(b.source==child.id && b.minimum.x==-1 && b.minimum.y==-2 && b.minimum.z==-3 && b.maximum.x==1 && b.maximum.y==2 && b.maximum.z==3);
    LabBoxMesh mesh;lab_box_mesh(&b,&mesh); CHECK(mesh.position[0].x==-1 && mesh.position[35].z==3);
    double distance; CHECK(lab_box_hit(&b,lab_vec(0,0,10),lab_vec(0,0,-1),&distance) && distance==7);
    CHECK(!lab_box_hit(&b,lab_vec(2,0,10),lab_vec(0,0,-1),&distance));
    CHECK(!lab_box_hit(&b,lab_vec(0,0,10),lab_vec(0,0,1),&distance));
    CHECK(lab_box_hit(&b,lab_vec(0,0,0),lab_vec(1,0,0),&distance) && distance==0);
    LabTransform t=lab_transform_identity();t.position[0]=10;t.rotation[2]=3.141592653589793/2;t.scale[0]=2;
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=root.id,.transform=t}).code);
    t=lab_transform_identity();t.position[0]=1;
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=child.id,.transform=t}).code);
    CHECK(!lab_evaluate_box(lab_project(e),child.id,&b).code);
    CHECK(fabs(b.minimum.x-8)<1e-12 && fabs(b.maximum.x-12)<1e-12 && fabs(b.minimum.y)<1e-12 && fabs(b.maximum.y-4)<1e-12);
    CHECK(lab_pick(lab_project(e),lab_vec(10,2,10),lab_vec(0,0,-1))==child.id);
    CHECK(lab_pick(lab_project(e),lab_vec(20,2,10),lab_vec(0,0,-1))==0);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_DISPLAY,.id=child.id,.display={{1,0,0},false}}).code);
    CHECK(!lab_pick(lab_project(e),lab_vec(10,2,10),lab_vec(0,0,-1)));
    CHECK(lab_evaluate_box(lab_project(e),root.id,&b).code==LAB_NOT_FOUND);
    lab_editor_destroy(e);
}
static void camera_ui(void) {
    LabCamera camera=lab_camera_default();LabRect vp={200,40,800,600};
    double x,y; CHECK(lab_camera_project(&camera,vp,camera.target,&x,&y)); CHECK(fabs(x-600)<1e-4 && fabs(y-340)<1e-4);
    LabVec3 origin,direction;lab_camera_ray(&camera,vp,x,y,&origin,&direction);
    CHECK(lab_dot(direction,lab_normalize(lab_sub(camera.target,origin)))>0.999999);
    lab_camera_zoom(&camera,10000);CHECK(camera.distance==0.00001);lab_camera_zoom(&camera,-10000);CHECK(camera.distance==1000);
    lab_camera_orbit(&camera,0,10000);CHECK(camera.pitch==1.5);
    LabCanvas c;CHECK(lab_canvas_init(&c,20000));lab_canvas_reset(&c,1000,600);LabUi ui={0};char edited[32];
    CHECK(lab_contains((LabRect){10,10,20,20},10,10));CHECK(!lab_contains((LabRect){10,10,20,20},30,30));
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_DOWN,.button=0,.x=20,.y=20});
    CHECK(!lab_ui_field(&ui,&c,1,(LabRect){10,10,100,30},"Old",edited,sizeof edited));lab_ui_end(&ui);CHECK(ui.focus==1 && ui.select_all);
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_TEXT,.character='N'});
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});
    CHECK(lab_ui_field(&ui,&c,1,(LabRect){10,10,100,30},"Old",edited,sizeof edited));CHECK(!strcmp(edited,"N"));
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});CHECK(!ui.focus);
    /* Tab wraps from the last field to the first without losing submitted text. */
    ui=(LabUi){.focus=2,.field_count=2,.fields={1,2}}; strcpy(ui.edit,"Second");
    lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_TAB});
    ui.field_count=0;
    CHECK(!lab_ui_field(&ui,&c,1,(LabRect){10,10,100,30},"First",edited,sizeof edited));
    CHECK(lab_ui_field(&ui,&c,2,(LabRect){10,50,100,30},"Old",edited,sizeof edited));
    CHECK(!strcmp(edited,"Second") && ui.focus==1 && !strcmp(ui.edit,"First"));
    lab_canvas_destroy(&c);
}
static void acceptance(void) {
    LabApp a;CHECK(lab_app_init(&a,NULL,true));
    for(int i=0;i<50 && !a.quit && !a.failed;i++)lab_app_frame(&a,1280,800);
    CHECK(a.quit && !a.failed && a.acceptance_checks==30);
    /* Resize and scroll exercise layout boundaries without a GPU. */
    a.acceptance=false;
    a.selected=1;a.ui.focus=100;strcpy(a.ui.edit,"Focused save");
    lab_app_event(&a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});
    lab_app_event(&a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='S',.action=LAB_ACTION_SAVE});
    lab_app_frame(&a,1280,800);
    CHECK(!a.status_error && a.ui.focus==100);
    LabEditor *saved=lab_editor_create();CHECK(saved);
    CHECK(!lab_load(saved,a.path).code);
    CHECK(!strcmp(lab_entity(lab_project(saved),1)->name,"Focused save"));
    a.ui.edit[0]=0;
    lab_app_event(&a,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});
    lab_app_event(&a,&(LabEvent){.kind=LAB_EVENT_KEY,.key='S',.action=LAB_ACTION_SAVE});
    lab_app_frame(&a,1280,800);
    CHECK(a.status_error && !a.save_requested);
    CHECK(!lab_load(saved,a.path).code);
    CHECK(!strcmp(lab_entity(lab_project(saved),1)->name,"Focused save"));
    lab_editor_destroy(saved);
    lab_ui_clear_focus(&a.ui);
    lab_app_frame(&a,900,600);CHECK(a.viewport.w>0 && a.viewport.h>0 && !a.canvas.overflow);
    lab_app_event(&a,&(LabEvent){.kind=LAB_EVENT_SCROLL,.x=895,.y=300,.scroll=-4});
    lab_app_frame(&a,900,600);CHECK(a.inspector_scroll>0);
    lab_app_frame(&a,320,240);CHECK(!a.canvas.overflow);
    lab_app_destroy(&a);
}
static void cad_acceptance(void){LabApp a;CHECK(lab_app_init(&a,NULL,false));a.cad_acceptance=true;for(unsigned i=0;i<120&&!a.quit&&!a.failed;i++)lab_app_frame(&a,1280,800);CHECK(a.quit&&!a.failed);printf("PASS integrated CAD UI: %u acceptance checks\n",a.acceptance_checks);lab_app_destroy(&a);}
static void shell_acceptance(void){LabApp a;CHECK(lab_app_init(&a,NULL,false));a.shell_acceptance=true;for(unsigned i=0;i<120&&!a.quit&&!a.failed;i++)lab_app_frame(&a,1280,800);CHECK(a.quit&&!a.failed);printf("PASS integrated shell UI: %u acceptance checks\n",a.acceptance_checks);lab_app_destroy(&a);}
static void mechanics_acceptance(void){LabApp a;CHECK(lab_app_init(&a,NULL,false));a.mechanics_acceptance=true;for(unsigned i=0;i<30&&!a.quit&&!a.failed;i++)lab_app_frame(&a,1280,800);CHECK(a.quit&&!a.failed);printf("PASS integrated mechanics UI: %u acceptance checks\n",a.acceptance_checks);lab_app_destroy(&a);}
static void electrical_acceptance(void){LabApp a;CHECK(lab_app_init(&a,NULL,false));a.electrical_acceptance=true;for(unsigned i=0;i<45&&!a.quit&&!a.failed;i++)lab_app_frame(&a,1280,800);CHECK(a.quit&&!a.failed);printf("PASS integrated electrical UI: %u acceptance checks\n",a.acceptance_checks);lab_app_destroy(&a);}
#include "ui_state.h"
int main(void) {
    lab_test_ui_state(); geometry();camera_ui();acceptance();shell_acceptance();cad_acceptance();mechanics_acceptance();electrical_acceptance();printf("PASS: 3 geometry/UI/integration cases, %d assertions + 30 acceptance checks\n",checks);return 0; }
