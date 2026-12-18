#include "readable_ui.h"
#include "questions.h"
#include "lab/idealization.h"
#include "../agent/records.h"
#include "../text/faces.h"
#include "lab/material_library.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase UI-4 step 4a: the scene of the two-pane screen shows what the text says. The parts in a light neutral grey with soft
   shading, thin edges and a soft contact shadow, the material of their region as a subtle tint; a support as a hatched mounting plate behind the face it holds (or hatching on
   the face when the face looks at the camera); a load as a pink arrow with its size through the display formatter (`2000 N`, `6.58 N`), a pressure as small arrows over its face. Every glyph is
   anchored to the faces its record names (the semantic surface of the CAD tessellation, the same selection rule as the FEM mesh). A click on a glyph or a part selects the line
   of the text that writes it and opens a small card with the fields of its phrase (an edit is one undo step through the records, and the text follows); the caret on a line of the
   text selects its object in the scene. After ▶ the field of the answered question is drawn on the part with the Result chapter's own drawing (result_view.c), a legend, a label
   at the peak and one card with the verdicts, in the core's words. Nothing here computes a value: every number is the record's, the result's or the core's verdict's. */
static struct LabReadableUi *R(const LabApp *a){return a->readable;}
static LabSize px(float v){return LAB_PX(v);}
static LabColor alpha(LabColor c,float a){c.a*=a;return c;}

/* ---------- records ---------- */
static const LabStructuralRegion *region_by_id(const LabProject *p,LabId id){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->id==id)return lab_structural_region_at(p,i);return NULL;}
static const LabStructuralRegion *region_in(const LabProject *p,LabId study,LabId part){for(size_t i=0;i<lab_structural_region_count(p);i++){const LabStructuralRegion *r=lab_structural_region_at(p,i);if(r->study==study&&(!part||r->part==part))return r;}return NULL;}
static long study_index(const LabProject *p,LabId id){for(size_t i=0;i<lab_structural_study_count(p);i++)if(lab_structural_study_at(p,i)->id==id)return (long)i;return -1;}
static const LabStructuralMaterial *smaterial_by_id(const LabProject *p,LabId id){return lab_structural_material(p,id);}
static const LabMaterial *material_by_id(const LabProject *p,LabId id){return lab_material(p,id);}
static size_t smaterial_count(const LabProject *p){const AgentRecord *r=lab_agent_record("structural.material");return r?r->count(p):0;}
static const LabStructuralMaterial *smaterial_at(const LabProject *p,size_t i){return lab_agent_record("structural.material")->at(p,i);}
static LabId study_of(const LabProject *p,LabSceneObject o){
    switch(o.kind){
    case SEL_SUPPORT:return o.index>=0&&(size_t)o.index<lab_structural_bc_count(p)?lab_structural_bc_at(p,(size_t)o.index)->study:0;
    case SEL_LOAD:return o.index>=0&&(size_t)o.index<lab_structural_load_count(p)?lab_structural_load_at(p,(size_t)o.index)->study:0;
    case SEL_REGION:return o.index>=0&&(size_t)o.index<lab_structural_region_count(p)?lab_structural_region_at(p,(size_t)o.index)->study:0;
    case SEL_STUDY:return o.index>=0&&(size_t)o.index<lab_structural_study_count(p)?lab_structural_study_at(p,(size_t)o.index)->id:0;
    case SEL_ASK:{const LabRequirement *rq=o.index>=0&&(size_t)o.index<lab_requirement_count(p)?lab_requirement_at(p,(size_t)o.index):NULL;return rq&&rq->count?rq->study[0]:0;}
    default:return 0;}
}
/* The study whose supports and loads the scene shows: the one of the selection, else the first. */
static LabId active_study(LabApp *a){
    const LabProject *p=lab_project(a->editor);LabId s=study_of(p,R(a)->selected);if(s&&study_index(p,s)>=0)return s;
    if(R(a)->result_study&&study_index(p,R(a)->result_study)>=0)return R(a)->result_study;
    return lab_structural_study_count(p)?lab_structural_study_at(p,0)->id:0;
}
static bool same_object(LabSceneObject a,LabSceneObject b){return a.kind==b.kind&&a.index==b.index&&a.kind!=SEL_NONE;}
static LabSceneObject object(LabSceneKind kind,long index,LabId id){return (LabSceneObject){kind,index,id};}

/* ---------- the faces a record names: the triangles of the tessellation that its selector picks, in the world frame ---------- */
typedef struct { LabVec3 *v;size_t n,cap; } Tris;
static Tris face_buf;
static bool tris_push(Tris *t,LabVec3 a,LabVec3 b,LabVec3 c){if(t->n+3>t->cap){size_t cap=t->cap?t->cap*2:768;while(cap<t->n+3)cap*=2;LabVec3 *q=realloc(t->v,cap*sizeof *q);if(!q)return false;t->v=q;t->cap=cap;}t->v[t->n++]=a;t->v[t->n++]=b;t->v[t->n++]=c;return true;}
typedef struct { unsigned selector,role,side,axis;LabId generator,element;double coordinate,tolerance;LabVec3 point; } Select;
static Select select_bc(const LabStructuralBC *b){return (Select){b->selector,b->role,b->side,b->axis,b->generator,b->element,b->coordinate,b->tolerance,lab_vec(b->px,b->py,b->pz)};}
static Select select_load(const LabStructuralLoad *l){return (Select){l->selector,l->role,l->side,l->axis,l->generator,l->element,l->coordinate,l->tolerance,lab_vec(l->px,l->py,l->pz)};}
static bool picks(const Select *s,const LabTriangle *t,const LabVec3 *w){
    if(s->selector==0)return t->reference.generator==s->generator&&(unsigned)t->reference.role==s->role&&(!s->element||(t->reference.element==s->element&&t->reference.side==s->side));
    if(s->selector==1){for(unsigned k=0;k<3;k++){double v=s->axis==0?w[k].x:s->axis==1?w[k].y:w[k].z;if(fabs(v-s->coordinate)>fmax(s->tolerance,1e-9))return false;}return true;}
    return s->selector==2;
}
typedef struct { bool ok;LabVec3 centroid,normal,lo,hi;double area,size; } Face;
static double handed_of(LabMatrix m){LabVec3 o=lab_matrix_point(m,lab_vec(0,0,0)),ex=lab_sub(lab_matrix_point(m,lab_vec(1,0,0)),o),ey=lab_sub(lab_matrix_point(m,lab_vec(0,1,0)),o),ez=lab_sub(lab_matrix_point(m,lab_vec(0,0,1)),o);return lab_dot(ex,lab_cross(ey,ez))<0?-1:1;}
static bool part_box(LabApp *a,LabId part,LabVec3 *lo,LabVec3 *hi){
    LabMeasurements m;if(lab_cad_measure(a->cad,part,&m).code||!m.bodies)return false;LabMatrix mx=lab_entity_matrix(lab_project(a->editor),part);
    *lo=lab_vec(INFINITY,INFINITY,INFINITY);*hi=lab_vec(-INFINITY,-INFINITY,-INFINITY);
    for(unsigned k=0;k<8;k++){LabVec3 v=lab_matrix_point(mx,lab_vec(k&1?m.maximum.x:m.minimum.x,k&2?m.maximum.y:m.minimum.y,k&4?m.maximum.z:m.minimum.z));lo->x=fmin(lo->x,v.x);lo->y=fmin(lo->y,v.y);lo->z=fmin(lo->z,v.z);hi->x=fmax(hi->x,v.x);hi->y=fmax(hi->y,v.y);hi->z=fmax(hi->z,v.z);}
    return true;
}
static Face face_of(LabApp *a,LabId part,const Select *s,Tris *out){
    Face f={0};out->n=0;const LabProject *p=lab_project(a->editor);LabMatrix m=lab_entity_matrix(p,part);double handed=handed_of(m);LabVec3 lo,hi;
    if(!part_box(a,part,&lo,&hi))return f;f.size=sqrt(lab_dot(lab_sub(hi,lo),lab_sub(hi,lo)));
    LabVec3 sum={0},normal={0};double area=0;f.lo=lab_vec(INFINITY,INFINITY,INFINITY);f.hi=lab_vec(-INFINITY,-INFINITY,-INFINITY);
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){const LabEvaluatedFeature *e=lab_cad_cache_at(a->cad,i);if(e->part!=part||!e->terminal||!e->body_count||e->status.code)continue;
        const LabCadMesh *mesh;if(lab_cad_mesh(a->cad,e->id,a->quality,&mesh).code)continue;
        for(size_t j=0;j<mesh->count;j++){const LabTriangle *t=mesh->triangles+j;LabVec3 w[3]={lab_matrix_point(m,t->a),lab_matrix_point(m,t->b),lab_matrix_point(m,t->c)};
            if(!picks(s,t,w))continue;if(!tris_push(out,w[0],w[1],w[2]))return f;
            LabVec3 cr=lab_mul(lab_cross(lab_sub(w[1],w[0]),lab_sub(w[2],w[0])),handed);double ar=.5*sqrt(lab_dot(cr,cr));
            area+=ar;normal=lab_add(normal,lab_mul(cr,.5));sum=lab_add(sum,lab_mul(lab_add(lab_add(w[0],w[1]),w[2]),ar/3));
            for(unsigned k=0;k<3;k++){f.lo.x=fmin(f.lo.x,w[k].x);f.lo.y=fmin(f.lo.y,w[k].y);f.lo.z=fmin(f.lo.z,w[k].z);f.hi.x=fmax(f.hi.x,w[k].x);f.hi.y=fmax(f.hi.y,w[k].y);f.hi.z=fmax(f.hi.z,w[k].z);}
        }
    }
    if(s->selector>=3){f.ok=true;f.centroid=s->point;f.normal=lab_vec(0,0,1);f.lo=f.hi=s->point;return f;}
    if(!(area>0))return f;
    f.ok=true;f.area=area;f.centroid=lab_mul(sum,1/area);double n=sqrt(lab_dot(normal,normal));f.normal=n>1e-30?lab_mul(normal,1/n):lab_vec(0,0,1);
    if(s->selector==2){f.centroid=lab_mul(lab_add(lo,hi),.5);f.normal=lab_vec(0,0,1);}
    return f;
}
static LabId bc_part(const LabProject *p,const LabStructuralBC *b){const LabStructuralRegion *r=region_by_id(p,b->region);return r?r->part:0;}
static LabId load_part(const LabProject *p,const LabStructuralLoad *l){const LabStructuralRegion *r=region_by_id(p,l->region);return r?r->part:0;}

/* ---------- the words of a face (the same names the text uses) ---------- */
static void face_words(LabApp *a,LabId part,LabId generator,unsigned role,LabId element,unsigned side,char *out,size_t cap){
    const LabProject *p=lab_project(a->editor);LabNamedFace *faces=NULL;size_t n=0;out[0]=0;
    if(!lab_part_faces(a->cad,p,part,&faces,&n).code){int i=lab_face_find(faces,n,generator,role,role==LAB_SURFACE_SIDE?element:0,role==LAB_SURFACE_SIDE?side:0);
        if(i>=0&&faces[i].orientation>=0&&lab_face_by_orientation(faces,n,faces[i].orientation)==i)snprintf(out,cap,"%s face",lab_face_orientation_word(faces[i].orientation));}
    free(faces);if(out[0])return;
    const LabFeature *f=lab_feature(p,generator);const char *name=f?f->name:"the part";
    if(role==LAB_SURFACE_START)snprintf(out,cap,"start face of %s",name);else if(role==LAB_SURFACE_END)snprintf(out,cap,"end face of %s",name);else snprintf(out,cap,"side %u of %s",side+1,name);
}

/* ---------- the colours of the parts ---------- */
static LabColor material_tint(const LabProject *p,LabId part,LabId study,bool *has){
    *has=false;const LabStructuralRegion *r=region_in(p,study,part);if(!r){for(size_t i=0;i<lab_structural_region_count(p);i++)if(lab_structural_region_at(p,i)->part==part){r=lab_structural_region_at(p,i);break;}}
    const LabStructuralMaterial *sm=r?smaterial_by_id(p,r->material):NULL;const LabMaterial *m=sm?material_by_id(p,sm->material):NULL;if(!m)return (LabColor){0};
    *has=true;char lower[96];size_t i=0;for(;m->name[i]&&i+1<sizeof lower;i++)lower[i]=(char)tolower((unsigned char)m->name[i]);lower[i]=0;
    for(size_t k=0;k<lab_material_library_count();k++){const LabLibraryMaterial *e=lab_material_library_at(k);char nm[96];size_t j=0;for(;e->name[j]&&j+1<sizeof nm;j++)nm[j]=(char)tolower((unsigned char)e->name[j]);nm[j]=0;
        if(strstr(lower,nm)||strstr(nm,lower)||strstr(lower,e->key))return (LabColor){(float)e->color[0],(float)e->color[1],(float)e->color[2],1};}
    if(strstr(lower,"steel")||strstr(lower,"iron"))return (LabColor){.55f,.6f,.68f,1};
    if(strstr(lower,"alu"))return (LabColor){.78f,.8f,.84f,1};
    if(strstr(lower,"copper")||strstr(lower,"brass")||strstr(lower,"bronze"))return (LabColor){.85f,.5f,.25f,1};
    unsigned h=0;for(const char *s=lower;*s;s++)h=h*31+(unsigned char)*s;   /* any other material: a quiet colour of its own */
    float hue=(float)(h%360)/60.f;int sector=(int)hue;float f=hue-sector;float q=1-f;float c[6][3]={{1,f,0},{q,1,0},{0,1,f},{0,q,1},{f,0,1},{1,0,q}};
    return (LabColor){.45f+.35f*c[sector%6][0],.45f+.35f*c[sector%6][1],.45f+.35f*c[sector%6][2],1};
}
/* The light neutral grey of the mockup, (g-6, g, g+8) with g from 158 to 250 as the face turns to the light, tinted by a tenth of the material's colour. */
static LabColor shade(LabColor base,LabVec3 n,bool dark){
    LabVec3 l=lab_normalize(lab_vec(-.35,-.62,.85));double k=.55+.45*fmax(0,lab_dot(n,l));
    float g=dark?(float)((105*k+70)/255):(float)((205*k+45)/255);
    LabColor c={g-6/255.f,g,g+8/255.f,1},t={base.r*(float)k,base.g*(float)k,base.b*(float)k,1};
    return lab_simple_mix(c,t,.10f);
}
/* A soft contact shadow under a part: rings of the background darkened a little more towards the middle (the 3D pass does not blend, so the softness is in the rings). */
static void contact_shadow(LabApp *a,LabVec3 lo,LabVec3 hi,LabColor ground){
    double z=lo.z-1e-4*fmax(1e-3,hi.z-lo.z),x=(lo.x+hi.x)*.5,y=(lo.y+hi.y)*.5,rx=fmax(.004,(hi.x-lo.x)*.62),ry=fmax(.004,(hi.y-lo.y)*.62);
    bool dark=lab_design()->dark;
    for(int ring=0;ring<4;ring++){float k=1-ring*.16f,dim=dark?.10f+ring*.04f:.018f+ring*.014f;LabColor c={ground.r*(1-dim),ground.g*(1-dim),ground.b*(1-dim),1};
        for(unsigned i=0;i<40;i++){double t0=i*2*LAB_PI/40,t1=(i+1)*2*LAB_PI/40;
            lab_render_triangle_flat(&a->canvas,&a->camera,a->viewport,lab_vec(x,y,z+ring*1e-7),lab_vec(x+rx*k*cos(t0),y+ry*k*sin(t0),z+ring*1e-7),lab_vec(x+rx*k*cos(t1),y+ry*k*sin(t1),z+ring*1e-7),c);}}
}

