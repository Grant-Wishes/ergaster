#ifndef LAB_FORMAT_H
#define LAB_FORMAT_H
#include "lab/core.h"
/* Phase 24B-D. The one library that decides how a number is SHOWN, for the interface and for the Engineering API alike. The data is never rounded: an API result carries the full value,
   the evidence band when there is one, and this suggested display string. Digits are a statement about knowledge, so they follow the kind of quantity and, when a band exists, the band:
   a result known to +-0.8 % is shown with at most three significant digits whatever its kind allows. */
typedef enum {
 LAB_FQ_LENGTH,        /* m   a length of the DEFINITION or of the evaluated geometry (kernel precision) */
 LAB_FQ_DISPLACEMENT,  /* m   a computed response */
 LAB_FQ_MASS,          /* kg  */
 LAB_FQ_FORCE,         /* N   */
 LAB_FQ_STRESS,        /* Pa  */
 LAB_FQ_FREQUENCY,     /* Hz  */
 LAB_FQ_TEMPERATURE,   /* K   */
 LAB_FQ_FACTOR,        /* 1   load / buckling factor, margin ratio */
 LAB_FQ_ANGLE,         /* rad shown in degrees */
 LAB_FQ_TIME,          /* s   */
 LAB_FQ_ENERGY,        /* J   */
 LAB_FQ_KINDS
} LabFormatKind;
typedef struct {
 char text[48];        /* "184 MPa": number and unit, ready to draw */
 char number[32];      /* "184" */
 char unit[16];        /* "MPa", empty for a factor */
 double rounded;       /* the displayed number back in SI (informative; the data is never replaced by it) */
 unsigned significant; /* significant digits of `number`; 0 when the value is not finite */
} LabFormatted;
/* Significant digits for a value of this kind known to within +-band (band <= 0 or not finite: no band). The last digit shown resolves no finer than the band:
   digits = floor(-log10(band / |value|)) + 1, at least one and at most the maximum of the kind (6 for a length or mass of the definition, 5 frequency, 4 any computed response). */
unsigned lab_format_significant(LabFormatKind kind,double value,double band);
/* LAB_OK always for a valid kind; a value that is not finite reads "n/a". Decimal separator is always '.', whatever the process locale. */
LabResult lab_format_value(LabFormatKind kind,double value,double band,LabFormatted *out);
const char *lab_format_kind_name(LabFormatKind kind);
/* A value shown next to the limit it is judged against (a verdict): the digits of lab_format_value, more when fewer would read the value equal to the limit or on
   the wrong side of it, up to 17 (1.99982 against 2 reads "1.9998", 2.000001 reads "2.000001", never "2"; 1.6 against 2 stays "1.6"). `limit_out` is the limit with
   at least the digits of its kind and as many as the value got, trailing zeros stripped ("2"). Either output may be NULL. The data is never rounded. */
LabResult lab_format_against(LabFormatKind kind,double value,double band,double limit,LabFormatted *value_out,LabFormatted *limit_out);
/* The printf %g precision, at least `minimum` (1..17), at which `value` and `limit` read in the order they have (equal only when they are equal): for sentences that
   print SI numbers ("the conservative end 2.000001 meets the limit 2"). */
int lab_format_precision_apart(double value,double limit,int minimum);
/* Measured lengths of the evaluated geometry are meaningful to the kernel tolerance (LAB_LINEAR_TOL): rounds a length in metres to it. */
double lab_round_to_tolerance(double value,double tolerance);
#endif
