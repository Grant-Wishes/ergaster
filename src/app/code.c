#include "../app/app.h"
#include "engineering_fields.h"
#include "lab/controller.h"
#include "lab/kit.h"
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The Model chapter, section Code: the program of the selected controller in the middle (line numbers, the diagnostic of the compiler drawn in the code itself and said once in a banner), the source list at
   the left (controllers with their pins, sensors), and at the right how the controller is wired to the circuit: every pin is a row that says what it reads or drives. Running the program is a question for
   Study; the live values of a running simulation are shown when there is one. Nothing the hosted CODE workspace could do is lost: new controller, source editing with validation, tick period, the part it
   belongs to, pins (type, index, source, range, PWM frequency, ADC bits), joint sensors, and the API reference. */
enum { F_PERIOD=7200,F_SOURCE=7300,F_PIN_LOW=7211,F_PIN_HIGH=7212,F_PIN_FREQUENCY=7213,F_PIN_BITS=7214,F_SENSOR_SCALE=7502,F_SENSOR_OFFSET=7503,F_SENSOR_COUNTS=7504 };
static const char *const pin_types[]={"GPIO in","GPIO out","ADC","PWM","DAC"};
static const char *const pin_details[]={"reads a digital input","writes a digital output","reads an analog input","writes a PWM duty","writes an analog output"};
struct LabCodeUi { bool ok;unsigned instructions;char message[200]; };
bool lab_code_init(LabApp *a){a->code=calloc(1,sizeof *a->code);return a->code!=NULL;}
void lab_code_destroy(LabApp *a){free(a->code);a->code=NULL;}

static LabResult error(const char *text){LabResult r={.code=LAB_INVALID};snprintf(r.message,sizeof r.message,"%s",text);return r;}
static void apply(LabApp *a,LabCommand c){LabResult r=lab_apply(a->editor,&c);lab_app_status(a,r);if(!r.code)a->simulation_running=false;}
static const LabMixedSignal *mixed(LabApp *a){return lab_simulation_mixed(lab_experiment_runtime(a->run));}
static const LabControllerDefinition *current(LabApp *a){
    const LabProject *p=lab_project(a->editor);const LabControllerDefinition *c=lab_controller(p,a->controller_selected);
    if(!c&&lab_controller_count(p)){a->controller_selected=lab_controller_at(p,0)->id;c=lab_controller(p,a->controller_selected);}
    return c;
}
static unsigned pins_of(const LabProject *p,LabId controller){unsigned n=0;for(size_t i=0;i<lab_pin_count(p);i++)if(lab_pin_at(p,i)->controller==controller)n++;return n;}
bool lab_code_wants_primary(LabApp *a){const LabControllerDefinition *c=current(a);return !c||!pins_of(lab_project(a->editor),c->id);}

