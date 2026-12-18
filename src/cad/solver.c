#include "lab/sketch.h"
#include "internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define MAX_VARIABLES 256
#define MAX_RESIDUALS 512
#define MAX_ELEMENTS 128

typedef struct {
    const LabProject *project;LabSolvedSketch *sketch;
    const LabSketchConstraint *constraints[256];double targets[256];unsigned constraint_count;
    double *variables[MAX_VARIABLES];unsigned count;double scale;
} System;
const LabSolvedElement *lab_solved_element(const LabSolvedSketch *s,LabId id) {
    for(size_t i=0;i<s->count;i++) if(s->elements[i].definition.id==id) return &s->elements[i];
    return NULL;
}
void lab_solved_sketch_free(LabSolvedSketch *s) { if(s) { free(s->elements);free(s->corners);memset(s,0,sizeof *s); } }
static LabVec2 point(const LabSolvedElement *e,unsigned endpoint) {
    unsigned k=e->definition.type==LAB_SKETCH_LINE?endpoint*2:0;return (LabVec2){e->value[k],e->value[k+1]};
}
static double length(const LabSolvedElement *e) {
    if(e->definition.type==LAB_SKETCH_CIRCLE || e->definition.type==LAB_SKETCH_ARC) return e->value[2];
    if(e->definition.type==LAB_SKETCH_RECTANGLE) return e->value[2];
    return hypot(e->value[2]-e->value[0],e->value[3]-e->value[1]);
}
static unsigned residuals(const System *s,double *r) {
    unsigned n=0;
    for(unsigned i=0;i<s->constraint_count;i++) {
        const LabSketchConstraint *c=s->constraints[i];const LabSolvedElement *a=lab_solved_element(s->sketch,c->a),*b=lab_solved_element(s->sketch,c->b);
        LabVec2 p=point(a,c->a_point),q=b?point(b,c->b_point):(LabVec2){a->value[2],a->value[3]};
        double ax=a->value[2]-a->value[0],ay=a->value[3]-a->value[1],bx=b?b->value[2]-b->value[0]:0,by=b?b->value[3]-b->value[1]:0;
        switch(c->type) {
        case LAB_COINCIDENT:case LAB_CONCENTRIC:r[n++]=(p.x-q.x)/s->scale;r[n++]=(p.y-q.y)/s->scale;break;
        case LAB_HORIZONTAL:r[n++]=ay/s->scale;break;
        case LAB_VERTICAL:r[n++]=ax/s->scale;break;
        case LAB_DISTANCE:r[n++]=(hypot(p.x-q.x,p.y-q.y)-s->targets[i])/s->scale;break;
        case LAB_RADIUS:r[n++]=(a->value[2]-s->targets[i])/s->scale;break;
        case LAB_DIAMETER:r[n++]=(2*a->value[2]-s->targets[i])/s->scale;break;
        case LAB_ANGLE_CONSTRAINT:r[n++]=remainder(atan2(ay,ax)-s->targets[i],2*LAB_PI);break;
        case LAB_PARALLEL:r[n++]=(ax*by-ay*bx)/fmax(LAB_LINEAR_TOL*LAB_LINEAR_TOL,hypot(ax,ay)*hypot(bx,by));break;
        case LAB_PERPENDICULAR:r[n++]=(ax*bx+ay*by)/fmax(LAB_LINEAR_TOL*LAB_LINEAR_TOL,hypot(ax,ay)*hypot(bx,by));break;
        case LAB_EQUAL:r[n++]=(length(a)-length(b))/s->scale;break;
        case LAB_FILLET:case LAB_CHAMFER:break;   /* never collected: corners are applied to the profile, not solved */
        }
    }
    return n;
}
static double norm(const double *r,unsigned n) { double sum=0;for(unsigned i=0;i<n;i++)sum+=r[i]*r[i];return sqrt(sum); }
static void jacobian(System *s,double *j,unsigned m) {
    double plus[MAX_RESIDUALS],minus[MAX_RESIDUALS];
    for(unsigned v=0;v<s->count;v++) {
        double old=*s->variables[v],h=fmax(s->scale*1e-6,fabs(old)*1e-7);
        *s->variables[v]=old+h;residuals(s,plus);*s->variables[v]=old-h;residuals(s,minus);*s->variables[v]=old;
        for(unsigned i=0;i<m;i++) j[i*s->count+v]=(plus[i]-minus[i])/(2*h)*s->scale;
    }
}
static unsigned rank_matrix(double *a,unsigned rows,unsigned columns) {
    unsigned rank=0;
    for(unsigned c=0;c<columns && rank<rows;c++) {
        unsigned pivot=rank;for(unsigned r=rank+1;r<rows;r++)if(fabs(a[r*columns+c])>fabs(a[pivot*columns+c]))pivot=r;
        if(fabs(a[pivot*columns+c])<1e-7)continue;
        for(unsigned k=c;k<columns;k++) { double t=a[rank*columns+k];a[rank*columns+k]=a[pivot*columns+k];a[pivot*columns+k]=t; }
        double divisor=a[rank*columns+c];for(unsigned k=c;k<columns;k++)a[rank*columns+k]/=divisor;
        for(unsigned r=rank+1;r<rows;r++) { double f=a[r*columns+c];for(unsigned k=c;k<columns;k++)a[r*columns+k]-=f*a[rank*columns+k]; }
        rank++;
    }
    return rank;
}
static bool linear_solve(double *a,double *b,unsigned n) {
    for(unsigned c=0;c<n;c++) {
        unsigned pivot=c;for(unsigned r=c+1;r<n;r++)if(fabs(a[r*n+c])>fabs(a[pivot*n+c]))pivot=r;
        if(fabs(a[pivot*n+c])<1e-20)return false;
        for(unsigned k=c;k<n;k++) { double t=a[c*n+k];a[c*n+k]=a[pivot*n+k];a[pivot*n+k]=t; }double t=b[c];b[c]=b[pivot];b[pivot]=t;
        for(unsigned r=c+1;r<n;r++) { double f=a[r*n+c]/a[c*n+c];for(unsigned k=c;k<n;k++)a[r*n+k]-=f*a[c*n+k];b[r]-=f*b[c]; }
    }
    for(unsigned r=n;r-->0;) { for(unsigned k=r+1;k<n;k++)b[r]-=a[r*n+k]*b[k];b[r]/=a[r*n+r]; }
    return true;
}
LabResult lab_solve_sketch(const LabProject *p,LabId id,LabSolvedSketch *out) {
    if(!out)return lab_result(LAB_INVALID,id,"null sketch output");
    memset(out,0,sizeof *out);
    const LabFeature *f=lab_feature(p,id);if(!f || f->type!=LAB_FEATURE_SKETCH)return lab_result(LAB_NOT_FOUND,id,"sketch missing");
    out->feature=id;out->plane=f->plane;
    if(f->reference) { const LabFeature *ref=lab_feature(p,f->reference);out->plane=ref->plane;out->offset=lab_project_expression(p,f->part,ref->expression[0],LAB_LENGTH).quantity.value; }
    if(!isfinite(out->offset)||fabs(out->offset)>LAB_MAX_GEOMETRY){lab_solved_sketch_free(out);out->diagnostics.state=LAB_SOLVE_FAILED;return lab_result(LAB_EVALUATION,id,"construction plane offset outside supported scale");}
    for(size_t i=0;i<lab_element_count(p);i++)if(lab_element_at(p,i)->sketch==id)out->count++;
    if(out->count>MAX_ELEMENTS){out->count=0;out->diagnostics.state=LAB_SOLVE_FAILED;return lab_result(LAB_EVALUATION,id,"sketch exceeds 128-element solver bound");}
    if(out->count) {out->elements=calloc(out->count,sizeof *out->elements);if(!out->elements){out->count=0;out->diagnostics.state=LAB_SOLVE_FAILED;return lab_result(LAB_OOM,id,"sketch allocation failed");}}
    System s={.project=p,.sketch=out,.scale=0.001};size_t next=0;
    for(size_t i=0;i<lab_element_count(p);i++) {
        const LabSketchElement *e=lab_element_at(p,i);if(e->sketch!=id)continue;
        LabSolvedElement *v=&out->elements[next++];v->definition=*e;
        for(unsigned k=0;k<lab_element_value_count(e->type);k++) {
            LabExpressionResult q=lab_project_expression(p,f->part,e->expression[k],lab_element_value_kind(e->type,k));
            if(!q.ok) {lab_solved_sketch_free(out);return lab_result(LAB_EVALUATION,e->id,q.message);}
            v->value[k]=q.quantity.value;if(lab_element_value_kind(e->type,k)==LAB_LENGTH)s.scale=fmax(s.scale,fabs(v->value[k]));
            if(!(e->fixed_mask&(1u<<k))) {
                if(s.count==MAX_VARIABLES){lab_solved_sketch_free(out);return lab_result(LAB_EVALUATION,id,"sketch exceeds 256 free-coordinate solver bound");}
                s.variables[s.count++]=&v->value[k];
            }
        }
    }
    for(size_t i=0;i<lab_constraint_count(p);i++) {
        const LabSketchConstraint *c=lab_constraint_at(p,i);if(c->sketch!=id)continue;
        if(LAB_CONSTRAINT_CORNER(c->type)) {
            /* a fillet or chamfer is not an equation: kept with its value for lab_profile_extract, in table order */
            LabSolvedCorner *grown=realloc(out->corners,(out->corner_count+1)*sizeof *grown);
            if(!grown){lab_solved_sketch_free(out);return lab_result(LAB_OOM,id,"corner allocation failed");}
            out->corners=grown;LabExpressionResult q=lab_project_expression(p,f->part,c->expression,LAB_LENGTH);
            out->corners[out->corner_count++]=(LabSolvedCorner){*c,q.ok?q.quantity.value:NAN};continue;
        }
        if(s.constraint_count==256){lab_solved_sketch_free(out);return lab_result(LAB_EVALUATION,id,"sketch exceeds 256-constraint solver bound");}
        s.constraints[s.constraint_count]=c;
        if(c->type==LAB_DISTANCE || c->type==LAB_RADIUS || c->type==LAB_DIAMETER || c->type==LAB_ANGLE_CONSTRAINT)
            s.targets[s.constraint_count]=lab_project_expression(p,f->part,c->expression,c->type==LAB_ANGLE_CONSTRAINT?LAB_ANGLE:LAB_LENGTH).quantity.value;
        s.constraint_count++;
    }
    double r[MAX_RESIDUALS],trial[MAX_RESIDUALS],old[MAX_VARIABLES],step[MAX_VARIABLES];unsigned m=residuals(&s,r),n=s.count;
    double *j=NULL,*matrix=NULL;
    if(n && m) {j=calloc((size_t)m*n,sizeof *j);matrix=calloc((size_t)n*n,sizeof *matrix);if(!j || !matrix){free(j);free(matrix);lab_solved_sketch_free(out);return lab_result(LAB_OOM,id,"solver matrix allocation failed");}}
    double residual=norm(r,m),damping=1e-6;unsigned iteration=0;
    for(;iteration<80 && residual>1e-11 && n && m;iteration++) {
        jacobian(&s,j,m);memset(matrix,0,(size_t)n*n*sizeof *matrix);memset(step,0,n*sizeof *step);
        for(unsigned a=0;a<n;a++) {
            for(unsigned row=0;row<m;row++) {step[a]-=j[row*n+a]*r[row];for(unsigned b=0;b<n;b++)matrix[a*n+b]+=j[row*n+a]*j[row*n+b];}
            matrix[a*n+a]+=damping;old[a]=*s.variables[a];
        }
        if(!linear_solve(matrix,step,n))break;
        for(unsigned a=0;a<n;a++)*s.variables[a]=old[a]+s.scale*step[a];
        residuals(&s,trial);double candidate=norm(trial,m);
        if(isfinite(candidate) && candidate<residual) {memcpy(r,trial,m*sizeof *r);residual=candidate;damping=fmax(1e-12,damping*0.2);}
        else {for(unsigned a=0;a<n;a++)*s.variables[a]=old[a];damping*=10;if(damping>1e10)break;}
    }
    unsigned rank=0;if(n && m){jacobian(&s,j,m);rank=rank_matrix(j,m,n);}free(j);free(matrix);
    out->diagnostics=(LabSolveDiagnostics){.state=residual>1e-7?LAB_SOLVE_CONFLICT:n>rank?LAB_SOLVE_UNDER:LAB_SOLVE_FULL,.variables=n,.rank=rank,.dof=n-rank,.iterations=iteration,.residual=residual,.redundant=m>rank?m-rank:0};
    for(size_t i=0;i<out->count;i++)for(unsigned k=0;k<lab_element_value_count(out->elements[i].definition.type);k++)if(!isfinite(out->elements[i].value[k]) || fabs(out->elements[i].value[k])>LAB_MAX_GEOMETRY)out->diagnostics.state=LAB_SOLVE_FAILED;
    for(size_t i=0;i<out->count;i++) {
        const LabSolvedElement *v=&out->elements[i];
        if((v->definition.type==LAB_SKETCH_LINE && hypot(v->value[2]-v->value[0],v->value[3]-v->value[1])<LAB_MIN_GEOMETRY) || ((v->definition.type==LAB_SKETCH_CIRCLE || v->definition.type==LAB_SKETCH_ARC) && v->value[2]<LAB_MIN_GEOMETRY) || (v->definition.type==LAB_SKETCH_RECTANGLE && (v->value[2]<LAB_MIN_GEOMETRY || v->value[3]<LAB_MIN_GEOMETRY))) out->diagnostics.state=LAB_SOLVE_FAILED;
    }
    return lab_result(out->diagnostics.state>=LAB_SOLVE_CONFLICT?LAB_EVALUATION:LAB_OK,id,out->diagnostics.state==LAB_SOLVE_CONFLICT?"conflicting constraints":out->diagnostics.state==LAB_SOLVE_FAILED?"sketch solve range failure":out->diagnostics.state==LAB_SOLVE_UNDER?"underconstrained sketch":"fully constrained sketch");
}
