#include "lab/controller.h"
#include "internal.h"
#include <math.h>
LabResult lab_controller_execute(const LabControlProgram *p,LabControlState *state,const LabControllerIO *io,double time,double dt)  {
    if(!p||!state||!io||!io->read||!io->write||!isfinite(time)||!isfinite(dt)||dt<=0)return lab_result(LAB_INVALID,0,"invalid controller execution arguments");
    if(p->version!=1)return lab_result(LAB_VERSION,0,"unsupported controller bytecode");
    if(p->count>LAB_CONTROL_INSTRUCTIONS||p->maximum_stack>LAB_CONTROL_STACK)return lab_result(LAB_MALFORMED,0,"invalid controller bytecode bounds");
    LabControlState next=*state;
    double stack[LAB_CONTROL_STACK];
    unsigned sp=0;
    struct  {
        unsigned pin,type;
        double value;
    }
    writes[LAB_CONTROL_INSTRUCTIONS];
    unsigned count=0;
    for(unsigned pc=0;pc<p->count;pc++)  {
        LabControlInstruction in=p->code[pc];
        unsigned op=in.opcode;
        double a=0,b=0,c=0,result=0;
        unsigned need=op==LAB_OP_CLAMP||op==LAB_OP_SELECT?3:op>=LAB_OP_ADD&&op<=LAB_OP_MAX?2:op==LAB_OP_NEGATE||op==LAB_OP_ABS||op>=LAB_OP_STORE?1:0;
        if(op>LAB_OP_DAC||sp<need)return lab_result(LAB_MALFORMED,pc,"invalid controller opcode/stack");
        if(need>=3)c=stack[--sp];
        if(need>=2)b=stack[--sp];
        if(need>=1)a=stack[--sp];
        switch(op)  {
            case LAB_OP_CONSTANT:result=in.value;
            break;
            case LAB_OP_STATE:if(in.argument>=16)return lab_result(LAB_MALFORMED,pc,"invalid state register");
            result=next.state[in.argument];
            break;
            case LAB_OP_TIME:result=time;
            break;
            case LAB_OP_DT:result=dt;
            break;
            case LAB_OP_ADC:case LAB_OP_GPIO:  {
                if(in.argument>=16)return lab_result(LAB_MALFORMED,pc,"invalid input pin");
                LabResult r=io->read(io->context,in.argument,op==LAB_OP_ADC,&result);
                if(r.code)return r;
                break;
            }
            case LAB_OP_NEGATE:result=-a;
            break;
            case LAB_OP_ADD:result=a+b;
            break;
            case LAB_OP_SUBTRACT:result=a-b;
            break;
            case LAB_OP_MULTIPLY:result=a*b;
            break;
            case LAB_OP_DIVIDE:if(b==0)return lab_result(LAB_EVALUATION,pc,"controller division by zero");
            result=a/b;
            break;
            case LAB_OP_LT:result=a<b;
            break;
            case LAB_OP_LE:result=a<=b;
            break;
            case LAB_OP_GT:result=a>b;
            break;
            case LAB_OP_GE:result=a>=b;
            break;
            case LAB_OP_EQ:result=a==b;
            break;
            case LAB_OP_NE:result=a!=b;
            break;
            case LAB_OP_MIN:result=fmin(a,b);
            break;
            case LAB_OP_MAX:result=fmax(a,b);
            break;
            case LAB_OP_ABS:result=fabs(a);
            break;
            case LAB_OP_CLAMP:if(b>c)return lab_result(LAB_EVALUATION,pc,"controller clamp lower exceeds upper");
            result=fmax(b,fmin(c,a));
            break;
            case LAB_OP_SELECT:result=a!=0?b:c;
            break;
            case LAB_OP_STORE:if(in.argument>=16)return lab_result(LAB_MALFORMED,pc,"invalid state register");
            next.state[in.argument]=a;
            continue;
            default:  {
                if(in.argument>=16)return lab_result(LAB_MALFORMED,pc,"invalid output pin");
                unsigned type=op==LAB_OP_PWM?LAB_PIN_PWM:op==LAB_OP_WRITE_GPIO?LAB_PIN_GPIO_OUT:LAB_PIN_DAC;
                result=type==LAB_PIN_GPIO_OUT?(a!=0):fmax(type==LAB_PIN_PWM?-1:0,fmin(1,a));
                if(result!=a)next.warnings|=1;
                writes[count].pin=in.argument;
                writes[count].type=type;
                writes[count++].value=result;
                continue;
            }
        }
        if(!isfinite(result)||sp==LAB_CONTROL_STACK)return lab_result(LAB_EVALUATION,pc,"nonfinite controller result / stack capacity");
        stack[sp++]=result;
    }
    if(sp)return lab_result(LAB_MALFORMED,0,"controller stack not empty at end");
    for(unsigned i=0;i<count;i++)  {
        LabResult r=io->write(io->context,writes[i].pin,writes[i].type,writes[i].value);
        if(r.code)return r;
    }
    next.ticks++;
    next.instructions+=p->count;
    *state=next;
    return lab_result(LAB_OK,0,"controller tick executed");
}
