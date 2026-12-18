/* Phase UI-4, step 2: the faces of a Part named by their orientation (faces.h). Read-only on the project; the CAD cache is the caller's. */
#include "faces.h"
#include "lab/cad.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LabResult result(LabCode code,LabId id,const char *message){LabResult r={.code=code,.id=id};snprintf(r.message,sizeof r.message,"%s",message);return r;}

static const char *const words[LAB_FACE_ORIENTATIONS]={"right","left","back","front","top","bottom"};
static const char *const axes[LAB_FACE_ORIENTATIONS]={"+x","-x","+y","-y","+z","-z"};
const char *lab_face_orientation_word(int o){return o>=0&&o<LAB_FACE_ORIENTATIONS?words[o]:NULL;}
const char *lab_face_orientation_axis(int o){return o>=0&&o<LAB_FACE_ORIENTATIONS?axes[o]:NULL;}
int lab_face_orientation_named(const char *word,size_t n){
 for(int o=0;o<LAB_FACE_ORIENTATIONS;o++){
  size_t m=strlen(words[o]);if(m!=n)continue;
  bool same=true;for(size_t i=0;i<n&&same;i++)same=(word[i]|0x20)==words[o][i];
  if(same)return o;
 }
 return -1;
}
/* the orientation of a unit normal: one component +-1 and the other two zero within 1e-9; -1 otherwise */
static int orientation_of(LabVec3 n){
 double v[3]={n.x,n.y,n.z};
 for(int axis=0;axis<3;axis++){
  int a=(axis+1)%3,b=(axis+2)%3;
  if(fabs(v[a])<=1e-9&&fabs(v[b])<=1e-9&&fabs(fabs(v[axis])-1)<=1e-9)return 2*axis+(v[axis]<0);
 }
 return -1;
}
LabResult lab_part_faces(LabCadCache *cache,const LabProject *p,LabId part,LabNamedFace **out,size_t *count){
 *out=NULL;*count=0;
 if(!cache||!p)return result(LAB_INVALID,part,"no project");
 LabMatrix m=lab_entity_matrix(p,part);
 /* a reflecting transform reverses the winding: the normal of the transformed triangle points inwards then */
 LabVec3 o=lab_matrix_point(m,(LabVec3){0,0,0}),ex=lab_sub(lab_matrix_point(m,(LabVec3){1,0,0}),o),ey=lab_sub(lab_matrix_point(m,(LabVec3){0,1,0}),o),ez=lab_sub(lab_matrix_point(m,(LabVec3){0,0,1}),o);
 double handed=lab_dot(ex,lab_cross(ey,ez))<0?-1:1;
 LabNamedFace *faces=NULL;size_t n=0,capacity=0;bool found=false;
 for(size_t f=0;f<lab_cad_cache_count(cache);f++){
  const LabEvaluatedFeature *e=lab_cad_cache_at(cache,f);if(e->part!=part||!e->terminal)continue;
  if(e->status.code){free(faces);return e->status;}
  const LabCadMesh *mesh=NULL;LabResult r=lab_cad_mesh(cache,e->id,0,&mesh);if(r.code){free(faces);return r;}
  found=true;
  for(size_t t=0;t<mesh->count;t++){
   const LabTriangle *tri=mesh->triangles+t;const LabReference *ref=&tri->reference;
   unsigned role=(unsigned)ref->role;LabId element=role==LAB_SURFACE_SIDE?ref->element:0;unsigned side=role==LAB_SURFACE_SIDE?ref->side:0;
   LabVec3 a=lab_matrix_point(m,tri->a),b=lab_matrix_point(m,tri->b),c=lab_matrix_point(m,tri->c);
   LabVec3 normal=lab_cross(lab_sub(b,a),lab_sub(c,a));double length=sqrt(lab_dot(normal,normal));
   if(!(length>1e-30))continue;
   normal.x*=handed/length;normal.y*=handed/length;normal.z*=handed/length;int oriented=orientation_of(normal);
   size_t i=0;while(i<n&&!(faces[i].generator==ref->generator&&faces[i].role==role&&faces[i].element==element&&faces[i].side==side))i++;
   if(i==n){
    if(n==capacity){size_t c=capacity?2*capacity:32;LabNamedFace *v=realloc(faces,c*sizeof *v);if(!v){free(faces);return result(LAB_OOM,part,"face list allocation failed");}faces=v;capacity=c;}
    faces[n++]=(LabNamedFace){ref->generator,element,role,side,oriented};
   }else if(faces[i].orientation!=oriented)faces[i].orientation=-1;
  }
 }
 if(!found){free(faces);return result(LAB_NOT_FOUND,part,"the part has no evaluated solid");}
 *out=faces;*count=n;return result(LAB_OK,part,"faces");
}
int lab_face_by_orientation(const LabNamedFace *faces,size_t count,int orientation){
 int found=-1;
 for(size_t i=0;i<count;i++)if(faces[i].orientation==orientation){if(found>=0)return -2;found=(int)i;}
 return found;
}
int lab_face_find(const LabNamedFace *faces,size_t count,LabId generator,unsigned role,LabId element,unsigned side){
 for(size_t i=0;i<count;i++)if(faces[i].generator==generator&&faces[i].role==role&&faces[i].element==element&&faces[i].side==side)return (int)i;
 return -1;
}
