#include "lab/sketch.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL constraints %d %s\n",__LINE__,#x);exit(1);}}while(0)
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"%s\n",r.message);exit(1);}return r.id;}
static LabEditor *fixture(LabId *sketch){LabEditor *e=lab_editor_create();CHECK(e);LabId p=apply(e,(LabCommand){.kind=LAB_CREATE_PART,.name="Constraint case"});*sketch=apply(e,(LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_SKETCH,.version=1,.name="Sketch"}});return e;}
static void near(double a,double b){CHECK(fabs(a-b)<1e-8);}
int main(void){
    unsigned scenarios=0;
    for(unsigned kind=0;kind<11;kind++){
        LabId s;LabEditor *e=fixture(&s);LabId a,b=0;LabConstraintType type=(LabConstraintType)kind;
        if(type==LAB_COINCIDENT){a=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_POINT,.fixed_mask=3,.expression={"1 mm","2 mm"}}});b=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_POINT,.expression={"5 mm","7 mm"}}});}
        else if(type==LAB_RADIUS||type==LAB_DIAMETER||type==LAB_EQUAL||type==LAB_CONCENTRIC){
            a=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=(type==LAB_EQUAL||type==LAB_CONCENTRIC)?7:3,.expression={"1 mm","2 mm","5 mm"}}});
            if(type==LAB_EQUAL||type==LAB_CONCENTRIC)b=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_CIRCLE,.fixed_mask=type==LAB_EQUAL?3:4,.expression={"6 mm","7 mm","2 mm"}}});
        } else {
            a=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_LINE,.fixed_mask=(type==LAB_PARALLEL||type==LAB_PERPENDICULAR)?15:3,.expression={"0","0","12 mm","9 mm"}}});
            if(type==LAB_PARALLEL||type==LAB_PERPENDICULAR)b=apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_LINE,.fixed_mask=3,.expression={"0","0","4 mm","15 mm"}}});
        }
        LabSketchConstraint c={.sketch=s,.a=a,.b=b,.type=type};strcpy(c.expression,type==LAB_ANGLE_CONSTRAINT?"45 deg":type==LAB_RADIUS?"6 mm":type==LAB_DIAMETER?"12 mm":type==LAB_DISTANCE?"20 mm":"0");apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint=c});
        if(type==LAB_HORIZONTAL||type==LAB_VERTICAL||type==LAB_ANGLE_CONSTRAINT||type==LAB_PARALLEL||type==LAB_PERPENDICULAR)apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=b?b:a,.type=LAB_DISTANCE,.expression="20 mm"}});
        LabSolvedSketch out;CHECK(!lab_solve_sketch(lab_project(e),s,&out).code);const LabSolvedElement *av=lab_solved_element(&out,a),*bv=lab_solved_element(&out,b);
        if(type==LAB_COINCIDENT||type==LAB_CONCENTRIC){near(av->value[0],bv->value[0]);near(av->value[1],bv->value[1]);}
        else if(type==LAB_EQUAL)near(av->value[2],bv->value[2]);
        else if(type==LAB_RADIUS||type==LAB_DIAMETER)near(av->value[2],.006);
        else if(type==LAB_HORIZONTAL)near(av->value[3],0);
        else if(type==LAB_VERTICAL)near(av->value[2],0);
        else if(type==LAB_DISTANCE)near(hypot(av->value[2],av->value[3]),.02);
        else if(type==LAB_ANGLE_CONSTRAINT)near(atan2(av->value[3],av->value[2]),LAB_PI/4);
        else if(type==LAB_PARALLEL)near(av->value[2]*bv->value[3]-av->value[3]*bv->value[2],0);
        else if(type==LAB_PERPENDICULAR)near(av->value[2]*bv->value[2]+av->value[3]*bv->value[3],0);
        CHECK(out.diagnostics.dof==(type==LAB_DISTANCE?1u:0u));lab_solved_sketch_free(&out);lab_editor_destroy(e);scenarios++;
    }
    LabId s;LabEditor *e=fixture(&s);
    for(unsigned i=0;i<32;i++){LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_LINE,.fixed_mask=3,.construction=true,.expression={"0","0","19 mm","2 mm"}}};LabId id=apply(e,c);apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=id,.type=LAB_HORIZONTAL}});apply(e,(LabCommand){.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.a=id,.type=LAB_DISTANCE,.expression="20 mm"}});}
    LabSolvedSketch out;CHECK(!lab_solve_sketch(lab_project(e),s,&out).code);CHECK(out.diagnostics.variables==64&&out.diagnostics.dof==0);for(size_t i=0;i<out.count;i++){near(out.elements[i].value[2],.02);near(out.elements[i].value[3],0);}lab_solved_sketch_free(&out);lab_editor_destroy(e);scenarios++;
    e=fixture(&s);for(unsigned i=0;i<129;i++)apply(e,(LabCommand){.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_POINT,.fixed_mask=3,.expression={"0","0"}}});CHECK(lab_solve_sketch(lab_project(e),s,&out).code==LAB_EVALUATION);CHECK(out.count==0&&!out.elements);lab_solved_sketch_free(&out);lab_editor_destroy(e);scenarios++;
    printf("PASS constraints: %u scenarios (all 11 relation types, 64-variable solve, explicit sketch capacity failure)\n",scenarios);
}
