#include "../app/app.h"
#include <math.h>
#include "engineering_fields.h"
#include <inttypes.h>
#include <string.h>
#include <time.h>
#include "lab/platform.h"
#include <dirent.h>
#define ui_ink (lab_design()->text)
#define ui_muted (lab_design()->muted)
#define ui_orange (lab_design()->warning)
#define ui_green (lab_design()->success)
static LabResult result(LabCode code,const char *message) {
    LabResult r= {
        .code=code
    };
    snprintf(r.message,sizeof r.message,"%s",message);
    return r;
}
static double now(void) {
    return lab_monotonic_seconds();
}
static LabSimulationInstance *runtime(LabApp *a) {
    return lab_experiment_runtime(a->run);
}
static void apply(LabApp *a,LabCommand c) {
    LabResult r=lab_apply(a->editor,&c);
    lab_app_status(a,r);
    if(!r.code) {
        a->simulation_running=false;
        a->mechanics_selected=r.id;
    }
}
static const LabRigidBodyDefinition *selected_body(LabApp *a) {
    const LabProject *p=lab_project(a->editor);
    for(size_t i=0;i<lab_body_count(p);i++)if(lab_body_at(p,i)->entity==a->selected)return lab_body_at(p,i);
    return NULL;
}
LabResult lab_mechanics_start(LabApp *a) {
    if(a->run)return result(LAB_CONFLICT,"Finish or reset the current experiment first");
    if(lab_in_transaction(a->editor))return result(LAB_CONFLICT,"Commit editing transaction before simulation");
    LabResult r=lab_experiment_create(lab_project(a->editor),10,&a->run);
    if(!r.code) {
        a->simulation_accumulator=0;
        a->simulation_wall=now();
    }
    return r;
}
LabResult lab_mechanics_finish(LabApp *a) {
    if(!a->run)return result(LAB_CONFLICT,"No experiment is recording");
    if(a->experiment_count==32)return result(LAB_CONFLICT,"32 loaded experiments; reopen project to release result memory");
    LabResult r=lab_experiment_finish(a->run);
    if(!r.code)r=lab_save(a->editor,a->path);
    if(!r.code)r=lab_experiment_store(a->run,a->path);
    if(!r.code) {
        a->experiments[a->experiment_count++]=a->run;
        a->experiment_selected=a->experiment_count-1;
        a->run=NULL;
        a->simulation_running=false;
    }
    return r;
}
void lab_mechanics_destroy(LabApp *a) {
    lab_cad_cache_destroy(a->simulation_cad);
    lab_experiment_destroy(a->run);
    for(size_t i=0;i<a->experiment_count;i++)lab_experiment_destroy(a->experiments[i]);
}
void lab_mechanics_clock(LabApp *a) {
    double time=now(),elapsed=a->simulation_wall?fmin(time-a->simulation_wall,.1):0;
    a->simulation_wall=time;
    if(!a->simulation_running||!a->run)return;
    a->simulation_accumulator+=elapsed*a->simulation_speed;
    double dt=lab_simulation_settings(runtime(a))->dt;
    unsigned count=0;
    while(a->simulation_accumulator>=dt&&count++<200) {
        LabResult r=lab_experiment_step(a->run);
        if(r.code) {
            lab_app_status(a,r);
            a->simulation_running=false;
            break;
        }
        a->simulation_accumulator-=dt;
    }
}
static bool field(LabApp *a,unsigned id,float x,float *y,const char *name,double *v) {
    const char *unit=strrchr(name,' ');unit=unit?unit+1:"";if(strcmp(unit,"m")&&strcmp(unit,"m/s")&&strcmp(unit,"rad")&&strcmp(unit,"rad/s")&&strcmp(unit,"N")&&strcmp(unit,"Nm"))unit="";
    char raw[96],out[128],display[96];LabRect rect={x+132,*y-4,155,24};lab_text(&a->canvas,x,*y,name,ui_muted,1.1f);snprintf(raw,sizeof raw,"%.17g %s",*v,unit);
    bool changed=lab_ui_field(&a->ui,&a->canvas,id,rect,raw,out,sizeof out);
    if(a->ui.focus!=id){lab_round_rect(&a->canvas,lab_inset(rect,2),3,lab_design()->raised);lab_format_quantity(display,sizeof display,*v,unit);lab_text_fit(&a->canvas,(LabRect){rect.x+8,rect.y+4,rect.w-16,rect.h-6},display,ui_ink,14,LAB_FONT_MONO);}
    *y+=30;if(changed){double parsed;if(lab_parse_quantity(out,unit,&parsed)){*v=parsed;return true;}LabExpressionResult r=lab_expression_as(out,LAB_SCALAR,NULL,NULL);if(!r.ok){lab_app_status(a,result(LAB_INVALID,r.message));return false;}*v=r.quantity.value;}return changed;
}
static void controls(LabApp *a) {
    float x=a->viewport.x+10,y=86;
    const char *names[]= {
        a->simulation_running?"Pause":"Run","Step","Reset","Record"
    };
    lab_round_rect(&a->canvas,(LabRect){x-4,82,a->viewport.w-12,a->thermal_panel?44:96},8,lab_design()->surface); /* the thermal view keeps only the run buttons (L7) */
    const LabIcon icons[]={a->simulation_running?LAB_ICON_PAUSE:LAB_ICON_PLAY,LAB_ICON_STEP,LAB_ICON_RESET,LAB_ICON_CHART};
    for(unsigned i=0;i<4;i++)if(lab_ui_icon_button(&a->ui,&a->canvas,(LabRect) {
        x+i*100,y,i==3?136:94,28
    },icons[i],names[i],i==3?"Finish and store experiment":names[i],false)) {
        LabResult r=result(LAB_OK,"Simulation controls updated");
        if(i==0) {
            if(!a->run)r=lab_mechanics_start(a);
            if(!r.code) {
                a->simulation_running=!a->simulation_running;
                r=lab_simulation_event(runtime(a),(LabRuntimeEvent) {
                    .type=LAB_EVENT_PAUSE,.scalar=a->simulation_running?0:1
                });
            }
        }
        if(i==1) {
            if(!a->run)r=lab_mechanics_start(a);
            a->simulation_running=false;
            if(!r.code)r=lab_experiment_step(a->run);
        }
        if(i==2) {
            lab_experiment_destroy(a->run);
            a->run=NULL;
            a->simulation_running=false;
            r=lab_mechanics_start(a);
        }
        if(i==3)r=lab_mechanics_finish(a);
        lab_app_status(a,r);
    }
    if(a->thermal_panel)return;
    const LabSimulationSettings *s=runtime(a)?lab_simulation_settings(runtime(a)):lab_settings_at(lab_project(a->editor),0);
    LabSimulationSettings fallback=lab_simulation_preset(1);
    if(!s)s=&fallback;
    char line[256];
    snprintf(line,sizeof line,"Step %.3g s · %u iterations · Speed %.2g×",s->dt,s->iterations,a->simulation_speed);
    lab_text(&a->canvas,x,120,line,ui_ink,1.1f);
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x,148,125,26
    },"Quality",false)) {
        unsigned preset=s->substeps>1?0:s->dt==.002?1:s->dt==.001?2:3;
        LabId id=lab_settings_count(lab_project(a->editor))?lab_settings_at(lab_project(a->editor),0)->id:0;
        apply(a,(LabCommand) {
            .kind=LAB_CONFIGURE_SIMULATION,.id=id,.simulation=lab_simulation_preset(preset)
        });
    }
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x+133,148,125,26
    },a->overlays==0?"Overlays off":a->overlays==1?"Vectors":a->overlays==2?"Shapes + vec":"All overlays",a->overlays!=0))a->overlays=(a->overlays+1)%4;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x+266,148,95,26
    },"Speed",false))a->simulation_speed=a->simulation_speed==1?.25:a->simulation_speed==.25?2:1;
    if(a->overlays){const char *labels[]={"COM / contact","Velocity · 0.1 m per m/s","Force · 0.01 m per N","Torque / ω · 0.02 scale"};LabColor colors[]={lab_design()->warning,ui_green,lab_design()->axis[0],lab_design()->plot[3]};float ly=188;for(unsigned i=0;i<4;i++){lab_line_2d(&a->canvas,x+4,ly+8,x+20,ly+8,2,colors[i]);lab_text_size(&a->canvas,x+28,ly,labels[i],ui_muted,12,LAB_FONT_UI);ly+=20;}lab_ui_tooltip(&a->ui,(LabRect){x,148,125,26},"Quality sets time step and solver iterations; reset to apply");}
    if(runtime(a)) {
        const LabSimulationDiagnostics *d=lab_simulation_diagnostics(runtime(a));
        float y0=a->viewport.y+a->viewport.h-84;lab_round_rect(&a->canvas,(LabRect){x-4,y0-56,a->viewport.w-12,132},8,lab_design()->surface);
        snprintf(line,sizeof line,"Time %.3f s · Step %" PRIu64 " · Contacts %zu",d->time,d->steps,d->contacts);
        lab_text(&a->canvas,x,y0,line,ui_ink,1.2f);
        snprintf(line,sizeof line,"Penetration %.3g m · Joint %.3g m · Residual %.3g",d->maximum_penetration,d->maximum_joint_error,d->residual);
        lab_text(&a->canvas,x,y0+22,line,ui_muted,1.1f);
        snprintf(line,sizeof line,"K %.4g J · U %.4g J · Substeps %u · %s",d->kinetic_energy,d->potential_energy,d->actual_substeps,d->smooth_integration?"Smooth midpoint":"Semi-implicit contacts");
        lab_text(&a->canvas,x,y0+44,line,ui_muted,1.1f);
        const LabMixedSignal *mixed=lab_simulation_mixed(runtime(a));
        if(mixed){const LabCircuitDiagnostics *electrical=lab_circuit_diagnostics(lab_mixed_circuit(mixed));
            snprintf(line,sizeof line,"Circuit %.3g s · Δt %.2g · Newton %" PRIu64 " · Rejected %" PRIu64,electrical->time,electrical->last_dt,electrical->newton_iterations,electrical->rejected);
            lab_text(&a->canvas,x,y0-48,line,ui_green,1.1f);
        }
        const LabCouplingDiagnostics *coupling=lab_simulation_coupling(runtime(a));if(coupling->strong_iterations){snprintf(line,sizeof line,"Strong coupling %u iterations · residual %.3g · relaxation %.3g",coupling->strong_iterations,coupling->strong_residual,coupling->relaxation);lab_text(&a->canvas,x,y0-24,line,coupling->strong_converged?ui_green:ui_orange,1.1f);}
        if(lab_project_revision(lab_simulation_definition(runtime(a)))!=lab_project_revision(lab_project(a->editor)))lab_text(&a->canvas,x,y0-24,"Definition changed: reset for new design",ui_orange,1.1f);
    }
}
static const LabEntity *body_entity(const LabProject *p,LabId id){const LabRigidBodyDefinition *body=lab_body(p,id);return body?lab_entity(p,body->entity):NULL;}
static void mechanics_tree(LabApp *a) {
    float y=56,bottom=a->viewport.y+a->viewport.h;
    lab_text(&a->canvas,12,y,"Scene / mechanics",ui_ink,1.3f);
    y+=32;
    const LabProject *p=lab_project(a->editor);
    for(size_t i=0;i<lab_entity_count(p)&&y<bottom-130;i++) {
        const LabEntity *entity=lab_entity_at(p,i);
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            10,y,215,26
        },entity->name,entity->id==a->selected)) {
            a->selected=entity->id;
            a->mechanics_selected=0;
        }
        y+=30;
    }
    lab_text(&a->canvas,12,y+8,"Independent joint graph",ui_muted,1.05f);
    y+=32;
    for(size_t i=0;i<lab_joint_count(p)&&y<bottom-100;i++) {
        const LabJointDefinition *j=lab_joint_at(p,i);
        char name[200];
        const LabEntity *from=body_entity(p,j->a),*to=body_entity(p,j->b);snprintf(name,sizeof name,"%s / %s",from?from->name:"World",to?to->name:"World");
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            10,y,215,26
        },name,a->mechanics_selected==j->id)) {
            a->mechanics_selected=j->id;
            a->mechanics_tab=3;
        }
        y+=30;
    }
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        10,bottom-90,215,28
    },"Add revolute joint",false)) {
        const LabRigidBodyDefinition *b=selected_body(a);
        if(b) {
            LabMatrix m=lab_entity_matrix(p,b->entity);
            LabVec3 origin=lab_matrix_point(m,lab_vec(0,0,0));
            apply(a,(LabCommand) {
                .kind=LAB_SET_JOINT,.joint= {
                    .a=b->id,.type=LAB_JOINT_REVOLUTE,.axis= {
                        0,1,0
                    },.anchor_b= {
                        origin.x,origin.y,origin.z
                    }
                }
            });
            a->mechanics_tab=3;
        }
    }
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        10,bottom-54,215,28
    },"Add torque actuator",false)) {
        const LabJointDefinition *j=lab_joint(p,a->mechanics_selected);
        if(j) {
            apply(a,(LabCommand) {
                .kind=LAB_SET_ACTUATOR,.actuator= {
                    .joint=j->id,.type=j->type==LAB_JOINT_PRISMATIC?LAB_ACTUATOR_FORCE:LAB_ACTUATOR_TORQUE,.target=.01,.maximum=1
                }
            });
            a->mechanics_tab=4;
        }
    }
}
static void mechanics_inspector(LabApp *a) {
    const LabProject *p=lab_project(a->editor);
    float x=a->viewport.x+a->viewport.w+12,y=85;
    char text[256];
    const char *tabs[]= {
        "Mat","Body","Shape","Joint","Drive"
    };
    for(unsigned i=0;i<5;i++)if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x+i*61,y,61,28
    },tabs[i],a->mechanics_tab==i))a->mechanics_tab=i;
    y+=42;
    if(a->mechanics_tab==0) {
        LabId assigned=lab_entity_material(p,a->selected);const LabMaterial *material=lab_material(p,assigned);
        lab_text_size(&a->canvas,x,y,"Assigned Part material",ui_ink,16,LAB_FONT_UI);y+=28;
        lab_text_fit(&a->canvas,(LabRect){x,y,285,24},material?material->name:a->selected?"No material assigned":"Select a Part to assign a material",ui_muted,14,LAB_FONT_UI);y+=30;
        if(material){LabMaterial copy=*material;lab_text_size(&a->canvas,x,y,"Assigned material density · kg/m³",ui_muted,13,LAB_FONT_UI);y+=21;if(lab_ui_quantity(&a->ui,&a->canvas,3110,(LabRect){x,y,285,28},&copy.density,"kg/m3"))apply(a,(LabCommand){.kind=LAB_SET_MATERIAL,.id=copy.id,.material=copy});y+=36;}
        for(size_t i=0;i<lab_material_count(p)&&y<a->viewport.y+a->viewport.h-80;i++){
            const LabMaterial *m=lab_material_at(p,i);if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,285,30},m->name,assigned==m->id))a->material_selected=m->id;y+=36;
        }
        if(lab_ui_enabled_button(&a->ui,&a->canvas,(LabRect){x,y,285,30},"Assign to selected Part",a->selected&&a->material_selected)){
            LabId link=0;for(size_t k=0;k<lab_material_link_count(p);k++)if(lab_material_link_at(p,k)->entity==a->selected)link=lab_material_link_at(p,k)->id;
            apply(a,(LabCommand){.kind=LAB_ASSIGN_MATERIAL,.id=link,.material_link={.entity=a->selected,.material=a->material_selected}});
        }y+=44;
        if(lab_ui_toggle(&a->ui,&a->canvas,(LabRect){x,y,285,30},"New material…",&a->new_material)){}y+=38;
        if(a->new_material){char out[128];lab_text_size(&a->canvas,x,y,"New material name",ui_muted,13,LAB_FONT_UI);y+=21;
            if(lab_ui_field(&a->ui,&a->canvas,3100,(LabRect){x,y,285,28},a->material_name,out,sizeof out)&&strlen(out)<sizeof a->material_name)strcpy(a->material_name,out);
            y+=35;
            lab_text_size(&a->canvas,x,y,"New material density · kg/m³",ui_muted,13,LAB_FONT_UI);y+=21;
            if(lab_ui_field(&a->ui,&a->canvas,3101,(LabRect){x,y,285,28},a->material_density,out,sizeof out)&&strlen(out)<sizeof a->material_density)strcpy(a->material_density,out);
            y+=35;
            if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,285,30},"Create material",false)){double density;if(lab_parse_quantity(a->material_density,"kg/m3",&density)){LabCommand c={.kind=LAB_SET_MATERIAL,.material={.version=1,.density=density,.color={.6,.6,.65}}};snprintf(c.material.name,sizeof c.material.name,"%s",a->material_name);apply(a,c);}else lab_app_status(a,result(LAB_INVALID,"Enter density in kg/m3"));}
        }
    }
    else if(a->mechanics_tab==1) {
        const LabRigidBodyDefinition *b=selected_body(a);
        if(!b) {
            if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
                x,y,285,30
            },"ADD DYNAMIC BODY (AUTO MASS)",false)&&a->selected)apply(a,(LabCommand) {
                .kind=LAB_SET_RIGID_BODY,.body= {
                    .entity=a->selected,.version=1,.motion=LAB_DYNAMIC
                }
            });
            y+=38;
            if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
                x,y,285,30
            },"Add static body",false)&&a->selected)apply(a,(LabCommand) {
                .kind=LAB_SET_RIGID_BODY,.body= {
                    .entity=a->selected,.version=1,.motion=LAB_STATIC
                }
            });
            return;
        }
        LabRigidBodyDefinition copy=*b;
        snprintf(text,sizeof text,"BODY %" PRIu64 " / %s",b->id,b->motion==LAB_STATIC?"Static":b->motion==LAB_DYNAMIC?"Dynamic":"Kinematic");
        lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
        y+=30;
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            x,y,285,26
        },"Cycle motion type",false)) {
            copy.motion=(copy.motion+1)%3;
            apply(a,(LabCommand) {
                .kind=LAB_SET_RIGID_BODY,.id=copy.id,.body=copy
            });
        }
        y+=44;
        LabMassProperties mass;
        LabResult r=lab_mass_properties(lab_project(a->editor),a->cad,&copy,&mass);
        if(!r.code) {
            snprintf(text,sizeof text,"MASS %.6g kg / V %.6g m3",mass.mass,mass.volume);
            lab_text(&a->canvas,x,y,text,ui_green,1.1f);
            y+=23;
            snprintf(text,sizeof text,"I %.4g %.4g %.4g kg*m2",mass.inertia[0],mass.inertia[4],mass.inertia[8]);
            lab_text(&a->canvas,x,y,text,ui_muted,1.1f);
            y+=23;
            lab_text(&a->canvas,x,y,mass.analytic?"Analytic / manual":"QUADRATURE / REL TARGET 1e-10",ui_muted,1.1f);
            y+=32;
        }
        bool changed=field(a,3200,x,&y,"Linear damping",&copy.linear_damping);
        changed|=field(a,3201,x,&y,"Angular damping",&copy.angular_damping);
        for(unsigned k=0;k<3;k++) {
            snprintf(text,sizeof text,"VELOCITY %c m/s",'X'+k);
            changed|=field(a,3202+k,x,&y,text,&copy.velocity[k]);
        }
        if(changed)apply(a,(LabCommand) {
            .kind=LAB_SET_RIGID_BODY,.id=copy.id,.body=copy
        });
        if(runtime(a)) {
            const LabBodyState *live=lab_simulation_body(runtime(a),copy.id);
            if(live) {
                y+=12;
                lab_text(&a->canvas,x,y,"Runtime state",ui_orange,1.15f);
                y+=25;
                snprintf(text,sizeof text,"POS %.5g %.5g %.5g m",live->position.x,live->position.y,live->position.z);
                lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
                y+=24;
                snprintf(text,sizeof text,"OMEGA %.4g %.4g %.4g rad/s",live->angular_velocity.x,live->angular_velocity.y,live->angular_velocity.z);
                lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
            }
        }
    }
    else if(a->mechanics_tab==2) {
        const LabRigidBodyDefinition *b=selected_body(a);
        if(!b) {
            lab_text(&a->canvas,x,y,"Add a body first",ui_muted,1.2f);
            return;
        }
        LabColliderDefinition copy= {
            .body=b->id,.type=LAB_COLLIDER_BOX,.automatic=1,.size= {
                .1,.1,.1
            }
        };
        for(size_t i=0;i<lab_collider_count(p);i++)if(lab_collider_at(p,i)->body==b->id)copy=*lab_collider_at(p,i);
        const char *names[]= {
            "Plane","Sphere","BOX","Capsule","Cylinder"
        };
        for(unsigned i=0;i<5;i++) {
            if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
                x,y,285,26
            },names[i],copy.id&&copy.type==i)) {
                copy.type=i;
                apply(a,(LabCommand) {
                    .kind=LAB_SET_COLLIDER,.id=copy.id,.collider=copy
                });
            }
            y+=30;
        }
        y+=10;
        lab_text(&a->canvas,x,y,copy.automatic?"Generated bounds approximation":"MANUAL DIMENSIONS (m)",ui_orange,1.05f);
        y+=26;
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            x,y,285,26
        },"Toggle auto / manual",false)) {
            copy.automatic=!copy.automatic;
            apply(a,(LabCommand) {
                .kind=LAB_SET_COLLIDER,.id=copy.id,.collider=copy
            });
        }
        y+=40;
        if(!copy.automatic) {
            bool changed=false;
            for(unsigned k=0;k<3;k++) {
                snprintf(text,sizeof text,"SIZE %u m",k);
                changed|=field(a,3300+k,x,&y,text,&copy.size[k]);
            }
            if(changed)apply(a,(LabCommand) {
                .kind=LAB_SET_COLLIDER,.id=copy.id,.collider=copy
            });
        }
    }
    else if(a->mechanics_tab==3) {
        const LabJointDefinition *j=lab_joint(p,a->mechanics_selected);
        if(!j) {
            lab_text(&a->canvas,x,y,"Select joint in mechanics tree",ui_muted,1.05f);
            return;
        }
        LabJointDefinition copy=*j;
        const char *names[]= {
            "Fixed","Revolute","Prismatic","Distance","Spherical"
        };
        const LabEntity *from=body_entity(p,copy.a),*to=body_entity(p,copy.b);snprintf(text,sizeof text,"%s · %s / %s",names[copy.type],from?from->name:"World",to?to->name:"World");
        lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
        y+=30;
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            x,y,285,26
        },"Cycle joint type",false)) {
            copy.type=(copy.type+1)%5;
            apply(a,(LabCommand) {
                .kind=LAB_SET_JOINT,.id=copy.id,.joint=copy
            });
        }
        y+=40;
        bool changed=false;
        for(unsigned k=0;k<3;k++) {
            snprintf(text,sizeof text,"ANCHOR A %c m",'X'+k);
            changed|=field(a,3400+k,x,&y,text,&copy.anchor_a[k]);
        }
        for(unsigned k=0;k<3;k++) {
            snprintf(text,sizeof text,"ANCHOR B %c m",'X'+k);
            changed|=field(a,3403+k,x,&y,text,&copy.anchor_b[k]);
        }
        changed|=field(a,3406,x,&y,copy.type==LAB_JOINT_PRISMATIC?"Lower m":"Lower rad",&copy.lower);
        changed|=field(a,3407,x,&y,copy.type==LAB_JOINT_PRISMATIC?"Upper m":"Upper rad",&copy.upper);
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            x,y,285,26
        },copy.limited?"Limits on":"Limits off",copy.limited)) {
            copy.limited=!copy.limited;
            changed=true;
        }
        if(changed)apply(a,(LabCommand) {
            .kind=LAB_SET_JOINT,.id=copy.id,.joint=copy
        });
    }
    else  {
        const LabActuatorDefinition *act=lab_actuator(p,a->mechanics_selected);
        if(!act&&lab_actuator_count(p))act=lab_actuator_at(p,0);
        if(!act) {
            lab_text(&a->canvas,x,y,"Select joint / add actuator",ui_muted,1.1f);
            return;
        }
        LabActuatorDefinition copy=*act;
        const LabJointDefinition *joint=lab_joint(p,copy.joint);const LabEntity *part=joint?body_entity(p,joint->a):NULL;snprintf(text,sizeof text,"Actuator · %s",part?part->name:"World");
        lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
        y+=32;
        const char *names[]= {
            "Torque","Force","Velocity","Servo"
        };
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            x,y,285,26
        },names[copy.type],false)) {
            copy.type=(copy.type+1)%4;
            apply(a,(LabCommand) {
                .kind=LAB_SET_ACTUATOR,.id=copy.id,.actuator=copy
            });
        }
        y+=42;
        const char *target_unit=copy.type==LAB_ACTUATOR_TORQUE?"Nm":copy.type==LAB_ACTUATOR_FORCE?"N":copy.type==LAB_ACTUATOR_VELOCITY?(joint&&joint->type==LAB_JOINT_PRISMATIC?"m/s":"rad/s"):(joint&&joint->type==LAB_JOINT_PRISMATIC?"m":"rad");snprintf(text,sizeof text,"Target %s",target_unit);
        bool changed=field(a,3500,x,&y,text,&copy.target);
        changed|=field(a,3501,x,&y,joint&&joint->type==LAB_JOINT_PRISMATIC?"Effort limit N":"Effort limit Nm",&copy.maximum);
        changed|=field(a,3502,x,&y,"GAIN",&copy.gain);
        if(changed)apply(a,(LabCommand) {
            .kind=LAB_SET_ACTUATOR,.id=copy.id,.actuator=copy
        });
        y+=16;
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            x,y,285,30
        },"Apply target to live run",false)&&runtime(a))lab_app_status(a,lab_simulation_event(runtime(a),(LabRuntimeEvent) {
            .type=LAB_EVENT_ACTUATOR,.target=copy.id,.scalar=copy.target
        }));
    }
}
void lab_app_load_runs(LabApp *a) {
    char root[600];
    snprintf(root,sizeof root,"%s/runs",a->path);
    DIR *dir=opendir(root);
    if(!dir) {
        /* An absent catalog is the normal empty state. */
        return;
    }
    struct dirent *entry;
    while((entry=readdir(dir))&&a->experiment_count<32) {
        if(entry->d_name[0]=='.')continue;
        char path[900];
        snprintf(path,sizeof path,"%s/%s",root,entry->d_name);
        LabExperiment *e=NULL;
        LabResult r=lab_experiment_load(path,&e);
        if(r.code)continue;
        bool duplicate=false;
        for(size_t i=0;i<a->experiment_count;i++)duplicate|=lab_experiment_id(a->experiments[i])==lab_experiment_id(e);
        if(duplicate)lab_experiment_destroy(e);
        else a->experiments[a->experiment_count++]=e;
    }
    closedir(dir);
    for(size_t i=1;i<a->experiment_count;i++) {
        LabExperiment *e=a->experiments[i];
        size_t j=i;
        while(j&&lab_experiment_id(a->experiments[j-1])>lab_experiment_id(e)) {
            a->experiments[j]=a->experiments[j-1];
            j--;
        }
        a->experiments[j]=e;
    }
}
static void plot(LabApp *a,const LabExperiment *e,size_t channel,LabRect rect,double lo,double hi,double end,LabColor color) {
    size_t count=lab_experiment_samples(e),stride=count>1500?(count+1499)/1500:1;LabPlotTransform t={0,end,lo,hi,rect};
    for(size_t i=stride;i<count;i+=stride){float x,y,X,Y;if(lab_plot_point(&t,lab_experiment_value(e,i-stride,0),lab_experiment_value(e,i-stride,channel),&x,&y)&&lab_plot_point(&t,lab_experiment_value(e,i,0),lab_experiment_value(e,i,channel),&X,&Y))lab_line_2d(&a->canvas,x,y,X,Y,1.7f,color);}
}
static void channel_name(const LabExperiment *e,const LabMeasurementChannel *ch,char *out,size_t cap){
    const LabProject *p=lab_simulation_definition(lab_experiment_simulation(e));const LabElectricalDevice *device=lab_device(p,ch->source);char name[96];snprintf(name,sizeof name,"%s",ch->name);for(char *c=name;*c;c++)if(*c=='_')*c=' ';snprintf(out,cap,"%s%s%s",device?device->name:"",device?" · ":"",name);
}
static void plot_axes(LabApp *a,LabRect r,double lo,double hi,double end,const char *name,const char *unit){
    LabPlotTransform p={0,end,lo,hi,r};lab_scientific_axes(&a->canvas,&p,name,"s",unit);
}
static void experiment_name(const LabExperiment *e,char *out,size_t cap){
 bool electrical=false,thermal=false,fluid=false;for(size_t i=0;i<lab_experiment_channels(e);i++){unsigned kind=lab_experiment_channel(e,i)->kind;electrical|=kind==111;thermal|=kind==210;fluid|=kind==320;}
 size_t count=lab_experiment_samples(e);double duration=count?lab_experiment_value(e,count-1,0):0;
 snprintf(out,cap,"%s %llu · %.3g s",fluid?"Cooling":thermal?"Thermal":electrical?"Circuit":"Motion",(unsigned long long)lab_experiment_id(e),duration);
}
static void analyze(LabApp *a) {
    float y=58;
    lab_text(&a->canvas,12,y,"Experiment history",ui_ink,1.3f);
    y+=30;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        10,y,a->viewport.x-20,28
    },"Load saved runs",false))lab_app_load_runs(a);
    y+=40;
    for(size_t i=0;i<a->experiment_count&&y<a->viewport.y+a->viewport.h-30;i++) {
        char name[128];LabExperiment *run=a->experiments[i];experiment_name(run,name,sizeof name);
        if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
            10,y,a->viewport.x-20,28
        },name,a->experiment_selected==i))a->experiment_selected=i;
        char details[160];snprintf(details,sizeof details,"Immutable experiment · source revision %llu · %zu samples",(unsigned long long)lab_experiment_revision(run),lab_experiment_samples(run));lab_ui_tooltip(&a->ui,(LabRect){10,y,a->viewport.x-20,28},details);
        y+=32;
    }
    if(!a->experiment_count) {
        lab_text(&a->canvas,a->viewport.x+25,120,"No experiments yet — record a run in Simulate",ui_ink,1.3f);
        return;
    }
    if(a->experiment_selected>=a->experiment_count)a->experiment_selected=0;
    if(a->compare_selected>=a->experiment_count)a->compare_selected=0;
    LabExperiment *e=a->experiments[a->experiment_selected],*b=a->experiments[a->compare_selected];
    if(!a->plot_channel||a->plot_channel>=lab_experiment_channels(e)){a->plot_channel=1;for(size_t i=0;i<lab_experiment_channels(e);i++)if(lab_experiment_channel(e,i)->kind==30){a->plot_channel=i;break;}}
    float x=a->viewport.x+a->viewport.w+12;
    y=90;
    char text[256];
    const LabMeasurementChannel *ch=lab_experiment_channel(e,a->plot_channel);
    channel_name(e,ch,text,sizeof text);
    lab_text(&a->canvas,x,y,text,ui_green,1.1f);
    y+=26;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x,y,135,28
    },"Previous",false))a->plot_channel=a->plot_channel?a->plot_channel-1:lab_experiment_channels(e)-1;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x+145,y,135,28
    },"Next",false))a->plot_channel=(a->plot_channel+1)%lab_experiment_channels(e);
    y+=44;
    experiment_name(b,text,sizeof text);
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect) {
        x,y,285,28
    },text,false))a->compare_selected=(a->compare_selected+1)%a->experiment_count;
    y+=48;
    size_t cb=SIZE_MAX;
    for(size_t i=0;i<lab_experiment_channels(b);i++) {
        const LabMeasurementChannel *bc=lab_experiment_channel(b,i);
        if(bc->source==ch->source&&bc->kind==ch->kind&&!strcmp(bc->unit,ch->unit))cb=i;
    }
    LabChannelStatistics stats;
    lab_experiment_statistics(e,a->plot_channel,&stats);
    lab_format_quantity_range(text,sizeof text,stats.minimum,stats.maximum,ch->unit);
    lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
    y+=26;
    char final[64],rms[64];lab_format_quantity(final,sizeof final,stats.final,ch->unit);lab_format_quantity(rms,sizeof rms,stats.rms,ch->unit);snprintf(text,sizeof text,"Final %s · RMS %s",final,rms);
    lab_text(&a->canvas,x,y,text,ui_ink,1.1f);
    y+=26;
    double lo=stats.minimum,hi=stats.maximum,end=lab_experiment_value(e,lab_experiment_samples(e)-1,0);
    if(cb!=SIZE_MAX) {
        LabExperimentComparison c;
        lab_experiment_compare(e,b,a->plot_channel,cb,&c);
        lo=fmin(lo,c.b.minimum);
        hi=fmax(hi,c.b.maximum);
        end=fmax(end,lab_experiment_value(b,lab_experiment_samples(b)-1,0));
        char delta[64];lab_format_quantity(delta,sizeof delta,c.final_difference,ch->unit);snprintf(text,sizeof text,"Reference − selected: %s",delta);
        lab_text(&a->canvas,x,y,text,ui_orange,1.1f);
        y+=26;
        lab_format_percent_change(text,sizeof text,c.a.final,c.b.final);
        lab_text(&a->canvas,x,y,text,ui_orange,1.1f);
    }
    y+=38;
    if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y,285,28},a->dual_plot?"Two channels":"Add second channel",a->dual_plot))a->dual_plot=!a->dual_plot;
    if(a->dual_plot&&lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y+36,285,28},"Next second channel",false))a->secondary_channel=(a->secondary_channel+1)%lab_experiment_channels(e);
    const unsigned kinds[]={30,111,31};const char *quick[]={"Joint angle","Motor current","Joint speed"};float qw=a->width-x-14;lab_text_size(&a->canvas,x,y+91,"Common channels",ui_muted,13,LAB_FONT_UI);for(unsigned k=0;k<3;k++)if(lab_ui_button(&a->ui,&a->canvas,(LabRect){x,y+118+k*36,qw,30},quick[k],false))for(size_t index=0;index<lab_experiment_channels(e);index++)if(lab_experiment_channel(e,index)->kind==kinds[k]&&(k!=1||(lab_device(lab_project(a->editor),lab_experiment_channel(e,index)->source)&&lab_device(lab_project(a->editor),lab_experiment_channel(e,index)->source)->type==LAB_E_MOTOR))){a->plot_channel=index;break;}
    const LabElectricalDevice *device=lab_device(lab_project(a->editor),ch->source);
    if(device){a->electrical_selected=device->id;a->selected=device->entity;}
    LabRect rect={a->viewport.x+94,a->viewport.y+130,a->viewport.w-132,a->dual_plot?(a->viewport.h-240)/2:a->viewport.h-190};
    double margin=fmax(1e-6,(hi-lo)*.08);lo-=margin;hi+=margin;end=fmax(end,1e-6);
    char legend[128];experiment_name(e,legend,sizeof legend);lab_icon(&a->canvas,LAB_ICON_CHART,(LabRect){rect.x,101,18,18},lab_design()->plot[0]);lab_text_size(&a->canvas,rect.x+26,101,legend,lab_design()->plot[0],14,LAB_FONT_UI);
    if(cb!=SIZE_MAX){experiment_name(b,legend,sizeof legend);lab_line_2d(&a->canvas,rect.x+292,110,rect.x+314,110,2,lab_design()->plot[1]);lab_text_size(&a->canvas,rect.x+322,101,legend,lab_design()->plot[1],14,LAB_FONT_UI);}
    channel_name(e,ch,text,sizeof text);plot_axes(a,rect,lo,hi,end,text,ch->unit);plot(a,e,a->plot_channel,rect,lo,hi,end,lab_design()->plot[0]);if(cb!=SIZE_MAX){
        bool identical=lab_experiment_samples(e)==lab_experiment_samples(b);
        for(size_t i=0;identical&&i<lab_experiment_samples(e);i++){double v=lab_experiment_value(e,i,a->plot_channel),w=lab_experiment_value(b,i,cb);identical=fabs(v-w)<=1e-9*fmax(1,fmax(fabs(v),fabs(w)))&&fabs(lab_experiment_value(e,i,0)-lab_experiment_value(b,i,0))<1e-9;}
        if(identical)lab_text_size(&a->canvas,rect.x,rect.y-48,"Curves coincide within display precision",lab_design()->success,13,LAB_FONT_UI);
        else plot(a,b,cb,rect,lo,hi,end,lab_design()->plot[1]);
    }
    if(a->dual_plot){if(a->secondary_channel>=lab_experiment_channels(e))a->secondary_channel=0;LabChannelStatistics second;lab_experiment_statistics(e,a->secondary_channel,&second);const LabMeasurementChannel *channel=lab_experiment_channel(e,a->secondary_channel);LabRect second_rect={rect.x,rect.y+rect.h+86,rect.w,rect.h};double m=fmax(1e-6,(second.maximum-second.minimum)*.08);channel_name(e,channel,text,sizeof text);plot_axes(a,second_rect,second.minimum-m,second.maximum+m,end,text,channel->unit);plot(a,e,a->secondary_channel,second_rect,second.minimum-m,second.maximum+m,end,lab_design()->plot[2]);}

}
void lab_mechanics_ui(LabApp *a) {
    float bottom=a->viewport.y+a->viewport.h;
    lab_rect(&a->canvas,(LabRect) {
        0,44,a->viewport.x,bottom-44
    },lab_design()->surface);
    lab_rect(&a->canvas,(LabRect) {
        a->viewport.x+a->viewport.w,44,(float)a->width-a->viewport.x-a->viewport.w,bottom-44
    },lab_design()->surface);
    if(a->workspace==LAB_WORKSPACE_ANALYZE) {
        if(a->thermal_panel)lab_thermal_ui(a);else analyze(a);
        return;
    }
    controls(a);
    if(a->thermal_panel){lab_thermal_list(a);lab_thermal_ui(a);}else{mechanics_tree(a);mechanics_inspector(a);}
}
static const LabBodyState *entity_state(LabApp *a,LabId entity) {
    LabSimulationInstance *s=runtime(a);
    if(!s)return NULL;
    for(size_t i=0;i<lab_simulation_diagnostics(s)->bodies;i++) {
        const LabBodyState *b=lab_simulation_body_at(s,i);
        if(b->entity==entity)return b;
    }
    return NULL;
}
static LabMatrix entity_matrix(LabApp *a,const LabProject *p,LabId entity) {
    const LabBodyState *b=entity_state(a,entity);
    return b?lab_simulation_entity_matrix(b):lab_entity_matrix(p,entity);
}
static void vector(LabApp *a,LabVec3 start,LabVec3 value,LabColor color) {
    lab_render_line(&a->canvas,&a->camera,a->viewport,start,lab_add(start,value),color,2);
}
static void bounds_wire(LabApp *a,LabVec3 lo,LabVec3 hi,LabColor color) {
    LabVec3 v[8];
    for(unsigned i=0;i<8;i++)v[i]=lab_vec(i&1?hi.x:lo.x,i&2?hi.y:lo.y,i&4?hi.z:lo.z);
    for(unsigned i=0;i<8;i++)for(unsigned k=0;k<3;k++)if(!(i&(1u<<k)))lab_render_line(&a->canvas,&a->camera,a->viewport,v[i],v[i|(1u<<k)],color,1);
}
void lab_mechanics_render(LabApp *a) {
    if(a->workspace==LAB_WORKSPACE_ANALYZE) {
        a->canvas.world_count=0;
        return;
    }
    LabSimulationInstance *s=runtime(a);
    const LabProject *p=s?lab_simulation_definition(s):lab_project(a->editor);
    LabCadCache *cache=a->cad;
    if(s) {
        if(!a->simulation_cad)a->simulation_cad=lab_cad_cache_create();
        cache=a->simulation_cad;
        if(!cache) {
            lab_app_status(a,result(LAB_OOM,"Runtime presentation cache allocation failed"));
            return;
        }
        LabResult r=lab_cad_update(cache,p);
        if(r.code) {
            lab_app_status(a,r);
            return;
        }
    }
    lab_render_scene(&a->canvas,NULL,0,&a->camera,a->viewport);
    for(size_t i=0;i<lab_entity_count(p);i++) {
        const LabEntity *entity=lab_entity_at(p,i);
        const LabComponent *display=lab_component(p,entity->id,LAB_DISPLAY);
        if(!display||!display->value.display.visible)continue;
        LabMatrix m=entity_matrix(a,p,entity->id);
        LabColor color=lab_design()->solid;for(unsigned k=0;k<3;k++){float *v=k==0?&color.r:k==1?&color.g:&color.b;*v=.6f**v+.4f*(float)display->value.display.color[k];}
        lab_thermal_entity_color(a,entity->id,&color);
        const LabComponent *g=lab_component(p,entity->id,LAB_GEOMETRY);
        if(g) {
            LabEvaluatedBox box= {
                0
            };
            for(unsigned k=0;k<8;k++)box.corner[k]=lab_matrix_point(m,lab_vec((k&1?.5:-.5)*g->value.box.size[0],(k&2?.5:-.5)*g->value.box.size[1],(k&4?.5:-.5)*g->value.box.size[2]));
            LabBoxMesh mesh;
            lab_box_mesh(&box,&mesh);
            for(unsigned k=0;k<36;k+=3)lab_render_triangle(&a->canvas,&a->camera,a->viewport,mesh.position[k],mesh.position[k+1],mesh.position[k+2],color);
        }
        for(size_t j=0;j<lab_cad_cache_count(cache);j++) {
            const LabEvaluatedFeature *f=lab_cad_cache_at(cache,j);
            if(f->part!=entity->id||!f->terminal||!f->body_count||f->status.code)continue;
            const LabCadMesh *mesh;
            LabResult r=lab_cad_mesh(cache,f->id,a->quality,&mesh);
            if(r.code) {
                lab_app_status(a,r);
                continue;
            }
            lab_render_edges(&a->canvas,&a->camera,a->viewport,mesh,m,entity->id==a->selected?lab_design()->accent:lab_design()->edge,entity->id==a->selected?1.6f:.8f);
            for(size_t k=0;k<mesh->count;k++)lab_render_triangle(&a->canvas,&a->camera,a->viewport,lab_matrix_point(m,mesh->triangles[k].a),lab_matrix_point(m,mesh->triangles[k].b),lab_matrix_point(m,mesh->triangles[k].c),color);
        }
    }
    if(s&&a->overlays) {
        const LabSimulationDiagnostics *d=lab_simulation_diagnostics(s);
        for(size_t i=0;i<d->bodies;i++) {
            const LabBodyState *b=lab_simulation_body_at(s,i);
            double scale=a->camera.distance*.025;
            vector(a,lab_add(b->position,lab_vec(-scale,0,0)),lab_vec(2*scale,0,0),ui_orange);
            vector(a,lab_add(b->position,lab_vec(0,-scale,0)),lab_vec(0,2*scale,0),ui_orange);
            vector(a,b->position,lab_mul(b->velocity,.1),ui_green);
            vector(a,b->position,lab_mul(b->applied_force,.01),lab_design()->axis[0]);
            vector(a,b->position,lab_mul(b->applied_torque,.02),lab_design()->plot[3]);
            vector(a,b->position,lab_mul(b->angular_velocity,.02),lab_design()->plot[3]);
        }
        for(size_t i=0;i<d->contacts;i++) {
            const LabContact *c=lab_simulation_contact_at(s,i);
            vector(a,c->point,lab_mul(c->normal,a->camera.distance*.06),ui_orange);
            if(a->overlays&2)vector(a,c->point,lab_mul(c->normal,c->normal_impulse*.1),ui_green);
        }
        for(size_t i=0;i<d->joints;i++) {
            LabVec3 anchor,other,axis;
            if(lab_simulation_joint_geometry(s,i,&anchor,&other,&axis)) {
                vector(a,anchor,lab_mul(axis,a->camera.distance*.15),ui_green);
                vector(a,anchor,lab_sub(other,anchor),ui_orange);
                const LabJointDefinition *joint=lab_joint_at(p,i);
                if(joint->limited){LabVec3 u=lab_normalize(lab_cross(axis,fabs(axis.x)<.7?lab_vec(1,0,0):lab_vec(0,1,0))),v=lab_cross(axis,u);double radius=a->camera.distance*.08;
                    if(joint->type==LAB_JOINT_REVOLUTE)for(unsigned k=0;k<32;k++){double aa=joint->lower+(joint->upper-joint->lower)*k/32,bb=joint->lower+(joint->upper-joint->lower)*(k+1)/32;LabVec3 p0=lab_add(other,lab_mul(lab_add(lab_mul(u,cos(aa)),lab_mul(v,sin(aa))),radius)),p1=lab_add(other,lab_mul(lab_add(lab_mul(u,cos(bb)),lab_mul(v,sin(bb))),radius));vector(a,p0,lab_sub(p1,p0),ui_orange);}
                    else if(joint->type==LAB_JOINT_PRISMATIC)vector(a,lab_add(other,lab_mul(axis,joint->lower)),lab_mul(axis,joint->upper-joint->lower),ui_orange);
                }
            }
        }
        if(a->overlays&2)for(size_t i=0;i<lab_simulation_collider_count(s);i++) {
            LabColliderView v;
            if(!lab_simulation_collider_view(s,i,&v)||v.type==LAB_COLLIDER_PLANE)continue;
            bounds_wire(a,v.bounds.minimum,v.bounds.maximum,ui_muted);
            if(v.type==LAB_COLLIDER_BOX) {
                LabVec3 points[8];
                for(unsigned k=0;k<8;k++)points[k]=lab_add(v.center,lab_quat_rotate(v.rotation,lab_vec((k&1?.5:-.5)*v.size.x,(k&2?.5:-.5)*v.size.y,(k&4?.5:-.5)*v.size.z)));
                for(unsigned k=0;k<8;k++)for(unsigned axis=0;axis<3;axis++)if(!(k&(1u<<axis)))vector(a,points[k],lab_sub(points[k|(1u<<axis)],points[k]),ui_green);
            }
            else {
                for(unsigned ring=0;ring<3;ring++)for(unsigned k=0;k<48;k++) {
                    double aa=2*LAB_PI*k/48,bb=2*LAB_PI*(k+1)/48;
                    LabVec3 u,w;
                    if(v.type==LAB_COLLIDER_SPHERE) {
                        u=ring==0?lab_vec(v.size.x*cos(aa),v.size.x*sin(aa),0):ring==1?lab_vec(v.size.x*cos(aa),0,v.size.x*sin(aa)):lab_vec(0,v.size.x*cos(aa),v.size.x*sin(aa));
                        w=ring==0?lab_vec(v.size.x*cos(bb),v.size.x*sin(bb),0):ring==1?lab_vec(v.size.x*cos(bb),0,v.size.x*sin(bb)):lab_vec(0,v.size.x*cos(bb),v.size.x*sin(bb));
                    }
                    else {
                        double height=(ring==0?-.5:ring==1?.5:0)*v.size.y;
                        u=lab_vec(v.size.x*cos(aa),v.size.x*sin(aa),height);
                        w=lab_vec(v.size.x*cos(bb),v.size.x*sin(bb),height);
                    }
                    LabVec3 start=lab_add(v.center,lab_quat_rotate(v.rotation,u)),end=lab_add(v.center,lab_quat_rotate(v.rotation,w));
                    vector(a,start,lab_sub(end,start),ui_green);
                }
            }
        }
    }
    a->canvas.world_count=a->canvas.count;
}
static bool ray_triangle(LabVec3 o,LabVec3 d,LabVec3 a,LabVec3 b,LabVec3 c,double *distance) {
    LabVec3 ab=lab_sub(b,a),ac=lab_sub(c,a),h=lab_cross(d,ac);
    double det=lab_dot(ab,h);
    if(fabs(det)<1e-20)return false;
    LabVec3 q=lab_sub(o,a);
    double u=lab_dot(q,h)/det;
    if(u<0||u>1)return false;
    LabVec3 r=lab_cross(q,ab);
    double v=lab_dot(d,r)/det;
    if(v<0||u+v>1)return false;
    double t=lab_dot(ac,r)/det;
    if(t<0||t>=*distance)return false;
    *distance=t;
    return true;
}
bool lab_mechanics_event(LabApp *a,const LabEvent *e) {
    if(a->workspace==LAB_WORKSPACE_ANALYZE)return false;
    if(e->kind!=LAB_EVENT_DOWN||e->button!=0||!lab_contains(a->viewport,e->x,e->y)||e->y<145)return false;
    LabVec3 origin,direction;
    lab_camera_ray(&a->camera,a->viewport,e->x,e->y,&origin,&direction);
    LabSimulationInstance *s=runtime(a);
    const LabProject *p=s?lab_simulation_definition(s):lab_project(a->editor);
    LabCadCache *cache=s?a->simulation_cad:a->cad;
    double nearest=INFINITY;
    LabId selected=0;
    for(size_t i=0;i<lab_entity_count(p);i++) {
        const LabEntity *en=lab_entity_at(p,i);
        const LabComponent *display=lab_component(p,en->id,LAB_DISPLAY);
        if(!display||!display->value.display.visible)continue;
        LabMatrix m=entity_matrix(a,p,en->id);
        const LabComponent *g=lab_component(p,en->id,LAB_GEOMETRY);
        if(g) {
            LabEvaluatedBox box= {
                0
            };
            for(unsigned k=0;k<8;k++)box.corner[k]=lab_matrix_point(m,lab_vec((k&1?.5:-.5)*g->value.box.size[0],(k&2?.5:-.5)*g->value.box.size[1],(k&4?.5:-.5)*g->value.box.size[2]));
            LabBoxMesh mesh;
            lab_box_mesh(&box,&mesh);
            for(unsigned k=0;k<36;k+=3)if(ray_triangle(origin,direction,mesh.position[k],mesh.position[k+1],mesh.position[k+2],&nearest))selected=en->id;
        }
        for(size_t j=0;j<lab_cad_cache_count(cache);j++) {
            const LabEvaluatedFeature *f=lab_cad_cache_at(cache,j);
            if(f->part!=en->id||!f->terminal||!f->body_count||f->status.code)continue;
            const LabCadMesh *mesh;
            if(lab_cad_mesh(cache,f->id,a->quality,&mesh).code)continue;
            for(size_t k=0;k<mesh->count;k++)if(ray_triangle(origin,direction,lab_matrix_point(m,mesh->triangles[k].a),lab_matrix_point(m,mesh->triangles[k].b),lab_matrix_point(m,mesh->triangles[k].c),&nearest))selected=en->id;
        }
    }
    a->selected=selected;
    lab_ui_clear_focus(&a->ui);
    return true;
}