/* ---------- the result in place ---------- */
static const LabStructuralResult *result_for(LabApp *a,LabId study){return study?lab_hub_structural(a,study,lab_hub_live_hash(a)):NULL;}
/* The question whose field is shown: the ask line of the caret, else the one already shown, else the first study that has a result of the live model. */
static LabId choose_result_study(LabApp *a){
    struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);
    if(r->selected.kind==SEL_ASK){LabId s=study_of(p,r->selected);if(s&&result_for(a,s))return s;}
    if(r->result_study&&result_for(a,r->result_study))return r->result_study;
    for(size_t i=0;i<lab_requirement_count(p);i++){const LabRequirement *rq=lab_requirement_at(p,i);for(unsigned k=0;k<rq->count;k++)if(result_for(a,rq->study[k]))return rq->study[k];}
    for(size_t i=0;i<lab_structural_study_count(p);i++)if(result_for(a,lab_structural_study_at(p,i)->id))return lab_structural_study_at(p,i)->id;
    return 0;
}
static const LabStructuralResult *shown_result(LabApp *a){struct LabReadableUi *r=R(a);return r&&r->show_result&&!lab_readable_dirty(a)&&!lab_readable_conflict(a)?result_for(a,r->result_study):NULL;}
bool lab_readable_result_shown(const LabApp *a){return shown_result((LabApp *)a)!=NULL;}
/* The element with the largest von Mises stress of a solid result, its centre and the face of the boundary next to it, in the words of the text. */
static void find_peak(LabApp *a,const LabStructuralResult *res){
    struct LabReadableUi *r=R(a);r->peak_valid=false;r->peak_where[0]=0;if(!res||res->reduced||res->mode_count||!res->elements||!res->mesh.element_count)return;
    const LabFemMesh *m=&res->mesh;size_t best=0;for(size_t i=1;i<m->element_count;i++)if(res->elements[i].von_mises>res->elements[best].von_mises)best=i;
    LabVec3 c={0};for(unsigned k=0;k<4;k++)c=lab_add(c,m->nodes[m->elements[best].node[k]]);c=lab_mul(c,.25);
    r->peak=c;r->peak_value=res->elements[best].von_mises;r->peak_valid=isfinite(r->peak_value);
    const LabFemFacet *near=NULL;double d2=INFINITY;
    for(size_t i=0;i<m->facet_count;i++){const LabFemFacet *f=m->facets+i;LabVec3 fc=lab_mul(lab_add(lab_add(m->nodes[f->node[0]],m->nodes[f->node[1]]),m->nodes[f->node[2]]),1./3);LabVec3 d=lab_sub(fc,c);double q=lab_dot(d,d)*(f->element==best?.25:1);if(q<d2){d2=q;near=f;}}
    if(near){const LabStructuralRegion *reg=region_by_id(lab_project(a->editor),near->region);if(reg)face_words(a,reg->part,near->reference.generator,(unsigned)near->reference.role,near->reference.element,near->reference.side,r->peak_where,sizeof r->peak_where);}
}

/* ---------- the 3D pass ---------- */
static void hatch_segment(LabApp *a,LabVec3 o,LabVec3 u,LabVec3 v,double u0,double v0,double u1,double v1,LabColor color,float width){lab_render_line(&a->canvas,&a->camera,a->viewport,lab_add(o,lab_add(lab_mul(u,u0),lab_mul(v,v0))),lab_add(o,lab_add(lab_mul(u,u1),lab_mul(v,v1))),color,width);}
static void basis(LabVec3 n,LabVec3 *u,LabVec3 *v){LabVec3 h=fabs(n.z)<.9?lab_vec(0,0,1):lab_vec(1,0,0);*u=lab_normalize(lab_cross(h,n));*v=lab_cross(n,*u);}
/* A support: the hatched plate it is fixed to, behind the face; hatching on the face itself when the face looks at the camera (a plate there would hide the part). */
static void support_glyph(LabApp *a,const Face *f,const Tris *t,bool selected){
    const LabSimpleStyle *k=lab_simple_style();LabVec3 u,v,o,dir;basis(f->normal,&u,&v);
    lab_camera_ray(&a->camera,a->viewport,a->viewport.x+a->viewport.w*.5,a->viewport.y+a->viewport.h*.5,&o,&dir);bool facing=lab_dot(f->normal,dir)<-.05;
    double u0=INFINITY,u1=-INFINITY,v0=INFINITY,v1=-INFINITY;for(size_t i=0;i<t->n;i++){LabVec3 d=lab_sub(t->v[i],f->centroid);double du=lab_dot(d,u),dv=lab_dot(d,v);u0=fmin(u0,du);u1=fmax(u1,du);v0=fmin(v0,dv);v1=fmax(v1,dv);}
    if(!(u1>u0)||!(v1>v0))return;
    double step=fmax(1e-6,lab_app_pixel_radius(a,f->centroid,9));LabColor line=selected?k->select:k->support_line;
    if(!facing){
        double m=.22*fmax(u1-u0,v1-v0);u0-=m;v0-=m;u1+=m;v1+=m;LabVec3 c=lab_add(f->centroid,lab_mul(f->normal,.004*f->size));
        LabVec3 q[4]={lab_add(c,lab_add(lab_mul(u,u0),lab_mul(v,v0))),lab_add(c,lab_add(lab_mul(u,u1),lab_mul(v,v0))),lab_add(c,lab_add(lab_mul(u,u1),lab_mul(v,v1))),lab_add(c,lab_add(lab_mul(u,u0),lab_mul(v,v1)))};
        lab_render_triangle_flat(&a->canvas,&a->camera,a->viewport,q[0],q[1],q[2],k->support_fill);lab_render_triangle_flat(&a->canvas,&a->camera,a->viewport,q[0],q[2],q[3],k->support_fill);
        unsigned lines=0;for(double s=(u0-v1)+step;s<u1-v0&&lines<160;s+=step,lines++){double a0=fmax(u0,v0+s),a1=fmin(u1,v1+s);if(a1>a0)hatch_segment(a,c,u,v,a0,a0-s,a1,a1-s,line,1.1f);}
        for(unsigned i=0;i<4;i++)lab_render_line(&a->canvas,&a->camera,a->viewport,q[i],q[(i+1)%4],line,selected?2:1.4f);
    }else{   /* the hatch lines of the plate clipped to the triangles of the face */
        LabVec3 c=lab_add(f->centroid,lab_mul(f->normal,.0015*f->size));unsigned lines=0;
        for(double s=(u0-v1)+step;s<u1-v0&&lines<160;s+=step,lines++)for(size_t i=0;i+2<t->n;i+=3){
            double P[3][2];for(unsigned j=0;j<3;j++){LabVec3 d=lab_sub(t->v[i+j],f->centroid);P[j][0]=lab_dot(d,u);P[j][1]=lab_dot(d,v);}
            double hit[2][2];unsigned h=0;for(unsigned j=0;j<3&&h<2;j++){const double *A=P[j],*B=P[(j+1)%3];double fa=A[0]-A[1]-s,fb=B[0]-B[1]-s;if((fa<0)==(fb<0)||fa==fb)continue;double q=fa/(fa-fb);hit[h][0]=A[0]+(B[0]-A[0])*q;hit[h][1]=A[1]+(B[1]-A[1])*q;h++;}
            if(h==2)hatch_segment(a,c,u,v,hit[0][0],hit[0][1],hit[1][0],hit[1][1],line,1.2f);}
    }
}
static void draw_parts(LabApp *a,LabId study,bool dimmed){
    const LabProject *p=lab_project(a->editor);const LabSimpleStyle *k=lab_simple_style();bool dark=lab_design()->dark;struct LabReadableUi *r=R(a);
    for(size_t e=0;e<lab_entity_count(p);e++){
        const LabEntity *ent=lab_entity_at(p,e);const LabComponent *display=lab_component(p,ent->id,LAB_DISPLAY);if(!display||!display->value.display.visible)continue;
        LabVec3 lo,hi;if(!part_box(a,ent->id,&lo,&hi))continue;if(!dimmed)contact_shadow(a,lo,hi,k->scene);
        bool tinted;LabColor tint=material_tint(p,ent->id,study,&tinted);if(!tinted)tint=(LabColor){.62f,.66f,.72f,1};
        bool selected=(r->selected.kind==SEL_PART&&r->selected.id==ent->id)||(r->selected.kind==SEL_REGION&&r->selected.index>=0&&(size_t)r->selected.index<lab_structural_region_count(p)&&lab_structural_region_at(p,(size_t)r->selected.index)->part==ent->id);if(dimmed)selected=false;
        LabMatrix m=lab_entity_matrix(p,ent->id);double handed=handed_of(m);
        for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){const LabEvaluatedFeature *f=lab_cad_cache_at(a->cad,i);if(f->part!=ent->id||!f->terminal||!f->body_count||f->status.code)continue;
            const LabCadMesh *mesh;LabResult res=lab_cad_mesh(a->cad,f->id,a->quality,&mesh);if(res.code)continue;
            for(size_t j=0;j<mesh->count;j++){const LabTriangle *t=mesh->triangles+j;LabVec3 w[3]={lab_matrix_point(m,t->a),lab_matrix_point(m,t->b),lab_matrix_point(m,t->c)};
                LabVec3 n=lab_mul(lab_cross(lab_sub(w[1],w[0]),lab_sub(w[2],w[0])),handed);double l=sqrt(lab_dot(n,n));if(!(l>0))continue;n=lab_mul(n,1/l);
                LabColor col=shade(tint,n,dark);if(dimmed)col=lab_simple_mix(col,k->scene,.62f);   /* the sketch mode: the rest of the model steps back */
                lab_render_triangle_flat(&a->canvas,&a->camera,a->viewport,w[0],w[1],w[2],col);}
            lab_render_edges(&a->canvas,&a->camera,a->viewport,mesh,m,dimmed?lab_simple_mix(k->edge,k->scene,.55f):selected?k->select:k->edge,dimmed?.8f:selected?1.8f:.9f);
        }
    }
}
/* The face under the pointer while the scene waits for a click on a face: drawn over the part in the colour of the selection. */
static bool pick_face(LabApp *a,float x,float y,LabReference *out);
static void pick_highlight(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r->picking||!lab_contains(a->viewport,a->ui.mouse_x,a->ui.mouse_y))return;LabReference ref;if(!pick_face(a,a->ui.mouse_x,a->ui.mouse_y,&ref))return;
    Select s={.selector=0,.role=(unsigned)ref.role,.generator=ref.generator,.element=ref.role==LAB_SURFACE_SIDE?ref.element:0,.side=ref.role==LAB_SURFACE_SIDE?ref.side:0};Face f=face_of(a,ref.part,&s,&face_buf);if(!f.ok)return;
    LabColor c=lab_simple_mix(lab_simple_style()->scene,lab_simple_style()->select,.45f);LabVec3 off=lab_mul(f.normal,.001*f.size);
    for(size_t i=0;i+2<face_buf.n;i+=3)lab_render_triangle_flat(&a->canvas,&a->camera,a->viewport,lab_add(face_buf.v[i],off),lab_add(face_buf.v[i+1],off),lab_add(face_buf.v[i+2],off),c);
}
void lab_readable_scene_render(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r)return;const LabProject *p=lab_project(a->editor);LabId study=active_study(a);
    if(lab_readable_sketching(a)){r->legend=(LabLegend){0};r->peak_valid=false;draw_parts(a,study,true);lab_readable_sketch_render(a);a->canvas.world_count=a->canvas.count;return;}   /* step 4e: the sketch mode */
    const LabStructuralResult *res=shown_result(a);
    if(res){LabFieldView fv={.field=r->field==0?1:0,.deformed=r->field==1,.edges=false,.overlay=false,.clip=r->field==0?LAB_STRESS_CLIP:0};lab_result_view_set_ramp(1);lab_result_view_draw(a,res,a->viewport,&fv,&r->legend);lab_result_view_set_ramp(0);if(r->field==0)find_peak(a,res);else r->peak_valid=false;}
    else{r->legend=(LabLegend){0};r->peak_valid=false;draw_parts(a,study,false);pick_highlight(a);}
    for(size_t i=0;i<lab_structural_bc_count(p);i++){const LabStructuralBC *b=lab_structural_bc_at(p,i);if(b->study!=study)continue;Select s=select_bc(b);LabId part=bc_part(p,b);if(!part)continue;
        Face f=face_of(a,part,&s,&face_buf);if(f.ok&&s.selector<=1)support_glyph(a,&f,&face_buf,r->selected.kind==SEL_SUPPORT&&r->selected.index==(long)i);}
    a->canvas.world_count=a->canvas.count;
}

