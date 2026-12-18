#ifndef LAB_UTF8_H
#define LAB_UTF8_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* No normalization; stored bytes preserved. Invalid, overlong and surrogate
   sequences rejected. Capacities remain bytes, editing boundaries codepoints. */
size_t lab_utf8_decode(const char *s,size_t bytes,uint32_t *codepoint);
size_t lab_utf8_encode(uint32_t codepoint,char out[4]);
bool lab_utf8_valid(const char *s,size_t bytes,bool whitespace);
void lab_utf8_backspace(char *s);
bool lab_utf8_append(char *s,size_t capacity,const char *text);
#endif