/* ---------- actions ---------- */
static void new_controller(LabApp *a){
    const LabProject *p=lab_project(a->editor);LabCommand c={.kind=LAB_SET_CONTROLLER,.controller={.version=1,.period=.001}};
    snprintf(c.controller.name,sizeof c.controller.name,"Controller %" PRIu64,lab_next_id(p));
    LabResult r=lab_apply(a->editor,&c);lab_app_status(a,r);if(!r.code){a->controller_selected=r.id;a->pin_selected=0;a->electrical_selected=0;}
}
static void new_sensor(LabApp *a){
    const LabProject *p=lab_project(a->editor);const LabJointDefinition *joint=lab_joint_at(p,0);
    LabCommand command={.kind=LAB_SET_SENSOR,.sensor={.joint=joint?joint->id:0,.scale=1,.name="Encoder"}};
    LabResult r=lab_apply(a->editor,&command);lab_app_status(a,r);if(!r.code){a->electrical_selected=r.id;a->pin_selected=0;}
}
static void add_pin(LabApp *a,unsigned type){
    const LabProject *p=lab_project(a->editor);const LabControllerDefinition *c=current(a);if(!c)return;unsigned index=0;
    for(;index<16;index++){bool used=false;for(size_t i=0;i<lab_pin_count(p);i++){const LabControllerPin *pin=lab_pin_at(p,i);if(pin->controller==c->id&&pin->index==index)used=true;}if(!used)break;}
    LabResult r=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_PIN,.pin={.controller=c->id,.type=type,.index=index,.high=3.3,.frequency=1000,.bits=12}});
    lab_app_status(a,r);if(!r.code){a->pin_selected=r.id;a->electrical_selected=0;}
}
/* The compiler says "... at byte N": the number places the diagnostic in the code, the rest is the message. */
static void diagnose(LabApp *a,const char *source){
    struct LabCodeUi *u=a->code;LabControlProgram program;LabResult r=lab_controller_compile(source,&program);
    u->ok=!r.code;u->instructions=r.code?0:program.count;u->message[0]=0;
    if(r.code){snprintf(u->message,sizeof u->message,"%s",r.message);char *at=strstr(u->message," at byte ");long byte=-1;if(at){byte=atol(at+9);*at=0;}lab_ui_text_diagnostic(&a->ui,byte,u->message);}
    else lab_ui_text_diagnostic(&a->ui,-1,NULL);
}

/* ---------- the program in the middle ---------- */
void lab_code_centre(LabApp *a,LabRect view){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);struct LabCodeUi *u=a->code;(void)view;const LabDesign *d=lab_design();
    const LabControllerDefinition *c=current(a);
    lab_open(t,(LabNodeSpec){.id="centre",.axis=LAB_LAY_COLUMN,.w=LAB_GROW(1),.pad=12,.gap=8,.paint=LAB_PAINT_SURFACE});
    lab_open(t,(LabNodeSpec){.id="head",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="name",.text=c?c->name:"Code",.w=LAB_GROW(1),.ts={.size=d->t_headline,.role=LAB_ROLE_TEXT,.min_chars=6}});
    if(c){const char *src=a->ui.focus==F_SOURCE?a->ui.edit:c->source;diagnose(a,src);char word[48];snprintf(word,sizeof word,u->ok?"%u instruction%s":"Does not compile",u->instructions,u->instructions==1?"":"s");
        lab_kit_pill(t,"status",0,word,u->ok?LAB_PILL_SUCCESS:LAB_PILL_ERROR);}
    else lab_ui_text_diagnostic(&a->ui,-1,NULL);
    lab_close(t);
    lab_open(t,(LabNodeSpec){.id="tools",.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});
    bool none=!c,bare=c&&!pins_of(p,c->id);
    lab_kit_button(t,"cnew",0,"New controller",LAB_ICON_ADD,none?LAB_BUTTON_PRIMARY:LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_kit_button(t,"cpin",0,"Add pin",LAB_ICON_ADD,bare?LAB_BUTTON_PRIMARY:LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT|(c?0:LAB_NODE_DISABLED),LAB_FIT);
    lab_kit_button(t,"cnew-sensor",0,"New joint sensor",LAB_ICON_ADD,LAB_BUTTON_SECONDARY,LAB_KIT_COMPACT,LAB_FIT);
    if(c)lab_kit_button(t,"cvalidate",0,"Validate",LAB_ICON_CHECK,LAB_BUTTON_TERTIARY,LAB_KIT_COMPACT,LAB_FIT);
    lab_close(t);
    if(!c){
        lab_open(t,(LabNodeSpec){.id="empty",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.gap=8});
        lab_leaf(t,(LabNodeSpec){.text="No controller yet",.ts={.size=d->t_title,.bold=true,.role=LAB_ROLE_MUTED}});
        lab_leaf(t,(LabNodeSpec){.text="A controller is a small program that reads inputs and writes outputs on every tick.",.w=((LabSize){LAB_SZ_FIT,0,0,420}),.ts={.size=d->t_body,.role=LAB_ROLE_MUTED,.overflow=LAB_TEXT_WRAP,.align=LAB_TEXT_CENTERED}});
        lab_close(t);lab_close(t);return;
    }
    if(!u->ok)lab_kit_banner(t,"error",LAB_BANNER_ERROR,"The program does not compile",u->message);
    lab_leaf(t,(LabNodeSpec){.id="source",.leaf=LAB_LEAF_FIELD,.flags=LAB_NODE_CODE,.field_id=F_SOURCE,.text=c->source,.w=LAB_FILL,.h=((LabSize){LAB_SZ_GROW,1,160,0})});
    const LabControllerRuntime *live=lab_mixed_controller(mixed(a),c->id);char line[200];
    if(live)snprintf(line,sizeof line,"Running: t %.6g s · %" PRIu64 " ticks · %s",live->time,live->execution.ticks,live->failed?"failed":"ready");
    else snprintf(line,sizeof line,"Enter inserts a line · ⌘Enter validates · state s0…s15 persists between ticks");
    lab_leaf(t,(LabNodeSpec){.id="foot",.text=line,.ts={.size=d->t_caption,.role=live&&live->failed?LAB_ROLE_ERROR:LAB_ROLE_MUTED,.min_chars=8}});
    lab_close(t);
}

