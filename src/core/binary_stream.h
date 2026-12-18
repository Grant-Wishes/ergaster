#ifndef LAB_BINARY_STREAM_H
#define LAB_BINARY_STREAM_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <limits.h>
_Static_assert(CHAR_BIT==8 && sizeof(double)==8 && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024,"result encoding requires IEEE-754 binary64 and octets");
/* Borrowed FILE; caller closes/syncs it. Sticky failure never transfers ownership. */
typedef struct {FILE *file;bool read,ok;uint64_t hash;bool oom;} LabBinaryStream;
static inline void lab_binary_word(LabBinaryStream *s,uint64_t *v){
    if(!s->ok)return;
    unsigned char bytes[8];
    if(s->read){
        if(fread(bytes,1,8,s->file)!=8){s->ok=false;return;}
        *v=0;for(unsigned i=0;i<8;i++)*v|=(uint64_t)bytes[i]<<(8*i);
    }else{
        for(unsigned i=0;i<8;i++)bytes[i]=(unsigned char)(*v>>(8*i));
        if(fwrite(bytes,1,8,s->file)!=8){s->ok=false;return;}
    }
    for(unsigned i=0;i<8;i++){s->hash^=bytes[i];s->hash*=UINT64_C(1099511628211);}
}
static inline void lab_binary_real(LabBinaryStream *s,double *v){
    uint64_t bits=0;if(!s->read)memcpy(&bits,v,8);
    lab_binary_word(s,&bits);if(!s->ok)return;
    if(s->read)memcpy(v,&bits,8);
    if(!isfinite(*v))s->ok=false;
}
#endif
