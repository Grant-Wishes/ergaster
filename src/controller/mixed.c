#include "lab/mixed_signal.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lab/platform.h"
#include <limits.h>
#include <float.h>
#define EVENT_CAPACITY 65536
#define EVENT_LOG_LIMIT 2000000
/* Queue events are internal scheduling; log kinds: 0 signal, 1 controller tick,
   2 PWM edge, 3 output command, 4 ADC sample. All times are simulation seconds. */ typedef struct  {
    double time;
    uint64_t sequence;
    size_t index;
    unsigned type,value;
}
Event;
struct LabMixedSignal  {
    const LabProject *project;
    LabCircuit *circuit;
    LabSensorSample sample;
    void *context;
    LabControlProgram *programs;
    LabControllerRuntime *controllers;
    LabPinState *pins;
    unsigned *signals,*gate_value;
    Event *queue;
    size_t queue_count;
    uint64_t sequence;
    LabMixedEvent *log;
    size_t log_count,log_capacity;
    LabMixedDiagnostics diagnostics;
    size_t executing;
    double max_interval;
};
static double seconds(void)  {
    return lab_monotonic_seconds();
}
static bool before(Event a,Event b)  {
    return a.time<b.time||(a.time==b.time&&(a.type<b.type||(a.type==b.type&&a.sequence<b.sequence)));
}
static LabResult push(LabMixedSignal *m,Event e)  {
    if(m->queue_count==EVENT_CAPACITY||m->sequence==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"digital event queue/sequence capacity exhausted");
    e.sequence=m->sequence++;
    size_t i=m->queue_count++;
    while(i&&before(e,m->queue[(i-1)/2]))  {
        m->queue[i]=m->queue[(i-1)/2];
        i=(i-1)/2;
    }
    m->queue[i]=e;
    return lab_result(LAB_OK,0,"event scheduled");
}
static Event pop(LabMixedSignal *m)  {
    Event out=m->queue[0],last=m->queue[--m->queue_count];
    size_t i=0;
    while(i*2+1<m->queue_count)  {
        size_t j=i*2+1;
        if(j+1<m->queue_count&&before(m->queue[j+1],m->queue[j]))j++;
        if(!before(m->queue[j],last))break;
        m->queue[i]=m->queue[j];
        i=j;
    }
    if(m->queue_count)m->queue[i]=last;
    return out;
}
static LabResult reserve_log(LabMixedSignal *m,size_t need)  {
    if(need>EVENT_LOG_LIMIT)return lab_result(LAB_CONFLICT,0,"mixed event log exceeds two million records");
    if(need<=m->log_capacity)return lab_result(LAB_OK,0,"event log ready");
    size_t cap=m->log_capacity?m->log_capacity*2:256;
    while(cap<need)cap*=2;
    if(cap>EVENT_LOG_LIMIT)cap=EVENT_LOG_LIMIT;
    LabMixedEvent *v=realloc(m->log,cap*sizeof *v);
    if(!v)return lab_result(LAB_OOM,0,"mixed event log allocation failed");
    m->log=v;
    m->log_capacity=cap;
    return lab_result(LAB_OK,0,"event log reserved");
}
static LabResult log_event(LabMixedSignal *m,LabId target,unsigned kind,double value)  {
    LabResult r=reserve_log(m,m->log_count+1);
    if(r.code)return r;
    m->log[m->log_count]=(LabMixedEvent)  {
        m->diagnostics.time,m->log_count,target,kind,value
    };
    m->log_count++;
    return lab_result(LAB_OK,target,"mixed event recorded");
}
static size_t index_of(const LabMixedSignal *m,LabId id,LabIdKind kind)  {
    const LabIndexEntry *v=lab_index(m->project,id);
    return v&&v->kind==kind?v->index:SIZE_MAX;
}
static size_t pin_index(const LabMixedSignal *m,size_t controller,unsigned number)  {
    LabId id=m->project->controllers[controller].id;
    for(size_t i=0;i<m->project->pins_count;i++)if(m->project->pins[i].controller==id&&m->project->pins[i].index==number)return i;
    return SIZE_MAX;
}
static unsigned logic_value(unsigned type,unsigned a,unsigned b)  {
    if(type==LAB_LOGIC_DELAY)return a;
    if(type==LAB_LOGIC_NOT)return a<=1?1-a:LAB_LOGIC_X;
    if(type==LAB_LOGIC_AND)  {
        if(a==0||b==0)return 0;
        if(a==1&&b==1)return 1;
        return LAB_LOGIC_X;
    }
    if(type==LAB_LOGIC_OR)  {
        if(a==1||b==1)return 1;
        if(a==0&&b==0)return 0;
        return LAB_LOGIC_X;
    }
    return LAB_LOGIC_X;
}
static LabResult gates(LabMixedSignal *m)  {
    for(size_t i=0;i<m->project->logic_count;i++)  {
        const LabLogicDevice *g=&m->project->logic[i];
        unsigned value;
        if(g->type==LAB_LOGIC_COMPARATOR)value=lab_circuit_voltage(m->circuit,g->input_a)>=g->threshold;
        else  {
            size_t a=index_of(m,g->input_a,LAB_ID_SIGNAL),b=index_of(m,g->input_b,LAB_ID_SIGNAL);
            value=logic_value(g->type,a==SIZE_MAX?LAB_LOGIC_X:m->signals[a],b==SIZE_MAX?LAB_LOGIC_X:m->signals[b]);
        }
        if(value!=m->gate_value[i])  {
            LabResult r=push(m,(Event)  {
                .time=m->diagnostics.time+g->delay,.index=index_of(m,g->output,LAB_ID_SIGNAL),.type=0,.value=value
            });
            if(r.code)return r;
            m->gate_value[i]=value;
        }
    }
    return lab_result(LAB_OK,0,"digital gates evaluated");
}
static LabResult signal_set(LabMixedSignal *m,size_t index,unsigned value)  {
    if(index>=m->project->signals_count)return lab_result(LAB_REFERENCE_MISSING,0,"digital signal missing");
    if(m->signals[index]==value)return lab_result(LAB_OK,0,"signal unchanged");
    LabResult r=log_event(m,m->project->signals[index].id,0,value);
    if(r.code)return r;
    m->signals[index]=value;
    return gates(m);
}
static LabResult io_read(void *context,unsigned number,bool analog,double *value)  {
    LabMixedSignal *m=context;
    size_t i=pin_index(m,m->executing,number);
    if(i==SIZE_MAX)return lab_result(LAB_REFERENCE_MISSING,0,"controller read pin is unmapped");
    const LabControllerPin *p=&m->project->pins[i];
    if(analog)  {
        if(p->type!=LAB_PIN_ADC)return lab_result(LAB_INVALID,p->id,"adc_read requires an ADC pin");
        double raw=0;
        if(lab_enet(m->project,p->source))raw=lab_circuit_voltage(m->circuit,p->source);
        else if(lab_sensor(m->project,p->source)&&m->sample)  {
            LabResult r=m->sample(m->context,p->source,&raw);
            if(r.code)return r;
        }
        else return lab_result(LAB_REFERENCE_MISSING,p->id,"ADC input source is unconnected");
        if(!isfinite(raw))return lab_result(LAB_EVALUATION,p->id,"nonfinite ADC input");
        double levels=(double)((UINT32_C(1)<<p->bits)-1),clipped=fmax(p->low,fmin(p->high,raw));
        *value=p->low+round((clipped-p->low)/(p->high-p->low)*levels)/levels*(p->high-p->low);
        if(clipped!=raw)m->diagnostics.warnings|=1;
        m->pins[i].sampled=*value;
        return log_event(m,p->id,4,*value);
    }
    if(p->type!=LAB_PIN_GPIO_IN&&p->type!=LAB_PIN_GPIO_OUT)return lab_result(LAB_INVALID,p->id,"gpio_read requires GPIO mapping");
    size_t signal=index_of(m,p->source,LAB_ID_SIGNAL);
    unsigned v=signal==SIZE_MAX?LAB_LOGIC_X:m->signals[signal];
    if(v>1)return lab_result(LAB_EVALUATION,p->id,"GPIO input is X/Z or disconnected");
    *value=v;
    return lab_result(LAB_OK,p->id,"GPIO sampled");
}
static LabResult io_write(void *context,unsigned number,unsigned type,double value)  {
    LabMixedSignal *m=context;
    size_t i=pin_index(m,m->executing,number);
    if(i==SIZE_MAX)return lab_result(LAB_REFERENCE_MISSING,0,"controller output pin unmapped");
    const LabControllerPin *p=&m->project->pins[i];
    if(p->type!=type)return lab_result(LAB_INVALID,p->id,"controller output type mismatch");
    LabResult r=log_event(m,p->id,3,value);
    if(r.code)return r;
    m->pins[i].value=value;
    if(type==LAB_PIN_GPIO_OUT)  {
        m->pins[i].level=value!=0;
        if(p->source)return signal_set(m,index_of(m,p->source,LAB_ID_SIGNAL),value!=0);
    }
    return lab_result(LAB_OK,p->id,"controller output applied");
}
static LabResult controls(LabMixedSignal *m)  {
    for(size_t i=0;i<m->project->devices_count;i++)  {
        const LabElectricalDevice *d=&m->project->devices[i];
        if(!d->control)continue;
        double value=0;
        size_t p=index_of(m,d->control,LAB_ID_PIN),s=index_of(m,d->control,LAB_ID_SIGNAL);
        if(p!=SIZE_MAX)  {
            const LabPinState *v=&m->pins[p];
            if(d->type==LAB_E_BRIDGE)value=d->parameter[0]?(v->active_duty<0?-(double)v->level:v->level):v->value;
            else if(d->type==LAB_E_DAC)value=v->value;
            else value=v->level;
        }
        else if(s!=SIZE_MAX)  {
            if(m->signals[s]>1)return lab_result(LAB_EVALUATION,d->id,"electrical control signal is X/Z");
            value=m->signals[s];
        }
        LabResult r=lab_circuit_set_control(m->circuit,d->id,value);
        if(r.code)return r;
    }
    return lab_result(LAB_OK,0,"mixed-signal controls updated");
}
void lab_mixed_destroy(LabMixedSignal *m)  {
    if(m)  {
        lab_circuit_destroy(m->circuit);
        free(m->programs);
        free(m->controllers);
        free(m->pins);
        free(m->signals);
        free(m->gate_value);
        free(m->queue);
        free(m->log);
        free(m);
    }
}
LabResult lab_mixed_create(const LabProject *p,LabSensorSample sample,void *context,LabMixedSignal **out)  {
    if(!p||!out)return lab_result(LAB_INVALID,0,"invalid mixed runtime arguments");
    *out=NULL;
    LabMixedSignal *m=calloc(1,sizeof *m);
    if(!m)return lab_result(LAB_OOM,0,"mixed runtime allocation failed");
    m->project=p;
    m->sample=sample;
    m->context=context;
    m->max_interval=p->esettings_count?p->esettings[0].dt_max:lab_electrical_defaults().dt_max;
    LabResult r=lab_circuit_create(p,&m->circuit);
    if(r.code)goto fail;
#define ALLOC(field,n) do{m->field=calloc((n)?(n):1,sizeof *m->field);if(!m->field){r=lab_result(LAB_OOM,0,"controller/event workspace allocation failed");goto fail;}}while(0)
    ALLOC(programs,p->controllers_count);
    ALLOC(controllers,p->controllers_count);
    ALLOC(pins,p->pins_count);
    ALLOC(signals,p->signals_count);
    ALLOC(gate_value,p->logic_count);
    ALLOC(queue,EVENT_CAPACITY);
#undef ALLOC
    for(size_t i=0;i<p->controllers_count;i++)  {
        r=lab_controller_compile(p->controllers[i].source,&m->programs[i]);
        if(r.code)  {
            r.id=p->controllers[i].id;
            goto fail;
        }
    }
    r=lab_mixed_reset(m);
    if(r.code)goto fail;
    *out=m;
    return lab_result(LAB_OK,0,"mixed runtime ready");
    fail:lab_mixed_destroy(m);
    return r;
}
LabResult lab_mixed_reset(LabMixedSignal *m)  {
    if(!m)return lab_result(LAB_INVALID,0,"missing mixed runtime");
    LabResult r=lab_circuit_reset(m->circuit);
    if(r.code)return r;
    m->queue_count=0;
    m->sequence=0;
    m->log_count=0;
    m->diagnostics=(LabMixedDiagnostics)  {
        0
    };
    for(size_t i=0;i<m->project->signals_count;i++)m->signals[i]=m->project->signals[i].initial;
    for(size_t i=0;i<m->project->controllers_count;i++)  {
        m->controllers[i]=(LabControllerRuntime)  {
            .id=m->project->controllers[i].id
        };
        r=push(m,(Event)  {
            .type=1,.index=i
        });
        if(r.code)return r;
    }
    for(size_t i=0;i<m->project->pins_count;i++)  {
        m->pins[i]=(LabPinState)  {
            .id=m->project->pins[i].id
        };
        if(m->project->pins[i].type==LAB_PIN_PWM)  {
            r=push(m,(Event)  {
                .type=2,.index=i
            });
            if(r.code)return r;
        }
    }
    for(size_t i=0;i<m->project->logic_count;i++)m->gate_value[i]=UINT_MAX;
    return gates(m);
}
static LabResult process(LabMixedSignal *m,Event e)  {
    LabResult r=lab_result(LAB_OK,0,"event processed");
    if(e.type==0)return signal_set(m,e.index,e.value);
    if(e.type==1)  {
        m->executing=e.index;
        LabControllerRuntime *c=&m->controllers[e.index];
        const LabControllerDefinition *d=&m->project->controllers[e.index];
        LabControllerIO io=  {
            m,io_read,io_write
        };
        double start=seconds();
        r=lab_controller_execute(&m->programs[e.index],&c->execution,&io,m->diagnostics.time,d->period);
        m->diagnostics.controller_seconds+=seconds()-start;
        if(r.code)  {
            c->failed=true;
            r.id=d->id;
            return r;
        }
        c->time=m->diagnostics.time;
        m->diagnostics.warnings|=c->execution.warnings;
        r=log_event(m,d->id,1,(double)c->execution.ticks);
        if(r.code)return r;
        double next=c->execution.ticks*d->period;
        if(next<=m->diagnostics.time)return lab_result(LAB_EVALUATION,d->id,"controller clock resolution exhausted");
        return push(m,(Event)  {
            .time=next,.type=1,.index=e.index
        });
    }
    const LabControllerPin *d=&m->project->pins[e.index];
    LabPinState *p=&m->pins[e.index];
    unsigned level=0;
    if(e.type==2)  {
        p->active_duty=p->value;
        level=fabs(p->active_duty)>0;
        if(level&&fabs(p->active_duty)<1)  {
            r=push(m,(Event)  {
                .time=m->diagnostics.time+fabs(p->active_duty)/d->frequency,.type=3,.index=e.index
            });
            if(r.code)return r;
        }
        p->cycles++;
        double next=p->cycles/d->frequency;
        if(next<=m->diagnostics.time)return lab_result(LAB_EVALUATION,d->id,"PWM clock resolution exhausted");
        r=push(m,(Event)  {
            .time=next,.type=2,.index=e.index
        });
        if(r.code)return r;
    }
    if(p->level!=level)  {
        r=log_event(m,d->id,2,level);
        if(r.code)return r;
        p->level=level;
        p->edges++;
        if(d->source)return signal_set(m,index_of(m,d->source,LAB_ID_SIGNAL),level);
    }
    return r;
}
LabResult lab_mixed_advance(LabMixedSignal *m,double target)  {
    if(!m||!isfinite(target)||target<m->diagnostics.time||m->diagnostics.failed)return lab_result(LAB_CONFLICT,0,"invalid mixed target or failed runtime");
    LabResult r=lab_result(LAB_OK,0,"mixed runtime advanced");
    unsigned budget=0;
    bool comparator=false;
    for(size_t i=0;i<m->project->logic_count;i++)if(m->project->logic[i].type==LAB_LOGIC_COMPARATOR)comparator=true;
    for(;;)  {
        while(m->queue_count&&m->queue[0].time<=m->diagnostics.time+8*DBL_EPSILON*fmax(1,fabs(m->diagnostics.time)))  {
            if(++budget>1000000)  {
                r=lab_result(LAB_CONFLICT,0,"digital/controller event budget exhausted (possible oscillation)");
                goto failed;
            }
            r=reserve_log(m,m->log_count+LAB_CONTROL_INSTRUCTIONS+8);
            if(r.code)goto failed;
            Event e=pop(m);
            double start=seconds();
            r=process(m,e);
            m->diagnostics.event_seconds+=seconds()-start;
            if(r.code)goto failed;
            m->diagnostics.events++;
        }
        r=controls(m);
        if(r.code)goto failed;
        if(m->diagnostics.time>=target)break;
        double next=m->queue_count?fmin(target,m->queue[0].time):target;
        if(comparator)next=fmin(next,m->diagnostics.time+m->max_interval);
        r=lab_circuit_advance(m->circuit,next);
        if(r.code)goto failed;
        m->diagnostics.time=next;
        r=gates(m);
        if(r.code)goto failed;
    }
    m->diagnostics.queued=m->queue_count;
    m->diagnostics.log_count=m->log_count;
    m->diagnostics.memory_bytes=sizeof *m+EVENT_CAPACITY*sizeof(Event)+m->log_capacity*sizeof(LabMixedEvent)+m->project->controllers_count*(sizeof(LabControlProgram)+sizeof(LabControllerRuntime))+m->project->pins_count*sizeof(LabPinState)+(m->project->signals_count+m->project->logic_count)*sizeof(unsigned)+lab_circuit_diagnostics(m->circuit)->memory_bytes;
    return r;
    failed:m->diagnostics.failed=true;
    return r;
}
LabResult lab_mixed_schedule_signal(LabMixedSignal *m,LabId signal,unsigned value,double time)  {
    if(!m||!isfinite(time)||time<m->diagnostics.time||value>LAB_LOGIC_Z||m->diagnostics.failed)return lab_result(LAB_INVALID,signal,"invalid scheduled digital input");
    size_t i=index_of(m,signal,LAB_ID_SIGNAL);
    if(i==SIZE_MAX)return lab_result(LAB_NOT_FOUND,signal,"digital signal missing");
    return push(m,(Event)  {
        .time=time,.index=i,.type=0,.value=value
    });
}
LabResult lab_mixed_motor_speed(LabMixedSignal *m,LabId motor,double omega)  {
    return m?lab_circuit_set_speed(m->circuit,motor,omega):lab_result(LAB_INVALID,motor,"missing mixed runtime");
}
const LabCircuit *lab_mixed_circuit(const LabMixedSignal *m)  {
    return m?m->circuit:NULL;
}
const LabPinState *lab_mixed_pin(const LabMixedSignal *m,LabId pin)  {
    if(!m)return NULL;
    size_t i=index_of(m,pin,LAB_ID_PIN);
    return i==SIZE_MAX?NULL:&m->pins[i];
}
const LabControllerRuntime *lab_mixed_controller(const LabMixedSignal *m,LabId controller)  {
    if(!m)return NULL;
    size_t i=index_of(m,controller,LAB_ID_CONTROLLER);
    return i==SIZE_MAX?NULL:&m->controllers[i];
}
unsigned lab_mixed_signal(const LabMixedSignal *m,LabId signal)  {
    if(!m)return LAB_LOGIC_X;
    size_t i=index_of(m,signal,LAB_ID_SIGNAL);
    return i==SIZE_MAX?LAB_LOGIC_X:m->signals[i];
}
const LabMixedDiagnostics *lab_mixed_diagnostics(const LabMixedSignal *m)  {
    return m?&m->diagnostics:NULL;
}
size_t lab_mixed_event_count(const LabMixedSignal *m)  {
    return m?m->log_count:0;
}
const LabMixedEvent *lab_mixed_event_at(const LabMixedSignal *m,size_t i)  {
    return m&&i<m->log_count?&m->log[i]:NULL;
}
LabResult lab_mixed_resistance_factor(LabMixedSignal *m,LabId device,double factor){
    return m?lab_circuit_set_resistance_factor(m->circuit,device,factor):lab_result(LAB_INVALID,device,"missing mixed runtime");
}

