#include "lab/cad.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);} } while(0)
int main(void) {
    LabEditor *e=lab_editor_create();CHECK(e);LabResult r=lab_apply(e,&(LabCommand){.kind=LAB_CREATE_PART,.name="Motor Mount"});CHECK(!r.code);LabId part=r.id;
    r=lab_apply(e,&(LabCommand){.kind=LAB_SET_PARAMETER,.parameter={.part=part,.kind=LAB_LENGTH,.name="width",.expression="80 mm"}});CHECK(!r.code);LabId width=r.id;
    r=lab_apply(e,&(LabCommand){.kind=LAB_SET_PARAMETER,.parameter={.part=part,.kind=LAB_LENGTH,.name="half",.expression="width / 2"}});CHECK(!r.code);
    CHECK(lab_project_expression(lab_project(e),part,"half",LAB_LENGTH).quantity.value==0.04);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_SET_PARAMETER,.id=width,.parameter={.part=part,.kind=LAB_LENGTH,.name="width",.expression="half"}}).code==LAB_INVALID);
    r=lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.type=LAB_FEATURE_SKETCH,.version=1,.name="Profile"}});CHECK(!r.code);LabId sketch=r.id;
    r=lab_apply(e,&(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=sketch,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","width","50 mm"}}});CHECK(!r.code);LabId rectangle=r.id;
    r=lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.input=sketch,.type=LAB_FEATURE_EXTRUDE,.version=1,.name="Thickness",.expression={"8 mm"}}});CHECK(!r.code);LabId extrude=r.id;
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.input=999999,.type=LAB_FEATURE_EXTRUDE,.version=1,.name="Missing",.expression={"8 mm"}}}).code==LAB_REFERENCE_MISSING);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.input=sketch,.type=LAB_FEATURE_EXTRUDE,.version=99,.name="Future",.expression={"8 mm"}}}).code==LAB_VERSION);
    r=lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.input=extrude,.type=LAB_FEATURE_LINEAR,.version=1,.name="Pattern A",.expression={"2","100 mm"}}});CHECK(!r.code);LabId pa=r.id;
    r=lab_apply(e,&(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=part,.input=pa,.type=LAB_FEATURE_LINEAR,.version=1,.name="Pattern B",.expression={"2","100 mm"}}});CHECK(!r.code);LabId pb=r.id;
    LabFeature cyclic=*lab_feature(lab_project(e),pa);cyclic.input=pb;CHECK(lab_apply(e,&(LabCommand){.kind=LAB_EDIT_FEATURE,.id=pa,.feature=cyclic}).code==LAB_CONFLICT);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=pb}).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=pa}).code);
    LabFeature changed_type=*lab_feature(lab_project(e),extrude);changed_type.type=LAB_FEATURE_REVOLVE;CHECK(lab_apply(e,&(LabCommand){.kind=LAB_EDIT_FEATURE,.id=extrude,.feature=changed_type}).code==LAB_CONFLICT);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=sketch}).code==LAB_CONFLICT);
    CHECK(!lab_begin(e).code);CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=extrude}).code);
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_DELETE_FEATURE,.id=sketch}).code);CHECK(!lab_commit(e).code);
    CHECK(!lab_feature(lab_project(e),sketch));CHECK(!lab_undo(e).code);CHECK(lab_feature(lab_project(e),sketch) && lab_element(lab_project(e),rectangle));
    CHECK(!lab_save(e,"build/cad-model.lab").code);LabEditor *copy=lab_editor_create();CHECK(copy);CHECK(!lab_load(copy,"build/cad-model.lab").code);
    CHECK(lab_feature_count(lab_project(copy))==2 && lab_parameter_count(lab_project(copy))==2 && lab_element(lab_project(copy),rectangle));
    CHECK(!strcmp(lab_feature(lab_project(copy),extrude)->expression[0],"8 mm"));
    CHECK(!lab_save(copy,"build/cad-model-copy.lab").code);
    FILE *a=fopen("build/cad-model.lab/manifest","rb"),*b=fopen("build/cad-model-copy.lab/manifest","rb");CHECK(a && b);int x,y;
    do {x=fgetc(a);y=fgetc(b);CHECK(x==y);}while(x!=EOF);fclose(a);fclose(b);
    lab_history_limits(e,2,1024*1024);CHECK(lab_history_entries(e)<=2 && lab_history_bytes(e)<=1024*1024);
    for(int i=0;i<20;i++) CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=part,.name="Renamed"}).code);
    CHECK(lab_history_entries(e)==2);CHECK(!lab_undo(e).code);CHECK(!lab_undo(e).code);CHECK(lab_undo(e).code==LAB_NOT_FOUND);
    CHECK(!lab_apply(copy,&(LabCommand){.kind=LAB_DELETE,.id=part}).code);CHECK(!lab_feature_count(lab_project(copy)) && !lab_element_count(lab_project(copy)));
    CHECK(!lab_undo(copy).code && lab_feature(lab_project(copy),extrude));
    lab_editor_destroy(copy);lab_editor_destroy(e);puts("PASS CAD model: parameter cycles, stable CAD IDs, dependency deletion, grouped history, v2 round trip, bounded history");return 0;
}
