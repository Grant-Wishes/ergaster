#ifndef LAB_MODEL_CARD_H
#define LAB_MODEL_CARD_H
#include "lab/core.h"
typedef struct {
    const char *name;unsigned version;
    const char *equations,*assumptions,*parameters,*validity,*references,*validation;
} LabModelCard;
/* Static read-only project-owned cards, lifetime of process. */
size_t lab_model_card_count(void);
const LabModelCard *lab_model_card_at(size_t index);
const LabModelCard *lab_model_card(const char *name);
#endif