/* ---------- the inspector: how the controller is wired ---------- */
static void api_reference(LabTree *t){
    static const char *const reference[]={"Inputs","adc_read(index) · sampled ADC","gpio_read(index) · digital input","Outputs","pwm_set(index, duty) · 0…1","gpio_write(index, value)","dac_set(index, value)","Math and state","clamp(value, low, high)","min(a, b), max(a, b), abs(x)","dt · controller tick in seconds","s0…s15 · persistent state"};
    for(unsigned i=0;i<sizeof reference/sizeof *reference;i++){bool head=i==0||i==3||i==7;if(head)lab_kit_section_title(t,reference[i]);else lab_model_caption(t,reference[i],LAB_ROLE_MUTED);}
}
static void pin_view(LabApp *a,const LabControllerPin *pin){
    LabTree *t=a->tree;char label[96],name[128];
    snprintf(label,sizeof label,"%s %u",pin_types[pin->type<5?pin->type:0],pin->index);lab_kit_section_title(t,"SELECTED PIN");
    lab_model_caption(t,label,LAB_ROLE_TEXT);
    lab_engineering_reference_name(a,"pin","source",pin->source,name,sizeof name);
    lab_model_choice_row(t,"psrc",0,pin->type==LAB_PIN_ADC||pin->type==LAB_PIN_GPIO_IN?"Reads":"Drives",name,true);
    lab_model_quantity_row(t,F_PIN_LOW,"Low value",pin->low,"",132);lab_model_quantity_row(t,F_PIN_HIGH,"High value",pin->high,"",132);
    if(pin->type==LAB_PIN_PWM)lab_model_quantity_row(t,F_PIN_FREQUENCY,"PWM frequency",pin->frequency,"Hz",132);
    if(pin->type==LAB_PIN_ADC)lab_model_quantity_row(t,F_PIN_BITS,"ADC bits",pin->bits,"",132);
    const LabPinState *live=lab_mixed_pin(mixed(a),pin->id);
    if(live){char v[64];lab_kit_section_title(t,"LIVE");snprintf(v,sizeof v,"%.5g",live->value);lab_kit_row_value(t,"lo",0,"Output",v,LAB_ROLE_TEXT);snprintf(v,sizeof v,"%.5g",live->sampled);lab_kit_row_value(t,"ls",0,"ADC",v,LAB_ROLE_TEXT);}
}
static void controller_view(LabApp *a,const LabControllerDefinition *c){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);bool details=lab_model_details_open(a);char name[128];
    lab_model_header(a,c->name,"Controller",false);
    lab_model_quantity_row(t,F_PERIOD,"Tick period",c->period,"s",132);
    lab_kit_section_title(t,"WIRING");
    unsigned n=0;
    for(size_t i=0;i<lab_pin_count(p);i++){const LabControllerPin *pin=lab_pin_at(p,i);if(pin->controller!=c->id)continue;n++;
        char label[64],trailing[160];snprintf(label,sizeof label,"%s %u",pin_types[pin->type<5?pin->type:0],pin->index);
        lab_engineering_reference_name(a,"pin","source",pin->source,name,sizeof name);
        if(pin->source)snprintf(trailing,sizeof trailing,"%s %.50s",pin->type==LAB_PIN_GPIO_IN||pin->type==LAB_PIN_ADC?"←":"→",name);else snprintf(trailing,sizeof trailing,"not connected");
        lab_model_list_row(a->tree,"bind",(unsigned)i,LAB_ICON_WIRE,label,trailing,0,pin->id==a->pin_selected?LAB_NODE_SELECTED:0,LAB_ROLE_TEXT);}
    if(!n)lab_model_caption(t,"No pin yet: add one to connect the program to the circuit.",LAB_ROLE_MUTED);
    const LabControllerPin *pin=lab_pin(p,a->pin_selected);if(pin&&pin->controller==c->id)pin_view(a,pin);
    lab_kit_hairline(t,false);lab_model_details_toggle(a);
    if(details){
        lab_engineering_reference_name(a,"controller","entity",c->entity,name,sizeof name);lab_model_choice_row(t,"cent",0,"Part",name,true);
        lab_kit_section_title(t,"PROGRAMMING INTERFACE");api_reference(t);
    }
}
static void sensor_view(LabApp *a,const LabSensorDefinition *s){
    LabTree *t=a->tree;char name[128];
    lab_model_header(a,s->name,"Ideal sensor",false);
    lab_model_choice_row(t,"stype",0,"Measures",s->type?"Angular velocity":"Encoder angle",true);
    lab_engineering_reference_name(a,"sensor","joint",s->joint,name,sizeof name);lab_model_choice_row(t,"sjoint",0,"Revolute joint",name,true);
    lab_engineering_reference_name(a,"sensor","entity",s->entity,name,sizeof name);lab_model_choice_row(t,"sentity",0,"Part",name,true);
    lab_model_quantity_row(t,F_SENSOR_SCALE,"Scale",s->scale,"",132);lab_model_quantity_row(t,F_SENSOR_OFFSET,"Offset",s->offset,"",132);
    lab_model_quantity_row(t,F_SENSOR_COUNTS,"Counts per turn",s->resolution,"",132);lab_model_caption(t,"0 means a continuous reading.",LAB_ROLE_MUTED);
}
void lab_code_inspector(LabApp *a){
    const LabProject *p=lab_project(a->editor);const LabSensorDefinition *s=lab_sensor(p,a->electrical_selected);const LabControllerDefinition *c=current(a);
    if(s)sensor_view(a,s);
    else if(c)controller_view(a,c);
    else{lab_model_header(a,"Code",NULL,false);lab_model_caption(a->tree,"Add a controller, then give it pins to read and drive the circuit.",LAB_ROLE_MUTED);}
}

