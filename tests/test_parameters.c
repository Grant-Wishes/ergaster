#include "lab/parameters.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1); } } while(0)
static bool resolve(void *context,const char *name,LabQuantity *q) {
    (void)context;if(strcmp(name,"width")) return false;*q=(LabQuantity){0.08,{1,0}};return true;
}
int main(void) {
    const char *lengths[]={"25 mm","2.5 cm","25000 um","0.025 m","1 in - 0.4 mm","(width - 30 mm) / 2"};
    for(size_t i=0;i<sizeof lengths/sizeof lengths[0];i++) { LabExpressionResult r=lab_expression_as(lengths[i],LAB_LENGTH,resolve,NULL);CHECK(r.ok && fabs(r.quantity.value-0.025)<1e-14); }
    LabExpressionResult r=lab_expression_as("90 deg",LAB_ANGLE,NULL,NULL);CHECK(r.ok && fabs(r.quantity.value-LAB_PI/2)<1e-14);
    r=lab_expression("width * width",resolve,NULL);CHECK(r.ok && r.quantity.dimension.length==2);
    r=lab_expression_as("width / 10 mm",LAB_SCALAR,resolve,NULL);CHECK(r.ok && fabs(r.quantity.value-8)<1e-12);
    const char *bad[]={"5 mm + 3 deg","1 / 0","nan","inf","0x10","1e309","unknown","(2 mm","2 mm junk","","1 + 2 mm","width / (width-width)"};
    for(size_t i=0;i<sizeof bad/sizeof bad[0];i++) CHECK(!lab_expression(bad[i],resolve,NULL).ok);
    CHECK(!lab_expression_as("25",LAB_LENGTH,NULL,NULL).ok);CHECK(lab_expression_as("0",LAB_LENGTH,NULL,NULL).ok);
    CHECK(lab_parameter_name_valid("plate_width"));CHECK(!lab_parameter_name_valid("mm"));CHECK(!lab_parameter_name_valid("2width"));
    unsigned rng=17;char mutation[64];
    for(int i=0;i<1000;i++) { strcpy(mutation,"(width + 20 mm) / 2");rng=rng*1664525u+1013904223u;mutation[rng%strlen(mutation)]=(char)(32+(rng>>16)%95);r=lab_expression(mutation,resolve,NULL);CHECK(!r.ok || isfinite(r.quantity.value)); }
    puts("PASS parameters: units, dimensional algebra, grammar errors and 1000 deterministic mutations");return 0;
}
