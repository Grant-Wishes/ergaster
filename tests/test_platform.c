#include "lab/platform.h"
#include "lab/utf8.h"
#include "lab/ui.h"
#include "lab/core.h"
#include <assert.h>
#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
int main(void){
    _Static_assert(sizeof(uint64_t)==8&&sizeof(uint32_t)==4,"exact integer widths");
    _Static_assert(sizeof(double)==8&&DBL_MANT_DIG==53&&DBL_MAX_EXP==1024,"binary64 required");
    LabDisplayMetrics m=lab_display_metrics(2560,1600,2);assert(m.logical_width==1280&&m.logical_height==800&&m.scale_x==2);
    float x=400,y=100;lab_display_point(&m,&x,&y);assert(x==200&&y==50);
    m=lab_display_metrics(1920,1080,1.5f);assert(m.logical_width==1280&&m.logical_height==720);
    assert(lab_shortcut(true,'Z',false,true,false)==LAB_ACTION_UNDO);
    assert(lab_shortcut(true,'Z',false,true,true)==LAB_ACTION_REDO);
    assert(lab_shortcut(true,'S',true,false,false)==LAB_ACTION_NONE);
    assert(lab_shortcut(false,'S',true,false,false)==LAB_ACTION_SAVE);
    char path[512];assert(lab_path_join(path,sizeof path,"/Users/工程/Parts/","Pièce.lab")&&!strcmp(path,"/Users/工程/Parts/Pièce.lab"));
    assert(!lab_path_join(path,4,"abc","def"));assert(!lab_path_join(path,sizeof path,"abc","/absolute"));
    assert(setenv("LAB_STATE_DIR",".local/platform-test",1)==0);assert(setenv("LAB_RESOURCE_DIR",".",1)==0);assert(lab_paths_init(NULL));assert(lab_state_path(path,sizeof path,"project.lab"));assert(!strcmp(path,".local/platform-test/project.lab"));
    assert(lab_resource_path(path,sizeof path,"tools/agent_provider.py"));assert(!strcmp(path,"./tools/agent_provider.py"));
    double start=lab_monotonic_seconds();assert(start>0&&lab_monotonic_seconds()>=start);
    assert(setenv("LAB_TEST_SECRET","synthetic",1)==0);assert(lab_secret_read(LAB_SECRET_ENVIRONMENT,"LAB_TEST_SECRET",path,sizeof path)&&!strcmp(path,"synthetic"));assert(!lab_secret_read(LAB_SECRET_KEYCHAIN,"not-implemented",path,sizeof path)&&!path[0]);unsetenv("LAB_TEST_SECRET");
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));close(pair[1]);assert(lab_socket_send(pair[0],"x",1)==-1);close(pair[0]);
    assert(lab_utf8_valid("Pièce 工程 🔧",strlen("Pièce 工程 🔧"),false));
    assert(!lab_utf8_valid("\xc0\xaf",2,false));assert(!lab_utf8_valid("\xed\xa0\x80",3,false));assert(!lab_utf8_valid("\xf0\x90",2,false));
    char text[64]="Pièce 🔧";lab_utf8_backspace(text);assert(!strcmp(text,"Pièce "));
    LabUi ui={.focus=1};lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_TEXT,.character=0x1f527});assert(!strcmp(ui.edit,"🔧"));lab_ui_event(&ui,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_BACKSPACE});assert(!ui.edit[0]);
    LabEditor *e=lab_editor_create(),*loaded=lab_editor_create();assert(e&&loaded);
    LabResult r=lab_apply(e,&(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="Pièce 工程 🔧",.box={{1,2,3}}});assert(!r.code);
    assert(!lab_save(e,".local/platform-test/Pièce.lab").code);assert(!lab_load(loaded,".local/platform-test/Pièce.lab").code);assert(!strcmp(lab_entity(lab_project(loaded),r.id)->name,"Pièce 工程 🔧"));
    char output[1024];assert(!lab_console(loaded,"entity.rename 1 \"轴承\"\r\n",output,sizeof output).code);
    lab_editor_destroy(e);lab_editor_destroy(loaded);
    puts("Platform portable/mock tests: Retina, Command actions, paths, timer, secrets, SIGPIPE, UTF-8, persistence and CRLF PASS (not native macOS validation)");
}
