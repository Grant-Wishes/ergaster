#include "result_view.h"
#include "reduced_structural_view.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The drawing of a structural result for the Result chapter (result_view.h). The colour scale is the one of the hosted viewer (a monotone blue-to-yellow ramp that survives a grey print and never
   passes through green, which is reserved for a verdict that is met). */
/* UI-4 4a: the two-pane screen draws the same field with a brighter ramp of its own (blue, violet, red, orange, yellow: rising lightness, still no green), closer to its
   mockup; the chapters keep this one. lab_result_view_set_ramp chooses the ramp of the next drawings. */
static unsigned ramp;
void lab_result_view_set_ramp(unsigned which){ramp=which;}
LabColor lab_result_view_color(double f){
    f=fmin(1,fmax(0,f));
    if(ramp==1){static const float stop[5][3]={{.231f,.357f,.859f},{.612f,.212f,.710f},{.878f,.192f,.192f},{.969f,.404f,.027f},{.988f,.769f,.098f}};
        double x=f*4;int i=(int)x;if(i>3)i=3;float t=(float)(x-i);return (LabColor){stop[i][0]+(stop[i+1][0]-stop[i][0])*t,stop[i][1]+(stop[i+1][1]-stop[i][1])*t,stop[i][2]+(stop[i+1][2]-stop[i][2])*t,1};}
    return (LabColor){(float)(.12+.80*f),(float)(.20+.67*f),(float)(.43-.2*f),1};
}
unsigned lab_result_view_fields(const LabStructuralResult *r,const char *names[2]){names[0]="Shape";names[1]="Stress";return r&&r->mode_count?1:2;}
bool lab_result_view_bounds(const LabStructuralResult *r,LabVec3 *low,LabVec3 *high){
    const LabVec3 *nodes=lab_structural_nodes(r);size_t n=lab_structural_node_count(r);if(!nodes||!n)return false;
    *low=*high=nodes[0];for(size_t i=1;i<n;i++){low->x=fmin(low->x,nodes[i].x);low->y=fmin(low->y,nodes[i].y);low->z=fmin(low->z,nodes[i].z);high->x=fmax(high->x,nodes[i].x);high->y=fmax(high->y,nodes[i].y);high->z=fmax(high->z,nodes[i].z);}
    return true;
}
/* The magnification that makes the largest displacement a few percent of the model, so that a micrometre of deflection and a buckling mode are both visible; the number is reported (the legend says it). */
static double magnification(const LabStructuralResult *r,const double *field,size_t stride){
    LabVec3 lo,hi;if(!lab_result_view_bounds(r,&lo,&hi))return 0;LabVec3 d=lab_sub(hi,lo);double diagonal=sqrt(lab_dot(d,d));size_t n=lab_structural_node_count(r);double peak=0;
    for(size_t i=0;i<n;i++)peak=fmax(peak,sqrt(field[stride*i]*field[stride*i]+field[stride*i+1]*field[stride*i+1]+field[stride*i+2]*field[stride*i+2]));
    return peak>0?.06*diagonal/peak:0;
}
static const double *shape_field(const LabStructuralResult *r,unsigned mode){return r->mode_count?r->modes+(r->reduced?6:3)*lab_structural_node_count(r)*(mode%r->mode_count):r->displacement;}
static double solid_value(const LabStructuralResult *r,const LabFieldView *v,size_t element){
    const LabFemElementResult *e=r->elements+element;if(v->field==1)return e->von_mises;
    const double *u=shape_field(r,v->mode);unsigned count=r->mesh.order==2?10:4;double q=0;
    for(unsigned i=0;i<count;i++){size_t n=r->mesh.elements[element].node[i]*3;q+=sqrt(u[n]*u[n]+u[n+1]*u[n+1]+u[n+2]*u[n+2]);}
    return q/count;
}
static LabVec3 solid_point(const LabStructuralResult *r,const LabFieldView *v,double scale,uint32_t node,double time){
    LabVec3 p=r->mesh.nodes[node];if(!v->deformed)return p;const double *u=shape_field(r,v->mode);double k=scale*(r->mode_count&&v->animate?sin(time*3):1);
    return lab_add(p,lab_vec(u[3*node]*k,u[3*node+1]*k,u[3*node+2]*k));
}
/* The p-quantile of the element values of a solid (nearest rank over the elements, each counted once): where a clipped colour scale ends. NaN when it cannot be computed. */
static int by_value(const void *x,const void *y){double a=*(const double*)x,b=*(const double*)y;return a<b?-1:a>b;}
static double clip_quantile(const LabStructuralResult *r,const LabFieldView *v,double p){
    size_t n=r->mesh.element_count;if(!n)return NAN;double *q=malloc(n*sizeof *q);if(!q)return NAN;
    for(size_t i=0;i<n;i++)q[i]=solid_value(r,v,i);qsort(q,n,sizeof *q,by_value);
    size_t k=(size_t)ceil(p*(double)n);if(k)k--;if(k>=n)k=n-1;double at=q[k];free(q);return at;
}
void lab_result_view_draw(LabApp *a,const LabStructuralResult *r,LabRect view,const LabFieldView *fv,LabLegend *legend){
    LabLegend none={0};if(legend)*legend=none;if(!r)return;
    bool shape_only=r->mode_count!=0;LabFieldView v=*fv;if(shape_only)v.field=0;
    const double *u=shape_field(r,v.mode);size_t stride=r->reduced?6:3;double scale=magnification(r,u,stride);
    if(legend){legend->arbitrary=shape_only;legend->exaggeration=v.deformed?scale:1;}
    if(r->reduced){
        LabReducedView rv={.map=v.field,.mode=v.mode,.scale=scale*(shape_only&&v.animate?sin(lab_monotonic_seconds()*3):1),.deformed=v.deformed,.edges=v.edges,.overlay=v.overlay};
        if(legend){double lo=INFINITY,hi=-INFINITY;for(size_t i=0;i<r->reduced->mesh.element_count;i++){double q=lab_reduced_view_value(&r->reduced->mesh,r,&rv,i);lo=fmin(lo,q);hi=fmax(hi,q);}
            if(!(hi>lo)){hi=lo+fmax(fabs(lo)*1e-6,1e-30);}const char *unit=lab_reduced_view_unit(r->reduced->mesh.representation,v.field);
            legend->valid=!shape_only&&isfinite(lo);legend->lo=lo;legend->hi=hi;legend->kind=lab_ui_kind_of_unit(unit);snprintf(legend->quantity,sizeof legend->quantity,"%s",shape_only?"Mode shape":lab_reduced_view_quantity(r->reduced->mesh.representation,v.field));}
        lab_reduced_view_draw(a,view,&r->reduced->mesh,r,&rv);return;
    }
    const LabFemMesh *m=&r->mesh;double lo=INFINITY,hi=-INFINITY;
    for(size_t i=0;i<m->element_count;i++){double q=solid_value(r,&v,i);lo=fmin(lo,q);hi=fmax(hi,q);}
    if(!(hi>lo))hi=lo+fmax(fabs(lo)*1e-6,1e-30);
    double peak=hi,top=v.field==1&&v.clip>0&&v.clip<1?clip_quantile(r,&v,v.clip):hi;bool clipped=isfinite(top)&&top>lo&&top<hi;if(clipped)hi=top;
    if(legend){legend->valid=!shape_only&&isfinite(lo);legend->lo=lo;legend->hi=hi;legend->clipped=clipped;legend->peak=peak;legend->clip=clipped?v.clip:0;
        legend->kind=v.field==1?LAB_FQ_STRESS:LAB_FQ_DISPLACEMENT;snprintf(legend->quantity,sizeof legend->quantity,"%s",shape_only?"Mode shape":v.field==1?"von Mises stress":"Displacement");}
    double time=lab_monotonic_seconds();static const unsigned tri[4][3]={{0,3,5},{3,1,4},{5,4,2},{3,4,5}};
    for(size_t i=0;i<m->facet_count;i++)for(unsigned sub=0;sub<(m->order==2?4u:1u);sub++){
        LabFemFacet facet=m->facets[i];if(m->order==2)for(unsigned j=0;j<3;j++)facet.node[j]=m->facets[i].node[tri[sub][j]];
        LabVec3 p[3];for(unsigned j=0;j<3;j++)p[j]=solid_point(r,&v,scale,facet.node[j],time);
        LabColor color=lab_result_view_color((solid_value(r,&v,facet.element)-lo)/(hi-lo));
        lab_render_triangle(&a->canvas,&a->camera,view,p[0],p[1],p[2],color);
        if(v.edges)for(unsigned j=0;j<3;j++)lab_render_line(&a->canvas,&a->camera,view,p[j],p[(j+1)%3],lab_design()->border,1);
        if(v.overlay)for(unsigned j=0;j<3;j++)lab_render_line(&a->canvas,&a->camera,view,m->nodes[facet.node[j]],m->nodes[facet.node[(j+1)%3]],lab_design()->muted,1);
    }
    a->canvas.world_count=a->canvas.count;
}
