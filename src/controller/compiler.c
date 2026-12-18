#include "lab/controller.h"
#include "internal.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct  {
    const char *source,*at;
    LabControlProgram *program;
    unsigned depth,stack;
    LabResult error;
}
Parser;
static void fail(Parser *p,const char *message)  {
    if(!p->error.code)  {
        p->error=lab_result(LAB_MALFORMED,0,message);
        size_t n=strlen(p->error.message);
        snprintf(p->error.message+n,sizeof p->error.message-n," at byte %zu",(size_t)(p->at-p->source));
    }
}
static void space(Parser *p)  {
    while(isspace((unsigned char)*p->at))p->at++;
}
static bool take(Parser *p,char c)  {
    space(p);
    if(*p->at==c)  {
        p->at++;
        return true;
    }
    return false;
}
static void expect(Parser *p,char c)  {
    if(!take(p,c))fail(p,"unexpected token");
}
static bool identifier(Parser *p,char *out,size_t cap)  {
    space(p);
    if(!isalpha((unsigned char)*p->at)&&*p->at!='_')return false;
    size_t n=0;
    while(isalnum((unsigned char)*p->at)||*p->at=='_')  {
        if(n+1>=cap)  {
            fail(p,"identifier too long");
            return false;
        }
        out[n++]=*p->at++;
    }
    out[n]=0;
    return true;
}
static void emit(Parser *p,unsigned op,unsigned arg,double value,int change)  {
    if(p->error.code)return;
    if((change<0&&p->stack<(unsigned)-change)||p->program->count==LAB_CONTROL_INSTRUCTIONS)  {
        fail(p,"controller instruction/stack capacity exceeded");
        return;
    }
    p->stack=(unsigned)((int)p->stack+change);
    if(p->stack>LAB_CONTROL_STACK)  {
        fail(p,"controller expression stack too deep");
        return;
    }
    if(p->stack>p->program->maximum_stack)p->program->maximum_stack=p->stack;
    p->program->code[p->program->count++]=(LabControlInstruction)  {
        op,arg,value
    };
}
static bool state_index(const char *name,unsigned *out)  {
    if(name[0]!='s'||!isdigit((unsigned char)name[1]))return false;
    char *end;
    unsigned long i=strtoul(name+1,&end,10);
    if(*end||i>=LAB_CONTROL_STATE)return false;
    *out=(unsigned)i;
    return true;
}
static unsigned pin(Parser *p)  {
    space(p);
    char *end;
    double v=strtod(p->at,&end);
    if(end==p->at||!isfinite(v)||v<0||v>=16||v!=floor(v))  {
        fail(p,"pin index must be a constant 0..15");
        return 0;
    }
    p->at=end;
    return (unsigned)v;
}
static void expression(Parser *p,unsigned minimum);
static void primary(Parser *p)  {
    if(p->error.code)return;
    if(++p->depth>32)  {
        fail(p,"expression nesting exceeds 32");
        return;
    }
    space(p);
    if(take(p,'-'))  {
        primary(p);
        emit(p,LAB_OP_NEGATE,0,0,0);
    }
    else if(take(p,'+'))primary(p);
    else if(take(p,'('))  {
        expression(p,1);
        expect(p,')');
    }
    else if(isdigit((unsigned char)*p->at)||*p->at=='.')  {
        char *end;
        double value=strtod(p->at,&end);
        if(end==p->at||!isfinite(value))fail(p,"invalid finite numeric literal");
        else  {
            p->at=end;
            emit(p,LAB_OP_CONSTANT,0,value,1);
        }
    }
    else  {
        char name[32];
        unsigned index=0;
        if(!identifier(p,name,sizeof name))  {
            fail(p,"expected expression");
            p->depth--;
            return;
        }
        if(state_index(name,&index))emit(p,LAB_OP_STATE,index,0,1);
        else if(!strcmp(name,"dt"))emit(p,LAB_OP_DT,0,0,1);
        else if(!strcmp(name,"time"))emit(p,LAB_OP_TIME,0,0,1);
        else  {
            expect(p,'(');
            if(!strcmp(name,"timer_get"))  {
                expect(p,')');
                emit(p,LAB_OP_TIME,0,0,1);
            }
            else if(!strcmp(name,"adc_read")||!strcmp(name,"gpio_read"))  {
                index=pin(p);
                expect(p,')');
                emit(p,!strcmp(name,"adc_read")?LAB_OP_ADC:LAB_OP_GPIO,index,0,1);
            }
            else  {
                unsigned op=LAB_OP_ABS,args=1;
                if(!strcmp(name,"min"))  {
                    op=LAB_OP_MIN;
                    args=2;
                }
                else if(!strcmp(name,"max"))  {
                    op=LAB_OP_MAX;
                    args=2;
                }
                else if(!strcmp(name,"clamp"))  {
                    op=LAB_OP_CLAMP;
                    args=3;
                }
                else if(!strcmp(name,"select"))  {
                    op=LAB_OP_SELECT;
                    args=3;
                }
                else if(strcmp(name,"abs"))  {
                    fail(p,"unknown controller function");
                    p->depth--;
                    return;
                }
                for(unsigned i=0;i<args;i++)  {
                    if(i)expect(p,',');
                    expression(p,1);
                }
                expect(p,')');
                emit(p,op,0,0,1-(int)args);
            }
        }
    }
    p->depth--;
}
static unsigned operator(Parser *p,unsigned *op,unsigned *length)  {
    space(p);
    *length=1;
    if(!strncmp(p->at,"<=",2))  {
        *op=LAB_OP_LE;
        *length=2;
        return 1;
    }
    if(!strncmp(p->at,">=",2))  {
        *op=LAB_OP_GE;
        *length=2;
        return 1;
    }
    if(!strncmp(p->at,"==",2))  {
        *op=LAB_OP_EQ;
        *length=2;
        return 1;
    }
    if(!strncmp(p->at,"!=",2))  {
        *op=LAB_OP_NE;
        *length=2;
        return 1;
    }
    switch(*p->at)  {
        case '<':*op=LAB_OP_LT;
        return 1;
        case '>':*op=LAB_OP_GT;
        return 1;
        case '+':*op=LAB_OP_ADD;
        return 2;
        case '-':*op=LAB_OP_SUBTRACT;
        return 2;
        case '*':*op=LAB_OP_MULTIPLY;
        return 3;
        case '/':*op=LAB_OP_DIVIDE;
        return 3;
        default:return 0;
    }
}
static void expression(Parser *p,unsigned minimum)  {
    primary(p);
    while(!p->error.code)  {
        unsigned op=0,length=0,precedence=operator(p,&op,&length);
        if(precedence<minimum)break;
        p->at+=length;
        expression(p,precedence+1);
        emit(p,op,0,0,-1);
    }
}
LabResult lab_controller_compile(const char *source,LabControlProgram *out)  {
    if(!source||!out)return lab_result(LAB_INVALID,0,"invalid controller compiler arguments");
    if(strnlen(source,LAB_CONTROLLER_SOURCE_CAP)>=LAB_CONTROLLER_SOURCE_CAP)return lab_result(LAB_MALFORMED,0,"controller source too long");
    LabControlProgram program=  {
        .version=1
    };
    Parser p=  {
        .source=source,.at=source,.program=&program
    };
    space(&p);
    while(*p.at&&!p.error.code)  {
        char name[32];
        unsigned index=0;
        if(!identifier(&p,name,sizeof name))  {
            fail(&p,"expected state assignment or I/O call");
            break;
        }
        if(state_index(name,&index))  {
            expect(&p,'=');
            expression(&p,1);
            emit(&p,LAB_OP_STORE,index,0,-1);
        }
        else  {
            unsigned op;
            if(!strcmp(name,"pwm_set"))op=LAB_OP_PWM;
            else if(!strcmp(name,"gpio_write"))op=LAB_OP_WRITE_GPIO;
            else if(!strcmp(name,"dac_set"))op=LAB_OP_DAC;
            else  {
                fail(&p,"only state assignment and explicit I/O calls are allowed");
                break;
            }
            expect(&p,'(');
            index=pin(&p);
            expect(&p,',');
            expression(&p,1);
            expect(&p,')');
            emit(&p,op,index,0,-1);
        }
        expect(&p,';');
        if(p.stack)fail(&p,"internal compiler stack imbalance");
        space(&p);
    }
    if(p.error.code)return p.error;
    *out=program;
    return lab_result(LAB_OK,0,"controller source compiled (execution model 1)");
}
