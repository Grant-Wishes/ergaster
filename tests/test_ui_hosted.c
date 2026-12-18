/* Surfaces that are still drawn by the old editors (hosted inside the new shell, declared "to migrate") are not under the hard layout gate, but they may not get worse and the known defects
   must stay closed. Every hosted state is built by the real application, headless, at five window sizes, and the draw log of the canvas counts: text cut by the clip in force, text outside the
   window, and text drawn under the status bar or the console. The counts are compared with the committed baseline (tests/fixtures/ui_hosted_baseline.txt): they may go down, never up.
   `test_ui_hosted --write` rewrites the baseline after a deliberate improvement. */
#include "../src/app/app.h"
#include "lab/structural.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
typedef struct { const char *name,*project;void (*setup)(LabApp *); } State;
static const float sizes[][2]={{1024,640},{1280,800},{1440,900},{1920,1080},{2560,1440}};
static void run(LabApp *a,int w,int h,unsigned n){for(unsigned i=0;i<n;i++)lab_app_frame(a,w,h);}
static void simulate_mech(LabApp *a){a->structural_panel=a->thermal_panel=a->fluid_panel=false;a->mechanics_domain=true;lab_app_open_chapter(a,LAB_CHAPTER_STUDY);}
static void simulate_thermal(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_STUDY);a->thermal_panel=true;a->structural_panel=a->fluid_panel=false;}
static void simulate_fluid(LabApp *a){lab_app_open_chapter(a,LAB_CHAPTER_STUDY);a->fluid_panel=true;a->structural_panel=a->thermal_panel=false;}
static void analyze_mech(LabApp *a){a->structural_panel=a->thermal_panel=a->fluid_panel=false;a->mechanics_domain=true;lab_app_open_chapter(a,LAB_CHAPTER_RESULT);}
static void build_thermal(LabApp *a){lab_app_open_section(a,LAB_SECTION_SHAPE);a->thermal_panel=true;}
static void build_fluid(LabApp *a){lab_app_open_section(a,LAB_SECTION_SHAPE);a->fluid_panel=true;}
static const State states[]={
    {"study: mechanics","build/controlled-arm.lab",simulate_mech},{"study: thermal","build/thermal-motor.lab",simulate_thermal},{"study: fluids","build/cfd-channel.lab",simulate_fluid},
    {"result: mechanics","build/controlled-arm.lab",analyze_mech},
    {"model: thermal network","build/thermal-motor.lab",build_thermal},{"model: fluid network","build/cfd-channel.lab",build_fluid},
};
#include "ui_state.h"
int main(int argc,char **argv){
    lab_test_ui_state();
    bool write=argc>1&&!strcmp(argv[1],"--write");const char *baseline_path="tests/fixtures/ui_hosted_baseline.txt";
    FILE *out=write?fopen(baseline_path,"w"):NULL;char baseline[256][160];unsigned baseline_count=0;
    if(!write){FILE *f=fopen(baseline_path,"r");if(f){while(baseline_count<256&&fgets(baseline[baseline_count],sizeof baseline[0],f)){size_t n=strlen(baseline[baseline_count]);while(n&&baseline[baseline_count][n-1]=='\n')baseline[baseline_count][--n]=0;baseline_count++;}fclose(f);}}
    unsigned worse=0,measured=0,missing=0;
    for(unsigned k=0;k<sizeof states/sizeof *states;k++)for(unsigned s=0;s<5;s++){
        FILE *probe=fopen(states[k].project,"r");if(!probe){missing++;continue;}fclose(probe);
        LabApp *a=calloc(1,sizeof *a);CHECK(a&&lab_app_init(a,states[k].project,false));lab_theme_set(LAB_THEME_LIGHT,false);a->display_scale=1;
        float w=sizes[s][0],h=sizes[s][1];states[k].setup(a);run(a,(int)w,(int)h,4);
        LabTextLog log={0};lab_text_log_begin(&a->canvas,&log,(LabRect){0,h-44,w,44});run(a,(int)w,(int)h,1);lab_text_log_end(&a->canvas);
        char key[160];snprintf(key,sizeof key,"%s @ %.0fx%.0f",states[k].name,w,h);
        char line[200];snprintf(line,sizeof line,"%s | cut=%u outside=%u under_status=%u",key,log.cut,log.outside_window,log.under_reserved);
        CHECK(log.count>5&&!a->canvas.overflow);
        measured++;
        if(write)fprintf(out,"%s\n",line);
        else{bool found=false;for(unsigned i=0;i<baseline_count;i++)if(!strncmp(baseline[i],key,strlen(key))&&baseline[i][strlen(key)]==' '){found=true;unsigned c,o,u;if(sscanf(baseline[i]+strlen(key),"| cut=%u outside=%u under_status=%u",&c,&o,&u)==3){
            if(log.cut>c||log.outside_window>o||log.under_reserved>u){fprintf(stderr,"WORSE: %s (baseline cut=%u outside=%u under_status=%u)\n",line,c,o,u);worse++;}}}
            if(!found){fprintf(stderr,"NEW state without a baseline: %s\n",line);worse++;}}
        if(getenv("LAB_UI_REPORT"))printf("%s\n",line);
        free(log.items);lab_app_destroy(a);free(a);
    }
    if(out)fclose(out);
    CHECK(measured>=25&&!missing);CHECK(!worse);   /* the Assistant left the hosted surfaces in UI-3 (five states): thirty remain */
    printf("PASS: hosted surfaces do not get worse, %u states measured against %s, %d assertions\n",measured,write?"(baseline written)":baseline_path,checks);
    return 0;
}