LabResult lab_mixed_copy_state(LabMixedSignal *d,const LabMixedSignal *s){if(!d||!s||d->project!=s->project)return lab_result(LAB_INVALID,0,"mixed checkpoint definition mismatch");LabResult r=reserve_log(d,s->log_count);if(r.code)return r;r=lab_circuit_copy_state(d->circuit,s->circuit);if(r.code)return r;
 memcpy(d->controllers,s->controllers,s->project->controllers_count*sizeof *s->controllers);memcpy(d->pins,s->pins,s->project->pins_count*sizeof *s->pins);memcpy(d->signals,s->signals,s->project->signals_count*sizeof *s->signals);memcpy(d->gate_value,s->gate_value,s->project->logic_count*sizeof *s->gate_value);memcpy(d->queue,s->queue,s->queue_count*sizeof *s->queue);if(s->log_count)memcpy(d->log,s->log,s->log_count*sizeof *s->log);d->queue_count=s->queue_count;d->sequence=s->sequence;d->log_count=s->log_count;d->diagnostics=s->diagnostics;d->executing=s->executing;d->max_interval=s->max_interval;return lab_result(LAB_OK,0,"controller/event checkpoint restored");}
LabResult lab_mixed_clone(const LabMixedSignal *s,LabMixedSignal **out){if(!s||!out)return lab_result(LAB_INVALID,0,"mixed clone arguments");*out=NULL;LabMixedSignal *d=NULL;LabResult r=lab_mixed_create(s->project,s->sample,s->context,&d);if(!r.code)r=lab_mixed_copy_state(d,s);if(r.code)lab_mixed_destroy(d);else *out=d;return r;}