/* ---------- the 2D marks ---------- */
static void push_glyph(struct LabReadableUi *r,LabSceneObject o,LabRect box,float x0,float y0,float x1,float y1,bool segment){if(r->glyph_count<LAB_SCENE_GLYPHS)r->glyph[r->glyph_count++]=(LabSceneGlyph){o,box,x0,y0,x1,y1,segment};}
static void filled_triangle(LabCanvas *c,float ax,float ay,float bx,float by,float cx,float cy,LabColor color){
    for(int i=0;i<=16;i++){float t=i/16.f;lab_line_2d(c,ax,ay,bx+(cx-bx)*t,by+(cy-by)*t,1.6f,color);}
}
/* An arrow on the screen: its head at (hx, hy), pointing along (dx, dy). */
static void arrow2d(LabCanvas *c,float hx,float hy,float dx,float dy,float length,float width,float head,LabColor color){
    float tx=hx-dx*length,ty=hy-dy*length,nx=-dy,ny=dx,bx=hx-dx*head,by=hy-dy*head;
    lab_line_2d(c,tx,ty,bx+dx*.5f,by+dy*.5f,width,color);lab_circle(c,tx,ty,width*.5f,color);
    filled_triangle(c,hx,hy,bx+nx*head*.5f,by+ny*head*.5f,bx-nx*head*.5f,by-ny*head*.5f,color);
}
static bool project(LabApp *a,LabVec3 p,float *x,float *y){double sx,sy;if(!lab_camera_project(&a->camera,a->viewport,p,&sx,&sy))return false;*x=(float)sx;*y=(float)sy;return true;}
static bool screen_dir(LabApp *a,LabVec3 at,LabVec3 dir,double length,float *dx,float *dy){
    float x0,y0,x1,y1;if(!project(a,at,&x0,&y0)||!project(a,lab_add(at,lab_mul(dir,length)),&x1,&y1))return false;float l=hypotf(x1-x0,y1-y0);if(l<1e-3f){*dx=0;*dy=1;return true;}*dx=(x1-x0)/l;*dy=(y1-y0)/l;return true;
}
/* A label of the scene: drawn only when it is wholly inside the scene (a glyph near the edge keeps its arrow and loses its words, it is never cut). */
static void label_text(LabCanvas *c,float x,float y,const char *text,LabColor color,float size,LabWeight weight){
    float w=lab_font_width_w(LAB_FONT_UI,text,size,weight);LabRect v=c->clip;if(x<v.x||y<v.y||x+w>v.x+v.w||y+size>v.y+v.h)return;
    lab_text_weight(c,x,y,text,color,size,LAB_FONT_UI,weight);
}
/* v0.1: a label of the scene is a DISPLAY: the number goes through the display formatter (lab/format.h, the digits and the unit ladder of its kind: "6.58 N" for a
   resultant of 6.579736267392906 N, "2000 N", "23.46 kN"), never the exact quantity of the text, which stays exact in the text pane and in the fields of the card. A unit that has no kind
   of the formatter (an acceleration, a moment, a line load, a volume) keeps the unit the text writes it in and the number of the formatter for a factor
   (four significant digits). */
void lab_readable_display_quantity(double si,LabReadableUnit unit,char *out,size_t cap){
    if(!cap)return;
    switch(unit){
    case LAB_RU_FORCE:lab_ui_number(out,cap,LAB_FQ_FORCE,si,-1);return;
    case LAB_RU_PRESSURE:case LAB_RU_STRESS:case LAB_RU_MODULUS:lab_ui_number(out,cap,LAB_FQ_STRESS,si,-1);return;
    case LAB_RU_LENGTH:lab_ui_number(out,cap,LAB_FQ_LENGTH,si,-1);return;
    case LAB_RU_MASS:lab_ui_number(out,cap,LAB_FQ_MASS,si,-1);return;
    default:break;
    }
    char exact[64];if(!lab_quantity_format(si,unit,NULL,exact,sizeof exact)){snprintf(out,cap,"n/a");return;}
    char *end=NULL;double shown=strtod(exact,&end);
    if(!end||end==exact||(*end&&*end!=' ')||!isfinite(shown)){snprintf(out,cap,"%s",exact);return;}   /* not "<number> <unit>": as the text writes it */
    LabFormatted f;lab_format_value(LAB_FQ_FACTOR,shown,-1,&f);snprintf(out,cap,"%s%s",f.number,end);
}
/* The size of a load in the unit the text writes it in ("force 2 kN down": 2 kN, not 2000 N), chosen as the phrase chooses it (from the largest component, src/text/phrase.c), with the
   display rounding of the scene. */
static void load_words(const LabStructuralLoad *l,char *out,size_t cap){
    double v[3]={l->x,l->y,l->z},m=sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]),big=fmax(fabs(v[0]),fmax(fabs(v[1]),fabs(v[2])));
    LabReadableUnit kind=l->type==1||l->type==2?LAB_RU_STRESS:l->type==3?LAB_RU_ACCELERATION:l->type==4?LAB_RU_MOMENT:l->type==5?LAB_RU_LINE_LOAD:LAB_RU_FORCE;
    double si=l->type==2?l->pressure:m;if(l->type==2)big=fabs(l->pressure);
    char unit[64],exact[64];const char *symbol=NULL;if(lab_quantity_format(big,kind,NULL,unit,sizeof unit)){char *space=strchr(unit,' ');if(space)symbol=space+1;}
    if(!lab_quantity_format(si,kind,symbol,exact,sizeof exact)){lab_readable_display_quantity(si,kind,out,cap);return;}
    char *end=NULL;double shown=strtod(exact,&end);
    if(!end||end==exact||(*end&&*end!=' ')||!isfinite(shown)){snprintf(out,cap,"%s",exact);return;}
    LabFormatted f;lab_format_value(LAB_FQ_FACTOR,shown,-1,&f);snprintf(out,cap,"%s%s",f.number,end);
}
static const char *load_kind_word(unsigned type){static const char *w[]={"force","traction","pressure","gravity","moment","line load","force"};return type<7?w[type]:"load";}
static void support_words(const LabStructuralBC *b,char *out,size_t cap){
    unsigned m=b->mask;if(m==63)snprintf(out,cap,"clamped");else if(m==7)snprintf(out,cap,"fixed");
    else{static const char *axes[]={"x","y","z","rx","ry","rz"};size_t n=(size_t)snprintf(out,cap,"fixed");for(unsigned i=0;i<6&&n<cap;i++)if(m&(1u<<i))n+=(size_t)snprintf(out+n,cap-n," %s",axes[i]);}
}
static void draw_load(LabApp *a,LabCanvas *c,size_t index,const LabStructuralLoad *l,bool selected,bool hovered){
    struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);const LabSimpleStyle *k=lab_simple_style();LabId part=load_part(p,l);if(!part)return;
    Select s=select_load(l);Face f=face_of(a,part,&s,&face_buf);if(!f.ok)return;
    LabColor color=hovered&&!selected?lab_simple_mix(k->load,(LabColor){0,0,0,1},.15f):k->load;float width=selected?5.5f:4.5f;char words[64];load_words(l,words,sizeof words);
    LabSceneObject o=object(SEL_LOAD,(long)index,l->id);LabVec3 v=lab_vec(l->x,l->y,l->z);double m=sqrt(lab_dot(v,v));
    if(l->type==2||l->type==1||l->type==5){   /* distributed: small arrows over the face */
        LabVec3 dir=l->type==2?lab_mul(f.normal,-1):m>0?lab_mul(v,1/m):lab_mul(f.normal,-1);size_t tris=face_buf.n/3,step=tris>7?tris/7:1;float lx=INFINITY,ly=INFINITY;unsigned drawn=0;
        LabRect box={INFINITY,INFINITY,0,0};float bx1=-INFINITY,by1=-INFINITY;
        for(size_t i=0;i<tris&&drawn<9;i+=step){LabVec3 cc=lab_mul(lab_add(lab_add(face_buf.v[3*i],face_buf.v[3*i+1]),face_buf.v[3*i+2]),1./3);float hx,hy,dx,dy;
            if(!project(a,cc,&hx,&hy)||!screen_dir(a,cc,dir,f.size*.1,&dx,&dy))continue;if(selected)lab_circle(c,hx,hy,8,alpha(k->load,.12f));arrow2d(c,hx,hy,dx,dy,30,2.2f,8,color);drawn++;
            float tx=hx-dx*30,ty=hy-dy*30;if(ty<ly){ly=ty;lx=tx;}box.x=fminf(box.x,fminf(hx,tx));box.y=fminf(box.y,fminf(hy,ty));bx1=fmaxf(bx1,fmaxf(hx,tx));by1=fmaxf(by1,fmaxf(hy,ty));}
        if(!drawn)return;box.w=bx1-box.x;box.h=by1-box.y;
        if(isfinite(lx)){label_text(c,lx+8,ly-20,words,color,15,LAB_WEIGHT_SEMIBOLD);float w=lab_font_width_w(LAB_FONT_UI,words,15,LAB_WEIGHT_SEMIBOLD);push_glyph(r,o,(LabRect){lx+4,ly-22,w+8,22},0,0,0,0,false);}
        push_glyph(r,o,(LabRect){box.x-6,box.y-6,box.w+12,box.h+12},0,0,0,0,false);
        (void)part;return;
    }
    LabVec3 dir=m>0?lab_mul(v,1/m):lab_mul(f.normal,-1);
    /* the head where the line of action meets the face: a force across a face (along its plane) lands on the edge it comes from, as a person draws it */
    LabVec3 head=f.centroid;if(fabs(lab_dot(dir,f.normal))<.5&&face_buf.n){double reach=0;for(size_t i=0;i<face_buf.n;i++)reach=fmax(reach,lab_dot(lab_sub(face_buf.v[i],f.centroid),lab_mul(dir,-1)));head=lab_add(f.centroid,lab_mul(dir,-reach));}
    float hx,hy,dx,dy;if(!project(a,head,&hx,&hy)||!screen_dir(a,head,dir,f.size*.1,&dx,&dy))return;
    if(l->type==4){   /* a moment: a ring of three quarters with its head */
        float rad=22;LabColor cc=color;for(int i=0;i<27;i++){float t0=(float)i/36*6.2832f,t1=(float)(i+1)/36*6.2832f;lab_line_2d(c,hx+rad*cosf(t0),hy+rad*sinf(t0),hx+rad*cosf(t1),hy+rad*sinf(t1),3,cc);}
        float t=27.f/36*6.2832f,ex=hx+rad*cosf(t),ey=hy+rad*sinf(t);filled_triangle(c,ex+8,ey,ex-4,ey-6,ex-4,ey+6,cc);
        label_text(c,hx+rad+8,hy-rad-6,words,color,15,LAB_WEIGHT_SEMIBOLD);push_glyph(r,o,(LabRect){hx-rad-6,hy-rad-6,2*rad+12+lab_font_width_w(LAB_FONT_UI,words,15,LAB_WEIGHT_SEMIBOLD)+10,2*rad+12},0,0,0,0,false);return;
    }
    float length=110;
    if(lab_dot(dir,f.normal)>.5){hx+=dx*length;hy+=dy*length;}   /* a force that pulls the face away from the part starts on the face and points out of it */
    float tx=hx-dx*length,ty=hy-dy*length;
    if(selected||hovered)lab_line_2d(c,tx,ty,hx,hy,14,alpha(k->load,selected?.16f:.08f));
    arrow2d(c,hx,hy,dx,dy,length,width,22,color);
    float lw=lab_font_width_w(LAB_FONT_UI,words,15,LAB_WEIGHT_SEMIBOLD);float lx=tx+(dx<=0?12:-12-lw),ly=ty+(dy>0?-22:2);if(fabsf(dx)<.3f){lx=tx+12;ly=ty-6;}
    label_text(c,lx,ly,words,color,15,LAB_WEIGHT_SEMIBOLD);
    push_glyph(r,o,(LabRect){lx-4,ly-2,lw+8,22},tx,ty,hx,hy,true);
}
static void draw_support_label(LabApp *a,LabCanvas *c,size_t index,const LabStructuralBC *b,bool selected){
    struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);const LabSimpleStyle *k=lab_simple_style();LabId part=bc_part(p,b);if(!part)return;
    Select s=select_bc(b);Face f=face_of(a,part,&s,&face_buf);if(!f.ok)return;LabVec3 u,v;basis(f.normal,&u,&v);
    double u0=INFINITY,u1=-INFINITY,v0=INFINITY,v1=-INFINITY;for(size_t i=0;i<face_buf.n;i++){LabVec3 d=lab_sub(face_buf.v[i],f.centroid);double du=lab_dot(d,u),dv=lab_dot(d,v);u0=fmin(u0,du);u1=fmax(u1,du);v0=fmin(v0,dv);v1=fmax(v1,dv);}
    if(!(u1>=u0))return;double m=.22*fmax(u1-u0,v1-v0);LabVec3 c0=lab_add(f.centroid,lab_mul(f.normal,.004*f.size));
    float sx[4],sy[4];LabRect box={INFINITY,INFINITY,0,0};float x1=-INFINITY,y1=-INFINITY;double cu[4]={u0-m,u1+m,u1+m,u0-m},cv[4]={v0-m,v0-m,v1+m,v1+m};
    for(unsigned i=0;i<4;i++){if(!project(a,lab_add(c0,lab_add(lab_mul(u,cu[i]),lab_mul(v,cv[i]))),&sx[i],&sy[i]))return;box.x=fminf(box.x,sx[i]);box.y=fminf(box.y,sy[i]);x1=fmaxf(x1,sx[i]);y1=fmaxf(y1,sy[i]);}
    box.w=x1-box.x;box.h=y1-box.y;
    unsigned top=0;for(unsigned i=1;i<4;i++)if(sy[i]<sy[top]||(sy[i]==sy[top]&&sx[i]>sx[top]))top=i;   /* the label at the highest corner of the plate, as on the mockup */
    char words[64];support_words(b,words,sizeof words);float size=lab_design()->t_caption;LabColor col=selected?k->select:k->support_text;
    label_text(c,sx[top]+8,sy[top]-size-6,words,col,size,selected?LAB_WEIGHT_MEDIUM:LAB_WEIGHT_REGULAR);
    push_glyph(r,object(SEL_SUPPORT,(long)index,b->id),box,0,0,0,0,false);
}
static void draw_peak(LabApp *a,LabCanvas *c){
    struct LabReadableUi *r=R(a);const LabSimpleStyle *k=lab_simple_style();if(!r->peak_valid)return;float x,y;if(!project(a,r->peak,&x,&y)||!lab_contains(a->viewport,x,y))return;
    char value[48],where[140];lab_ui_number(value,sizeof value,LAB_FQ_STRESS,r->peak_value,-1);   /* the number as the Result chapter formats it */snprintf(where,sizeof where,"peak%s%s",r->peak_where[0]?" · ":"",r->peak_where);
    float size=lab_design()->t_caption,w0=lab_font_width_w(LAB_FONT_UI,value,size,LAB_WEIGHT_SEMIBOLD),w1=lab_font_width_w(LAB_FONT_UI,where,size,LAB_WEIGHT_REGULAR),w=w0+w1+26,h=size+14;
    float bx=fminf(fmaxf(a->viewport.x+8,x-w*.5f),a->viewport.x+a->viewport.w-w-8),by=y+14;if(by+h>a->viewport.y+a->viewport.h-40)by=y-14-h;
    if(bx<a->viewport.x||by<a->viewport.y||bx+w>a->viewport.x+a->viewport.w||by+h>a->viewport.y+a->viewport.h)return;
    lab_circle(c,x,y,4,k->card);lab_circle(c,x,y,2.5f,k->hint_strong);lab_line_2d(c,x,y,fminf(fmaxf(x,bx+8),bx+w-8),by<y?by+h:by,1,alpha(k->hint_strong,.5f));
    for(int i=3;i>=1;i--)lab_round_rect(c,(LabRect){bx-i,by-i+2,w+2*i,h+2*i},8+i,(LabColor){0,0,0,.025f});
    lab_round_rect(c,(LabRect){bx,by,w,h},8,k->card_border);lab_round_rect(c,(LabRect){bx+1,by+1,w-2,h-2},7,k->card);
    label_text(c,bx+10,by+7,value,k->hint_strong,size,LAB_WEIGHT_SEMIBOLD);label_text(c,bx+16+w0,by+7,where,k->muted,size,LAB_WEIGHT_REGULAR);
}
static bool glyph_hit(const LabSceneGlyph *g,float x,float y){
    if(lab_contains(g->box,x,y))return true;if(!g->segment)return false;
    float dx=g->x1-g->x0,dy=g->y1-g->y0,l2=dx*dx+dy*dy;if(l2<1)return false;float t=fmaxf(0,fminf(1,((x-g->x0)*dx+(y-g->y0)*dy)/l2));return hypotf(x-g->x0-t*dx,y-g->y0-t*dy)<=8;
}
static LabSceneObject glyph_at(const struct LabReadableUi *r,float x,float y){for(unsigned i=r->glyph_count;i-->0;)if(glyph_hit(&r->glyph[i],x,y))return r->glyph[i].object;return object(SEL_NONE,-1,0);}
static void scene_click(LabApp *a,float x,float y);
void lab_readable_scene_draw(LabApp *a,LabCanvas *c,LabRect view){
    struct LabReadableUi *r=R(a);const LabProject *p=lab_project(a->editor);LabId study=active_study(a);r->glyph_count=0;
    LabRect old=c->clip;c->clip=view;
    if(lab_readable_sketching(a)){c->clip=old;lab_readable_sketch_draw(a,c,view);r->hovered=(LabSceneObject){SEL_NONE,-1,0};   /* step 4e: the sketch, not the glyphs of the study */
        if(lab_ui_press(&a->ui,c,view)&&!a->ui.claimed){a->ui.claimed=true;lab_ui_clear_focus(&a->ui);r->press_ok=true;if(r->pending_click){r->pending_click=false;r->press_ok=false;scene_click(a,r->press_x,r->press_y);}}
        return;}
    LabSceneObject hover=glyph_at(r,a->ui.mouse_x,a->ui.mouse_y);
    for(size_t i=0;i<lab_structural_bc_count(p);i++){const LabStructuralBC *b=lab_structural_bc_at(p,i);if(b->study==study)draw_support_label(a,c,i,b,r->selected.kind==SEL_SUPPORT&&r->selected.index==(long)i);}
    for(size_t i=0;i<lab_structural_load_count(p);i++){const LabStructuralLoad *l=lab_structural_load_at(p,i);if(l->study==study)draw_load(a,c,i,l,r->selected.kind==SEL_LOAD&&r->selected.index==(long)i,hover.kind==SEL_LOAD&&hover.index==(long)i);}
    if(shown_result(a))draw_peak(a,c);
    c->clip=old;
    r->hovered=hover;
    /* the press of this frame when nothing above the scene took it: a click selects (on its release, so that a drag orbits) */
    if(lab_ui_press(&a->ui,c,view)&&!a->ui.claimed){a->ui.claimed=true;lab_ui_clear_focus(&a->ui);r->press_ok=true;
        if(r->pending_click){r->pending_click=false;r->press_ok=false;scene_click(a,r->press_x,r->press_y);}}
}

