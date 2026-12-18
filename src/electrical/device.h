#ifndef LAB_DEVICE_EQUATIONS_H
#define LAB_DEVICE_EQUATIONS_H
#include "lab/circuit.h"
/* Device equations only see scalar assembly callbacks, not dense matrix storage. */
typedef struct {
    void *context;const double *x;
    void (*jacobian)(void *context,size_t row,size_t col,double value);
    void (*residual)(void *context,size_t row,double value);
} LabDeviceStamp;
typedef struct {double voltage,current,older_voltage,older_current,emf,soc,previous_dt;unsigned history;} LabDeviceHistory;
typedef struct {
    const LabElectricalDevice *definition;size_t node[4],branch;
    LabDeviceHistory history;double control,omega,resistance_factor;
} LabDeviceEquation;
void lab_device_stamp(const LabDeviceEquation *device,const LabDeviceStamp *stamp,double time,double dt,unsigned method,bool dc);
void lab_device_measure(const LabDeviceEquation *device,const double *x,double time,double dt,unsigned method,bool dc,LabDeviceState *state);
bool lab_device_branch(unsigned type);
#endif
