#include "lab/evaluate.h"
#include "internal.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct LabCadCache {LabEvaluatedFeature **entries;size_t count,evaluations;uint64_t revision,generation;const LabProject *owner;bool valid;};
LabMatrix lab_identity(void){return (LabMatrix){{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1}};}
LabMatrix lab_matrix_product(LabMatrix a,LabMatrix b){LabMatrix c={{0}};for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++)for(unsigned k=0;k<4;k++)c.v[4*i+j]+=a.v[4*i+k]*b.v[4*k+j];return c;}
static LabMatrix rotation(LabAxis axis,double angle){LabMatrix m=lab_identity();unsigned a=(axis+1)%3,b=(axis+2)%3;m.v[a*4+a]=m.v[b*4+b]=cos(angle);m.v[a*4+b]=-sin(angle);m.v[b*4+a]=sin(angle);return m;}
LabMatrix lab_entity_matrix(const LabProject *p,LabId id){
    LabMatrix m=lab_identity();size_t depth=0;
    while(id && depth++<lab_entity_count(p)) {
        const LabEntity *e=lab_entity(p,id);const LabComponent *c=lab_component(p,id,LAB_TRANSFORM);if(!e||!c)break;
        const LabTransform *t=&c->value.transform;LabMatrix a=lab_identity();a.v[0]=t->scale[0];a.v[5]=t->scale[1];a.v[10]=t->scale[2];
        for(unsigned axis=0;axis<3;axis++)a=lab_matrix_product(rotation((LabAxis)axis,t->rotation[axis]),a);
        a.v[3]=t->position[0];a.v[7]=t->position[1];a.v[11]=t->position[2];m=lab_matrix_product(a,m);id=e->parent;
    }return m;
}
static void clear(LabEvaluatedFeature *f){lab_solved_sketch_free(&f->sketch);lab_profile_free(&f->profile);free(f->bodies);f->bodies=NULL;f->body_count=0;lab_cad_mesh_free(&f->mesh);f->mesh_generation=0;}
LabCadCache *lab_cad_cache_create(void){return calloc(1,sizeof(LabCadCache));}
void lab_cad_cache_destroy(LabCadCache *c){if(c){for(size_t i=0;i<c->count;i++){clear(c->entries[i]);free(c->entries[i]);}free(c->entries);free(c);}}
static LabEvaluatedFeature *find_entry(const LabCadCache *c,LabId id){if(c)for(size_t i=0;i<c->count;i++)if(c->entries[i]->id==id)return c->entries[i];return NULL;}
const LabEvaluatedFeature *lab_cad_feature(const LabCadCache *c,LabId id){return c&&c->valid?find_entry(c,id):NULL;}
size_t lab_cad_evaluation_count(const LabCadCache *c){return c?c->evaluations:0;}
static uint64_t hash(uint64_t h,const void *data,size_t n){const unsigned char *bytes=data;for(size_t i=0;i<n;i++){h^=bytes[i];h*=UINT64_C(1099511628211);}return h;}
static uint64_t exprhash(uint64_t h,const LabProject *p,LabId part,const char *s,LabUnitKind kind){double v=lab_project_expression(p,part,s,kind).quantity.value;return hash(h,&v,sizeof v);}
static uint64_t fingerprint(const LabProject *p,const LabFeature *f){
    uint64_t h=hash(UINT64_C(1469598103934665603),f,sizeof *f);
    if(f->type==LAB_FEATURE_SKETCH){
        for(size_t i=0;i<lab_element_count(p);i++){const LabSketchElement *e=lab_element_at(p,i);if(e->sketch!=f->id)continue;h=hash(h,e,sizeof *e);for(unsigned k=0;k<lab_element_value_count(e->type);k++)h=exprhash(h,p,f->part,e->expression[k],lab_element_value_kind(e->type,k));}
        for(size_t i=0;i<lab_constraint_count(p);i++){const LabSketchConstraint *v=lab_constraint_at(p,i);if(v->sketch!=f->id)continue;h=hash(h,v,sizeof *v);if(*v->expression)h=exprhash(h,p,f->part,v->expression,v->type==LAB_ANGLE_CONSTRAINT?LAB_ANGLE:LAB_LENGTH);}
    } else {
        h=exprhash(h,p,f->part,f->expression[0],f->type==LAB_FEATURE_REVOLVE?LAB_ANGLE:f->type==LAB_FEATURE_LINEAR||f->type==LAB_FEATURE_RADIAL?LAB_SCALAR:LAB_LENGTH);
        if(f->type==LAB_FEATURE_LINEAR||f->type==LAB_FEATURE_RADIAL)h=exprhash(h,p,f->part,f->expression[1],f->type==LAB_FEATURE_LINEAR?LAB_LENGTH:LAB_ANGLE);
    }return h;
}
static void bound(LabVec3 *lo,LabVec3 *hi,LabVec3 p){lo->x=fmin(lo->x,p.x);lo->y=fmin(lo->y,p.y);lo->z=fmin(lo->z,p.z);hi->x=fmax(hi->x,p.x);hi->y=fmax(hi->y,p.y);hi->z=fmax(hi->z,p.z);}
static LabVec3 revolved(const LabProfile *p,double r,double y,double angle){return lab_plane_point(p->plane,0,r*cos(angle),y,-r*sin(angle));}
static double radial_integral(const LabProfile *p){double total=0;for(size_t i=0;i<p->count;i++)for(size_t j=0;j<p->loops[i].count;j++){const LabCurve *c=&p->loops[i].curves[j];total+=c->arc?c->radius*(c->center.x*fabs(c->sweep)+c->radius*(sin(c->start+c->sweep)-sin(c->start))*(c->sweep>0?1:-1)):(c->a.x+c->b.x)*.5*hypot(c->b.x-c->a.x,c->b.y-c->a.y);}return total;}
/* volume, area, centroid and bounds of one swept body from its profile, extent and start (analytic: Green moments of the profile) */
static LabResult sweep_measures(LabBody *b,LabId id){
    const LabProfile *profile=b->profile;double extent=b->extent;
    b->minimum=(LabVec3){INFINITY,INFINITY,INFINITY};b->maximum=(LabVec3){-INFINITY,-INFINITY,-INFINITY};
    if(b->type==LAB_FEATURE_EXTRUDE){b->volume=profile->area*fabs(extent);b->area=2*profile->area+profile->perimeter*fabs(extent);b->centroid=lab_plane_point(profile->plane,profile->offset,profile->mx/profile->area,profile->my/profile->area,b->start+extent/2);
        for(unsigned k=0;k<8;k++)bound(&b->minimum,&b->maximum,lab_plane_point(profile->plane,profile->offset,k&1?profile->maximum.x:profile->minimum.x,k&2?profile->maximum.y:profile->minimum.y,b->start+(k&4?extent:0)));
    } else {
        b->start=0;b->volume=extent*profile->mx;b->area=extent*radial_integral(profile)+(extent<2*LAB_PI-LAB_ANGULAR_TOL?2*profile->area:0);
        if(b->volume<=0)return lab_result(LAB_EVALUATION,id,"revolve profile has no positive volume");
        b->centroid=lab_plane_point(profile->plane,0,profile->qxx*sin(extent)/b->volume,profile->qxy/profile->mx,-profile->qxx*(1-cos(extent))/b->volume);
        double angles[6]={0,extent};unsigned count=2;for(unsigned k=1;k<=4;k++)if(k*LAB_PI/2<extent)angles[count++]=k*LAB_PI/2;
        for(unsigned k=0;k<count;k++)for(unsigned v=0;v<4;v++)bound(&b->minimum,&b->maximum,revolved(profile,v&1?profile->maximum.x:profile->minimum.x,v&2?profile->maximum.y:profile->minimum.y,angles[k]));
    }
    return lab_result(LAB_OK,id,"analytic swept solid evaluated");
}
static LabResult failf(LabCode code,LabId id,const char *format,...){LabResult r={.code=code,.id=id};va_list args;va_start(args,format);vsnprintf(r.message,sizeof r.message,format,args);va_end(args);return r;}
/* ---- v0.1 Booleans (docs/GEOMETRY.md, "Booleans") ----
   A is one swept body (an Extrude, a Revolve or another Boolean); B is any solid output, one body or several (a pattern of holes). Each body of B is
   brought into the sketch frame of A: its placement must be a rigid motion that keeps A's sketch plane (a move in the plane, a turn about its
   normal, a mirror across a plane perpendicular to it, a flip of the normal for an extrusion; for revolutions only a move along the axis, and a
   turn or mirror about it when both are whole turns). The result is one sweep of the 2D Boolean of the profiles when the extents allow it:
   union over the same extent, cut through the whole extent of A, intersection over the common extent. Everything else is refused with the reason.
   The result body keeps A's generator and copy path, so the start, end and side faces of A keep their semantic references (a support on "the
   bottom face of A" still resolves after a cut); faces made by B carry the element and side of B's sketch, unique in the project. */
