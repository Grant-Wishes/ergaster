#include "nonlinear_curves.h"
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* The data of the equilibrium-path chart. See nonlinear_curves.h for the rules it keeps. */
static double x_of(const LabNonlinearIncrement *v,LabCurveX axis){return axis==LAB_CURVE_X_ARC_LENGTH?v->arc_length:axis==LAB_CURVE_X_CONTROL?v->displacement:v->maximum_displacement;}
static double y_of(const LabNonlinearIncrement *v,LabCurveY axis){return axis==LAB_CURVE_Y_REACTION?v->reaction:v->load;}
static bool has_values(const LabNonlinearResult *n,double (*pick)(const LabNonlinearIncrement *)){
    for(size_t i=0;i<n->increment_count;i++)if(n->increments[i].accepted&&pick(n->increments+i)!=0)return true;
    return false;
}
static double control_value(const LabNonlinearIncrement *v){return v->displacement;}
static double load_value(const LabNonlinearIncrement *v){return v->load;}
LabCurveX lab_curve_default_x(const LabNonlinearResult *n){
    if(!n)return LAB_CURVE_X_MAX_DISPLACEMENT;
    return n->control==LAB_NONLINEAR_CONTROL_PATH&&has_values(n,control_value)?LAB_CURVE_X_CONTROL:LAB_CURVE_X_MAX_DISPLACEMENT;
}
LabCurveY lab_curve_default_y(const LabNonlinearResult *n){
    if(!n)return LAB_CURVE_Y_LOAD;
    return has_values(n,load_value)?LAB_CURVE_Y_LOAD:LAB_CURVE_Y_REACTION;   /* a path driven by displacement only has no load factor to show */
}
const char *lab_curve_x_name(LabCurveX a){static const char *const names[]={"Largest displacement","Arc length s","Prescribed displacement factor"};return a<LAB_CURVE_X_COUNT?names[a]:"?";}
const char *lab_curve_x_unit(LabCurveX a){return a==LAB_CURVE_X_MAX_DISPLACEMENT?"m":"";}
const char *lab_curve_y_name(LabCurveY a){return a==LAB_CURVE_Y_REACTION?"Reaction":"Load factor λ";}
const char *lab_curve_y_unit(LabCurveY a){return a==LAB_CURVE_Y_REACTION?"N":"";}
const char *lab_curve_branch_name(unsigned b){return b==0?"fundamental":b==1?"secondary +mode":b==2?"secondary −mode":"branch ?";}
const char *lab_curve_end_name(LabCurveEnd e){return e==LAB_CURVE_END_COMPLETE?"COMPLETE":e==LAB_CURVE_END_CRITICAL?"STOPPED AT CRITICAL POINT":"PARTIAL PATH";}
const char *lab_curve_marker_kind_name(unsigned k){return k==LAB_CURVE_MARKER_INERTIA?"INERTIA_CHANGE":lab_critical_kind_name(k);}
static const char *branch_status_name(unsigned s){return s==1?"OK":s==2?"SUSPECT":s==3?"FAILED":"not requested";}
static const char *cause_text(unsigned termination){
    switch(termination){
        case LAB_NONLINEAR_TERMINATION_ARC_STEP_TOO_SMALL:return "the arc length fell below its minimum";
        case LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE:return "Newton did not converge at the minimum arc length";
        case LAB_NONLINEAR_TERMINATION_ARC_CAPACITY:return "the capacity of attempted increments was reached";
        case LAB_NONLINEAR_TERMINATION_CRITICAL_POINT:return "an inertia change stopped the load-controlled path";
        default:return NULL;
    }
}
static bool finite_point(double x,double y){return isfinite(x)&&isfinite(y);}
static LabResult failure(const char *text){LabResult r={.code=LAB_OOM};snprintf(r.message,sizeof r.message,"%s",text);return r;}
void lab_curve_free(LabCurveModel *m){if(!m)return;free(m->points);free(m->runs);free(m->rejected);memset(m,0,sizeof *m);}
/* The marker position: the critical point lies inside the bracket of two increments of the history; x is read on the chord between them at the fraction of
   the arc length that the root of mu(s) gives (the same cubic as lambda_critical), y is the load factor of the point itself. */
