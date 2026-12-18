#ifndef LAB_ELECTRICAL_H
#define LAB_ELECTRICAL_H
#include "lab/core.h"
#define LAB_E_ACCESS(name,type) \
 size_t lab_##name##_count(const LabProject *p); \
 const type *lab_##name##_at(const LabProject *p,size_t index); \
 const type *lab_##name(const LabProject *p,LabId id);
LAB_E_ACCESS(enet,LabElectricalNet)
LAB_E_ACCESS(device,LabElectricalDevice)
LAB_E_ACCESS(terminal,LabElectricalTerminal)
LAB_E_ACCESS(symbol,LabSchematicSymbol)
LAB_E_ACCESS(wire,LabSchematicWire)
LAB_E_ACCESS(controller,LabControllerDefinition)
LAB_E_ACCESS(pin,LabControllerPin)
LAB_E_ACCESS(signal,LabDigitalSignal)
LAB_E_ACCESS(logic,LabLogicDevice)
LAB_E_ACCESS(sensor,LabSensorDefinition)
LAB_E_ACCESS(esettings,LabElectricalSettings)
#undef LAB_E_ACCESS
unsigned lab_device_terminal_count(unsigned type);
const char *lab_device_type_name(unsigned type);
LabElectricalDevice lab_device_default(unsigned type);
LabElectricalSettings lab_electrical_defaults(void);
typedef struct {const char *name,*unit,*choices;} LabDeviceParameterInfo;
const LabDeviceParameterInfo *lab_device_parameter_info(unsigned type,unsigned index);
const char *lab_device_parameter_name(unsigned type,unsigned index);
const LabElectricalTerminal *lab_device_terminal(const LabProject *p,LabId device,unsigned ordinal);
#endif
