#include "lab/parameters.h"
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name; double scale; LabUnitKind kind; } Unit;
static const Unit units[]={
    {"m",1,LAB_LENGTH},{"cm",0.01,LAB_LENGTH},{"mm",0.001,LAB_LENGTH},
    {"um",1e-6,LAB_LENGTH},{"in",0.0254,LAB_LENGTH},{"ft",0.3048,LAB_LENGTH},
    {"rad",1,LAB_ANGLE},{"deg",LAB_PI/180,LAB_ANGLE}
};
LabDimension lab_dimension(LabUnitKind kind) { return (LabDimension){kind==LAB_LENGTH,kind==LAB_ANGLE}; }
bool lab_dimension_equal(LabDimension a,LabDimension b) { return a.length==b.length && a.angle==b.angle; }
static const Unit *unit(const char *name) {
    for(size_t i=0;i<sizeof units/sizeof units[0];i++) if(!strcmp(name,units[i].name)) return &units[i];
    return NULL;
}
bool lab_parameter_name_valid(const char *s) {
    if(!s || (!isalpha((unsigned char)*s) && *s!='_') || unit(s) || !strcmp(s,"pi")) return false;
    size_t n=0;
    for(;s[n];n++) if(n>=63 || (!isalnum((unsigned char)s[n]) && s[n]!='_')) return false;
    return true;
}
typedef struct {
    const char *start,*cursor;
    LabResolveParameter resolve;
    void *context;
    unsigned depth,tokens;
    LabExpressionResult result;
} Parser;
static void error(Parser *p,const char *message) {
    if(p->result.ok) { p->result.ok=false;p->result.offset=(size_t)(p->cursor-p->start);snprintf(p->result.message,sizeof p->result.message,"%s",message); }
}
static void space(Parser *p) { while(*p->cursor==' ' || *p->cursor=='\t') p->cursor++; }
static LabQuantity sum(Parser *p);
static LabQuantity primary(Parser *p) {
    LabQuantity q={0};space(p);
    if(++p->tokens>256 || ++p->depth>32) { error(p,"expression complexity limit");p->depth--;return q; }
    char sign=*p->cursor;
    if(sign=='+' || sign=='-') { p->cursor++;q=primary(p);if(sign=='-') q.value=-q.value; }
    else if(sign=='(') { p->cursor++;q=sum(p);space(p);if(*p->cursor!=')') error(p,"expected closing parenthesis");else p->cursor++; }
    else if(isdigit((unsigned char)sign) || sign=='.') {
        errno=0;char *end; q.value=strtod(p->cursor,&end);
        if(end==p->cursor || errno || !isfinite(q.value)) error(p,"invalid finite decimal number");
        /* Reject hex syntax, which strtod otherwise accepts. */
        for(const char *s=p->cursor;s<end;s++) if(!strchr("0123456789.eE+-",*s)) error(p,"decimal numbers required");
        p->cursor=end;
        space(p);
        const char *begin=p->cursor;char name[64];size_t n=0;
        while(isalpha((unsigned char)*p->cursor)) { if(n<sizeof name-1) name[n++]=*p->cursor;p->cursor++; }
        name[n]=0;const Unit *u=unit(name);
        if(u) { q.value*=u->scale;q.dimension=lab_dimension(u->kind); }
        else p->cursor=begin;
    } else if(isalpha((unsigned char)sign) || sign=='_') {
        char name[64];size_t n=0;
        while(isalnum((unsigned char)*p->cursor) || *p->cursor=='_') {
            if(n>=sizeof name-1) { error(p,"parameter name too long");break; }
            name[n++]=*p->cursor++;
        }
        name[n]=0;const Unit *u=unit(name);
        if(u) q=(LabQuantity){u->scale,lab_dimension(u->kind)};
        else if(!strcmp(name,"pi")) q.value=LAB_PI;
        else if(!p->resolve || !p->resolve(p->context,name,&q)) error(p,"unknown or cyclic parameter reference");
    } else error(p,"expected value, parameter or parenthesis");
    p->depth--;return q;
}
static LabQuantity product(Parser *p) {
    LabQuantity a=primary(p);space(p);
    while(p->result.ok && (*p->cursor=='*' || *p->cursor=='/')) {
        char op=*p->cursor++;LabQuantity b=primary(p);int sign=op=='*'?1:-1;
        if(op=='/' && b.value==0) { error(p,"division by zero");break; }
        a.value=op=='*'?a.value*b.value:a.value/b.value;
        a.dimension.length+=sign*b.dimension.length;a.dimension.angle+=sign*b.dimension.angle;
        if(abs(a.dimension.length)>8 || abs(a.dimension.angle)>8 || !isfinite(a.value)) error(p,"dimension or numeric range exceeded");
        space(p);
    }
    return a;
}
static LabQuantity sum(Parser *p) {
    LabQuantity a=product(p);space(p);
    while(p->result.ok && (*p->cursor=='+' || *p->cursor=='-')) {
        char op=*p->cursor++;LabQuantity b=product(p);
        if(!lab_dimension_equal(a.dimension,b.dimension)) { error(p,"incompatible dimensions in addition/subtraction");break; }
        a.value+=op=='+'?b.value:-b.value;if(!isfinite(a.value)) error(p,"numeric overflow");space(p);
    }
    return a;
}
LabExpressionResult lab_expression(const char *expression,LabResolveParameter resolve,void *context) {
    Parser p={.start=expression,.cursor=expression,.resolve=resolve,.context=context,.result={.ok=true}};
    if(!expression || !expression[0] || strlen(expression)>=LAB_EXPR_CAP) return (LabExpressionResult){.message="expression must contain 1-127 bytes"};
    locale_t loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);
    if(!loc) return (LabExpressionResult){.message="numeric locale allocation failed"};
    locale_t old=uselocale(loc);p.result.quantity=sum(&p);space(&p);
    if(*p.cursor) error(&p,"unexpected trailing expression text");
    if(!isfinite(p.result.quantity.value)) error(&p,"non-finite expression result");
    uselocale(old);freelocale(loc);return p.result;
}
LabExpressionResult lab_expression_as(const char *expression,LabUnitKind kind,LabResolveParameter resolve,void *context) {
    LabExpressionResult r=lab_expression(expression,resolve,context);
    if(r.ok && r.quantity.value==0 && lab_dimension_equal(r.quantity.dimension,lab_dimension(LAB_SCALAR))) r.quantity.dimension=lab_dimension(kind);
    if(r.ok && !lab_dimension_equal(r.quantity.dimension,lab_dimension(kind))) { r.ok=false;snprintf(r.message,sizeof r.message,"expression has incompatible target dimension"); }
    return r;
}