/* ---------- picking a face, selecting, the card of an object ---------- */
static bool pick_face(LabApp *a,float x,float y,LabReference *out){
    const LabProject *p=lab_project(a->editor);LabVec3 origin,direction;lab_camera_ray(&a->camera,a->viewport,x,y,&origin,&direction);double nearest=INFINITY;bool hit=false;
    for(size_t i=0;i<lab_cad_cache_count(a->cad);i++){const LabEvaluatedFeature *f=lab_cad_cache_at(a->cad,i);if(!f->terminal||!f->body_count||f->status.code)continue;
        const LabComponent *display=lab_component(p,f->part,LAB_DISPLAY);if(!display||!display->value.display.visible)continue;const LabCadMesh *mesh;if(lab_cad_mesh(a->cad,f->id,a->quality,&mesh).code)continue;LabMatrix m=lab_entity_matrix(p,f->part);
        for(size_t j=0;j<mesh->count;j++){LabTriangle t=mesh->triangles[j];t.a=lab_matrix_point(m,t.a);t.b=lab_matrix_point(m,t.b);t.c=lab_matrix_point(m,t.c);LabCadMesh one={.triangles=&t,.count=1};double d;LabReference ref;
            if(lab_cad_ray(&one,origin,direction,&d,&ref)&&d<nearest){nearest=d;*out=ref;out->part=f->part;hit=true;}}}
    return hit;
}
bool lab_readable_pick_face(LabApp *a,float x,float y,LabReference *out){return pick_face(a,x,y,out);}
void lab_readable_highlight_face(LabApp *a,const LabReference *ref,LabColor c){
    Select s={.selector=0,.role=(unsigned)ref->role,.generator=ref->generator,.element=ref->role==LAB_SURFACE_SIDE?ref->element:0,.side=ref->role==LAB_SURFACE_SIDE?ref->side:0};Face f=face_of(a,ref->part,&s,&face_buf);if(!f.ok)return;
    LabVec3 off=lab_mul(f.normal,.001*f.size);for(size_t i=0;i+2<face_buf.n;i+=3)lab_render_triangle_flat(&a->canvas,&a->camera,a->viewport,lab_add(face_buf.v[i],off),lab_add(face_buf.v[i+1],off),lab_add(face_buf.v[i+2],off),c);
}
void lab_readable_scene_parts(LabApp *a,bool dimmed){draw_parts(a,active_study(a),dimmed);}
static long index_of_id(const AgentRecord *rec,const LabProject *p,LabId id){if(!rec)return -1;for(size_t i=0;i<rec->count(p);i++)if(*(const LabId*)rec->at(p,i)==id)return (long)i;return -1;}
static const char *record_of(LabSceneKind k){switch(k){case SEL_PART:return "entity";case SEL_REGION:return "structural.region";case SEL_SUPPORT:return "structural.bc";case SEL_LOAD:return "structural.load";case SEL_STUDY:return "structural.study";case SEL_ASK:return "requirement";default:return NULL;}}
/* Selecting an object from the scene: its line in the text, scrolled into view and marked. */
static void select_object(LabApp *a,LabSceneObject o,bool reveal){
    struct LabReadableUi *r=R(a);r->selected=o;r->select_from_scene=o.kind!=SEL_NONE;
    if(o.kind==SEL_PART)a->selected=o.id;else if(o.kind==SEL_REGION&&o.index>=0){const LabStructuralRegion *reg=lab_structural_region_at(lab_project(a->editor),(size_t)o.index);if(reg)a->selected=reg->part;}
    long line=lab_readable_line_of(a,record_of(o.kind),o.index);
    if(line<0&&o.kind==SEL_REGION&&o.index>=0){const LabStructuralRegion *reg=lab_structural_region_at(lab_project(a->editor),(size_t)o.index);if(reg)line=lab_readable_line_of(a,"entity",index_of_id(lab_agent_record("entity"),lab_project(a->editor),reg->part));}
    lab_textpane_set_highlight(r->model,o.kind!=SEL_NONE?line:-1);
    if(reveal&&line>=0)lab_readable_reveal_line(a,(size_t)line);
}
static void open_card(LabApp *a,LabSceneObject o,float x,float y){
    struct LabReadableUi *r=R(a);r->popover=o;r->popover_anchor=(LabRect){x-2,y-2,4,4};r->popover_details=false;lab_ui_overlay_open(&a->ui,lab_id("scene-object"),LAB_LAYER_POPOVER,false);
}
static void set_face(LabApp *a,LabSceneObject o,const LabReference *ref){
    const LabProject *p=lab_project(a->editor);LabId study=study_of(p,o);const LabStructuralRegion *reg=region_in(p,study,ref->part);
    if(!reg){lab_readable_say(a,"That part is not in this study: add a region for it first",true);return;}
    unsigned role=(unsigned)ref->role;LabId element=ref->role==LAB_SURFACE_SIDE?ref->element:0;unsigned side=ref->role==LAB_SURFACE_SIDE?ref->side:0;LabResult res={.code=LAB_NOT_FOUND};
    if(o.kind==SEL_SUPPORT&&o.index>=0&&(size_t)o.index<lab_structural_bc_count(p)){LabStructuralBC b=*lab_structural_bc_at(p,(size_t)o.index);b.selector=0;b.region=reg->id;b.generator=ref->generator;b.element=element;b.role=role;b.side=side;if(!(b.tolerance>0))b.tolerance=1e-6;res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=b.id,.structural_bc=b});}
    else if(o.kind==SEL_LOAD&&o.index>=0&&(size_t)o.index<lab_structural_load_count(p)){LabStructuralLoad l=*lab_structural_load_at(p,(size_t)o.index);l.selector=0;l.region=reg->id;l.generator=ref->generator;l.element=element;l.role=role;l.side=side;if(!(l.tolerance>0))l.tolerance=1e-6;res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=l.id,.structural_load=l});}
    if(res.code)lab_readable_say(a,res.message,true);   /* the glyph moves to the face clicked: the person sees it, nothing to say */
}
static void scene_click(LabApp *a,float x,float y){
    struct LabReadableUi *r=R(a);LabReference ref;
    if(lab_readable_sketching(a)){lab_readable_sketch_click(a,x,y);return;}
    if(r->picking){r->picking=false;if(pick_face(a,x,y,&ref))set_face(a,r->pick,&ref);else lab_readable_say(a,"No face there: nothing changed",false);return;}
    LabSceneObject o=glyph_at(r,x,y);
    r->card_face=(LabReference){0};
    if(o.kind==SEL_NONE&&pick_face(a,x,y,&ref)){const LabProject *p=lab_project(a->editor);r->card_face=ref;const LabStructuralRegion *reg=region_in(p,active_study(a),ref.part);
        if(reg){long i=index_of_id(lab_agent_record("structural.region"),p,reg->id);o=object(SEL_REGION,i,reg->id);}else{long i=index_of_id(lab_agent_record("entity"),p,ref.part);o=object(SEL_PART,i,ref.part);}}
    select_object(a,o,true);
    if(o.kind!=SEL_NONE)open_card(a,o,x,y);else lab_ui_overlay_close(&a->ui,lab_id("scene-object"));
}
bool lab_readable_scene_event(LabApp *a,const LabEvent *e){
    struct LabReadableUi *r=R(a);LabRect v=a->viewport;
    if(e->kind==LAB_EVENT_KEY&&e->key==LAB_KEY_ESCAPE&&r->picking){r->picking=false;return true;}
    if(e->kind==LAB_EVENT_DOWN&&e->button==0&&lab_contains(v,e->x,e->y)&&!a->ui.consumed){r->down=true;r->dragged=false;r->press_ok=false;r->pending_click=false;r->press_x=e->x;r->press_y=e->y;return true;}
    if(e->kind==LAB_EVENT_MOVE&&r->down&&a->ui.down){
        if(!r->dragged&&hypotf(e->x-r->press_x,e->y-r->press_y)>4&&r->press_ok)r->dragged=true;
        if(r->dragged){if(lab_readable_sketching(a)&&R(a)->sketch.stage==SKETCH_DRAW)lab_camera_pan(&a->camera,e->dx,e->dy,a->viewport.h);else lab_camera_orbit(&a->camera,e->dx,e->dy);return true;}   /* drawing: a drag moves the sheet, it does not turn it */
    }
    if((e->kind==LAB_EVENT_UP&&e->button==0)||e->kind==LAB_EVENT_BLUR){
        if(r->down){r->down=false;if(!r->dragged&&e->kind==LAB_EVENT_UP){if(r->press_ok){r->press_ok=false;scene_click(a,r->press_x,r->press_y);}else r->pending_click=true;}r->dragged=false;}
    }
    return false;
}
/* For tests and the acceptance: a click on the scene at a point, as the release of a press there. */
void lab_readable_scene_click(LabApp *a,float x,float y){scene_click(a,x,y);}
bool lab_readable_glyph_point(LabApp *a,LabSceneKind kind,long index,float *x,float *y){
    struct LabReadableUi *r=R(a);for(unsigned i=0;i<r->glyph_count;i++){const LabSceneGlyph *g=&r->glyph[i];if(g->object.kind!=kind||g->object.index!=index)continue;
        if(g->segment){*x=g->x0+(g->x1-g->x0)*.6f;*y=g->y0+(g->y1-g->y0)*.6f;}else{*x=g->box.x+g->box.w*.5f;*y=g->box.y+g->box.h*.5f;}return true;}
    return false;
}
bool lab_readable_part_point(LabApp *a,LabId part,float *x,float *y){
    LabVec3 lo,hi;if(!part_box(a,part,&lo,&hi))return false;LabRect v=a->viewport;
    for(int gy=1;gy<20;gy++)for(int gx=1;gx<20;gx++){float px=v.x+v.w*gx/20.f,py=v.y+v.h*gy/20.f;LabReference ref;if(pick_face(a,px,py,&ref)&&ref.part==part&&glyph_at(R(a),px,py).kind==SEL_NONE){*x=px;*y=py;return true;}}
    return false;
}

/* ---------- the object of a line of the text ---------- */
LabSceneObject lab_readable_object_of_line(LabApp *a,size_t line){
    const LabTextStructure *s=lab_readable_structure(a);const LabProject *p=lab_project(a->editor);if(line>=s->count)return object(SEL_NONE,-1,0);
    const LabReadableLine *l=&s->line[line];if((l->kind==LAB_LINE_DETAIL||l->kind==LAB_LINE_FIELD)&&l->owner>=0&&(size_t)l->owner<s->count)l=&s->line[l->owner];
    if(l->kind!=LAB_LINE_RECORD||!l->record||l->live<0){   /* a line of a part (a parameter, a sketch, a feature) is the part's: the record line it is written in */
        if(l->kind!=LAB_LINE_RECORD)return object(SEL_NONE,-1,0);
    }
    const char *rec=l->record;long live=l->live;
    if(!strcmp(rec,"parameter")||!strcmp(rec,"feature")||!strcmp(rec,"element")||!strcmp(rec,"constraint")){
        const LabTextDoc *d=lab_readable_doc(a);const char *t=lab_textdoc_text(d);
        for(size_t k=line+1;k-->0;){if(s->line[k].kind!=LAB_LINE_RECORD||!s->line[k].record||strcmp(s->line[k].record,"entity"))continue;if(t[lab_textdoc_line_start(d,k)]==' ')continue;rec="entity";live=s->line[k].live;break;}
        if(strcmp(rec,"entity"))return object(SEL_NONE,-1,0);
    }
    if(live<0)return object(SEL_NONE,-1,0);
    const AgentRecord *ar=lab_agent_record(rec);LabId id=ar&&(size_t)live<ar->count(p)?*(const LabId*)ar->at(p,(size_t)live):0;
    if(!strcmp(rec,"entity"))return object(SEL_PART,live,id);
    if(!strcmp(rec,"structural.region"))return object(SEL_REGION,live,id);
    if(!strcmp(rec,"structural.bc"))return object(SEL_SUPPORT,live,id);
    if(!strcmp(rec,"structural.load"))return object(SEL_LOAD,live,id);
    if(!strcmp(rec,"structural.study"))return object(SEL_STUDY,live,id);
    if(!strcmp(rec,"requirement"))return object(SEL_ASK,live,id);
    return object(SEL_NONE,-1,0);
}

