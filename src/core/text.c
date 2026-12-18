#include "lab/utf8.h"
#include "text.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <inttypes.h>

bool lab_tokenize(const char *line,LabTokens *out) {
    if(!line || strlen(line)>=sizeof out->text || !lab_utf8_valid(line,strlen(line),true)) return false;
    memset(out,0,sizeof *out); size_t n=0;
    const unsigned char *p=(const unsigned char*)line;
    while(*p) {
        while(*p==' ' || *p=='\t' || *p=='\n' || *p=='\r') p++;
        if(!*p) break;
        if(out->count==LAB_TOKEN_CAP) return false;
        out->token[out->count++]=out->text+n;
        bool quoted=*p=='"'; if(quoted) p++;
        while(*p && (quoted ? *p!='"' : *p!=' ' && *p!='\t' && *p!='\r' && *p!='\n')) {
            if(*p<32 || *p==127) return false;
            if(*p=='\\') { p++; if(*p!='\\' && *p!='"') return false; }
            if(n+1>=sizeof out->text) return false;
            out->text[n++]=(char)*p++;
        }
        if(quoted) { if(*p!='"') return false; p++; if(*p && *p!=' ' && *p!='\t' && *p!='\r' && *p!='\n') return false; }
        out->text[n++]=0;
    }
    return true;
}
bool lab_parse_id(const char *s,LabId *out) {
    if(!s || !*s) return false;
    for(const char *p=s;*p;p++) if(*p<'0' || *p>'9') return false;
    errno=0; char *end; uintmax_t value=strtoumax(s,&end,10);
    if(errno || *end || value>UINT64_MAX) return false;
    *out=(LabId)value; return true;
}
bool lab_parse_double(const char *s,double *out) {
    if(!s || !*s) return false;
    /* Decimal only, no hex or non-finite spellings. */
    for(const char *p=s;*p;p++) if(!strchr("0123456789.eE+-",*p)) return false;
    errno=0; char *end; double value=strtod(s,&end);
    if(errno || *end || !isfinite(value)) return false;
    *out=value==0?0:value; return true;
}
void lab_write_string(FILE *f,const char *s) {
    fputc('"',f);
    for(;*s;s++) { if(*s=='"' || *s=='\\') fputc('\\',f); fputc(*s,f); }
    fputc('"',f);
}
