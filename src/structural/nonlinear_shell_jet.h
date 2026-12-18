/* Second-order forward-mode jets with a compile-time variable count JN.
   Template header (included with JN = 3, 6 and 9 by nonlinear_shell.c): value,
   gradient and the packed upper triangle of the Hessian, all double. The
   variable count is small because the corotational kinematics depend on few
   quantities (frame vectors, one nodal rotation vector), never on all 24 DOFs. */
#ifndef JN
#error "define JN before including nonlinear_shell_jet.h"
#endif
#define JNH ((JN)*((JN)+1)/2)
#define JCAT_(a,b) a##b
#define JCAT(a,b) JCAT_(a,b)
#define JT JCAT(Jet,JN)
#define JOP(name) JCAT(JCAT(jet,JN),JCAT(_,name))
typedef struct {double v,g[JN],h[JNH];} JT;
static inline void JOP(constant)(JT *c,double v){memset(c,0,sizeof *c);c->v=v;}
static inline void JOP(variable)(JT *c,double v,unsigned i){memset(c,0,sizeof *c);c->v=v;c->g[i]=1;}
/* c += s*a */
static inline void JOP(axpy)(JT *c,double s,const JT *a){
 c->v+=s*a->v;for(unsigned i=0;i<JN;i++)c->g[i]+=s*a->g[i];for(unsigned k=0;k<JNH;k++)c->h[k]+=s*a->h[k];
}
static inline void JOP(scale)(JT *c,const JT *a,double s){
 c->v=a->v*s;for(unsigned i=0;i<JN;i++)c->g[i]=a->g[i]*s;for(unsigned k=0;k<JNH;k++)c->h[k]=a->h[k]*s;
}
static inline void JOP(add)(JT *c,const JT *a,const JT *b){
 c->v=a->v+b->v;for(unsigned i=0;i<JN;i++)c->g[i]=a->g[i]+b->g[i];for(unsigned k=0;k<JNH;k++)c->h[k]=a->h[k]+b->h[k];
}
static inline void JOP(sub)(JT *c,const JT *a,const JT *b){
 c->v=a->v-b->v;for(unsigned i=0;i<JN;i++)c->g[i]=a->g[i]-b->g[i];for(unsigned k=0;k<JNH;k++)c->h[k]=a->h[k]-b->h[k];
}
/* c += a*b. c must not alias a or b. */
static inline void JOP(mul_add)(JT *c,const JT *a,const JT *b){
 c->v+=a->v*b->v;
 for(unsigned i=0;i<JN;i++)c->g[i]+=a->g[i]*b->v+a->v*b->g[i];
 unsigned k=0;
 for(unsigned i=0;i<JN;i++)for(unsigned j=i;j<JN;j++,k++)c->h[k]+=a->h[k]*b->v+a->v*b->h[k]+a->g[i]*b->g[j]+a->g[j]*b->g[i];
}
static inline void JOP(mul)(JT *c,const JT *a,const JT *b){JOP(constant)(c,0);JOP(mul_add)(c,a,b);}
/* c = f(a) given f(a.v), f'(a.v), f''(a.v). c must not alias a. */
static inline void JOP(unary)(JT *c,const JT *a,double f,double f1,double f2){
 c->v=f;for(unsigned i=0;i<JN;i++)c->g[i]=f1*a->g[i];
 unsigned k=0;
 for(unsigned i=0;i<JN;i++)for(unsigned j=i;j<JN;j++,k++)c->h[k]=f1*a->h[k]+f2*a->g[i]*a->g[j];
}
#undef JNH
#undef JCAT_
#undef JCAT
#undef JT
#undef JOP