/* ---------- every frame ---------- */
static void view_tick(LabApp *a);
void lab_readable_scene_tick(LabApp *a){
    view_tick(a);
    struct LabReadableUi *r=R(a);LabTextDoc *d=lab_readable_doc(a);const LabProject *p=lab_project(a->editor);
    /* the caret selects: a move of the caret in the focused text selects the object of its line */
    size_t caret=lab_textdoc_line_of(d,lab_textdoc_cursor(d));uint64_t dr=lab_textdoc_revision(d);
    if(lab_textpane_focused(r->model,&a->ui)&&(caret!=r->caret_line_seen||dr!=r->caret_doc_seen)){
        r->caret_line_seen=caret;r->caret_doc_seen=dr;LabSceneObject o=lab_readable_object_of_line(a,caret);
        if(!same_object(o,r->selected)){r->selected=o;r->select_from_scene=false;lab_textpane_set_highlight(r->model,-1);if(o.kind==SEL_PART)a->selected=o.id;}
    }
    /* a selection whose record is gone */
    const char *rec=record_of(r->selected.kind);const AgentRecord *ar=rec?lab_agent_record(rec):NULL;
    if(r->selected.kind!=SEL_NONE&&(!ar||r->selected.index<0||(size_t)r->selected.index>=ar->count(p))){r->selected=object(SEL_NONE,-1,0);lab_textpane_set_highlight(r->model,-1);}
    if(r->popover.kind!=SEL_NONE&&!lab_ui_overlay_is_open(&a->ui,lab_id("scene-object")))r->popover=object(SEL_NONE,-1,0);
    if(r->select_from_scene&&r->selected.kind!=SEL_NONE){long line=lab_readable_line_of(a,record_of(r->selected.kind),r->selected.index);lab_textpane_set_highlight(r->model,line);}
    /* the result: shown when the solves of ▶ end with one for the live model, hidden when the model changes */
    bool running=r->running||lab_hub_active(a,0);
    if(r->was_running&&!running&&r->ran&&!r->stopped){LabId s=choose_result_study(a);if(s){r->result_study=s;r->show_result=true;r->field=0;}}
    r->was_running=running;
    /* C2: a project that was opened shows the field of its saved result when it answers the model as it is (the verdicts of the ask lines come back by themselves: they are judged from the
       same archive); a saved result that could not be read is said once, and ▶ solves again */
    if(r->restore_result&&!running){r->restore_result=false;lab_hub_sync(a);LabId s=choose_result_study(a);if(s){r->result_study=s;r->show_result=true;r->field=0;}
        char why[160];unsigned bad=lab_hub_unreadable(a,why,sizeof why);
        if(bad){char line[240];snprintf(line,sizeof line,"%s saved result%s could not be read (%.120s): press ▶ to solve again",bad==1?"A":"Some",bad==1?"":"s",why);lab_readable_say(a,line,true);}}
    if(r->show_result){LabId s=choose_result_study(a);if(!s)r->show_result=false;else if(s!=r->result_study)r->result_study=s;}
    /* the first shape of a project: the scene turns to the iso view of the mockup and frames it */
    size_t parts=0;for(size_t i=0;i<lab_entity_count(p);i++){LabVec3 lo,hi;if(part_box(a,lab_entity_at(p,i)->id,&lo,&hi))parts++;}
    if(lab_readable_sketching(a))return;   /* the sketch mode turns the camera itself, and frames the first part when it ends */
    if(parts&&!r->framed_parts){lab_app_standard_view(a,6);lab_app_frame_selection(a,true);}
    r->framed_parts=parts;
}

/* ---------- the HUD of the scene ---------- */
static const char *field_name(unsigned f){return f==1?"deformation":"stress";}
void lab_readable_scene_status(LabApp *a,char *out,size_t cap,bool *strong){
    struct LabReadableUi *r=R(a);*strong=true;char t[40]="";if(r->run_seconds>0)lab_ui_number(t,sizeof t,LAB_FQ_TIME,r->run_seconds,-1);
    const char *q=r->legend.quantity[0]?r->legend.quantity:field_name(r->field);char lower[64];snprintf(lower,sizeof lower,"%s",q);if(lower[0]>='A'&&lower[0]<='Z')lower[0]=(char)(lower[0]-'A'+'a');
    const LabStructuralStudy *study=lab_structural_study(lab_project(a->editor),r->result_study);
    unsigned mismatch=lab_beam_section_warning(lab_project(a->editor),a->cad,r->result_study);
    if(mismatch){snprintf(out,cap,"%s",lab_fem_warning(mismatch));return;}
    if(study&&!study->idealization&&study->type==0&&r->legend.valid){
        char size[48];lab_ui_number(size,sizeof size,LAB_FQ_LENGTH,ldexp(study->size,-(int)study->refinement),-1);
        snprintf(out,cap,"%s · %s · mesh target %s",lower,r->field==1?"element mean":"per element",size);return;
    }
    if(t[0])snprintf(out,cap,"Answered in %s · %s",t,lower);else snprintf(out,cap,"Showing %s",lower);
}
static void verdict_pill(LabTree *t,unsigned idx,LabVerdict v,const char *words){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    LabColor bg=v==LAB_VERDICT_MEETS?k->pill_ok:v==LAB_VERDICT_FAILS?k->pill_bad:k->pill_warn,ink=v==LAB_VERDICT_MEETS?k->pill_ok_text:v==LAB_VERDICT_FAILS?k->pill_bad_text:k->pill_warn_text;
    lab_open(t,(LabNodeSpec){.id="pill",.idx=idx,.axis=LAB_LAY_ROW,.h=px(24),.padx=10,.gap=5,.cross=LAB_CROSS_CENTER,.fill=bg,.radius=12});
    lab_leaf(t,(LabNodeSpec){.icon=v==LAB_VERDICT_MEETS?LAB_ICON_MEETS:v==LAB_VERDICT_FAILS?LAB_ICON_FAILS:v==LAB_VERDICT_UNDETERMINED?LAB_ICON_UNDETERMINED:LAB_ICON_NOT_EVALUATED,.icon_size=14,.ts={.color=ink}});   /* the verdict's own glyph, its mark cut out */
    lab_leaf(t,(LabNodeSpec){.text=words,.ts={.size=d->t_caption-1,.weight=LAB_WEIGHT_SEMIBOLD,.color=ink,.min_chars=6}});
    lab_close(t);
}
static const char *verdict_word(LabVerdict v){return v==LAB_VERDICT_MEETS?"MEETS":v==LAB_VERDICT_FAILS?"FAILS":v==LAB_VERDICT_UNDETERMINED?"UNDETERMINED":"NOT EVALUATED";}
/* One card with the verdicts of the questions of the shown study (2_risultato.png): the verdict, the value the core judged, its limit and margin, and, when the core could not
   decide, why, in its own words. */
static void result_card(LabApp *a,LabRect view){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;const LabProject *p=lab_project(a->editor);const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    const LabVerdicts *vs=lab_requirement_count(p)?lab_hub_verdicts(a):NULL;if(!vs||!vs->valid)return;
    float w=fminf(280,fmaxf(200,view.w*.34f));size_t order[LAB_REQUIREMENT_LIMIT];size_t shown=0,total=lab_requirement_count(p)<vs->count?lab_requirement_count(p):vs->count;
    for(int pass=0;pass<2;pass++)for(size_t i=0;i<total&&shown<LAB_REQUIREMENT_LIMIT;i++){const LabRequirement *rq=lab_requirement_at(p,i);bool here=false;for(unsigned c=0;c<rq->count;c++)if(rq->study[c]==r->result_study)here=true;if(here==(pass==0))order[shown++]=i;}   /* the questions of the field on show first */
    if(!shown)return;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=(LabRect){view.x+view.w-w-24,view.y+10+VIEW_CUBE+20+12,w,10},.id="result-card",.w=px(w)});   /* under the view cube */
    lab_open(t,(LabNodeSpec){.id="verdict-card",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.pad=14,.gap=4,.paint=LAB_PAINT_CARD,.fill=k->card,.stroke=k->card_border,.radius=10});
    unsigned n=0;
    for(size_t j=0;j<shown&&n<3;j++){size_t i=order[j];
        const LabRequirement *rq=lab_requirement_at(p,i);
        const LabRequirementOutcome *o=&vs->outcomes[i];const LabRequirementCheck *c=o->count&&o->governing<o->count?&o->cases[o->governing]:NULL;
        if(n)lab_leaf(t,(LabNodeSpec){.id="gap",.idx=n,.h=px(6),.flags=LAB_NODE_DECORATION});
        lab_open(t,(LabNodeSpec){.id="verdict",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.gap=8,.cross=LAB_CROSS_CENTER});verdict_pill(t,(unsigned)i,o->verdict,verdict_word(o->verdict));
        lab_leaf(t,(LabNodeSpec){.text=rq->name,.w=LAB_GROW(1),.ts={.size=d->t_caption-1,.color=k->muted,.min_chars=6}});lab_close(t);
        if(c&&c->has_value){LabFormatKind kind=lab_requirement_format_kind(rq->quantity);char value[48],limit[48],margin[48],line[200];lab_ui_number_against(value,sizeof value,kind,c->value,c->has_band?c->band:-1,c->limit_ok?c->limit:NAN);
            lab_open(t,(LabNodeSpec){.id="big",.idx=(unsigned)i,.axis=LAB_LAY_ROW,.gap=6,.pad_t=4,.cross=LAB_CROSS_END});
            lab_leaf(t,(LabNodeSpec){.text=value,.ts={.size=d->t_title,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->hint_strong,.min_chars=4}});
            const char *what=kind==LAB_FQ_STRESS?"stress":kind==LAB_FQ_DISPLACEMENT?"displacement":kind==LAB_FQ_MASS?"mass":kind==LAB_FQ_FREQUENCY?"frequency":"";
            if(*what)lab_leaf(t,(LabNodeSpec){.text=what,.pad_b=3,.ts={.size=d->t_caption-1,.color=k->muted,.min_chars=4}});lab_close(t);
            size_t m=0;line[0]=0;if(c->limit_ok){lab_ui_number(limit,sizeof limit,kind,c->limit,-1);m+=(size_t)snprintf(line+m,sizeof line-m,"limit %s",limit);}
            if(c->margin_ok){lab_ui_number_against(margin,sizeof margin,c->margin_difference?kind:LAB_FQ_FACTOR,c->margin,-1,c->margin_difference?0:1);m+=(size_t)snprintf(line+m,sizeof line-m,c->margin_difference?"%smargin %s":"%smargin %s×",m?" · ":"",margin);}
            const LabVerificationDefinition *ev=lab_verification_study(p,c->evidence);
            if(c->levels&&ev&&!ev->domain&&!ev->kind&&(ev->metric==0||ev->metric==1)&&m<sizeof line){
                char size[48];lab_ui_number(size,sizeof size,LAB_FQ_LENGTH,ev->initial/pow(ev->ratio,c->levels-1),-1);
                snprintf(line+m,sizeof line-m,"%s%s · %u levels · target %s",m?" · ":"",ev->metric?"peak stress":"nodal max",c->levels,size);
            }else if(c->levels&&m<sizeof line)snprintf(line+m,sizeof line-m,"%schecked: %u levels",m?" · ":"",c->levels);
            if(line[0])lab_leaf(t,(LabNodeSpec){.id="why",.idx=(unsigned)i,.text=line,.ts={.size=d->t_caption-1,.color=k->muted,.overflow=LAB_TEXT_WRAP}});}
        if(o->verdict==LAB_VERDICT_UNDETERMINED||o->verdict==LAB_VERDICT_NOT_EVALUATED){const char *why=c&&c->why_text[0]?c->why_text:c?lab_why_name(c->why):"nothing to judge yet";
            lab_leaf(t,(LabNodeSpec){.id="undetermined",.idx=(unsigned)i,.text=why,.ts={.size=d->t_caption-1,.color=k->muted,.overflow=LAB_TEXT_WRAP,.max_lines=4}});}
        n++;
    }
    if(r->field==0&&r->legend.valid&&r->legend.clipped){   /* the true peak of the field on show, whatever the scale of its colours */
        char peak[48],at[48],line[160];lab_ui_number(peak,sizeof peak,r->legend.kind,r->legend.peak,-1);lab_ui_number(at,sizeof at,r->legend.kind,r->legend.hi,-1);
        snprintf(line,sizeof line,"field peak %s",peak);(void)at;
        lab_leaf(t,(LabNodeSpec){.id="field-peak",.text=line,.pad_t=6,.ts={.size=d->t_caption-1,.color=k->muted,.overflow=LAB_TEXT_WRAP}});
    }
    lab_close(t);lab_layer_end(t);
}
static void draw_ramp(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)t;LabApp *a=user;struct LabReadableUi *r=R(a);const LabSimpleStyle *k=lab_simple_style();LabRect box=lab_node_box(n);float bw=12,bx=box.x+box.w-bw,top=box.y+8,h=box.h-16;
    const unsigned steps=64;lab_result_view_set_ramp(1);for(unsigned i=0;i<steps;i++){float y0=top+h*i/steps;lab_rect(c,(LabRect){bx,y0,bw,h/steps+.6f},lab_result_view_color(1-(double)i/(steps-1)));}lab_result_view_set_ramp(0);
    lab_round_rect(c,(LabRect){bx-1,top-1,bw+2,4},2,k->scene);lab_round_rect(c,(LabRect){bx-1,top+h-3,bw+2,4},2,k->scene);   /* rounded ends */
    char hi[56],lo[48];lab_ui_number(hi,sizeof hi,r->legend.kind,r->legend.hi,-1);lab_ui_number(lo,sizeof lo,r->legend.kind,r->legend.lo,-1);float size=fmaxf(13,lab_design()->t_caption-2);   /* measured at the size the canvas draws (13 at least) */
    if(r->legend.clipped){   /* the scale ends at the clip quantile: a cap in the top colour says that the values above it are drawn saturated */
        char at[48];snprintf(at,sizeof at,"%s",hi);snprintf(hi,sizeof hi,"≥ %s",at);lab_result_view_set_ramp(1);LabColor cap=lab_result_view_color(1);lab_result_view_set_ramp(0);
        for(float k2=0;k2<6;k2+=.5f){float half=(bw*.5f)*(k2/6);lab_rect(c,(LabRect){bx+bw*.5f-half,top-7+k2,2*half,.5f},cap);}
    }
    float wh=lab_font_width(LAB_FONT_UI,hi,size),wl=lab_font_width(LAB_FONT_UI,lo,size);lab_text_size(c,bx-10-wh,top-size*.5f,hi,k->legend_text,size,LAB_FONT_UI);lab_text_size(c,bx-10-wl,top+h-size*.6f,lo,k->legend_text,size,LAB_FONT_UI);
}
/* "scale to 98th pct · peak 1.273 GPa": what the clipped scale leaves out, under the legend (the peak is also the label on the part and a line of the card) */
static void legend_note(LabApp *a,LabRect ramp){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();if(!r->legend.clipped)return;
    char pct[16],peak[48],first[40],second[64];snprintf(pct,sizeof pct,"%.0f",r->legend.clip*100);lab_ui_number(peak,sizeof peak,r->legend.kind,r->legend.peak,-1);
    snprintf(first,sizeof first,"scale to %sth pct",pct);snprintf(second,sizeof second,"peak %s",peak);float size=fmaxf(11,lab_design()->t_caption-2),w=170;
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=(LabRect){ramp.x+ramp.w-w,ramp.y+ramp.h+6,w,10},.id="legend-note",.w=px(w)});
    lab_open(t,(LabNodeSpec){.id="legend-note",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.gap=1,.cross=LAB_CROSS_END,.tooltip="The colours end at the 98th percentile of the element values so that one sharp corner does not turn the rest into one colour; the values above it are drawn in the top colour. The data are unchanged."});
    lab_leaf(t,(LabNodeSpec){.id="clip-scale",.text=first,.ts={.size=size,.color=k->legend_text,.align=LAB_TEXT_RIGHT,.min_chars=6}});
    lab_leaf(t,(LabNodeSpec){.id="clip-peak",.text=second,.ts={.size=size,.weight=LAB_WEIGHT_MEDIUM,.color=k->legend_text,.align=LAB_TEXT_RIGHT,.min_chars=6}});
    lab_close(t);lab_layer_end(t);
}
static void legend(LabApp *a,LabRect view){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;if(!r->legend.valid)return;float h=fminf(244,view.h*.36f),w=96,top=view.y+view.h*.5f-h*.5f+40;
    /* under the card of verdicts (its bottom in the last frame), with room for the top label; shorter when the window is low */
    if(r->card_bottom>0)top=fmaxf(top,r->card_bottom+34);
    float limit=view.y+view.h-60-(r->legend.clipped?40:0);if(top+h>limit)h=fmaxf(72,limit-top);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=(LabRect){view.x+view.w-w-22,top,w,h},.id="legend",.w=px(w),.h=px(h)});
    lab_leaf(t,(LabNodeSpec){.id="ramp",.w=LAB_FILL,.h=LAB_FILL,.draw=draw_ramp,.user=a,.flags=LAB_NODE_DECORATION,.label="Legend"});
    lab_layer_end(t);
    legend_note(a,(LabRect){view.x+view.w-w-22,top,w,h});
}
static void link(LabTree *t,const char *id,unsigned idx,const char *words,bool on){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_leaf(t,(LabNodeSpec){.id=id,.idx=idx,.text=words,.padx=3,.flags=LAB_NODE_INTERACTIVE,.fill_hover=lab_simple_mix(k->scene,k->info,.10f),.radius=4,.ts={.size=d->t_caption-1,.weight=on?LAB_WEIGHT_MEDIUM:LAB_WEIGHT_REGULAR,.color=on?k->hint_strong:k->info,.min_chars=4},.label=words});
}
/* The line at the bottom of the scene: the face the scene waits for, else a sentence for something the person did not see happen (an agent's change applied, undo, a
   refusal), on show for SAID_SECONDS and then fading; nothing otherwise (routine edits are seen where they are made). */
