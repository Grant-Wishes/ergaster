#include "lab/sketch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}return r.id;}
static LabId sketch(LabEditor *e){LabId p=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Test"});return apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_SKETCH,.version=1,.name="Sketch"}});}
static void close_to(double a,double b){if(fabs(a-b)>=1e-11*fmax(1,fabs(b)))fprintf(stderr,"got %.17g expected %.17g\n",a,b);CHECK(fabs(a-b)<1e-11*fmax(1,fabs(b)));}
int main(void){
    LabEditor *e=lab_editor_create();CHECK(e);LabId s=sketch(e);
    LabId line=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_LINE,.fixed_mask=3,.expression={"0","0","19 mm","2 mm"}}});
    LabSolvedSketch solved={0};CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(solved.diagnostics.dof==2);lab_solved_sketch_free(&solved);
    apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=line,.type=LAB_HORIZONTAL}});
    LabId distance=apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=line,.type=LAB_DISTANCE,.expression="20 mm"}});
    CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(solved.diagnostics.state==LAB_SOLVE_FULL);close_to(solved.elements[0].value[2],.02);close_to(solved.elements[0].value[3],0);
    double x=solved.elements[0].value[2];lab_solved_sketch_free(&solved);CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(x==solved.elements[0].value[2]);lab_solved_sketch_free(&solved);
    apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=line,.type=LAB_HORIZONTAL}});
    CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(solved.diagnostics.redundant==1);lab_solved_sketch_free(&solved);
    apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=line,.type=LAB_DISTANCE,.expression="30 mm"}});
    CHECK(lab_solve_sketch(lab_project(e),s,&solved).code==LAB_EVALUATION);CHECK(solved.diagnostics.state==LAB_SOLVE_CONFLICT);lab_solved_sketch_free(&solved);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_EDIT_CONSTRAINT,.id=distance,.constraint={.sketch=s,.a=line,.type=LAB_DISTANCE,.expression="20 deg"}}).code==LAB_INVALID);
    s=sketch(e);apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_RECTANGLE,.fixed_mask=15,.expression={"0","0","80 mm","50 mm"}}});
    LabId hole=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"20 mm","25 mm","2.5 mm"}}});
    apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=7,.expression={"60 mm","25 mm","2.5 mm"}}});
    CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);LabProfile profile;
    CHECK(!lab_profile_extract(&solved,&profile).code);CHECK(profile.count==3);close_to(profile.area,.08*.05-2*LAB_PI*.0025*.0025);close_to(profile.mx/profile.area,.04);close_to(profile.my/profile.area,.025);close_to(profile.perimeter,.26+4*LAB_PI*.0025);lab_profile_free(&profile);lab_solved_sketch_free(&solved);
    LabSketchElement v=*lab_element(lab_project(e),hole);strcpy(v.expression[0],"1 mm");apply(e,(LabCommand){.kind=LAB_EDIT_ELEMENT,.id=hole,.element=v});
    CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(lab_profile_extract(&solved,&profile).code==LAB_EVALUATION);lab_solved_sketch_free(&solved);
    s=sketch(e);apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_LINE,.fixed_mask=15,.expression={"0","0","10 mm","0"}}});
    CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(lab_profile_extract(&solved,&profile).code==LAB_EVALUATION);lab_solved_sketch_free(&solved);
    s=sketch(e);apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_ARC,.fixed_mask=31,.expression={"0","0","10 mm","0 deg","180 deg"}}});
    apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_LINE,.fixed_mask=15,.expression={"-10 mm","0","10 mm","0"}}});
    CHECK(!lab_solve_sketch(lab_project(e),s,&solved).code);CHECK(!lab_profile_extract(&solved,&profile).code);close_to(profile.area,LAB_PI*.0001/2);close_to(profile.my/profile.area,4*.01/(3*LAB_PI));lab_profile_free(&profile);lab_solved_sketch_free(&solved);
    lab_editor_destroy(e);puts("PASS sketches: deterministic solve, DOF, redundancy/conflict, dimensions, plate holes, intersections, open loops, analytic arc moments");
}
