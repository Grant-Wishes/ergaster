#include "lab/broadphase.h"
#include "internal.h"
#include <stdlib.h>
#include <math.h>
typedef struct  {
    LabId id;
    LabAabb bounds;
}
Proxy;
struct LabBroadphase  {
    Proxy *proxies;
    size_t *order,capacity,count;
    bool dirty;
};
static bool valid(LabAabb a) {
    return isfinite(a.minimum.x)&&isfinite(a.minimum.y)&&isfinite(a.minimum.z)&&isfinite(a.maximum.x)&&isfinite(a.maximum.y)&&isfinite(a.maximum.z)&&a.minimum.x<=a.maximum.x&&a.minimum.y<=a.maximum.y&&a.minimum.z<=a.maximum.z;
}
static bool overlap(LabAabb a,LabAabb b) {
    return a.minimum.x<=b.maximum.x&&a.maximum.x>=b.minimum.x&&a.minimum.y<=b.maximum.y&&a.maximum.y>=b.minimum.y&&a.minimum.z<=b.maximum.z&&a.maximum.z>=b.minimum.z;
}
LabBroadphase *lab_broadphase_create(size_t n) {
    if(!n||n>100000)return NULL;
    LabBroadphase *b=calloc(1,sizeof *b);
    if(!b)return NULL;
    b->capacity=n;
    b->proxies=calloc(n,sizeof *b->proxies);
    b->order=calloc(n,sizeof *b->order);
    if(!b->proxies||!b->order) {
        lab_broadphase_destroy(b);
        return NULL;
    }
    return b;
}
void lab_broadphase_destroy(LabBroadphase *b) {
    if(b) {
        free(b->proxies);
        free(b->order);
        free(b);
    }
}
LabResult lab_broadphase_insert(LabBroadphase *b,LabId id,LabAabb box,size_t *handle) {
    if(!b||!id||!handle||!valid(box))return lab_result(LAB_INVALID,id,"invalid broad-phase insertion");
    size_t slot=SIZE_MAX;
    for(size_t i=0;i<b->capacity;i++) {
        if(b->proxies[i].id==id)return lab_result(LAB_CONFLICT,id,"duplicate proxy ID");
        if(!b->proxies[i].id&&slot==SIZE_MAX)slot=i;
    }
    if(slot==SIZE_MAX)return lab_result(LAB_CONFLICT,id,"broad-phase capacity exceeded");
    b->proxies[slot]=(Proxy) {
        id,box
    };
    b->order[b->count++]=slot;
    b->dirty=true;
    *handle=slot+1;
    return lab_result(LAB_OK,id,"proxy inserted");
}
LabResult lab_broadphase_update(LabBroadphase *b,size_t handle,LabAabb box) {
    if(!b||!handle||handle>b->capacity||!b->proxies[handle-1].id)return lab_result(LAB_NOT_FOUND,0,"proxy handle missing");
    if(!valid(box))return lab_result(LAB_INVALID,0,"invalid AABB");
    b->proxies[handle-1].bounds=box;
    b->dirty=true;
    return lab_result(LAB_OK,0,"proxy updated");
}
LabResult lab_broadphase_remove(LabBroadphase *b,size_t handle) {
    if(!b||!handle||handle>b->capacity||!b->proxies[handle-1].id)return lab_result(LAB_NOT_FOUND,0,"proxy handle missing");
    b->proxies[handle-1].id=0;
    for(size_t i=0;i<b->count;i++)if(b->order[i]==handle-1) {
        for(size_t j=i+1;j<b->count;j++)b->order[j-1]=b->order[j];
        b->count--;
        break;
    }
    return lab_result(LAB_OK,0,"proxy removed");
}
static void sort(LabBroadphase *b) {
    if(!b->dirty)return;
    for(size_t i=1;i<b->count;i++) {
        size_t id=b->order[i],j=i;
        double x=b->proxies[id].bounds.minimum.x;
        while(j&&(b->proxies[b->order[j-1]].bounds.minimum.x>x||(b->proxies[b->order[j-1]].bounds.minimum.x==x&&b->proxies[b->order[j-1]].id>b->proxies[id].id))) {
            b->order[j]=b->order[j-1];
            j--;
        }
        b->order[j]=id;
    }
    b->dirty=false;
}
LabResult lab_broadphase_query(LabBroadphase *b,LabAabb box,LabId *ids,size_t capacity,size_t *count) {
    if(!b||!count||(!ids&&capacity)||!valid(box))return lab_result(LAB_INVALID,0,"invalid broad-phase query");
    sort(b);
    *count=0;
    for(size_t i=0;i<b->count;i++) {
        const Proxy *p=&b->proxies[b->order[i]];
        if(p->bounds.minimum.x>box.maximum.x)break;
        if(overlap(p->bounds,box)) {
            if(*count<capacity)ids[*count]=p->id;
            (*count)++;
        }
    }
    return lab_result(*count>capacity?LAB_CONFLICT:LAB_OK,0,*count>capacity?"query capacity too small":"query complete");
}
LabResult lab_broadphase_pairs(LabBroadphase *b,LabBroadphasePair callback,void *context) {
    if(!b||!callback)return lab_result(LAB_INVALID,0,"invalid pair query");
    sort(b);
    for(size_t i=0;i<b->count;i++)for(size_t j=i+1;j<b->count;j++) {
        const Proxy *a=&b->proxies[b->order[i]],*c=&b->proxies[b->order[j]];
        if(c->bounds.minimum.x>a->bounds.maximum.x)break;
        if(overlap(a->bounds,c->bounds)&&!callback(context,a->id<c->id?a->id:c->id,a->id<c->id?c->id:a->id))return lab_result(LAB_CONFLICT,0,"pair callback capacity exceeded");
    }
    return lab_result(LAB_OK,0,"pairs enumerated");
}
size_t lab_broadphase_bytes(const LabBroadphase *b) {
    return b?sizeof *b+b->capacity*(sizeof *b->proxies+sizeof *b->order):0;
}