void lab_readable_bottom_line(LabApp *a,char *out,size_t cap,LabColor *color){
    struct LabReadableUi *r=R(a);const LabSimpleStyle *k=lab_simple_style();double age=lab_monotonic_seconds()-r->said_at;out[0]=0;*color=k->stat;
    if(r->picking){snprintf(out,cap,"%s",r->pick_hint);*color=k->select;return;}
    double life=r->said_error||r->said_warn?SAID_ERROR_SECONDS:SAID_SECONDS;
    if(lab_readable_sketching(a)&&!(r->said[0]&&age<life)){bool bad;if(lab_readable_sketch_note(a,out,cap,&bad))*color=bad?k->warn:!strncmp(out,"✓",3)?k->ok:k->hint;return;}   /* step 4e: whether the profile is closed, in the words of lab_profile_extract */
    if(r->said[0]&&age<life+SAID_FADE){snprintf(out,cap,"%s",r->said);LabColor c=r->said_error?k->error:r->said_warn?k->warn:k->hint;if(age>life)c.a*=(float)fmax(0,1-(age-life)/SAID_FADE);*color=c;}
}
static void bottom_line(LabApp *a,LabRect view){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    bool result=shown_result(a)&&!r->picking;char said[200];LabColor said_color;if(!result){lab_readable_bottom_line(a,said,sizeof said,&said_color);if(!said[0])return;}
    float w=fmaxf(120,view.w-32);
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=(LabRect){view.x+16,view.y+view.h-36,w,24},.id="scene-line",.w=LAB_FIT_MAX(w)});
    lab_open(t,(LabNodeSpec){.id="scene-line",.axis=LAB_LAY_ROW,.h=px(24),.gap=2,.cross=LAB_CROSS_CENTER});
    if(result){
        char s[80];if(r->field==1&&r->legend.exaggeration>0){char x[24];lab_ui_number(x,sizeof x,LAB_FQ_FACTOR,r->legend.exaggeration,.1*r->legend.exaggeration);snprintf(s,sizeof s,"Showing deformation ×%s · also:",x);}else snprintf(s,sizeof s,"Showing %s · also:",field_name(r->field));lab_leaf(t,(LabNodeSpec){.id="line-text",.text=s,.pad_r=2,.ts={.size=d->t_caption-1,.color=k->stat,.min_chars=6}});
        const LabStructuralResult *res=shown_result(a);bool solid=res&&!res->mode_count;
        if(r->field!=0&&solid)link(t,"field",0,"stress",false);
        if(r->field!=1){char def[48]="deformation";if(r->legend.exaggeration>0&&r->field==1){char x[24];lab_ui_number(x,sizeof x,LAB_FQ_FACTOR,r->legend.exaggeration,.1*r->legend.exaggeration);snprintf(def,sizeof def,"deformation ×%s",x);}link(t,"field",1,def,false);}
        lab_leaf(t,(LabNodeSpec){.id="dot",.text="·",.padx=2,.ts={.size=d->t_caption-1,.color=k->stat}});
        link(t,"field",2,"the model",false);
    }else{const char *words=said;
        if(!strncmp(said,"\xe2\x9c\x93 ",4)){words=said+4;lab_leaf(t,(LabNodeSpec){.id="line-glyph",.icon=LAB_ICON_CHECK,.icon_size=14,.pad_r=3,.ts={.color=said_color}});}   /* "✓ Closed profile": the check of the icon set */
        lab_leaf(t,(LabNodeSpec){.id="line-text",.text=words,.ts={.size=d->t_caption-1,.weight=r->picking?LAB_WEIGHT_MEDIUM:LAB_WEIGHT_REGULAR,.color=said_color,.min_chars=8}});}
    lab_close(t);lab_layer_end(t);
}
/* ---------- the view cube, at the top right of the scene (where 3D tools keep it): the six sides of the model, turned as the camera turns. ui6 (the owner's review): a drag on it orbits
   the camera freely (the cube turns with it); a click looks from the face, the edge or the corner under the pointer, with a short eased turn; a second click there at once, or the home
   button under it, goes back to the iso view; ▾ lists the views. Nothing locks: the scene orbits, pans and zooms after a snap as before. ---------- */
