/* Mac cycle, part C: the data of the equilibrium-path chart (src/app/nonlinear_curves.c).
   `synthetic` checks the rules on hand-made results (no solver); `demo` solves the studies of examples/nonlinear-arc-length-demo.lab in process and checks the chart data of the perfect strip with
   a branch switch, the imperfect strip, the Box 139.104 g at 5 mm in axial compression, a partial path and a load-controlled path that stops at an inertia change.
   Usage: test_nonlinear_curves [synthetic | demo]   (no argument: both) */
#include "../src/app/nonlinear_curves.h"
#include "lab/core.h"
#include "lab/structural.h"
#include "lab/nonlinear.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"nonlinear_curves:%d: %s\n",__LINE__,#x);exit(1);}}while(0)
static LabNonlinearResult synthetic_result;   /* large (64 critical points): static storage, zeroed */
static void reset(LabNonlinearResult *n,unsigned control,size_t count){
    memset(n,0,sizeof *n);n->control=control;n->complete=true;n->termination=LAB_NONLINEAR_TERMINATION_COMPLETE;
    n->increments=calloc(count,sizeof *n->increments);n->increment_count=count;CHECK(n->increments);
}
static void inc(LabNonlinearIncrement *v,unsigned accepted,unsigned branch,unsigned stability,double load,double u,double s){
    *v=(LabNonlinearIncrement){.accepted=accepted,.branch=branch,.stability=stability,.load=load,.maximum_displacement=u,.arc_length=s,.reaction=load*10};
}
static void synthetic(void){
    LabNonlinearResult *n=&synthetic_result;LabCurveModel m;
    /* 1. an arc-length path: fundamental stable, then unstable after a critical point, a rejected attempt, a secondary branch that stays stable */
    reset(n,LAB_NONLINEAR_CONTROL_ARC_LENGTH,9);
    inc(n->increments+0,1,0,LAB_STABILITY_STABLE,.2,.01,.1);inc(n->increments+1,1,0,LAB_STABILITY_STABLE,.6,.03,.3);
    inc(n->increments+2,0,0,LAB_STABILITY_STABLE,.9,.2,.9);   /* rejected: never part of the path, shown as a cross */
    inc(n->increments+3,1,0,LAB_STABILITY_STABLE,1.0,.05,.5);inc(n->increments+4,1,0,LAB_STABILITY_UNSTABLE,1.0,.06,.7);inc(n->increments+5,1,0,LAB_STABILITY_UNSTABLE,1.0,.07,.9);
    inc(n->increments+6,1,1,LAB_STABILITY_STABLE,1.02,.08,.1);inc(n->increments+7,1,1,LAB_STABILITY_UNKNOWN,1.05,.12,.2);inc(n->increments+8,1,1,LAB_STABILITY_STABLE,1.1,.2,.3);
    n->termination=LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET;n->critical_point_count=1;n->branch_count=2;
    n->branches[0].status=1;n->branches[1].status=3;   /* a secondary branch that FAILED */
    n->critical_points[0]=(LabNonlinearCriticalPoint){.branch=0,.kind=LAB_CRITICAL_SIMPLE_BIFURCATION,.index_lo=3,.index_hi=4,.s_lo=.5,.s_hi=.7,.s_critical=.6,.lambda_critical=1.0,.lambda_lo=.999,.lambda_hi=1.001,.tests_agree=true,.tolerance_met=true,.negative_lo=0,.negative_hi=1,.flip=0,.mode_stored=true};
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
    CHECK(m.arc_length&&m.point_count>=8&&m.rejected_count==1&&m.rejected[0].increment==2&&fabs(m.rejected[0].x-.2)<1e-15);
    CHECK(m.branch_mask==3&&m.branch_points[0]==5&&m.branch_points[1]==3&&m.branch_points[2]==0);
    /* runs: F stable, F unstable, B1 stable, B1 unknown, B1 stable. A second stretch of a branch starts at the last point of the first: no gap. */
    CHECK(m.run_count==5);
    CHECK(m.runs[0].branch==0&&m.runs[0].stability==LAB_STABILITY_STABLE&&m.runs[0].count==3);
    CHECK(m.runs[1].branch==0&&m.runs[1].stability==LAB_STABILITY_UNSTABLE&&m.runs[1].count==3);
    CHECK(m.points[m.runs[1].first].x==m.points[m.runs[0].first+m.runs[0].count-1].x&&m.points[m.runs[1].first].y==m.points[m.runs[0].first+m.runs[0].count-1].y);
    CHECK(m.runs[2].branch==1&&m.runs[2].count==1&&m.runs[3].stability==LAB_STABILITY_UNKNOWN&&m.runs[4].stability==LAB_STABILITY_STABLE);
    for(size_t r=0;r<m.run_count;r++)for(size_t i=0;i<m.runs[r].count;i++){
        bool joint=i==0&&r>0&&m.runs[r-1].branch==m.runs[r].branch;   /* the first point of a continued branch is the last one of the stretch before it: it keeps ITS stability */
        CHECK(m.points[m.runs[r].first+i].branch==m.runs[r].branch&&(joint||m.points[m.runs[r].first+i].stability==m.runs[r].stability));}
    CHECK(m.marker_count==1&&m.markers[0].kind==LAB_CRITICAL_SIMPLE_BIFURCATION&&fabs(m.markers[0].lambda-1)<1e-15&&fabs(m.markers[0].y-1)<1e-15);
    CHECK(m.markers[0].x>.05&&m.markers[0].x<.06);                      /* inside the bracket of the increments 3 and 4, at the fraction of the arc length */
    CHECK(fabs(m.markers[0].x-(.05+.5*(.06-.05)))<1e-12);               /* s_critical is halfway between s_lo and s_hi */
    CHECK(m.end==LAB_CURVE_END_COMPLETE&&strstr(m.headline,"COMPLETE")&&strstr(m.headline,"LAMBDA_TARGET"));
    CHECK(m.caution&&strstr(m.detail,"FAILED")&&strstr(m.detail,"UNSTABLE")&&strstr(m.detail,"UNKNOWN"));   /* a complete path with a failed branch and unstable stretches says so */
    char lines[6][200];size_t count=lab_curve_marker_lines(&m,0,lines,6);
    CHECK(count>=4&&strstr(lines[0],"SIMPLE_BIFURCATION")&&strstr(lines[0],"fundamental")&&strstr(lines[2],"AGREE")&&strstr(lines[3],"near-degenerate"));
    CHECK(m.x_min<=.01&&m.x_max>=.2&&m.y_max>=1.1);
    lab_curve_free(&m);
    /* the same increments with the reaction as the ordinate */
    CHECK(!lab_curve_build(n,LAB_CURVE_X_ARC_LENGTH,LAB_CURVE_Y_REACTION,&m).code&&fabs(m.points[0].y-2)<1e-12&&fabs(m.points[0].x-.1)<1e-15);
    lab_curve_free(&m);
    /* 2. a partial path never looks complete, whatever else the result says */
    n->termination=LAB_NONLINEAR_TERMINATION_ARC_CAPACITY;n->complete=false;snprintf(n->solver_note,sizeof n->solver_note,"increment capacity 5");
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
    CHECK(m.end==LAB_CURVE_END_PARTIAL&&strstr(m.headline,"PARTIAL")&&!strstr(m.headline,"COMPLETE")&&strstr(m.headline,"capacity")&&strstr(m.detail,"ARC_CAPACITY")&&strstr(m.detail,"increment capacity 5")&&m.caution);
    lab_curve_free(&m);
    n->termination=LAB_NONLINEAR_TERMINATION_ARC_STEP_TOO_SMALL;CHECK(!lab_curve_build(n,0,0,&m).code&&m.end==LAB_CURVE_END_PARTIAL&&strstr(m.headline,"minimum"));lab_curve_free(&m);
    n->termination=LAB_NONLINEAR_TERMINATION_ARC_NO_CONVERGENCE;CHECK(!lab_curve_build(n,0,0,&m).code&&m.end==LAB_CURVE_END_PARTIAL&&strstr(m.headline,"converge"));lab_curve_free(&m);
    /* complete = false with a "requested" termination is still partial: only the pair (complete, requested stop) is complete */
    n->termination=LAB_NONLINEAR_TERMINATION_LAMBDA_TARGET;n->complete=false;CHECK(!lab_curve_build(n,0,0,&m).code&&m.end==LAB_CURVE_END_PARTIAL&&!strstr(m.headline,"COMPLETE"));lab_curve_free(&m);
    free(n->increments);
    /* 3. load control that stopped at an inertia change: CRITICAL, one marker with the bracket and no claim about its nature */
    reset(n,LAB_NONLINEAR_CONTROL_PATH,3);
    inc(n->increments+0,1,0,LAB_STABILITY_STABLE,.25,.01,0);inc(n->increments+1,1,0,LAB_STABILITY_STABLE,.5,.02,0);inc(n->increments+2,1,0,LAB_STABILITY_STABLE,.96875,.0399,0);
    n->termination=LAB_NONLINEAR_TERMINATION_CRITICAL_POINT;n->complete=false;n->critical_found=true;n->critical=(LabNonlinearCritical){.negative_lo=0,.negative_hi=1,.load_lo=.96875,.load_hi=.9697,.tolerance_met=true,.relative_width=1e-3};
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
    CHECK(!m.arc_length&&m.rejected_count==0&&m.run_count==1&&m.point_count==3);
    CHECK(m.end==LAB_CURVE_END_CRITICAL&&strstr(m.headline,"STOPPED")&&strstr(m.headline,"NOT complete")&&strstr(m.detail,"0.96875"));
    CHECK(m.marker_count==1&&m.markers[0].kind==LAB_CURVE_MARKER_INERTIA&&m.markers[0].range_only&&m.markers[0].lambda_lo==.96875&&m.markers[0].lambda_hi==.9697&&m.markers[0].x==m.end_x);
    count=lab_curve_marker_lines(&m,0,lines,6);CHECK(count==3&&strstr(lines[0],"NOT classified")&&strstr(lines[1],"0 → 1"));
    CHECK(m.y_max>=.9697);                                              /* the bracket is inside the plotted range */
    lab_curve_free(&m);
    /* 4. a complete load-controlled path: no marker, COMPLETE, no unstable stretch, nothing to be cautious about */
    n->termination=LAB_NONLINEAR_TERMINATION_COMPLETE;n->complete=true;n->critical_found=false;
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code&&m.end==LAB_CURVE_END_COMPLETE&&m.marker_count==0&&!m.caution&&strstr(m.headline,"COMPLETE"));
    lab_curve_free(&m);
    /* 5. an unclassified stability is drawn as such, a non-finite value is dropped, an empty result is an honest empty model */
    n->increments[1].stability=7;n->increments[2].maximum_displacement=NAN;
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code&&m.branch_points[0]==2&&m.point_count==3&&m.run_count==2&&m.runs[1].stability==LAB_STABILITY_UNKNOWN&&m.runs[1].count==2&&m.caution);lab_curve_free(&m);
    free(n->increments);n->increments=NULL;n->increment_count=0;
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code&&m.point_count==0&&m.run_count==0&&m.x_max==0);lab_curve_free(&m);
    CHECK(lab_curve_build(NULL,0,0,&m).code&&lab_curve_build(n,LAB_CURVE_X_COUNT,0,&m).code);
    puts("PASS nonlinear curves, synthetic: runs split at every change of stability and branch, rejected attempts, markers inside their bracket, COMPLETE / PARTIAL / STOPPED never confused");
}
static LabId study_named(const LabProject *p,const char *name){
    for(size_t i=0;i<lab_structural_study_count(p);i++){const LabStructuralStudy *s=lab_structural_study_at(p,i);if(!strcmp(s->name,name))return s->id;}
    fprintf(stderr,"no study named \"%s\"\n",name);exit(1);
}
static LabStructuralResult *solve(LabEditor *e,LabCadCache *cad,LabId study){
    LabStructuralResult *r=NULL;LabResult st=lab_structural_solve_compute(lab_project(e),cad,study,NULL,NULL,LAB_COMPUTE_CPU,&r);
    if(st.code)fprintf(stderr,"solve: %s\n",st.message);
    CHECK(!st.code&&r&&r->nonlinear);
    return r;
}
static const LabStructuralNonlinear *settings_of(const LabProject *p,LabId study){
    for(size_t i=0;i<lab_structural_nonlinear_count(p);i++)if(lab_structural_nonlinear_at(p,i)->study==study)return lab_structural_nonlinear_at(p,i);
    return NULL;
}
static void demo(void){
    LabEditor *e=lab_editor_create();CHECK(e);LabResult st=lab_load(e,"examples/nonlinear-arc-length-demo.lab");if(st.code)fprintf(stderr,"load: %s\n",st.message);CHECK(!st.code);
    LabCadCache *cad=lab_cad_cache_create();CHECK(cad);const LabProject *p=lab_project(e);LabCurveModel m;
    /* the perfect strip: one simple bifurcation at the Euler load, three branches, the fundamental unstable beyond it, both secondary branches stable and mirror images */
    LabId perfect=study_named(p,"Strip perfect, arc length, both secondary branches");LabStructuralResult *r=solve(e,cad,perfect);const LabNonlinearResult *n=r->nonlinear;
    CHECK(lab_curve_default_x(n)==LAB_CURVE_X_MAX_DISPLACEMENT&&lab_curve_default_y(n)==LAB_CURVE_Y_LOAD);
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
    printf("   strip perfect: branch mask %u, points %zu / %zu / %zu, branch status %u %u %u, %u critical points, termination %s\n",m.branch_mask,m.branch_points[0],m.branch_points[1],m.branch_points[2],m.branch_status[0],m.branch_status[1],m.branch_status[2],n->critical_point_count,lab_nonlinear_termination_name(n->termination));
    CHECK(m.arc_length&&m.branch_mask==7&&m.branch_points[0]>=4&&m.branch_points[1]>10&&m.branch_points[2]>10&&m.branch_status[1]==1&&m.branch_status[2]==1);
    CHECK(m.marker_count==1&&m.markers[0].kind==LAB_CRITICAL_SIMPLE_BIFURCATION&&m.markers[0].branch==0&&fabs(m.markers[0].lambda-1)<.01&&m.markers[0].tests_agree&&m.markers[0].negative_lo==0&&m.markers[0].negative_hi==1);
    CHECK(m.end==LAB_CURVE_END_COMPLETE&&strstr(m.headline,"LAMBDA_TARGET")&&m.caution);   /* complete, with an unstable fundamental stretch */
    size_t unstable_f=0,stable_f=0,unstable_s=0;
    for(size_t i=0;i<m.point_count;i++){const LabCurvePoint *q=m.points+i;
        if(q->branch==0&&q->stability==LAB_STABILITY_UNSTABLE){unstable_f++;CHECK(q->y>m.markers[0].lambda_lo-1e-9);}   /* unstable only beyond the bifurcation */
        if(q->branch==0&&q->stability==LAB_STABILITY_STABLE){stable_f++;CHECK(q->y<m.markers[0].lambda_hi+1e-9);}
        if(q->branch>0&&q->stability!=LAB_STABILITY_STABLE)unstable_s++;}
    printf("   fundamental path: %zu stable and %zu unstable points, secondary branches: %zu not stable\n",stable_f,unstable_f,unstable_s);
    CHECK(unstable_f>=1&&stable_f>=2&&unstable_s==0);
    /* mirror branches: the largest displacement of +mode and -mode agree point by point */
    size_t i1=0,i2=0,pairs=0;double worst=0;
    for(;i1<m.point_count&&m.points[i1].branch!=1;i1++);
    for(;i2<m.point_count&&m.points[i2].branch!=2;i2++);
    while(i1<m.point_count&&i2<m.point_count&&m.points[i1].branch==1&&m.points[i2].branch==2){worst=fmax(worst,fabs(m.points[i1].x-m.points[i2].x)/fmax(1e-12,fabs(m.points[i1].x)));worst=fmax(worst,fabs(m.points[i1].y-m.points[i2].y));pairs++;i1++;i2++;}
    CHECK(pairs>5&&worst<1e-3);
    CHECK(m.x_max>m.x_min&&m.y_min>=0&&m.y_max>=1.29&&m.y_max<=1.31);
    lab_curve_free(&m);
    /* arc length as the abscissa: strictly increasing along each branch */
    CHECK(!lab_curve_build(n,LAB_CURVE_X_ARC_LENGTH,LAB_CURVE_Y_LOAD,&m).code);
    for(size_t i=1;i<m.point_count;i++)if(m.points[i].branch==m.points[i-1].branch&&m.points[i].increment!=m.points[i-1].increment)CHECK(m.points[i].x>m.points[i-1].x);
    lab_curve_free(&m);
    lab_structural_result_destroy(r);
    /* the imperfect strip: no critical point, one branch, one run, every increment stable, the path goes through the knee to the target */
    r=solve(e,cad,study_named(p,"Strip imperfect (lateral tip force 0.1 %)"));n=r->nonlinear;
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
    CHECK(m.marker_count==0&&m.branch_mask==1&&m.run_count==1&&m.runs[0].stability==LAB_STABILITY_STABLE&&m.end==LAB_CURVE_END_COMPLETE&&!m.caution);
    CHECK(fabs(m.end_y-1.3)<1e-6&&m.x_max>.5);   /* the knee: a tip displacement of the order of the strip length */
    lab_curve_free(&m);lab_structural_result_destroy(r);
    /* a partial path: the capacity of attempted increments reached before the target */
    {const LabStructuralNonlinear *found=settings_of(p,perfect);CHECK(found);const LabStructuralNonlinear original=*found;   /* a copy: the project owns the record and replaces it on every edit */
     LabStructuralNonlinear partial=original;partial.increments=5;partial.arc_branch_switch=0;partial.arc_lambda_target=3.0;
     LabResult ap=lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=original.id,.structural_nonlinear=partial});CHECK(!ap.code);
     r=solve(e,cad,perfect);n=r->nonlinear;CHECK(!n->complete&&n->termination==LAB_NONLINEAR_TERMINATION_ARC_CAPACITY);
     CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
     CHECK(m.end==LAB_CURVE_END_PARTIAL&&strstr(m.headline,"PARTIAL")&&!strstr(m.headline,"COMPLETE")&&m.caution&&m.point_count>0&&m.point_count<=7);
     lab_curve_free(&m);lab_structural_result_destroy(r);
     /* the same strip under load control, through the Euler load: it stops at the inertia change (stop_at_critical) and the chart says so */
     LabStructuralNonlinear load_control=original;load_control.control=LAB_NONLINEAR_CONTROL_PATH;load_control.arc_lambda_target=0;load_control.arc_branch_switch=0;load_control.increments=2000;load_control.initial_step=.1;load_control.maximum_step=.25;
     ap=lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_NONLINEAR,.id=original.id,.structural_nonlinear=load_control});if(ap.code)fprintf(stderr,"load control: %s\n",ap.message);CHECK(!ap.code);
     ap=lab_apply(e,&(LabCommand){.kind=LAB_SET_STRUCTURAL_PATH,.structural_path={.study=perfect,.sequence=0,.load=1.3,.displacement=0,.thermal=0}});if(ap.code)fprintf(stderr,"path: %s\n",ap.message);CHECK(!ap.code);
     r=solve(e,cad,perfect);n=r->nonlinear;
     CHECK(n->control==LAB_NONLINEAR_CONTROL_PATH&&n->termination==LAB_NONLINEAR_TERMINATION_CRITICAL_POINT&&!n->complete&&n->critical_found);
     CHECK(!lab_curve_build(n,lab_curve_default_x(n),lab_curve_default_y(n),&m).code);
     printf("   load control: end %s \"%s\", %zu markers, kind %u, bracket [%.8g, %.8g], %zu points\n",lab_curve_end_name(m.end),m.headline,m.marker_count,m.marker_count?m.markers[0].kind:0,m.marker_count?m.markers[0].lambda_lo:0.,m.marker_count?m.markers[0].lambda_hi:0.,m.point_count);
     CHECK(m.end==LAB_CURVE_END_CRITICAL&&strstr(m.headline,"NOT complete")&&m.marker_count==1&&m.markers[0].kind==LAB_CURVE_MARKER_INERTIA&&fabs(m.markers[0].lambda_lo-1)<.02&&m.markers[0].lambda_hi>=m.markers[0].lambda_lo&&m.markers[0].lambda_hi-m.markers[0].lambda_lo<.01);   /* the discrete strip buckles within 1 % of the Euler load */
     CHECK(m.run_count==1&&m.runs[0].stability==LAB_STABILITY_STABLE);   /* load control stops at the last STABLE equilibrium: no unstable point is ever drawn */
     printf("   load control stopped at the inertia change: lambda in [%.6f, %.6f], %zu points\n",m.markers[0].lambda_lo,m.markers[0].lambda_hi,m.point_count);
     lab_curve_free(&m);lab_structural_result_destroy(r);}
    /* the Box 139.104 g at 5 mm in axial compression: two bifurcation-type points 4 % apart declared a cluster, never followed */
    r=solve(e,cad,study_named(p,"Box 139.104 g axial compression (control case), arc length"));n=r->nonlinear;
    CHECK(!lab_curve_build(n,LAB_CURVE_X_MAX_DISPLACEMENT,LAB_CURVE_Y_LOAD,&m).code);
    CHECK(m.marker_count==2&&m.branch_mask==1&&m.end==LAB_CURVE_END_COMPLETE);
    CHECK(m.markers[0].kind==LAB_CRITICAL_MULTIPLE_BIFURCATION&&m.markers[1].kind==LAB_CRITICAL_MULTIPLE_BIFURCATION&&m.markers[0].near_degenerate&&m.markers[1].near_degenerate);
    CHECK(fabs(m.markers[0].lambda/29.493058-1)<.02&&fabs(m.markers[1].lambda/30.717992-1)<.02&&m.markers[1].lambda/m.markers[0].lambda-1<.05);
    printf("   box markers: x %.6g, %.6g (path x range %.6g .. %.6g), increments %zu..%zu and %zu..%zu of %zu, s_c from the increments\n",m.markers[0].x,m.markers[1].x,m.x_min,m.x_max,m.markers[0].increment_lo,m.markers[0].increment_hi,m.markers[1].increment_lo,m.markers[1].increment_hi,n->increment_count);
    CHECK(m.markers[0].x>=m.x_min&&m.markers[0].x<=m.x_max&&m.markers[1].x>=m.x_min&&m.markers[1].x<=m.x_max);   /* both points of the cluster lie inside the bracket of one step: the largest displacement need not grow monotonically inside it */
    char box[8][200];CHECK(lab_curve_marker_lines(&m,1,box,8)>=5&&strstr(box[0],"MULTIPLE_BIFURCATION")&&strstr(box[3],"near-degenerate YES"));
    printf("   box 5 mm axial: critical points at %.4f and %.4f, %zu points, end %s\n",m.markers[0].lambda,m.markers[1].lambda,m.point_count,lab_curve_end_name(m.end));
    lab_curve_free(&m);lab_structural_result_destroy(r);
    lab_cad_cache_destroy(cad);lab_editor_destroy(e);
    puts("PASS nonlinear curves, demo project: strip with branch switch, imperfect strip, partial path, load control stopped at the inertia change, Box 5 mm cluster");
}
int main(int argc,char **argv){
    bool all=argc<2;
    if(all||!strcmp(argv[1],"synthetic"))synthetic();
    if(all||!strcmp(argv[1],"demo"))demo();
    return 0;
}
