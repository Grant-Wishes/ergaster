#include "lab/render.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
typedef struct {LabVec3 a,b,n,other;bool paired;} Edge;
typedef struct {uint64_t hash;Edge *edges;size_t count;} EdgeSet;
struct LabEdgeCache {EdgeSet sets[32];unsigned next;};
static int point_compare(LabVec3 a,LabVec3 b){if(a.x!=b.x)return a.x<b.x?-1:1;if(a.y!=b.y)return a.y<b.y?-1:1;return (a.z>b.z)-(a.z<b.z);}
static int edge_compare(const void *a,const void *b){const Edge *x=a,*y=b;int c=point_compare(x->a,y->a);return c?c:point_compare(x->b,y->b);}
static uint64_t fingerprint(const LabCadMesh *m){uint64_t h=1469598103934665603ULL;for(size_t i=0;i<m->count;i++){LabVec3 points[]={m->triangles[i].a,m->triangles[i].b,m->triangles[i].c};const unsigned char *p=(const unsigned char *)points;for(size_t j=0;j<sizeof points;j++){h^=p[j];h*=1099511628211ULL;}}return h;}
void lab_edges_destroy(LabCanvas *c){if(!c->edges)return;for(unsigned i=0;i<32;i++)free(c->edges->sets[i].edges);free(c->edges);c->edges=NULL;}
static LabVec3 normal_matrix(LabMatrix m,LabVec3 n){
    LabVec3 o=lab_matrix_point(m,lab_vec(0,0,0)),x=lab_sub(lab_matrix_point(m,lab_vec(1,0,0)),o),y=lab_sub(lab_matrix_point(m,lab_vec(0,1,0)),o),z=lab_sub(lab_matrix_point(m,lab_vec(0,0,1)),o);
    return lab_normalize(lab_add(lab_add(lab_mul(lab_cross(y,z),n.x),lab_mul(lab_cross(z,x),n.y)),lab_mul(lab_cross(x,y),n.z)));
}
void lab_render_edges(LabCanvas *c,const LabCamera *cam,LabRect vp,const LabCadMesh *m,LabMatrix matrix,LabColor color,float width){
    if(!m||!m->count||m->count>200000)return;
    if(!c->edges)c->edges=calloc(1,sizeof *c->edges);
    if(!c->edges)return;
    uint64_t hash=fingerprint(m);EdgeSet *set=NULL;for(unsigned i=0;i<32;i++)if(c->edges->sets[i].hash==hash){set=&c->edges->sets[i];break;}
    if(!set){set=&c->edges->sets[c->edges->next++%32];free(set->edges);*set=(EdgeSet){0};Edge *edges=calloc(m->count*3,sizeof *edges);if(!edges)return;
        for(size_t i=0;i<m->count;i++){LabVec3 v[]={m->triangles[i].a,m->triangles[i].b,m->triangles[i].c};LabVec3 normal=lab_normalize(lab_cross(lab_sub(v[1],v[0]),lab_sub(v[2],v[0])));
            for(unsigned k=0;k<3;k++){LabVec3 a=v[k],b=v[(k+1)%3];if(point_compare(a,b)>0){LabVec3 t=a;a=b;b=t;}edges[i*3+k]=(Edge){.a=a,.b=b,.n=normal};}}
        qsort(edges,m->count*3,sizeof *edges,edge_compare);size_t count=0;
        for(size_t i=0;i<m->count*3;){Edge e=edges[i++];while(i<m->count*3&&!edge_compare(&e,edges+i)){e.paired=true;e.other=edges[i++].n;}edges[count++]=e;}
        *set=(EdgeSet){hash,edges,count};
    }
    LabVec3 eye,ray;lab_camera_ray(cam,vp,vp.x+vp.w*.5,vp.y+vp.h*.5,&eye,&ray);
    for(size_t i=0;i<set->count;i++){const Edge *e=&set->edges[i];LabVec3 n=normal_matrix(matrix,e->n),other=normal_matrix(matrix,e->other);bool silhouette=lab_dot(n,ray)*lab_dot(other,ray)<0;
        if(!e->paired||lab_dot(e->n,e->other)<.94||silhouette)lab_render_line(c,cam,vp,lab_matrix_point(matrix,e->a),lab_matrix_point(matrix,e->b),color,width);
    }
}