static void place_arc_marker(const LabNonlinearResult *n,const LabNonlinearCriticalPoint *c,LabCurveMarker *k,LabCurveX xa,LabCurveY ya){
    size_t hi=c->index_hi<n->increment_count?c->index_hi:n->increment_count?n->increment_count-1:0;
    size_t lo=c->index_lo==UINT_MAX||c->index_lo>=n->increment_count?hi:c->index_lo;
    k->increment_lo=lo;k->increment_hi=hi;
    double t=c->s_hi>c->s_lo?(c->s_critical-c->s_lo)/(c->s_hi-c->s_lo):0;if(!(t>=0))t=0;if(t>1)t=1;
    double x0=0,x1=0;
    if(n->increment_count){x0=x_of(n->increments+lo,xa);x1=x_of(n->increments+hi,xa);}
    k->x=x0+t*(x1-x0);
    k->y=ya==LAB_CURVE_Y_LOAD?c->lambda_critical:(n->increment_count?y_of(n->increments+lo,ya)+t*(y_of(n->increments+hi,ya)-y_of(n->increments+lo,ya)):0);
}
static void add_run(LabCurveModel *m,unsigned branch,unsigned stability,size_t first){
    m->runs[m->run_count++]=(LabCurveRun){.branch=branch,.stability=stability,.first=first,.count=0};
}
LabResult lab_curve_build(const LabNonlinearResult *n,LabCurveX xa,LabCurveY ya,LabCurveModel *m){
    if(!m)return failure("no model");
    memset(m,0,sizeof *m);
    if(!n||xa>=LAB_CURVE_X_COUNT||ya>=LAB_CURVE_Y_COUNT)return failure("not a nonlinear result or an unknown axis");
    m->xaxis=xa;m->yaxis=ya;m->arc_length=n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH;
    size_t accepted=0,rejected=0;
    for(size_t i=0;i<n->increment_count;i++){if(n->increments[i].accepted)accepted++;else rejected++;}
    /* a stretch repeats one point at every change of stability, hence up to 2 * accepted points */
    m->points=calloc(2*accepted+1,sizeof *m->points);m->runs=calloc(accepted+1,sizeof *m->runs);m->rejected=rejected?calloc(rejected,sizeof *m->rejected):NULL;
    if(!m->points||!m->runs||(rejected&&!m->rejected)){lab_curve_free(m);return failure("chart allocation");}
    double xmin=INFINITY,xmax=-INFINITY,ymin=INFINITY,ymax=-INFINITY;
    bool open=false;unsigned run_branch=0,run_stability=0;size_t previous=SIZE_MAX;unsigned unknown=0,unstable=0;
    for(size_t i=0;i<n->increment_count;i++){
        const LabNonlinearIncrement *v=n->increments+i;
        double x=x_of(v,xa),y=y_of(v,ya);
        if(!finite_point(x,y))continue;
        unsigned branch=m->arc_length?(v->branch<LAB_ARC_BRANCH_LIMIT?v->branch:0):0;
        if(!v->accepted){
            if(m->arc_length)m->rejected[m->rejected_count++]=(LabCurveRejected){.increment=i,.x=x,.y=y,.branch=branch,.reason=v->reason};
            continue;
        }
        unsigned stability=v->stability>LAB_STABILITY_UNSTABLE?LAB_STABILITY_UNKNOWN:v->stability;
        if(!open||branch!=run_branch||stability!=run_stability){
            bool same_branch=open&&branch==run_branch;
            add_run(m,branch,stability,m->point_count);
            if(same_branch&&previous!=SIZE_MAX){m->points[m->point_count]=m->points[previous];m->runs[m->run_count-1].count++;m->point_count++;}   /* no gap between two stretches of one branch */
            open=true;run_branch=branch;run_stability=stability;
        }
        m->points[m->point_count]=(LabCurvePoint){.x=x,.y=y,.increment=i,.branch=branch,.stability=stability};
        previous=m->point_count;m->point_count++;m->runs[m->run_count-1].count++;
        m->branch_mask|=1u<<branch;m->branch_points[branch]++;
        if(stability==LAB_STABILITY_UNKNOWN)unknown++;else if(stability==LAB_STABILITY_UNSTABLE)unstable++;
        xmin=fmin(xmin,x);xmax=fmax(xmax,x);ymin=fmin(ymin,y);ymax=fmax(ymax,y);
        m->end_x=x;m->end_y=y;
    }
    for(unsigned b=0;b<LAB_ARC_BRANCH_LIMIT;b++)m->branch_status[b]=n->branches[b].status;
    /* critical points */
    if(m->arc_length){
        unsigned count=n->critical_point_count<LAB_CRITICAL_POINT_LIMIT?n->critical_point_count:LAB_CRITICAL_POINT_LIMIT;
        for(unsigned i=0;i<count;i++){
            const LabNonlinearCriticalPoint *c=n->critical_points+i;LabCurveMarker *k=m->markers+m->marker_count++;
            *k=(LabCurveMarker){.index=i,.branch=c->branch,.kind=c->kind,.negative_lo=c->negative_lo,.negative_hi=c->negative_hi,.tests_agree=c->tests_agree,.near_degenerate=c->near_degenerate,
                .degeneracy_unknown=c->degeneracy_unknown,.tolerance_met=c->tolerance_met,.mode_stored=c->mode_stored,.flip=c->flip,.lambda=c->lambda_critical,.lambda_lo=c->lambda_lo,
                .lambda_hi=c->lambda_hi,.extremum=c->lambda_extremum,.rho_lo=c->rho_lo,.rho_hi=c->rho_hi,.width=c->relative_width,.mu_lo=c->mu_lo,.mu_hi=c->mu_hi,
                .mu_second_lo=c->mu_second_lo,.mu_second_hi=c->mu_second_hi,.predicted_distance=c->predicted_distance};
            place_arc_marker(n,c,k,xa,ya);
            xmin=fmin(xmin,k->x);xmax=fmax(xmax,k->x);ymin=fmin(ymin,k->y);ymax=fmax(ymax,k->y);
        }
    }else if(n->critical_found&&accepted){
        /* load control: the path stops at the last stable equilibrium; the bracket of the load factor is the only thing known about the critical point */
        LabCurveMarker *k=m->markers+m->marker_count++;
        *k=(LabCurveMarker){.index=0,.kind=LAB_CURVE_MARKER_INERTIA,.negative_lo=n->critical.negative_lo,.negative_hi=n->critical.negative_hi,.tolerance_met=n->critical.tolerance_met,
            .flip=-1,.range_only=true,.lambda=.5*(n->critical.load_lo+n->critical.load_hi),.lambda_lo=n->critical.load_lo,.lambda_hi=n->critical.load_hi,.width=n->critical.relative_width};
        k->x=m->end_x;k->y=ya==LAB_CURVE_Y_LOAD?k->lambda:m->end_y;
        if(ya==LAB_CURVE_Y_LOAD){ymin=fmin(ymin,n->critical.load_lo);ymax=fmax(ymax,n->critical.load_hi);}
    }
    if(!m->point_count){xmin=xmax=ymin=ymax=0;}
    m->x_min=xmin;m->x_max=xmax;m->y_min=ymin;m->y_max=ymax;
    /* how the path ended: never COMPLETE unless the result says so */
    bool requested=n->complete&&lab_nonlinear_termination_complete(n->termination);
    const char *cause=cause_text(n->termination);
    if(n->termination==LAB_NONLINEAR_TERMINATION_CRITICAL_POINT){
        m->end=LAB_CURVE_END_CRITICAL;
        snprintf(m->headline,sizeof m->headline,"STOPPED at a critical point — the path is NOT complete");
        snprintf(m->detail,sizeof m->detail,"Load control stopped at the last stable equilibrium; the critical load factor lies in [%.6g, %.6g]. The fields are that equilibrium, not the state at the requested load.",n->critical.load_lo,n->critical.load_hi);
    }else if(!requested){
        m->end=LAB_CURVE_END_PARTIAL;
        snprintf(m->headline,sizeof m->headline,"PARTIAL path — %s",cause?cause:"the run did not end by a requested stop");
        snprintf(m->detail,sizeof m->detail,"%s Termination %s%s%s.",accepted?"A valid partial path is published: nothing beyond its last point is known.":"No accepted point was published.",lab_nonlinear_termination_name(n->termination),n->solver_note[0]?" · ":"",n->solver_note);
    }else{
        m->end=LAB_CURVE_END_COMPLETE;
        snprintf(m->headline,sizeof m->headline,"COMPLETE — %s",n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH?lab_nonlinear_termination_name(n->termination):"the requested path was followed to its end");
        snprintf(m->detail,sizeof m->detail,"%s%u critical point%s%s.",n->termination==LAB_NONLINEAR_TERMINATION_COMPLETE?"":"Requested stop reached · ",n->critical_point_count,n->critical_point_count==1?"":"s",n->control==LAB_NONLINEAR_CONTROL_ARC_LENGTH?"":" (load control reports an inertia change only as a stop)");
    }
    /* what the path does not guarantee, appended to the detail whatever the ending */
    size_t used=strlen(m->detail);
    for(unsigned b=1;b<LAB_ARC_BRANCH_LIMIT&&m->arc_length;b++)if(n->branches[b].status==2||n->branches[b].status==3){
        used+=(size_t)snprintf(m->detail+used,sizeof m->detail-used," Branch %s: %s.",lab_curve_branch_name(b),branch_status_name(n->branches[b].status));m->caution=true;
    }
    if(unstable&&used<sizeof m->detail-1){used+=(size_t)snprintf(m->detail+used,sizeof m->detail-used," %u UNSTABLE increment%s.",unstable,unstable==1?"":"s");m->caution=true;}
    if(unknown&&used<sizeof m->detail-1){(void)snprintf(m->detail+used,sizeof m->detail-used," %u increment%s with UNKNOWN stability.",unknown,unknown==1?"":"s");m->caution=true;}
    if(m->end!=LAB_CURVE_END_COMPLETE)m->caution=true;
    return (LabResult){.code=LAB_OK};
}
static const char *flip_text(int flip){return flip==1?"yes":flip==0?"no":"undecided";}
size_t lab_curve_marker_lines(const LabCurveModel *m,size_t index,char (*text)[200],size_t lines){
    if(!m||index>=m->marker_count||!lines)return 0;
    const LabCurveMarker *k=m->markers+index;size_t n=0;
    if(k->kind==LAB_CURVE_MARKER_INERTIA){
        snprintf(text[n++],200,"Inertia change — the nature of the point is NOT classified (load control)");
        if(n<lines)snprintf(text[n++],200,"load factor in [%.7g, %.7g] · negative eigenvalues %u → %u",k->lambda_lo,k->lambda_hi,k->negative_lo,k->negative_hi);
        if(n<lines)snprintf(text[n++],200,"bracket width %.2e (relative) · tolerance %s",k->width,k->tolerance_met?"met":"NOT met");
        return n;
    }
    snprintf(text[n++],200,"#%u %s on the %s path · λ_c = %.8g",k->index+1,lab_curve_marker_kind_name(k->kind),lab_curve_branch_name(k->branch),k->lambda);
    if(n<lines)snprintf(text[n++],200,"bracket λ in [%.8g, %.8g] · width %.2e · localization %s",k->lambda_lo,k->lambda_hi,k->width,k->tolerance_met?"converged":"NOT converged");
    if(k->kind==LAB_CRITICAL_LIMIT_POINT&&n<lines)snprintf(text[n++],200,"load extremum of the path λ = %.8g",k->extremum);
    if(n<lines)snprintf(text[n++],200,"tests: ρ %.2e / %.2e · dλ/ds sign change %s · negative eigenvalues %u → %u · %s",k->rho_lo,k->rho_hi,flip_text(k->flip),k->negative_lo,k->negative_hi,k->tests_agree?"the three tests AGREE":"the tests DISAGREE");
    if(n<lines)snprintf(text[n++],200,"μ %.3e → %.3e · second %.3e → %.3e · near-degenerate %s%s",k->mu_lo,k->mu_hi,k->mu_second_lo,k->mu_second_hi,k->near_degenerate?"YES (cluster)":"no",k->degeneracy_unknown?" (degeneracy unknown)":"");
    if(n<lines)snprintf(text[n++],200,"critical mode %s · increments %zu … %zu of the history",k->mode_stored?"stored":"not stored",k->increment_lo,k->increment_hi);
    return n;
}
void lab_curve_branch_line(const LabCurveModel *m,unsigned b,char *text,size_t capacity){
    if(!m||b>=LAB_ARC_BRANCH_LIMIT){if(capacity)text[0]=0;return;}
    snprintf(text,capacity,"%s · %zu point%s%s%s",lab_curve_branch_name(b),m->branch_points[b],m->branch_points[b]==1?"":"s",b?" · switch ":"",b?branch_status_name(m->branch_status[b]):"");
}
