#ifndef LAB_TEST_UI_STATE_H
#define LAB_TEST_UI_STATE_H
#include <errno.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>

/* Directly running a UI test must never default to the person's settings. */
static void lab_test_ui_state(void){
    if(getenv("LAB_STATE_DIR")&&*getenv("LAB_STATE_DIR"))return;
    if(mkdir("tmp",0700)&&errno!=EEXIST){perror("UI test directory");exit(1);}
    char path[4096];
    if(!getcwd(path,sizeof path)){perror("working directory");exit(1);}
    size_t n=0;while(path[n])n++;
    if(n+32>=sizeof path){fputs("Test state path too long\n",stderr);exit(1);}
    snprintf(path+n,sizeof path-n,"/tmp/ui-test-XXXXXX");
    if(!mkdtemp(path)||setenv("LAB_STATE_DIR",path,1)){perror("UI test state");exit(1);}
}
#endif
