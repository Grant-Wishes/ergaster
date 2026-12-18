#ifndef LAB_CONTROLLER_H
#define LAB_CONTROLLER_H
#include "lab/electrical.h"
#define LAB_CONTROL_INSTRUCTIONS 256
#define LAB_CONTROL_STATE 16
#define LAB_CONTROL_STACK 64
typedef enum {
    LAB_OP_CONSTANT,LAB_OP_STATE,LAB_OP_TIME,LAB_OP_DT,LAB_OP_ADC,LAB_OP_GPIO,
    LAB_OP_NEGATE,LAB_OP_ADD,LAB_OP_SUBTRACT,LAB_OP_MULTIPLY,LAB_OP_DIVIDE,
    LAB_OP_LT,LAB_OP_LE,LAB_OP_GT,LAB_OP_GE,LAB_OP_EQ,LAB_OP_NE,
    LAB_OP_MIN,LAB_OP_MAX,LAB_OP_CLAMP,LAB_OP_ABS,LAB_OP_SELECT,
    LAB_OP_STORE,LAB_OP_PWM,LAB_OP_WRITE_GPIO,LAB_OP_DAC
} LabControlOpcode;
typedef struct { unsigned opcode,argument;double value; } LabControlInstruction;
typedef struct { unsigned version,count,maximum_stack;LabControlInstruction code[LAB_CONTROL_INSTRUCTIONS]; } LabControlProgram;
typedef struct { double state[LAB_CONTROL_STATE];uint64_t ticks,instructions;unsigned warnings; } LabControlState;
typedef struct {
    void *context;
    LabResult (*read)(void *context,unsigned pin,bool analog,double *value);
    LabResult (*write)(void *context,unsigned pin,unsigned type,double value);
} LabControllerIO;
LabResult lab_controller_compile(const char *source,LabControlProgram *out);
/* State updates are atomic on evaluation failure. I/O writes are collected first,
   then validated with the callback contract; simulation failure stops the run. */
LabResult lab_controller_execute(const LabControlProgram *program,LabControlState *state,const LabControllerIO *io,double time,double dt);
#endif