typedef struct {double lo,hi;} Range;
static Range sweep_range(const LabBody *b){double a=b->profile->offset+b->start,c=a+b->extent;return (Range){fmin(a,c),fmax(a,c)};}
static const double *plane_basis(LabPlane plane){
    static const double e[3][9]={{1,0,0, 0,1,0, 0,0,1},{1,0,0, 0,0,-1, 0,1,0},{0,0,1, 1,0,0, 0,1,0}};   /* rows X,Y,Z; columns local x,y,w */
    return e[plane];
}
static const char *mm(char *out,double v){snprintf(out,24,"%.6g",v*1e3);return out;}
static LabResult boolean_feature(const LabProject *p,const LabFeature *f,LabEvaluatedFeature *out,const LabEvaluatedFeature *ea,const LabEvaluatedFeature *eb){
    const char *word=f->type==LAB_FEATURE_UNION?"union":f->type==LAB_FEATURE_CUT?"cut":"intersect";
    const LabFeature *fa=lab_feature(p,f->input),*fb=lab_feature(p,f->reference);const char *na=fa?fa->name:"?",*nb=fb?fb->name:"?";
    if(!eb||eb->status.code)return lab_result(LAB_REFERENCE_MISSING,f->id,"the second body of the Boolean has no valid evaluated geometry");
    if(f->input==f->reference)return failf(LAB_EVALUATION,f->id,"%s: a body with itself",word);
    if(ea->body_count!=1||(ea->bodies[0].type!=LAB_FEATURE_EXTRUDE&&ea->bodies[0].type!=LAB_FEATURE_REVOLVE)||ea->bodies[0].path.depth)
        return failf(LAB_EVALUATION,f->id,"%s: \"%.40s\" must be one Extrude, Revolve or Boolean body",word,na);
    const LabBody *A=&ea->bodies[0];bool extrude=A->type==LAB_FEATURE_EXTRUDE;
    for(unsigned k=0;k<16;k++)if(fabs(A->placement.v[k]-(k%5==0?1:0))>1e-12)return failf(LAB_EVALUATION,f->id,"%s: \"%.40s\" must be in its sketch frame",word,na);
    if(!eb->body_count)return failf(LAB_EVALUATION,f->id,"%s: \"%.40s\" has no solid body",word,nb);
    Range ra=sweep_range(A),common=ra;LabBooleanOp op=f->type==LAB_FEATURE_UNION?LAB_BOOLEAN_UNION:f->type==LAB_FEATURE_CUT?LAB_BOOLEAN_DIFFERENCE:LAB_BOOLEAN_INTERSECTION;
    double angle=A->extent;char s1[24],s2[24],s3[24],s4[24];
    LabProfile tool={0};bool have_tool=false;LabResult r=lab_result(LAB_OK,f->id,"");
    for(size_t j=0;j<eb->body_count;j++){
        const LabBody *B=&eb->bodies[j];
        if(B->type!=A->type){r=failf(LAB_EVALUATION,f->id,"%s: an extrusion combines with extrusions, a revolution with revolutions (\"%.40s\", \"%.40s\")",word,na,nb);break;}
        if(B->profile->plane!=A->profile->plane){r=failf(LAB_EVALUATION,f->id,"%s: \"%.40s\" is sketched on another plane than \"%.40s\"; v0.1 combines bodies of the same sketch plane",word,nb,na);break;}
        /* the placement of B in the sketch frame of A: Q = E^T R E, tau = E^T t */
        const double *e=plane_basis(A->profile->plane);double R[9],t[3],Q[9],tau[3];
        for(unsigned a=0;a<3;a++){for(unsigned c=0;c<3;c++)R[3*a+c]=B->placement.v[4*a+c];t[a]=B->placement.v[4*a+3];}
        for(unsigned a=0;a<3;a++){tau[a]=0;for(unsigned k=0;k<3;k++)tau[a]+=e[3*k+a]*t[k];for(unsigned c=0;c<3;c++){double v=0;for(unsigned k=0;k<3;k++)for(unsigned m=0;m<3;m++)v+=e[3*k+a]*R[3*k+m]*e[3*m+c];Q[3*a+c]=v;}}
        double qc=Q[0],qs=Q[3],det=Q[0]*Q[4]-Q[1]*Q[3];bool reflect=det<0;double m=reflect?-1:1;
        if(extrude){
            bool rigid=fabs(Q[2])<1e-9&&fabs(Q[5])<1e-9&&fabs(Q[6])<1e-9&&fabs(Q[7])<1e-9&&fabs(fabs(Q[8])-1)<1e-9&&fabs(qc*qc+qs*qs-1)<1e-9&&fabs(Q[1]+qs*m)<1e-9&&fabs(Q[4]-qc*m)<1e-9;
            if(!rigid){r=failf(LAB_EVALUATION,f->id,"%s: a copy of \"%.40s\" is turned out of the sketch plane of \"%.40s\"",word,nb,na);break;}
        }else{
            /* the revolve axis is local y: it must stay (a move along it is a shift of the profile in y); a turn or mirror about it only between whole turns */
            bool about_axis=fabs(Q[1])<1e-9&&fabs(Q[3])<1e-9&&fabs(Q[5])<1e-9&&fabs(Q[7])<1e-9&&fabs(Q[4]-1)<1e-9&&fabs(tau[0])<=LAB_LINEAR_TOL&&fabs(tau[2])<=LAB_LINEAR_TOL;
            bool still=fabs(Q[0]-1)<1e-9&&fabs(Q[8]-1)<1e-9,whole=fabs(A->extent-2*LAB_PI)<LAB_ANGULAR_TOL&&fabs(B->extent-2*LAB_PI)<LAB_ANGULAR_TOL;
            if(!about_axis){r=failf(LAB_EVALUATION,f->id,"%s: \"%.40s\" is not coaxial with \"%.40s\"",word,nb,na);break;}
            if(!still&&!whole){r=failf(LAB_EVALUATION,f->id,"%s: a copy of \"%.40s\" is turned about the axis of a partial revolution",word,nb);break;}
            qc=1;qs=0;reflect=false;
        }
        LabProfile moved={0};
        r=extrude?lab_profile_transform(B->profile,qc,qs,reflect,tau[0],tau[1],&moved):lab_profile_transform(B->profile,1,0,false,0,tau[1],&moved);
        if(r.code){r=failf(LAB_EVALUATION,f->id,"%s: \"%.40s\" moved into the frame of \"%.40s\": %s",word,nb,na,r.message);break;}
        if(extrude){
            Range rb=sweep_range(B);double w0=Q[8]*rb.lo+tau[2],w1=Q[8]*rb.hi+tau[2];rb=(Range){fmin(w0,w1),fmax(w0,w1)};
            if(f->type==LAB_FEATURE_UNION&&(fabs(rb.lo-ra.lo)>LAB_LINEAR_TOL||fabs(rb.hi-ra.hi)>LAB_LINEAR_TOL))
                r=failf(LAB_EVALUATION,f->id,"union: \"%.30s\" spans %s..%s mm along the extrusion, \"%.30s\" %s..%s mm; v0.1 unites bodies of the same extent (a boss is v0.2)",nb,mm(s1,rb.lo),mm(s2,rb.hi),na,mm(s3,ra.lo),mm(s4,ra.hi));
            else if(f->type==LAB_FEATURE_CUT&&(rb.lo>ra.lo+LAB_LINEAR_TOL||rb.hi<ra.hi-LAB_LINEAR_TOL))
                r=failf(LAB_EVALUATION,f->id,"cut: \"%.30s\" must go through all of \"%.30s\" (it spans %s..%s mm, the body %s..%s mm); a blind pocket is v0.2",nb,na,mm(s1,rb.lo),mm(s2,rb.hi),mm(s3,ra.lo),mm(s4,ra.hi));
            else if(f->type==LAB_FEATURE_INTERSECT){
                Range c={fmax(ra.lo,rb.lo),fmin(ra.hi,rb.hi)};
                if(c.hi-c.lo<LAB_MIN_GEOMETRY)r=failf(LAB_EVALUATION,f->id,"intersect: \"%.40s\" and \"%.40s\" do not overlap along the extrusion",na,nb);
                else if(j&&(fabs(c.lo-common.lo)>LAB_LINEAR_TOL||fabs(c.hi-common.hi)>LAB_LINEAR_TOL))r=failf(LAB_EVALUATION,f->id,"intersect: the copies of \"%.40s\" overlap \"%.40s\" over different extents; the result would not be one sweep",nb,na);
                else common=c;
            }
        }else{
            if(f->type==LAB_FEATURE_UNION&&fabs(B->extent-A->extent)>LAB_ANGULAR_TOL)r=failf(LAB_EVALUATION,f->id,"union: \"%.40s\" and \"%.40s\" revolve by different angles; v0.1 unites revolutions of the same angle",nb,na);
            else if(f->type==LAB_FEATURE_CUT&&B->extent<A->extent-LAB_ANGULAR_TOL)r=failf(LAB_EVALUATION,f->id,"cut: \"%.40s\" must revolve at least as far as \"%.40s\"; a partial groove is v0.2",nb,na);
            else if(f->type==LAB_FEATURE_INTERSECT)angle=fmin(angle,B->extent);
        }
        if(r.code){lab_profile_free(&moved);break;}
        /* union and cut take the copies one at a time; an intersection is with all of B: B's copies are united first */
        if(f->type==LAB_FEATURE_INTERSECT){
            if(!have_tool){tool=moved;have_tool=true;}
            else{LabProfile both={0};r=lab_profile_boolean(&tool,&moved,LAB_BOOLEAN_UNION,f->id,&both);lab_profile_free(&moved);lab_profile_free(&tool);if(r.code)break;tool=both;}
        }else{
            LabProfile next={0};r=lab_profile_boolean(have_tool?&tool:A->profile,&moved,op,f->id,&next);lab_profile_free(&moved);
            if(have_tool)lab_profile_free(&tool);if(r.code)break;tool=next;have_tool=true;
        }
    }
    if(!r.code&&f->type==LAB_FEATURE_INTERSECT){LabProfile result={0};r=lab_profile_boolean(A->profile,&tool,op,f->id,&result);lab_profile_free(&tool);tool=result;have_tool=!r.code;}
    if(r.code){if(have_tool)lab_profile_free(&tool);if(r.code==LAB_EVALUATION&&strncmp(r.message,word,strlen(word))){LabResult w=failf(r.code,f->id,"%s \"%.40s\" with \"%.40s\": %s",word,na,nb,r.message);r=w;}return r;}
    out->profile=tool;out->profile.plane=A->profile->plane;out->profile.offset=A->profile->offset;
    out->bodies=calloc(1,sizeof *out->bodies);if(!out->bodies)return lab_result(LAB_OOM,f->id,"body allocation failed");out->body_count=1;
    LabBody *b=out->bodies;*b=(LabBody){.type=A->type,.generator=A->generator,.profile=&out->profile,.extent=A->extent,.start=A->start,.placement=lab_identity(),.path=A->path};
    if(extrude&&f->type==LAB_FEATURE_INTERSECT){double off=A->profile->offset;if(A->extent>=0){b->start=common.lo-off;b->extent=common.hi-common.lo;}else{b->start=common.hi-off;b->extent=-(common.hi-common.lo);}}
    if(!extrude)b->extent=f->type==LAB_FEATURE_INTERSECT?angle:A->extent;
    r=sweep_measures(b,f->id);if(r.code)return r;
    return lab_result(LAB_OK,f->id,f->type==LAB_FEATURE_UNION?"Boolean union evaluated (one sweep)":f->type==LAB_FEATURE_CUT?"Boolean cut evaluated (one sweep)":"Boolean intersection evaluated (one sweep)");
}
static LabResult evaluate(const LabProject *p,const LabFeature *f,LabEvaluatedFeature *out,const LabEvaluatedFeature *input,const LabEvaluatedFeature *reference){
    if(f->type==LAB_FEATURE_PLANE){double offset=lab_project_expression(p,f->part,f->expression[0],LAB_LENGTH).quantity.value;return lab_result(fabs(offset)>LAB_MAX_GEOMETRY?LAB_EVALUATION:LAB_OK,f->id,fabs(offset)>LAB_MAX_GEOMETRY?"construction plane offset outside supported scale":"construction plane evaluated");}
    if(f->type==LAB_FEATURE_SKETCH){LabResult r=lab_solve_sketch(p,f->id,&out->sketch);if(r.code)return r;return lab_profile_extract(&out->sketch,&out->profile);}
    if(!input || input->status.code)return lab_result(LAB_REFERENCE_MISSING,f->id,"input feature has no valid evaluated geometry");
    if(LAB_FEATURE_BOOLEAN(f->type))return boolean_feature(p,f,out,input,reference);
    if(f->type==LAB_FEATURE_EXTRUDE||f->type==LAB_FEATURE_REVOLVE){
        const LabProfile *profile=&input->profile;double extent=lab_project_expression(p,f->part,f->expression[0],f->type==LAB_FEATURE_EXTRUDE?LAB_LENGTH:LAB_ANGLE).quantity.value;
        if(f->type==LAB_FEATURE_EXTRUDE && (fabs(extent)<LAB_MIN_GEOMETRY||fabs(extent)>LAB_MAX_GEOMETRY))return lab_result(LAB_EVALUATION,f->id,"extrusion distance outside supported scale");
        if(f->type==LAB_FEATURE_REVOLVE && (extent<LAB_ANGULAR_TOL||extent>2*LAB_PI+LAB_ANGULAR_TOL||profile->minimum.x<-LAB_LINEAR_TOL||fabs(profile->offset)>LAB_LINEAR_TOL||f->axis!=(profile->plane==LAB_XY?LAB_AXIS_Y:LAB_AXIS_Z)))return lab_result(LAB_EVALUATION,f->id,"revolve requires nonnegative radial profile, in-plane vertical origin axis, angle (0,360] degrees");
        out->bodies=calloc(1,sizeof *out->bodies);if(!out->bodies)return lab_result(LAB_OOM,f->id,"body allocation failed");out->body_count=1;
        LabBody *b=out->bodies;*b=(LabBody){.type=f->type,.generator=f->id,.profile=profile,.extent=extent,.start=f->symmetric?-extent*.5:0,.placement=lab_identity()};
        return sweep_measures(b,f->id);
    }
    unsigned count=1;double spacing=0;
    if(f->type!=LAB_FEATURE_MIRROR){double value=lab_project_expression(p,f->part,f->expression[0],LAB_SCALAR).quantity.value;if(value<1||value>100||floor(value)!=value)return lab_result(LAB_EVALUATION,f->id,"pattern count must be integer 1..100");count=(unsigned)value;spacing=lab_project_expression(p,f->part,f->expression[1],f->type==LAB_FEATURE_LINEAR?LAB_LENGTH:LAB_ANGLE).quantity.value;}
    if(fabs(spacing)>(f->type==LAB_FEATURE_RADIAL?2*LAB_PI:LAB_MAX_GEOMETRY))return lab_result(LAB_EVALUATION,f->id,"pattern step outside supported range");
    if(input->body_count*count>1000)return lab_result(LAB_EVALUATION,f->id,"compound exceeds 1000 bodies");
    out->bodies=calloc(input->body_count*count,sizeof *out->bodies);if(!out->bodies)return lab_result(LAB_OOM,f->id,"pattern allocation failed");
    for(unsigned i=0;i<count;i++){
        LabMatrix m=lab_identity();if(f->type==LAB_FEATURE_LINEAR)m.v[f->axis*4+3]=i*spacing;
        else if(f->type==LAB_FEATURE_RADIAL)m=rotation(f->axis,i*spacing);
        else {unsigned axis=f->plane==LAB_XY?2:f->plane==LAB_XZ?1:0;double offset=lab_project_expression(p,f->part,f->expression[0],LAB_LENGTH).quantity.value;if(fabs(offset)>LAB_MAX_GEOMETRY)return lab_result(LAB_EVALUATION,f->id,"mirror offset outside supported scale");m.v[axis*4+axis]=-1;m.v[axis*4+3]=2*offset*(f->plane==LAB_XZ?-1:1);}
        for(size_t j=0;j<input->body_count;j++){
            LabBody *b=&out->bodies[out->body_count++];*b=input->bodies[j];if(b->path.depth==8)return lab_result(LAB_EVALUATION,f->id,"pattern/mirror nesting exceeds 8 semantic copy levels");b->path.feature[b->path.depth]=f->id;b->path.copy[b->path.depth++]=i;b->placement=lab_matrix_product(m,b->placement);b->centroid=lab_matrix_point(m,b->centroid);
            LabVec3 lo=b->minimum,hi=b->maximum;b->minimum=lab_vec(INFINITY,INFINITY,INFINITY);b->maximum=lab_vec(-INFINITY,-INFINITY,-INFINITY);
            for(unsigned v=0;v<8;v++)bound(&b->minimum,&b->maximum,lab_matrix_point(m,lab_vec(v&1?hi.x:lo.x,v&2?hi.y:lo.y,v&4?hi.z:lo.z)));
        }
    }
    return lab_result(LAB_OK,f->id,"parametric compound evaluated (no fusion)");
}
static LabResult visit(LabCadCache *c,const LabProject *p,size_t i,unsigned char *states){
    if(states[i]==2)return c->entries[i]->status;
    if(states[i]==1)return lab_result(LAB_CONFLICT,c->entries[i]->id,"feature cycle");
    states[i]=1;const LabFeature *f=lab_feature_at(p,i);const LabEvaluatedFeature *dependency[2]={NULL,NULL};uint64_t h=fingerprint(p,f);
    LabId deps[2]={f->input,f->reference};
    for(unsigned k=0;k<2;k++)if(deps[k]){const LabIndexEntry *entry=lab_index(p,deps[k]);if(!entry)return lab_result(LAB_REFERENCE_MISSING,deps[k],"dependency missing");LabResult r=visit(c,p,entry->index,states);if(r.code==LAB_OOM)return r;LabEvaluatedFeature *dep=c->entries[entry->index];h=hash(h,&dep->generation,sizeof dep->generation);dependency[k]=dep;}
    LabEvaluatedFeature *out=c->entries[i];
    if(!out->generation||h!=out->fingerprint){clear(out);out->fingerprint=h;out->generation=++c->generation;out->part=f->part;out->status=evaluate(p,f,out,dependency[0],dependency[1]);c->evaluations++;if(out->status.code==LAB_OOM)out->fingerprint=0;}
    states[i]=2;return out->status;
}
LabResult lab_cad_update(LabCadCache *c,const LabProject *p){
    if(!c||!p)return lab_result(LAB_INVALID,0,"invalid cache arguments");
    if(c->valid && c->owner==p && c->revision==lab_project_revision(p) && c->count==lab_feature_count(p))return lab_result(LAB_OK,0,"cache current");
    c->valid=false;
    size_t n=lab_feature_count(p);LabEvaluatedFeature **entries=calloc(n?n:1,sizeof *entries);unsigned char *states=calloc(n?n:1,1);
    if(!entries||!states){free(entries);free(states);return lab_result(LAB_OOM,0,"cache allocation failed");}
    for(size_t i=0;i<n;i++){
        LabId id=lab_feature_at(p,i)->id;entries[i]=find_entry(c,id);
        if(!entries[i]){entries[i]=calloc(1,sizeof **entries);if(!entries[i]){for(size_t j=0;j<i;j++)if(!find_entry(c,entries[j]->id))free(entries[j]);free(entries);free(states);return lab_result(LAB_OOM,id,"feature cache allocation failed");}entries[i]->id=id;}
    }
    for(size_t i=0;i<c->count;i++)if(!lab_feature(p,c->entries[i]->id)){clear(c->entries[i]);free(c->entries[i]);}
    free(c->entries);c->entries=entries;c->count=n;c->revision=0;c->owner=p;
    LabResult result=lab_result(LAB_OK,0,"geometry cache updated");
    for(size_t i=0;i<n;i++){entries[i]->terminal=true;LabResult r=visit(c,p,i,states);if(r.code==LAB_OOM){result=r;break;}}
    /* a feature consumed by another is not terminal: the input of any feature, and both bodies of a Boolean (B is its `reference`) */
    for(size_t i=0;i<n;i++){const LabFeature *f=lab_feature_at(p,i);if(f->input){const LabIndexEntry *index=lab_index(p,f->input);c->entries[index->index]->terminal=false;}
        if(LAB_FEATURE_BOOLEAN(f->type)&&f->reference){const LabIndexEntry *index=lab_index(p,f->reference);if(index)c->entries[index->index]->terminal=false;}}
    free(states);if(!result.code){c->revision=lab_project_revision(p);c->valid=true;}return result;
}
LabResult lab_cad_measure(const LabCadCache *c,LabId part,LabMeasurements *out){
    if(!c||!out)return lab_result(LAB_INVALID,part,"invalid measurement arguments");
    if(!c->valid)return lab_result(LAB_EVALUATION,part,"cache incomplete; retry evaluation before reading geometry");
    *out=(LabMeasurements){.minimum={INFINITY,INFINITY,INFINITY},.maximum={-INFINITY,-INFINITY,-INFINITY}};
    for(size_t i=0;i<c->count;i++){const LabEvaluatedFeature *f=c->entries[i];if(f->part!=part||!f->terminal)continue;if(f->status.code)return f->status;
        for(size_t j=0;j<f->body_count;j++){const LabBody *b=&f->bodies[j];out->volume+=b->volume;out->area+=b->area;out->centroid=lab_add(out->centroid,lab_mul(b->centroid,b->volume));bound(&out->minimum,&out->maximum,b->minimum);bound(&out->minimum,&out->maximum,b->maximum);out->bodies++;}}
    if(!out->bodies)return lab_result(LAB_NOT_FOUND,part,"Part has no evaluated solid");
    out->centroid=lab_mul(out->centroid,1/out->volume);return lab_result(LAB_OK,part,"Part-local compound measurements (overlaps not fused)");
}
LabResult lab_cad_mesh(LabCadCache *c,LabId id,unsigned quality,const LabCadMesh **out){
    LabEvaluatedFeature *f=(LabEvaluatedFeature *)lab_cad_feature(c,id);if(!f||!out)return lab_result(LAB_NOT_FOUND,id,"feature missing");if(f->status.code)return f->status;
    if(f->mesh_generation!=f->generation||f->mesh_quality!=quality){LabCadMesh mesh={0};LabResult r=lab_tessellate(f,quality,&mesh);if(r.code)return r;lab_cad_mesh_free(&f->mesh);f->mesh=mesh;f->mesh_generation=f->generation;f->mesh_quality=quality;}
    *out=&f->mesh;return lab_result(LAB_OK,id,"derived mesh current");
}
static bool path_equal(LabInstancePath a,LabInstancePath b){if(a.depth!=b.depth || a.depth>8)return false;for(unsigned i=0;i<a.depth;i++)if(a.feature[i]!=b.feature[i]||a.copy[i]!=b.copy[i])return false;return true;}
LabResult lab_reference_resolve(const LabCadCache *c,LabReference ref,LabReference *out){
    const LabEvaluatedFeature *f=lab_cad_feature(c,ref.feature);if(!f||f->part!=ref.part||f->status.code||(unsigned)ref.role>LAB_SURFACE_SIDE)return lab_result(LAB_REFERENCE_MISSING,ref.feature,"feature output unavailable");unsigned matches=0;LabReference found=ref;
    for(size_t i=0;i<f->body_count;i++){const LabBody *b=&f->bodies[i];if(b->generator!=ref.generator || (ref.path.depth && !path_equal(ref.path,b->path)))continue;bool has=ref.role!=LAB_SURFACE_SIDE && !(b->type==LAB_FEATURE_REVOLVE&&fabs(b->extent-2*LAB_PI)<LAB_ANGULAR_TOL);
        for(size_t j=0;j<b->profile->count;j++)for(size_t k=0;k<b->profile->loops[j].count;k++){const LabCurve *curve=&b->profile->loops[j].curves[k];if(ref.role==LAB_SURFACE_SIDE&&curve->element==ref.element&&curve->side==ref.side)has=true;}
        if(has){matches++;found.path=b->path;}}
    if(matches!=1)return lab_result(matches?LAB_REFERENCE_AMBIGUOUS:LAB_REFERENCE_MISSING,ref.feature,matches?"multiple instances match semantic reference":"generating element/surface missing");
    if(out)*out=found;
    return lab_result(LAB_OK,ref.feature,"semantic reference resolved");
}
size_t lab_cad_cache_count(const LabCadCache *c){return c&&c->valid?c->count:0;}
const LabEvaluatedFeature *lab_cad_cache_at(const LabCadCache *c,size_t i){return c&&c->valid&&i<c->count?c->entries[i]:NULL;}