static const struct { double nx,ny,nz;unsigned view;const char *word,*name; } cube_sides[6]={{0,-1,0,0,"Front","front"},{0,1,0,1,"Back","back"},{-1,0,0,2,"Left","left"},{1,0,0,3,"Right","right"},{0,0,1,4,"Top","top"},{0,0,-1,5,"Bottom","bottom"}};
static void cube_basis(const LabCamera *c,LabVec3 *right,LabVec3 *up,LabVec3 *toward){   /* the camera's axes as the renderer makes them; toward: from the model to the eye */
    LabVec3 e=lab_vec(cos(c->yaw)*cos(c->pitch),sin(c->yaw)*cos(c->pitch),sin(c->pitch)),f=lab_mul(e,-1);*right=lab_normalize(lab_cross(f,lab_vec(0,0,1)));*up=lab_cross(*right,f);*toward=e;
}
static int cube_face_at(const struct LabReadableUi *r,float x,float y){
    int best=-1;
    for(int i=0;i<6;i++){const LabCubeFace *f=&r->cube[i];if(!f->visible)continue;float sign=0;bool in=true;
        for(unsigned k=0;k<4&&in;k++){unsigned j=(k+1)%4;float cr=(f->x[j]-f->x[k])*(y-f->y[k])-(f->y[j]-f->y[k])*(x-f->x[k]);if(fabsf(cr)<1e-4f)continue;if(sign==0)sign=cr;else if((cr>0)!=(sign>0))in=false;}
        if(in&&(best<0||f->facing>r->cube[best].facing))best=i;}
    return best;
}
/* Where a point of the screen is in the square of a face, and what a click there looks along: the face, the band of an edge along one side, or a corner (two bands). */
static bool face_coords(const LabCubeFace *f,float x,float y,float *su,float *sv){
    float det=f->ux*f->vy-f->uy*f->vx;if(fabsf(det)<1e-6f)return false;float dx=x-f->ox,dy=y-f->oy;*su=(dx*f->vy-dy*f->vx)/det;*sv=(f->ux*dy-f->uy*dx)/det;return true;
}
static void face_dir(const LabCubeFace *f,float su,float sv,int dir[3]){
    for(int k=0;k<3;k++)dir[k]=f->n[k];
    if(fabsf(su)>CUBE_EDGE)for(int k=0;k<3;k++)dir[k]+=su>0?f->ax_u[k]:-f->ax_u[k];
    if(fabsf(sv)>CUBE_EDGE)for(int k=0;k<3;k++)dir[k]+=sv>0?f->ax_v[k]:-f->ax_v[k];
}
static bool cube_target(const struct LabReadableUi *r,float x,float y,int dir[3]){
    int i=cube_face_at(r,x,y);float su,sv;if(i<0||!face_coords(&r->cube[i],x,y,&su,&sv))return false;face_dir(&r->cube[i],su,sv,dir);return true;
}
bool lab_readable_cube_target(LabApp *a,float x,float y,int dir[3]){return cube_target(R(a),x,y,dir);}
/* The words of a direction: "Top", "Top front", "Top front right" (the tooltip). */
static void dir_words(const int d[3],char *out,size_t cap){
    const char *z=d[2]>0?"Top":d[2]<0?"Bottom":"",*y=d[1]<0?"front":d[1]>0?"back":"",*x=d[0]>0?"right":d[0]<0?"left":"";char w[48];snprintf(w,sizeof w,"%s%s%s%s%s",z,*z&&*y?" ":"",y,(*z||*y)&&*x?" ":"",x);
    if(w[0]>='a'&&w[0]<='z')w[0]=(char)(w[0]-'a'+'A');snprintf(out,cap,"%s",w);
}
/* The part of a face that a direction stands for, as a quadrilateral on the screen (for the hover); false when the face is not part of it. */
static bool dir_region(const LabCubeFace *f,const int d[3],float qx[4],float qy[4]){
    for(int k=0;k<3;k++)if(f->n[k]&&d[k]!=f->n[k])return false;
    int cu=0,cv=0;for(int k=0;k<3;k++){cu+=d[k]*f->ax_u[k];cv+=d[k]*f->ax_v[k];}
    float u0=cu>0?CUBE_EDGE:cu<0?-1:-CUBE_EDGE,u1=cu>0?1:cu<0?-CUBE_EDGE:CUBE_EDGE,v0=cv>0?CUBE_EDGE:cv<0?-1:-CUBE_EDGE,v1=cv>0?1:cv<0?-CUBE_EDGE:CUBE_EDGE;
    const float su[4]={u0,u1,u1,u0},sv[4]={v0,v0,v1,v1};for(int q=0;q<4;q++){qx[q]=f->ox+su[q]*f->ux+sv[q]*f->vx;qy[q]=f->oy+su[q]*f->uy+sv[q]*f->vy;}
    return true;
}
static void fill_quad(LabCanvas *c,const float *x,const float *y,LabColor color){   /* a convex quadrilateral, span by span */
    float y0=fminf(fminf(y[0],y[1]),fminf(y[2],y[3])),y1=fmaxf(fmaxf(y[0],y[1]),fmaxf(y[2],y[3])),step=c->scale>1?.5f:1;
    for(float yy=y0;yy<y1;yy+=step){float sy=yy+step*.5f,lo=INFINITY,hi=-INFINITY;
        for(unsigned i=0;i<4;i++){unsigned j=(i+1)%4;if((sy<y[i])==(sy<y[j]))continue;float q=(sy-y[i])/(y[j]-y[i]),xx=x[i]+(x[j]-x[i])*q;lo=fminf(lo,xx);hi=fmaxf(hi,xx);}
        if(hi>lo)lab_rect(c,(LabRect){lo,yy,hi-lo,step},color);}
}
static float span_at(const LabCubeFace *f,float y){   /* the width of a side along the row of pixels at y */
    float lo=INFINITY,hi=-INFINITY;for(unsigned i=0;i<4;i++){unsigned j=(i+1)%4;if((y<f->y[i])==(y<f->y[j]))continue;float q=(y-f->y[i])/(f->y[j]-f->y[i]),x=f->x[i]+(f->x[j]-f->x[i])*q;lo=fminf(lo,x);hi=fmaxf(hi,x);}
    return hi>lo?hi-lo:0;
}
static void draw_cube(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    LabApp *a=user;struct LabReadableUi *r=R(a);const LabSimpleStyle *k=lab_simple_style();bool dark=lab_design()->dark;LabRect b=lab_node_box(n);
    float cx=b.x+b.w*.5f,cy=b.y+b.h*.5f,s=(fminf(b.w,b.h)*.5f-4)/1.7320508f;LabVec3 right,up,toward;cube_basis(&a->camera,&right,&up,&toward);
    for(unsigned i=0;i<6;i++){LabCubeFace *f=&r->cube[i];LabVec3 nn=lab_vec(cube_sides[i].nx,cube_sides[i].ny,cube_sides[i].nz);
        LabVec3 u=fabs(nn.x)>.5?lab_vec(0,1,0):lab_vec(1,0,0),v=fabs(nn.z)>.5?lab_vec(0,1,0):lab_vec(0,0,1);static const double su[4]={-1,1,1,-1},sv[4]={-1,-1,1,1};
        f->view=cube_sides[i].view;f->facing=(float)lab_dot(nn,toward);f->visible=f->facing>.02f;
        f->ox=cx+s*(float)lab_dot(nn,right);f->oy=cy-s*(float)lab_dot(nn,up);f->ux=s*(float)lab_dot(u,right);f->uy=-s*(float)lab_dot(u,up);f->vx=s*(float)lab_dot(v,right);f->vy=-s*(float)lab_dot(v,up);
        f->n[0]=(signed char)nn.x;f->n[1]=(signed char)nn.y;f->n[2]=(signed char)nn.z;f->ax_u[0]=(signed char)u.x;f->ax_u[1]=(signed char)u.y;f->ax_u[2]=(signed char)u.z;f->ax_v[0]=(signed char)v.x;f->ax_v[1]=(signed char)v.y;f->ax_v[2]=(signed char)v.z;
        for(unsigned q=0;q<4;q++){LabVec3 p=lab_add(nn,lab_add(lab_mul(u,su[q]),lab_mul(v,sv[q])));f->x[q]=cx+s*(float)lab_dot(p,right);f->y[q]=cy-s*(float)lab_dot(p,up);}}
    int hover[3];bool hot=lab_hot(t,lab_node_id(n))&&!r->cube_dragged&&cube_target(r,a->ui.mouse_x,a->ui.mouse_y,hover);
    for(unsigned i=0;i<6;i++){const LabCubeFace *f=&r->cube[i];if(!f->visible)continue;   /* the sides that face the eye never overlap: no order needed */
        LabColor fill=lab_simple_mix(k->card,k->muted,(dark?.10f:.10f)+(1-f->facing)*(dark?.34f:.30f));
        if(f->facing>.999f)fill=lab_simple_mix(fill,k->info,dark?.22f:.10f);   /* looking straight at this side */
        fill_quad(c,f->x,f->y,fill);
        float qx[4],qy[4];if(hot&&dir_region(f,hover,qx,qy))fill_quad(c,qx,qy,lab_simple_mix(fill,k->info,dark?.40f:.26f));}   /* the face, edge or corner a click would look from */
    LabColor edge=dark?lab_simple_mix(k->card,k->muted,.55f):lab_simple_mix(k->scene,k->edge,.70f);   /* lighter than the sides in the dark appearance */
    for(unsigned i=0;i<6;i++){const LabCubeFace *f=&r->cube[i];if(!f->visible)continue;for(unsigned q=0;q<4;q++)lab_line_2d(c,f->x[q],f->y[q],f->x[(q+1)%4],f->y[(q+1)%4],1,edge);}
    float size=fmaxf(13,lab_design()->t_caption-1);   /* the canvas draws no text under 13 points: the word is measured at the size it is drawn */
    for(unsigned i=0;i<6;i++){const LabCubeFace *f=&r->cube[i];if(!f->visible||f->facing<.3f)continue;
        float y0=fminf(fminf(f->y[0],f->y[1]),fminf(f->y[2],f->y[3])),y1=fmaxf(fmaxf(f->y[0],f->y[1]),fmaxf(f->y[2],f->y[3]));
        float w=lab_font_width_w(LAB_FONT_UI,cube_sides[i].word,size,LAB_WEIGHT_MEDIUM),mx=(f->x[0]+f->x[1]+f->x[2]+f->x[3])*.25f,my=(f->y[0]+f->y[1]+f->y[2]+f->y[3])*.25f;
        if(w>fminf(span_at(f,my-size*.4f),span_at(f,my+size*.4f))-6||size>(y1-y0)*.5f)continue;   /* the word fits the side, or is not written (the tooltip names it) */
        bool on=hot&&hover[0]==f->n[0]&&hover[1]==f->n[1]&&hover[2]==f->n[2];
        label_text(c,mx-w*.5f,my-size*.6f,cube_sides[i].word,on?k->info:k->hint,size,LAB_WEIGHT_MEDIUM);}
}
bool lab_readable_cube_point(LabApp *a,unsigned view,float *x,float *y){
    struct LabReadableUi *r=R(a);for(unsigned i=0;i<6;i++){const LabCubeFace *f=&r->cube[i];if(!f->visible||f->view!=view)continue;*x=f->ox;*y=f->oy;return true;}
    return false;
}
bool lab_readable_cube_point_dir(LabApp *a,const int d[3],float *x,float *y){   /* the middle of the region of that direction on the face that shows the most of it */
    struct LabReadableUi *r=R(a);float best=0;bool found=false;
    for(unsigned i=0;i<6;i++){const LabCubeFace *f=&r->cube[i];float qx[4],qy[4];if(!f->visible||!dir_region(f,d,qx,qy))continue;
        float area=fabsf((qx[2]-qx[0])*(qy[3]-qy[1])-(qx[3]-qx[1])*(qy[2]-qy[0]))*.5f;if(area<=best)continue;
        float mx=(qx[0]+qx[1]+qx[2]+qx[3])*.25f,my=(qy[0]+qy[1]+qy[2]+qy[3])*.25f;int got[3];if(!cube_target(r,mx,my,got)||got[0]!=d[0]||got[1]!=d[1]||got[2]!=d[2])continue;
        best=area;*x=mx;*y=my;found=true;}
    return found;
}
/* ---------- turning to a view: eased, and given up as soon as anything else moves the camera (a drag, the wheel, a pan) ---------- */
bool lab_readable_view_easing(const LabApp *a){return R(a)&&R(a)->view_easing;}
static void ease_from(LabApp *a,LabCamera from){   /* the camera is at its target: go there from `from` */
    struct LabReadableUi *r=R(a);r->view_to=a->camera;r->view_from=from;r->view_ease_at=lab_monotonic_seconds();r->view_easing=true;
    a->camera=from;a->camera.orthographic=r->view_to.orthographic;a->camera.free_ortho=r->view_to.free_ortho;r->view_last=a->camera;
}
static void view_tick(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r->view_easing)return;const LabCamera *c=&a->camera,*l=&r->view_last;
    if(c->yaw!=l->yaw||c->pitch!=l->pitch||c->distance!=l->distance||c->target.x!=l->target.x||c->target.y!=l->target.y||c->target.z!=l->target.z){r->view_easing=false;return;}   /* the person took the camera */
    double t=(lab_monotonic_seconds()-r->view_ease_at)/VIEW_EASE;
    if(t>=1){a->camera=r->view_to;r->view_easing=false;return;}
    double k=1-pow(1-t,3);LabCamera m=r->view_to;const LabCamera *f=&r->view_from,*to=&r->view_to;   /* ease-out: quick to start, settling at the end */
    m.yaw=f->yaw+remainder(to->yaw-f->yaw,2*LAB_PI)*k;m.pitch=f->pitch+(to->pitch-f->pitch)*k;m.target=lab_add(f->target,lab_mul(lab_sub(to->target,f->target),k));
    m.distance=f->distance*pow(to->distance/fmax(1e-12,f->distance),k);a->camera=m;r->view_last=m;
}
static void look_dir(LabApp *a,const int d[3]){   /* a face is its standard view; an edge or a corner looks along the diagonal */
    int axes=(d[0]!=0)+(d[1]!=0)+(d[2]!=0);if(!axes)return;
    if(axes==1){for(unsigned i=0;i<6;i++)if((int)cube_sides[i].nx==d[0]&&(int)cube_sides[i].ny==d[1]&&(int)cube_sides[i].nz==d[2]){lab_app_standard_view(a,cube_sides[i].view);return;}}
    double l=sqrt((double)(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]));
    a->camera.pitch=asin(d[2]/l);a->camera.yaw=d[0]||d[1]?atan2((double)d[1],(double)d[0]):-LAB_PI/2;a->camera.orthographic=true;a->camera.free_ortho=true;a->standard_view=7;   /* 7: not one of the named views */
}
void lab_readable_look_along(LabApp *a,const int d[3],bool ease){
    LabCamera from=a->camera;look_dir(a,d);lab_app_frame_selection(a,true);
    if(ease&&!lab_readable_sketching(a))ease_from(a,from);else R(a)->view_easing=false;
}
static void view_named(LabApp *a,unsigned view){LabCamera from=a->camera;if(view<7)lab_app_standard_view(a,view);lab_app_frame_selection(a,true);if(!lab_readable_sketching(a))ease_from(a,from);}
void lab_readable_view_home(LabApp *a){view_named(a,6);}
/* ---------- the press on the cube: the layout engine takes it on the press; what it becomes is decided by the moves and the release ---------- */
static void cube_release(LabApp *a,float x,float y,bool blur){
    struct LabReadableUi *r=R(a);r->cube_down=false;if(blur)return;
    if(!r->cube_dragged&&hypotf(x-r->cube_x,y-r->cube_y)>CUBE_DRAG){r->view_easing=false;lab_camera_orbit(&a->camera,x-r->cube_x,y-r->cube_y);a->standard_view=7;return;}   /* a drag that ended before a frame saw it */
    if(r->cube_dragged){r->cube_dragged=false;return;}
    double now=lab_monotonic_seconds();bool twice=now-r->cube_click_at<CUBE_DOUBLE&&hypotf(r->cube_x-r->cube_click_x,r->cube_y-r->cube_click_y)<=CUBE_DRAG;
    r->cube_click_at=twice?0:now;r->cube_click_x=r->cube_x;r->cube_click_y=r->cube_y;
    if(twice){lab_readable_view_home(a);return;}   /* a double click: home */
    int d[3];if(cube_target(r,r->cube_x,r->cube_y,d))lab_readable_look_along(a,d,true);
}
static void cube_press(LabApp *a){
    struct LabReadableUi *r=R(a);r->cube_down=true;r->cube_dragged=false;r->cube_x=r->cube_last_x=a->ui.click_x;r->cube_y=r->cube_last_y=a->ui.click_y;
    if(!a->ui.down){cube_release(a,a->ui.mouse_x,a->ui.mouse_y,false);return;}   /* released before this frame: a quick click */
    LabEvent move={.kind=LAB_EVENT_MOVE,.x=a->ui.mouse_x,.y=a->ui.mouse_y};lab_readable_cube_event(a,&move);   /* moved before this frame */
}
bool lab_readable_cube_event(LabApp *a,const LabEvent *e){
    struct LabReadableUi *r=R(a);if(!r||!r->cube_down)return false;
    if(e->kind==LAB_EVENT_MOVE){
        float dx=e->x-r->cube_last_x,dy=e->y-r->cube_last_y;
        if(!r->cube_dragged&&hypotf(e->x-r->cube_x,e->y-r->cube_y)>CUBE_DRAG){r->cube_dragged=true;dx=e->x-r->cube_x;dy=e->y-r->cube_y;}   /* the cube follows the pointer from the press */
        if(r->cube_dragged&&(dx||dy)){r->view_easing=false;lab_camera_orbit(&a->camera,dx,dy);a->camera.free_ortho=true;a->standard_view=7;}
        r->cube_last_x=e->x;r->cube_last_y=e->y;return true;}
    if((e->kind==LAB_EVENT_UP&&e->button==0)||e->kind==LAB_EVENT_BLUR){cube_release(a,e->x,e->y,e->kind==LAB_EVENT_BLUR);return true;}
    return false;
}
/* The home glyph under the cube: the house of the icon set, 12 points, in the colour of the hint. */
static void draw_home(LabTree *t,const LabLayNode *n,LabCanvas *c,void *user){
    (void)user;const LabSimpleStyle *k=lab_simple_style();LabRect b=lab_node_box(n);LabColor ink=lab_hot(t,lab_node_id(n))?k->info:k->hint;
    lab_icon(c,LAB_ICON_HOME,(LabRect){b.x+b.w*.5f-6,b.y+b.h*.5f-6,12,12},ink);
}
static void view_cube(LabApp *a,LabRect view){
    LabTree *t=a->tree;const LabSimpleStyle *k=lab_simple_style();float w=VIEW_CUBE,h=w+20;bool open=lab_ui_overlay_is_open(&a->ui,lab_id("views"));
    static char tip[96];int d[3];if(cube_target(R(a),a->ui.mouse_x,a->ui.mouse_y,d)){char words[48];dir_words(d,words,sizeof words);snprintf(tip,sizeof tip,"%s · drag to turn",words);}else snprintf(tip,sizeof tip,"View");   /* what is under the pointer, as drawn last */
    lab_layer_begin(t,(LabLayerSpec){.layer=LAB_LAYER_HUD,.place=LAB_PLACE_WINDOW,.anchor=(LabRect){view.x+view.w-w-12,view.y+10,w,h},.id="view-cube",.w=px(w),.h=px(h)});
    lab_open(t,(LabNodeSpec){.id="view-cube-column",.axis=LAB_LAY_COLUMN,.w=LAB_FILL,.h=LAB_FILL,.cross=LAB_CROSS_CENTER,.gap=0});
    lab_leaf(t,(LabNodeSpec){.id="view-cube",.w=px(w),.h=px(w),.draw=draw_cube,.user=a,.flags=LAB_NODE_INTERACTIVE,.label="View",.tooltip=tip});
    lab_open(t,(LabNodeSpec){.id="view-chips",.axis=LAB_LAY_ROW,.h=px(18),.gap=6,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.id="view-home",.w=px(34),.h=px(18),.draw=draw_home,.fill=k->scene,.fill_hover=lab_simple_mix(k->scene,k->info,.10f),.stroke=k->chip_border,.radius=9,.flags=LAB_NODE_INTERACTIVE,.label="Home view",.tooltip="Home view"});
    lab_open(t,(LabNodeSpec){.id="view-more",.axis=LAB_LAY_ROW,.w=px(34),.h=px(18),.main=LAB_MAIN_CENTER,.cross=LAB_CROSS_CENTER,.fill=open?lab_simple_mix(k->scene,k->info,.10f):k->scene,.fill_hover=lab_simple_mix(k->scene,k->info,.10f),.stroke=k->chip_border,.radius=9,
        .flags=LAB_NODE_INTERACTIVE|(open?LAB_NODE_SELECTED:0),.label="More views",.tooltip="Views"});
    lab_leaf(t,(LabNodeSpec){.icon=LAB_ICON_DOWN,.icon_size=12,.ts={.color=k->hint}});
    lab_close(t);lab_close(t);lab_close(t);lab_layer_end(t);
}
void lab_readable_scene_declare(LabApp *a,LabRect view){
    if(shown_result(a)&&!lab_readable_sketching(a)){result_card(a,view);legend(a,view);}
    bottom_line(a,view);view_cube(a,view);
}
void lab_readable_scene_after_run(LabApp *a){
    struct LabReadableUi *r=R(a);LabTree *t=a->tree;unsigned i;
    {LabRect card;r->card_bottom=lab_node_rect_named(t,"verdict-card",0,&card)?card.y+card.h:0;}   /* the legend stays under it in the next frame */
    if(lab_clicked_idx(t,"field",&i)){if(i==2)r->show_result=false;else r->field=i;}
    if(lab_clicked(t,"view-cube"))cube_press(a);   /* a drag orbits, a click snaps: decided by what follows the press */
    if(lab_clicked(t,"view-home"))lab_readable_view_home(a);
    if(lab_clicked(t,"view-more"))lab_ui_overlay_open(&a->ui,lab_id("views"),LAB_LAYER_POPOVER,false);
}

