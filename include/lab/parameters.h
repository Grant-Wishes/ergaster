#ifndef LAB_PARAMETERS_H
#define LAB_PARAMETERS_H
#include <stdbool.h>
#include <stddef.h>
#define LAB_EXPR_CAP 128
#define LAB_PI 3.14159265358979323846264338327950288
/* Angle remains a distinct dimension, even though SI formally treats rad as 1. */
typedef struct { int length, angle; } LabDimension;
typedef struct { double value; LabDimension dimension; } LabQuantity;
typedef enum { LAB_SCALAR, LAB_LENGTH, LAB_ANGLE } LabUnitKind;
typedef bool (*LabResolveParameter)(void *context,const char *name,LabQuantity *value);
typedef struct { bool ok; LabQuantity quantity; size_t offset; char message[128]; } LabExpressionResult;
LabDimension lab_dimension(LabUnitKind kind);
bool lab_dimension_equal(LabDimension a,LabDimension b);
bool lab_parameter_name_valid(const char *name);
LabExpressionResult lab_expression(const char *expression,LabResolveParameter resolve,void *context);
/* No implicit SI conversion: dimensionless 0 alone is allowed for any dimension. */
LabExpressionResult lab_expression_as(const char *expression,LabUnitKind kind,LabResolveParameter resolve,void *context);
#endif
