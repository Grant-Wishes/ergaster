/* Portable model of Mac behavior. Deliberately NOT the native backend. */
#ifndef LAB_PLATFORM_MACOS_TEST
#error This executable is explicitly a portable mock
#endif
#include "lab/platform.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void){
    char path[LAB_PATH_CAP];assert(lab_default_state_path(path,sizeof path,true,"/Users/工程",NULL));
    assert(!strcmp(path,"/Users/工程/Library/Application Support/" LAB_PRODUCT_ID));
    assert(lab_default_state_path(path,sizeof path,false,"/home/user","/custom/state"));assert(!strcmp(path,"/custom/state/" LAB_PRODUCT_ID));
    assert(!lab_default_state_path(path,sizeof path,true,NULL,NULL));
    LabDisplayMetrics m=lab_display_metrics(2880,1800,2);assert(m.logical_width==1440&&m.logical_height==900);
    float x=1440,y=900;lab_display_point(&m,&x,&y);assert(x==720&&y==450);
    assert(lab_shortcut(true,'A',false,true,false)==LAB_ACTION_SELECT_ALL);
    assert(lab_shortcut(true,'C',false,true,false)==LAB_ACTION_COPY);
    assert(lab_shortcut(true,'V',false,true,false)==LAB_ACTION_PASTE);
    assert(lab_shortcut(true,'Y',false,true,false)==LAB_ACTION_NONE);
    puts("macOS behavior MOCK ONLY: paths, Retina resize and Command shortcuts PASS; Cocoa/Metal NOT compiled");
}
