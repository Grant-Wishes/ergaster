#include "lab/platform.h"
#include "lab/evaluate.h"
#include "internal.h"
#include <math.h>
#include <float.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
_Static_assert(sizeof(float)==4 && FLT_RADIX==2, "STL requires binary32 float storage");
static bool u32(FILE *f,uint32_t n){unsigned char b[4]={(unsigned char)n,(unsigned char)(n>>8),(unsigned char)(n>>16),(unsigned char)(n>>24)};return fwrite(b,1,4,f)==4;}
static bool real(FILE *f,double n){float v=(float)n;uint32_t bits;memcpy(&bits,&v,4);return isfinite(v)&&u32(f,bits);}
static LabResult export_mesh(LabCadCache *c,LabId part,unsigned quality,double scale,const char *path,char *created,size_t cap){
    if(!c||!path||!*path||!isfinite(scale)||scale<=0||quality>2)return lab_result(LAB_INVALID,part,"invalid STL export argument");
    LabMeasurements measure;LabResult r=lab_cad_measure(c,part,&measure);if(r.code)return r;
    uint64_t count=0;
    for(size_t i=0;i<lab_cad_cache_count(c);i++){const LabEvaluatedFeature *f=lab_cad_cache_at(c,i);if(f->part!=part||!f->terminal||!f->body_count)continue;const LabCadMesh *m;r=lab_cad_mesh(c,f->id,quality,&m);if(r.code)return r;count+=m->count;}
    if(count>UINT32_MAX)return lab_result(LAB_INVALID,part,"STL triangle limit");
    char temp[4096];if(snprintf(temp,sizeof temp,"%s.tmp.%ld",path,(long)getpid())>=(int)sizeof temp)return lab_result(LAB_INVALID,part,"STL path too long");
    int fd=open(temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(fd<0)return lab_result(LAB_IO,part,"cannot create STL temporary file");
    FILE *file=fdopen(fd,"wb");if(!file){close(fd);unlink(temp);return lab_result(LAB_IO,part,"cannot open STL stream");}
    char header[80]={0};snprintf(header,sizeof header,LAB_PRODUCT_NAME " evaluated mesh; %.12g units/metre; evaluator 1",scale);bool ok=fwrite(header,1,80,file)==80&&u32(file,(uint32_t)count);
    for(size_t i=0;i<lab_cad_cache_count(c)&&ok;i++){const LabEvaluatedFeature *f=lab_cad_cache_at(c,i);if(f->part!=part||!f->terminal||!f->body_count)continue;const LabCadMesh *m;lab_cad_mesh(c,f->id,quality,&m);
        for(size_t j=0;j<m->count&&ok;j++){const LabTriangle *t=&m->triangles[j];LabVec3 n=lab_normalize(lab_cross(lab_sub(t->b,t->a),lab_sub(t->c,t->a))),vs[4]={n,lab_mul(t->a,scale),lab_mul(t->b,scale),lab_mul(t->c,scale)};for(unsigned k=0;k<4;k++)ok=ok&&real(file,vs[k].x)&&real(file,vs[k].y)&&real(file,vs[k].z);unsigned char zero[2]={0};ok=ok&&fwrite(zero,1,2,file)==2;}}
    if(fflush(file)||lab_sync_file(fileno(file)))ok=false;
    if(fclose(file))ok=false;
    if(ok&&created){
        /* Publish only into a free name, even if another window exports concurrently. */
        for(unsigned n=1;n<=10000;n++){
            int len=snprintf(created,cap,"%s-%u.stl",path,n);
            if(len<0||(size_t)len>=cap)break;
            if(!link(temp,created)){unlink(temp);return lab_result(LAB_OK,part,"STL exported");}
            if(errno!=EEXIST)break;
        }
        created[0]=0;ok=false;
    }else if(ok&&rename(temp,path))ok=false;
    if(!ok)unlink(temp);
    return lab_result(ok?LAB_OK:LAB_IO,part,ok?"STL exported (Part-local coordinates)":"STL export failed");
}
LabResult lab_stl_export(LabCadCache *c,LabId part,unsigned quality,double scale,const char *path){
    return export_mesh(c,part,quality,scale,path,NULL,0);
}
LabResult lab_stl_export_new(LabCadCache *c,LabId part,unsigned quality,double scale,const char *stem,char *path,size_t cap){
    if(!path||!cap)return lab_result(LAB_INVALID,part,"missing export path buffer");
    path[0]=0;return export_mesh(c,part,quality,scale,stem,path,cap);
}