/* ---------- results of the frame ---------- */
void lab_code_after_run(LabApp *a){
    LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);unsigned i;char out[1024];double v;
    if(lab_clicked(t,"cnew")){new_controller(a);return;}
    if(lab_clicked(t,"cnew-sensor")){new_sensor(a);return;}
    if(lab_clicked(t,"cpin")){lab_ui_overlay_open(&a->ui,lab_id("pins"),LAB_LAYER_POPOVER,false);return;}
    const LabSensorDefinition *s=lab_sensor(p,a->electrical_selected);
    if(s){LabSensorDefinition copy=*s;bool edit=false;
        if(lab_clicked(t,"stype")){copy.type=!copy.type;edit=true;}
        if(lab_clicked(t,"sjoint")){copy.joint=lab_engineering_reference_next(a,"sensor","joint",copy.joint);edit=true;}
        if(lab_clicked(t,"sentity")){copy.entity=lab_engineering_reference_next(a,"sensor","entity",copy.entity);edit=true;}
        if(lab_quantity_result(t,F_SENSOR_SCALE,&v)){copy.scale=v;edit=true;}
        if(lab_quantity_result(t,F_SENSOR_OFFSET,&v)){copy.offset=v;edit=true;}
        if(lab_quantity_result(t,F_SENSOR_COUNTS,&v)){if(v>=0&&v<=10000000&&floor(v)==v){copy.resolution=(unsigned)v;edit=true;}else lab_app_status(a,error("Counts per turn: a whole number, 0 for continuous"));}
        if(edit)apply(a,(LabCommand){.kind=LAB_SET_SENSOR,.id=copy.id,.sensor=copy});
        return;
    }
    const LabControllerDefinition *c=current(a);if(!c)return;
    LabControllerDefinition copy=*c;bool edit=false;
    if(lab_clicked(t,"cvalidate")){LabControlProgram program;const char *src=a->ui.focus==F_SOURCE?a->ui.edit:c->source;LabResult r=lab_controller_compile(src,&program);if(!r.code)snprintf(r.message,sizeof r.message,"Validated %u deterministic instructions",program.count);lab_app_status(a,r);}
    if(lab_field_result(t,F_SOURCE,out,sizeof out)){if(strlen(out)>=sizeof copy.source)lab_app_status(a,error("Program exceeds 767 source bytes"));else{strcpy(copy.source,out);edit=true;}}
    if(lab_quantity_result(t,F_PERIOD,&v)){copy.period=v;edit=true;}
    if(lab_clicked(t,"cent")){copy.entity=lab_engineering_reference_next(a,"controller","entity",copy.entity);edit=true;}
    if(edit){apply(a,(LabCommand){.kind=LAB_SET_CONTROLLER,.id=copy.id,.controller=copy});return;}
    if(lab_clicked_idx(t,"bind",&i)&&i<lab_pin_count(p)){a->pin_selected=lab_pin_at(p,i)->id;return;}
    const LabControllerPin *pin=lab_pin(p,a->pin_selected);
    if(pin&&pin->controller==c->id){LabControllerPin q=*pin;bool changed=false;
        if(lab_clicked(t,"psrc")){q.source=lab_engineering_reference_next(a,"pin","source",q.source);changed=true;}
        if(lab_quantity_result(t,F_PIN_LOW,&v)){q.low=v;changed=true;}
        if(lab_quantity_result(t,F_PIN_HIGH,&v)){q.high=v;changed=true;}
        if(lab_quantity_result(t,F_PIN_FREQUENCY,&v)){q.frequency=v;changed=true;}
        if(lab_quantity_result(t,F_PIN_BITS,&v)){if(v>=1&&v<=24&&floor(v)==v){q.bits=(unsigned)v;changed=true;}else lab_app_status(a,error("ADC bits: a whole number from 1 to 24"));}
        if(changed)apply(a,(LabCommand){.kind=LAB_SET_PIN,.id=q.id,.pin=q});
    }
}

/* ---------- popovers ---------- */
void lab_code_overlays(LabApp *a){
    LabTree *t=a->overlay_tree;LabRect anchor;
    if(lab_node_rect_named(a->tree,"cpin",0,&anchor)&&lab_kit_popover_begin(t,&a->ui,"pins",anchor,LAB_PLACE_BELOW,280)){
        for(unsigned k=0;k<5;k++)lab_model_menu_item(t,"ptype",k,pin_types[k],pin_details[k],LAB_ICON_WIRE);
        lab_kit_popover_end(t);
    }
}
void lab_code_overlays_after(LabApp *a){
    LabTree *t=a->overlay_tree;unsigned i;
    if(lab_clicked_idx(t,"ptype",&i)){lab_ui_overlay_close(&a->ui,lab_id("pins"));add_pin(a,i);}
}
