#ifndef LAB_ELECTRICAL_TYPES_H
#define LAB_ELECTRICAL_TYPES_H
/* Authoritative definitions only; SI, stable references, no simulation buffers. */
#define LAB_ELECTRICAL_VERSION 1
#define LAB_CONTROLLER_VERSION 1
#define LAB_COUPLING_VERSION 1
#define LAB_CONTROLLER_SOURCE_CAP 768
#define LAB_DEVICE_PARAMETER_COUNT 12
#define LAB_CONTROLLER_PIN_COUNT 16

typedef struct { LabId id; char name[96]; unsigned ground; } LabElectricalNet;
typedef enum {
    LAB_E_RESISTOR, LAB_E_CAPACITOR, LAB_E_INDUCTOR, LAB_E_VOLTAGE,
    LAB_E_CURRENT, LAB_E_SWITCH, LAB_E_DIODE, LAB_E_BATTERY,
    LAB_E_MOTOR, LAB_E_BRIDGE, LAB_E_DAC
} LabElectricalDeviceType;
typedef enum { LAB_WAVE_DC, LAB_WAVE_STEP, LAB_WAVE_PULSE, LAB_WAVE_SINE } LabWaveform;
typedef struct {
    LabId id,entity,joint,control;
    unsigned type,version,waveform;
    char name[96];
    double parameter[LAB_DEVICE_PARAMETER_COUNT];
    /* step: low,high,delay; pulse: low,high,delay,width,period,rise;
       sine: offset,amplitude,frequency,phase,delay. */
    double wave[6];
} LabElectricalDevice;
/* Ordinal 0 positive, 1 negative. Bridge: 0/1 supply, 2/3 output.
   Voltage is potential; current positive INTO each device terminal. */
typedef struct { LabId id,device,net; unsigned ordinal; } LabElectricalTerminal;
typedef struct { LabId id,device; double x,y; unsigned rotation; } LabSchematicSymbol;
typedef struct { LabId id,from,to; double bend_x,bend_y; } LabSchematicWire;
typedef struct {
    LabId id,entity; unsigned version; char name[96]; double period;
    char source[LAB_CONTROLLER_SOURCE_CAP];
} LabControllerDefinition;
typedef enum { LAB_PIN_GPIO_IN,LAB_PIN_GPIO_OUT,LAB_PIN_ADC,LAB_PIN_PWM,LAB_PIN_DAC } LabControllerPinType;
typedef struct {
    LabId id,controller,source; unsigned index,type;
    double low,high,frequency; unsigned bits;
} LabControllerPin;
typedef enum { LAB_LOGIC_0,LAB_LOGIC_1,LAB_LOGIC_X,LAB_LOGIC_Z } LabLogicValue;
typedef struct { LabId id;char name[96];unsigned initial; } LabDigitalSignal;
typedef enum { LAB_LOGIC_NOT,LAB_LOGIC_AND,LAB_LOGIC_OR,LAB_LOGIC_DELAY,LAB_LOGIC_COMPARATOR } LabLogicType;
typedef struct {
    LabId id,input_a,input_b,output; unsigned type; double delay,threshold;
} LabLogicDevice;
typedef enum { LAB_SENSOR_ANGLE, LAB_SENSOR_SPEED } LabSensorType;
typedef struct { LabId id,entity,joint;char name[96];unsigned type,resolution;double scale,offset; } LabSensorDefinition;
typedef enum { LAB_E_BE,LAB_E_TRAPEZOIDAL,LAB_E_BDF2 } LabElectricalMethod;
typedef struct {
    LabId id;unsigned version,controller_version,coupling_version,method,newton_limit;
    double dt_min,dt_max,relative_tolerance,voltage_tolerance,current_tolerance;
    double coupling_interval;
} LabElectricalSettings;
#endif