/* ---------- the card of an object (1_modello.png): the fields of its phrase, Details, All settings ---------- */
static unsigned size_field,pressure_field;
static void card_row(LabTree *t,const char *label,const char *value,unsigned idx){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id="card-row",.idx=idx,.axis=LAB_LAY_ROW,.h=px(28),.gap=12,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=d->t_caption,.color=k->hint_strong,.min_chars=4}});
    lab_leaf(t,(LabNodeSpec){.text=value,.w=LAB_FIT_MAX(170),.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->hint_strong,.align=LAB_TEXT_RIGHT,.min_chars=4}});
    lab_close(t);
}
static void card_choice(LabTree *t,const char *label,const char *id,const char *value,const char *tooltip,unsigned idx){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_open(t,(LabNodeSpec){.id="card-row",.idx=idx,.axis=LAB_LAY_ROW,.h=px(28),.gap=12,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=d->t_caption,.color=k->hint_strong,.min_chars=4}});
    lab_open(t,(LabNodeSpec){.id=id,.axis=LAB_LAY_ROW,.h=px(24),.padx=8,.gap=4,.cross=LAB_CROSS_CENTER,.fill_hover=lab_simple_mix(k->card,k->info,.10f),.radius=5,.flags=LAB_NODE_INTERACTIVE,.label=tooltip,.tooltip=tooltip,.w=LAB_FIT_MAX(190)});
    lab_leaf(t,(LabNodeSpec){.text=value,.ts={.size=d->t_caption,.weight=LAB_WEIGHT_SEMIBOLD,.color=k->info,.min_chars=4}});
    lab_close(t);lab_close(t);
}
/* The size field shows the value in the unit the text writes it in ("2 kN"); `factor` turns what is typed back into SI. */
static double size_factor;static char size_unit[16];
static void card_size(LabTree *t,const char *label,double si,LabReadableUnit kind,unsigned *field){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();char words[48];lab_quantity_format(si,kind,NULL,words,sizeof words);
    char *space=strchr(words,' ');double shown=space?strtod(words,NULL):si;snprintf(size_unit,sizeof size_unit,"%s",space?space+1:"");size_factor=space&&shown!=0?si/shown:1;if(!space)shown=si;
    lab_open(t,(LabNodeSpec){.id="card-row",.idx=90,.axis=LAB_LAY_ROW,.h=px(d->h_control),.gap=12,.cross=LAB_CROSS_CENTER});
    lab_leaf(t,(LabNodeSpec){.text=label,.w=LAB_GROW(1),.ts={.size=d->t_caption,.color=k->hint_strong,.min_chars=4}});
    *field=lab_kit_quantity(t,"card-size",0,&shown,size_unit,LAB_PX(112));
    lab_close(t);
}
static const char *direction_word(double x,double y,double z){
    double ax=fabs(x),ay=fabs(y),az=fabs(z);if(az>=ax&&az>=ay&&ax<1e-12*az&&ay<1e-12*az)return z<0?"down":"up";
    if(ax>=ay&&ax>=az&&ay<1e-12*ax&&az<1e-12*ax)return x<0?"along -x":"along +x";if(ay>=ax&&ay>=az&&ax<1e-12*ay&&az<1e-12*ay)return y<0?"along -y":"along +y";return "custom";
}
static void card_link(LabTree *t,const char *id,const char *words,const char *tooltip){
    const LabSimpleStyle *k=lab_simple_style();const LabDesign *d=lab_design();
    lab_leaf(t,(LabNodeSpec){.id=id,.text=words,.padx=6,.pady=4,.flags=LAB_NODE_INTERACTIVE,.fill_hover=lab_simple_mix(k->card,k->info,.10f),.radius=4,.tooltip=tooltip,.label=words,.ts={.size=d->t_caption,.weight=LAB_WEIGHT_MEDIUM,.color=k->info,.min_chars=6}});
}
static void card_buttons(LabApp *a,bool details){
    LabTree *t=a->overlay_tree;lab_kit_hairline(t,false);lab_open(t,(LabNodeSpec){.id="card-actions",.axis=LAB_LAY_ROW,.gap=6,.pad_t=2,.main=LAB_MAIN_END});
    if(details)card_link(t,"card-details","Details","Its other lines, in the text");
    card_link(t,"card-all","All settings","Every field, in the full form");
    lab_close(t);
}
void lab_readable_scene_overlays(LabApp *a){
    struct LabReadableUi *r=R(a);LabTree *t=a->overlay_tree;const LabProject *p=lab_project(a->editor);size_field=pressure_field=0;
    LabRect anchor;
    if(lab_node_rect_named(a->tree,"view-more",0,&anchor)&&lab_readable_pop_begin(a,"views",anchor,LAB_PLACE_BELOW,190)){
        lab_readable_pop_title(a,"VIEW");static const char *names[]={"Iso","Front","Back","Left","Right","Top","Bottom","Fit everything"};
        for(unsigned i=0;i<8;i++)lab_readable_menu_row(t,"view",i,names[i],"",LAB_ICON_NONE,true);lab_readable_pop_end(a);}
    LabSceneObject o=r->popover;if(o.kind==SEL_NONE||!lab_ui_overlay_is_open(&a->ui,lab_id("scene-object")))return;
    if(!lab_readable_pop_begin(a,"scene-object",r->popover_anchor,LAB_PLACE_RIGHT,260))return;
    char text[160];
    if(o.kind==SEL_LOAD&&(size_t)o.index<lab_structural_load_count(p)){
        const LabStructuralLoad *l=lab_structural_load_at(p,(size_t)o.index);char title[32];snprintf(title,sizeof title,"%s",load_kind_word(l->type));for(char *c=title;*c;c++)*c=(char)toupper((unsigned char)*c);lab_readable_pop_title(a,title);
        double m=sqrt(l->x*l->x+l->y*l->y+l->z*l->z);
        if(l->type==2)card_size(t,"Size",l->pressure,LAB_RU_PRESSURE,&pressure_field);
        else if(l->type==0||l->type==6)card_size(t,"Size",m,LAB_RU_FORCE,&size_field);
        else{load_words(l,text,sizeof text);card_row(t,"Size",text,1);}
        if(l->type!=2)card_choice(t,"Direction","card-direction",direction_word(l->x,l->y,l->z),"Turn the direction: down, up, along an axis",2);
        char where[120]="the whole region";if(l->selector==0)face_words(a,load_part(p,l),l->generator,l->role,l->element,l->side,where,sizeof where);else if(l->selector==1)snprintf(where,sizeof where,"a plane");else if(l->selector>=3)snprintf(where,sizeof where,"a point");
        card_choice(t,"Where","card-where",where,"Click a face of the part to move it there",3);
        card_buttons(a,true);
    }else if(o.kind==SEL_SUPPORT&&(size_t)o.index<lab_structural_bc_count(p)){
        const LabStructuralBC *b=lab_structural_bc_at(p,(size_t)o.index);lab_readable_pop_title(a,"SUPPORT");support_words(b,text,sizeof text);
        card_choice(t,"Holds","card-kind",text,"fixed (x y z) or clamped (also the rotations)",1);
        char where[120]="the whole region";if(b->selector==0)face_words(a,bc_part(p,b),b->generator,b->role,b->element,b->side,where,sizeof where);else if(b->selector==1)snprintf(where,sizeof where,"a plane");else if(b->selector>=3)snprintf(where,sizeof where,"a point");
        card_choice(t,"Where","card-where",where,"Click a face of the part to move it there",2);
        card_buttons(a,true);
    }else if(o.kind==SEL_REGION||o.kind==SEL_PART){
        LabId part=o.id;const LabStructuralRegion *reg=NULL;if(o.kind==SEL_REGION&&(size_t)o.index<lab_structural_region_count(p)){reg=lab_structural_region_at(p,(size_t)o.index);part=reg->part;}
        const LabEntity *e=lab_entity(p,part);lab_readable_pop_title(a,"PART");card_row(t,"Name",e?e->name:"",1);
        if(reg){const LabStructuralMaterial *sm=smaterial_by_id(p,reg->material);const LabMaterial *m=sm?material_by_id(p,sm->material):NULL;card_choice(t,"Material","card-material",m?m->name:"none","Use the next material of the model",2);}
        LabMeasurements ms;if(!lab_cad_measure(a->cad,part,&ms).code&&ms.bodies){char vol[48];lab_readable_display_quantity(ms.volume,LAB_RU_VOLUME,vol,sizeof vol);card_row(t,"Volume",vol,3);}
        LabId sketch=r->card_face.part==part?lab_readable_sketch_of_face(a,&r->card_face):0;const LabFeature *sf=sketch?lab_feature(p,sketch):NULL;
        if(sf){char words[120];snprintf(words,sizeof words,"%.60s ✎",sf->name);card_choice(t,"Sketch","card-sketch",words,"Edit the sketch this face was made from, in the scene",4);}
        card_buttons(a,false);
    }
    lab_readable_pop_end(a);
}
/* An edit in the card is seen at once (the card, the arrow, the line of the text): only a refusal is said. */
static void apply_load(LabApp *a,LabStructuralLoad l){LabResult res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=l.id,.structural_load=l});if(res.code)lab_readable_say(a,res.message,true);}
void lab_readable_scene_overlays_after(LabApp *a){
    struct LabReadableUi *r=R(a);LabTree *t=a->overlay_tree;const LabProject *p=lab_project(a->editor);unsigned i;LabSceneObject o=r->popover;double v;
    if(lab_clicked_idx(t,"view",&i)&&i<8){lab_ui_overlay_close(&a->ui,lab_id("views"));static const unsigned views[8]={6,0,1,2,3,4,5,7};view_named(a,views[i]);}   /* 7: Fit everything, the view kept */
    if(o.kind==SEL_NONE)return;
    if(o.kind==SEL_LOAD&&(size_t)o.index<lab_structural_load_count(p)){
        LabStructuralLoad l=*lab_structural_load_at(p,(size_t)o.index);double m=sqrt(l.x*l.x+l.y*l.y+l.z*l.z);
        if(size_field&&lab_quantity_result(t,size_field,&v)){v*=size_factor;if(v>0&&isfinite(v)){if(m>0){l.x*=v/m;l.y*=v/m;l.z*=v/m;}else l.z=-v;apply_load(a,l);}else lab_readable_say(a,"The size must be a positive force",true);}
        if(pressure_field&&lab_quantity_result(t,pressure_field,&v)){v*=size_factor;if(isfinite(v)){l.pressure=v;apply_load(a,l);}}
        if(lab_clicked(t,"card-direction")){static const double dirs[6][3]={{0,0,-1},{0,0,1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}};unsigned cur=0;const char *w=direction_word(l.x,l.y,l.z);static const char *names[6]={"down","up","along +x","along -x","along +y","along -y"};
            for(unsigned k=0;k<6;k++)if(!strcmp(w,names[k]))cur=k+1;unsigned next=cur%6;if(!(m>0))m=1000;l.x=dirs[next][0]*m;l.y=dirs[next][1]*m;l.z=dirs[next][2]*m;apply_load(a,l);}
    }
    if(o.kind==SEL_SUPPORT&&(size_t)o.index<lab_structural_bc_count(p)&&lab_clicked(t,"card-kind")){LabStructuralBC b=*lab_structural_bc_at(p,(size_t)o.index);b.mask=b.mask==63?7:63;LabResult res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.id=b.id,.structural_bc=b});if(res.code)lab_readable_say(a,res.message,true);}
    if(o.kind==SEL_REGION&&(size_t)o.index<lab_structural_region_count(p)&&lab_clicked(t,"card-material")&&smaterial_count(p)){
        LabStructuralRegion reg=*lab_structural_region_at(p,(size_t)o.index);size_t n=smaterial_count(p),cur=0;for(size_t k=0;k<n;k++)if(smaterial_at(p,k)->id==reg.material)cur=k+1;reg.material=smaterial_at(p,cur%n)->id;
        LabResult res=lab_apply(a->editor,&(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.id=reg.id,.structural_region=reg});if(res.code)lab_readable_say(a,res.message,true);}
    if(lab_clicked(t,"card-sketch")){LabId sketch=lab_readable_sketch_of_face(a,&r->card_face);lab_ui_overlay_close(&a->ui,lab_id("scene-object"));if(sketch)lab_readable_sketch_begin(a,sketch);return;}
    if(lab_clicked(t,"card-where")){lab_ui_overlay_close(&a->ui,lab_id("scene-object"));r->picking=true;r->pick=o;snprintf(r->pick_hint,sizeof r->pick_hint,"Click the face for the %s · Esc keeps it where it is",o.kind==SEL_SUPPORT?"support":"load");}
    if(lab_clicked(t,"card-details")){lab_ui_overlay_close(&a->ui,lab_id("scene-object"));long line=lab_readable_line_of(a,record_of(o.kind),o.index);if(line>=0){lab_textpane_set_fold(r->model,(size_t)line,true);lab_readable_reveal_line(a,(size_t)line);lab_textpane_focus(r->model,&a->ui);}}
    if(lab_clicked(t,"card-all")){lab_ui_overlay_close(&a->ui,lab_id("scene-object"));lab_readable_apply_now(a);
        if(o.kind==SEL_PART||o.kind==SEL_REGION){lab_app_open_section(a,LAB_SECTION_SHAPE);a->selected_feature=0;lab_model_show_details(a,a->selected!=0);}
        else{LabId s=study_of(p,o);lab_app_open_chapter(a,LAB_CHAPTER_STUDY);if(s)lab_study_select(a,s);}}
}
void lab_readable_scene_start_pick(LabApp *a,LabSceneObject o,const char *hint){struct LabReadableUi *r=R(a);r->picking=true;r->pick=o;snprintf(r->pick_hint,sizeof r->pick_hint,"%s",hint);}

/* Tests: the card of an object, the result of a study on show. */
void lab_readable_scene_open_card(LabApp *a,LabSceneObject o,float x,float y){select_object(a,o,false);open_card(a,o,x,y);}
void lab_readable_restore_result(LabApp *a){struct LabReadableUi *r=R(a);if(r){r->show_result=false;r->restore_result=true;}}
void lab_readable_show_result(LabApp *a,LabId study,unsigned field){struct LabReadableUi *r=R(a);r->result_study=study;r->show_result=study!=0;r->field=field;}
