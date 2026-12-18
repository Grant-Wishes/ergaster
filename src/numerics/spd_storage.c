#include "spd_storage.h"
#include <math.h>
static void integer(LabBinaryStream *s,unsigned *v,uint64_t limit){uint64_t u=*v;lab_binary_word(s,&u);if(u>limit)s->ok=false;if(s->read)*v=(unsigned)u;}
static void number(LabBinaryStream *s,size_t *v,uint64_t limit){uint64_t u=*v;lab_binary_word(s,&u);if(u>limit||u>SIZE_MAX)s->ok=false;if(s->read)*v=(size_t)u;}
static void flag(LabBinaryStream *s,bool *v){unsigned value=*v;integer(s,&value,1);if(s->read)*v=value!=0;}
void lab_spd_evidence_stream(LabBinaryStream *s,LabSpdEvidence *e){
 LabSpdFactorEvidence *f=&e->factor;LabPcgEvidence *p=&e->pcg;
 integer(s,&e->ic_attempts,5);lab_binary_real(s,&e->ic_shift);
 integer(s,&e->attempt_count,4);for(unsigned i=0;i<4;i++){LabSpdAttempt *a=e->attempts+i;integer(s,&a->policy,5);integer(s,&a->outcome,6);integer(s,&a->iterations,100000);lab_binary_real(s,&a->shift);lab_binary_real(s,&a->residual);if(a->shift<0||a->shift>.1||a->residual<0)s->ok=false;}
 integer(s,&e->requested,4);integer(s,&e->selected,5);integer(s,&e->fallbacks,32);integer(s,&e->solves,100000);
 flag(s,&e->scaled);flag(s,&e->reordered);flag(s,&e->reused);flag(s,&e->warm_start);flag(s,&e->assembly_reused);
 integer(s,&f->attempts,5);number(s,&f->entries,1500000000);number(s,&f->breakdown_row,SIZE_MAX);number(s,&f->bandwidth_before,UINT32_MAX);number(s,&f->bandwidth_after,UINT32_MAX);
 lab_binary_real(s,&f->shift);lab_binary_real(s,&f->drop_tolerance);lab_binary_real(s,&f->diagonal_min);lab_binary_real(s,&f->diagonal_max);lab_binary_real(s,&f->scale_min);lab_binary_real(s,&f->scale_max);lab_binary_real(s,&f->pivot_min);lab_binary_real(s,&f->pivot_max);lab_binary_real(s,&f->setup_seconds);
 integer(s,&p->iterations,100000);integer(s,&p->true_residual_checks,100001);integer(s,&p->residual_replacements,100001);unsigned outcome=p->outcome;integer(s,&outcome,6);if(s->read)p->outcome=(LabPcgOutcome)outcome;
 lab_binary_real(s,&p->residual);lab_binary_real(s,&p->initial_residual);lab_binary_real(s,&p->best_residual);
 if(!lab_spd_evidence_valid(e))s->ok=false;
 if(f->shift<0||f->shift>.1||f->drop_tolerance<0||f->drop_tolerance>=1||f->setup_seconds<0||p->residual<0||f->diagonal_min<0||f->diagonal_max<f->diagonal_min||f->scale_min<0||f->scale_max<f->scale_min||f->pivot_min<0||f->pivot_max<f->pivot_min)s->ok=false;
}
