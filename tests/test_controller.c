#include "lab/mixed_signal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL controller %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static unsigned scenarios;
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);return r.id;}
static void success(LabResult r){if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);}
static LabResult read_value(void *context,unsigned pin,bool analog,double *v){(void)pin;(void)analog;*v=*(double*)context;return (LabResult){0};}
static LabResult write_value(void *context,unsigned pin,unsigned type,double v){(void)pin;(void)type;*(double*)context=v;return (LabResult){0};}
static void compiler_vm(void){
    LabControlProgram p;success(lab_controller_compile("s0 = s0 + dt*(2-adc_read(0)); pwm_set(1, clamp(s0 + 0.1*(2-adc_read(0)), -1, 1));",&p));
    LabControlState s={0};double io_value=1;LabControllerIO io={&io_value,read_value,write_value};success(lab_controller_execute(&p,&s,&io,0,.01));CHECK(fabs(s.state[0]-.01)<1e-14&&fabs(io_value-.11)<1e-14);CHECK(s.ticks==1);
    success(lab_controller_compile("s0 = select(time >= 1, max(2, 3), min(4, 5)); gpio_write(0, s0 == 3);",&p));success(lab_controller_execute(&p,&s,&io,1,.01));CHECK(s.state[0]==3&&io_value==1);
    LabControlState old=s;success(lab_controller_compile("s0 = 99; pwm_set(0, 1/0);",&p));CHECK(lab_controller_execute(&p,&s,&io,0,.01).code==LAB_EVALUATION);CHECK(!memcmp(&old,&s,sizeof s));
    const char *invalid[]={"fopen(0);","while (1) {}","s99 = 1;","pwm_set(16, 1);","s0 = nan;","s0=1e999;","s0=1","system(1);","s0=*1;","s0=adc_read(s0);"};
    for(size_t i=0;i<sizeof invalid/sizeof invalid[0];i++)CHECK(lab_controller_compile(invalid[i],&p).code!=LAB_OK);
    unsigned rejected=0;const char *source="s0 = 1 + 2 * 3; pwm_set(0, clamp(s0/10, 0, 1));";size_t n=strlen(source);uint32_t random=17;
    for(unsigned i=0;i<1000;i++){char mutated[128];strcpy(mutated,source);random=random*1664525+1013904223;mutated[random%n]=(char)(32+(random>>16)%95);LabResult r=lab_controller_compile(mutated,&p);if(r.code)rejected++;else{LabControlState x={0};double val=0;LabControllerIO test={&val,read_value,write_value};r=lab_controller_execute(&p,&x,&test,0,.001);CHECK(r.code==LAB_OK||r.code==LAB_EVALUATION);}}
    printf("controller compiler mutations: 1000 inputs, %u rejected\n",rejected);scenarios+=5;
}
static LabId make_signal(LabEditor *e,const char *name,unsigned initial){LabCommand c={.kind=LAB_SET_SIGNAL,.signal={.initial=initial}};snprintf(c.signal.name,sizeof c.signal.name,"%s",name);return apply(e,c);}
static LabId pin(LabEditor *e,LabId ctl,unsigned index,unsigned type,LabId source){return apply(e,(LabCommand){.kind=LAB_SET_PIN,.pin={.controller=ctl,.source=source,.index=index,.type=type,.low=0,.high=3.3,.frequency=1000,.bits=12}});}
static void events_and_pwm(void){
    LabEditor *e=lab_editor_create();CHECK(e);LabId output=make_signal(e,"PWM",0),input=make_signal(e,"input",0),inverted=make_signal(e,"inverted",1),gpio=make_signal(e,"GPIO",0);
    LabId controller=apply(e,(LabCommand){.kind=LAB_SET_CONTROLLER,.controller={.version=1,.period=.001,.name="Clock test",.source="s0 = timer_get(); pwm_set(0, 0.25); gpio_write(1, time >= 0.003); s1 = gpio_read(2);"}});
    LabId pwm=pin(e,controller,0,LAB_PIN_PWM,output);pin(e,controller,1,LAB_PIN_GPIO_OUT,gpio);pin(e,controller,2,LAB_PIN_GPIO_IN,input);
    apply(e,(LabCommand){.kind=LAB_SET_LOGIC,.logic={.input_a=input,.output=inverted,.type=LAB_LOGIC_NOT,.delay=.0001}});
    LabMixedSignal *m=NULL;success(lab_mixed_create(lab_project(e),NULL,NULL,&m));success(lab_mixed_schedule_signal(m,input,LAB_LOGIC_1,.002));success(lab_mixed_advance(m,.01));
    const LabControllerRuntime *c=lab_mixed_controller(m,controller);CHECK(c->execution.ticks==11&&fabs(c->execution.state[0]-.01)<1e-14&&c->execution.state[1]==1);CHECK(lab_mixed_signal(m,gpio)==1&&lab_mixed_signal(m,inverted)==0);
    const LabPinState *p=lab_mixed_pin(m,pwm);CHECK(p->edges==21&&p->cycles==11&&p->value==.25);double rise=-1;unsigned pulses=0;bool gpio_at_time=false;
    for(size_t i=0;i<lab_mixed_event_count(m);i++){const LabMixedEvent *v=lab_mixed_event_at(m,i);if(v->target==pwm&&v->kind==2){if(v->value==1)rise=v->time;else{CHECK(rise>=0&&fabs(v->time-rise-.00025)<1e-14);pulses++;}}if(v->target==gpio&&v->kind==0&&v->value==1){CHECK(fabs(v->time-.003)<1e-14);gpio_at_time=true;}}
    CHECK(pulses==10&&gpio_at_time);size_t count=lab_mixed_event_count(m);LabMixedEvent *events=malloc(count*sizeof *events);CHECK(events);for(size_t i=0;i<count;i++)events[i]=*lab_mixed_event_at(m,i);
    success(lab_mixed_reset(m));success(lab_mixed_schedule_signal(m,input,LAB_LOGIC_1,.002));success(lab_mixed_advance(m,.004));success(lab_mixed_advance(m,.01));CHECK(lab_mixed_event_count(m)==count);for(size_t i=0;i<count;i++){const LabMixedEvent *v=lab_mixed_event_at(m,i);CHECK(v->time==events[i].time&&v->target==events[i].target&&v->kind==events[i].kind&&v->value==events[i].value);}
    free(events);lab_mixed_destroy(m);lab_editor_destroy(e);scenarios+=4;
}
static void adc_comparator(void){
    LabEditor *e=lab_editor_create();LabId ground=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="g",.ground=1}}),input=apply(e,(LabCommand){.kind=LAB_SET_ENET,.enet={.name="analog"}});
    LabElectricalDevice d=lab_device_default(LAB_E_VOLTAGE);d.parameter[0]=1.65;LabId source=apply(e,(LabCommand){.kind=LAB_SET_DEVICE,.device=d});
    for(unsigned k=0;k<2;k++){LabElectricalTerminal t=*lab_device_terminal(lab_project(e),source,k);t.net=k?ground:input;apply(e,(LabCommand){.kind=LAB_SET_TERMINAL,.id=t.id,.terminal=t});}
    LabId logic=make_signal(e,"threshold",0);apply(e,(LabCommand){.kind=LAB_SET_LOGIC,.logic={.type=LAB_LOGIC_COMPARATOR,.input_a=input,.output=logic,.delay=1e-6,.threshold=1}});
    LabId controller=apply(e,(LabCommand){.kind=LAB_SET_CONTROLLER,.controller={.name="ADC test",.version=1,.period=.001,.source="s0 = adc_read(0); s1 = gpio_read(1);"}});LabId adc=pin(e,controller,0,LAB_PIN_ADC,input);pin(e,controller,1,LAB_PIN_GPIO_IN,logic);
    LabMixedSignal *m=NULL;success(lab_mixed_create(lab_project(e),NULL,NULL,&m));success(lab_mixed_advance(m,.002));double value=lab_mixed_pin(m,adc)->sampled;CHECK(fabs(value-1.65)<=3.3/4095);CHECK(lab_mixed_controller(m,controller)->execution.state[1]==1);CHECK(lab_mixed_signal(m,logic)==1);printf("ADC: %.9g V from 1.65 V, 12 bits; comparator delay and GPIO bridge PASS\n",value);lab_mixed_destroy(m);lab_editor_destroy(e);scenarios+=2;
}
static void logic_truth_tables(void){
    for(unsigned type=LAB_LOGIC_AND;type<=LAB_LOGIC_OR;type++)for(unsigned x=0;x<4;x++)for(unsigned y=0;y<4;y++){
        LabEditor *e=lab_editor_create();CHECK(e);LabId a=make_signal(e,"a",x),b=make_signal(e,"b",y),o=make_signal(e,"o",LAB_LOGIC_X);
        apply(e,(LabCommand){.kind=LAB_SET_LOGIC,.logic={.input_a=a,.input_b=b,.output=o,.type=type,.delay=1e-6}});LabMixedSignal *m=NULL;success(lab_mixed_create(lab_project(e),NULL,NULL,&m));success(lab_mixed_advance(m,2e-6));
        unsigned expected=type==LAB_LOGIC_AND?((x==0||y==0)?0:(x==1&&y==1)?1:2):((x==1||y==1)?1:(x==0&&y==0)?0:2);CHECK(lab_mixed_signal(m,o)==expected);lab_mixed_destroy(m);lab_editor_destroy(e);
    }
    scenarios++;
}
int main(void){compiler_vm();events_and_pwm();adc_comparator();logic_truth_tables();printf("PASS controller/digital: %u scenarios, restricted compiler/VM, GPIO/PWM timing, quantized ADC, comparator, deterministic split advance/reset\n",scenarios);return 0;}
