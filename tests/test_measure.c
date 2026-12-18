/* Phase 24B-D2: measuring on the evaluated geometry. The test first REPRODUCES the cause of "19.999987 mm" for a 20 mm edge (the pointer pipeline: a corner projected through float32,
   clicked as a float pixel, the ray/surface hit taken as the point) and then checks the core's answer: snap to the kernel's own vertices, round to the kernel tolerance, return the stated value
   of a length parameter when the length is one, and say how well the ends are known. */
#include "../src/app/app.h"
#include "lab/format.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL measure %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)
static void run(LabEditor *e,const char *line){char out[1024];LabResult r=lab_console(e,line,out,sizeof out);if(r.code){fprintf(stderr,"%s -> %s\n",line,r.message);exit(1);}}
/* The point the Measure tool took: where the ray of a float32 click through the projection of `corner` meets the tessellated surface. A ray through an exact corner grazes the silhouette
   and can miss both faces by round-off, so the click moves toward the centre of the viewport by 1/64 pixel until it lands on the surface: the first landing is the point. */
static bool pointer_pick(LabCadCache *cache,const LabProject *p,const LabCamera *camera,LabRect vp,LabVec3 corner,LabVec3 *hit,double *moved_px){
 double x,y;if(!lab_camera_project(camera,vp,corner,&x,&y))return false;
 double cx=vp.x+vp.w/2,cy=vp.y+vp.h/2,norm=hypot(cx-x,cy-y);if(!(norm>0))return false;
 for(unsigned step=0;step<256;step++){
  double shift=step/64.0,px=(double)(float)(x+(cx-x)/norm*shift),py=(double)(float)(y+(cy-y)/norm*shift);   /* the click is a float pixel */
  LabVec3 origin,direction;lab_camera_ray(camera,vp,px,py,&origin,&direction);
  double nearest=INFINITY;
  for(size_t i=0;i<lab_cad_cache_count(cache);i++){
   const LabEvaluatedFeature *f=lab_cad_cache_at(cache,i);if(!f->terminal||!f->body_count)continue;
   const LabCadMesh *mesh;if(lab_cad_mesh(cache,f->id,1,&mesh).code)return false;LabMatrix matrix=lab_entity_matrix(p,f->part);
   for(size_t j=0;j<mesh->count;j++){
    LabTriangle t=mesh->triangles[j];t.a=lab_matrix_point(matrix,t.a);t.b=lab_matrix_point(matrix,t.b);t.c=lab_matrix_point(matrix,t.c);
    LabCadMesh one={.triangles=&t,.count=1};double distance;LabReference ref;
    if(lab_cad_ray(&one,origin,direction,&distance,&ref)&&distance<nearest)nearest=distance;
   }
  }
  if(isfinite(nearest)){*hit=lab_add(origin,lab_mul(direction,nearest));*moved_px=shift;return true;}
 }
 return false;
}
static double length(LabVec3 a,LabVec3 b){LabVec3 d=lab_sub(a,b);return sqrt(lab_dot(d,d));}
int main(void){
 LabEditor *e=lab_editor_create();CHECK(e);
 run(e,"begin");run(e,"part.create \"Plate\"");run(e,"param.set 1 w length \"20 mm\"");run(e,"param.set 1 h length \"10 mm\"");run(e,"param.set 1 d length \"5 mm\"");
 run(e,"sketch.create 1 XY \"Plate profile\"");run(e,"sketch.rect 5 \"0\" \"0\" \"w\" \"h\"");run(e,"sketch.circle 5 \"w / 2\" \"h / 2\" \"2 mm\"");run(e,"feature.extrude 5 d \"Plate\"");run(e,"commit");
 LabCadCache *cache=lab_cad_cache_create();CHECK(cache&&!lab_cad_update(cache,lab_project(e)).code);const LabProject *p=lab_project(e);
 const LabVec3 o=lab_vec(0,0,0),x20=lab_vec(.02,0,0),y10=lab_vec(0,.01,0),z5=lab_vec(0,0,.005),far=lab_vec(.02,.01,.005);

 /* 1. the cause: the pointer pipeline cannot return 20 mm. A default camera, a 1280x800 viewport. */
 LabCamera camera=lab_camera_default();camera.target=lab_vec(.01,.005,.0025);camera.distance=.12;LabRect vp={0,0,1280,800};
 LabVec3 hit0,hit1;double moved0,moved1;CHECK(pointer_pick(cache,p,&camera,vp,o,&hit0,&moved0)&&pointer_pick(cache,p,&camera,vp,x20,&hit1,&moved1));
 printf("  clicks landed %.4f and %.4f px from the exact corners\n",moved0,moved1);
 double picked=length(hit0,hit1);
 printf("pointer pipeline: the 20 mm edge reads %.9f mm (error %.3g nm)\n",picked*1e3,(picked-.02)*1e9);
 CHECK(fabs(picked-.02)>10*LAB_LINEAR_TOL);    /* beyond the kernel tolerance: the digits of the pointer, not of the model */
 CHECK(fabs(picked-.02)<1e-3);                  /* and nothing worse than a pixel */
 LabFormatted raw;CHECK(!lab_format_value(LAB_FQ_LENGTH,picked,-1,&raw).code);printf("  unsnapped, the length formatter shows %s\n",raw.text);

 /* 2. the core's answer, from the very same pointer hits */
 const double radius=1e-3;LabMeasuredDistance m;
 CHECK(!lab_cad_measure_distance(p,cache,hit0,hit1,radius,&m).code);
 CHECK(m.snapped[0]&&m.snapped[1]&&m.end[0].kind==LAB_SNAP_VERTEX&&m.end[1].kind==LAB_SNAP_VERTEX);
 CHECK(m.raw==picked&&m.value==.02&&m.authoritative&&m.uncertainty==0);
 CHECK(m.parameter!=0&&!strcmp(lab_parameter(p,m.parameter)->name,"w")&&!strcmp(m.source,"parameter w (Part Plate)"));
 {LabFormatted f;CHECK(!lab_format_value(LAB_FQ_LENGTH,m.value,m.uncertainty>0?m.uncertainty:-1,&f).code);CHECK(!strcmp(f.text,"20 mm"));}
 /* the other two edges and their parameters */
 CHECK(!lab_cad_measure_distance(p,cache,o,y10,radius,&m).code&&m.value==.01&&m.authoritative&&!strcmp(lab_parameter(p,m.parameter)->name,"h"));
 CHECK(!lab_cad_measure_distance(p,cache,z5,o,radius,&m).code&&m.value==.005&&m.authoritative&&!strcmp(lab_parameter(p,m.parameter)->name,"d"));
 /* 3. a length the definition does not state: kernel vertices, rounded to the tolerance, exact */
 CHECK(!lab_cad_measure_distance(p,cache,o,far,radius,&m).code&&m.snapped[0]&&m.snapped[1]&&!m.authoritative&&m.parameter==0&&!strcmp(m.source,"kernel vertices")&&m.uncertainty==0);
 CHECK(fabs(m.value-sqrt(.02*.02+.01*.01+.005*.005))<LAB_LINEAR_TOL);
 CHECK(fabs(m.value/LAB_LINEAR_TOL-nearbyint(m.value/LAB_LINEAR_TOL))<1e-6);   /* a whole number of kernel tolerances */
 /* 4. a click that is not near a vertex stays a pick: not snapped, its own uncertainty, never called exact */
 CHECK(!lab_cad_measure_distance(p,cache,lab_vec(.0123,.0041,.005),lab_vec(.0123,.0041+.0042,.005),radius,&m).code);
 CHECK(!m.snapped[0]&&!m.snapped[1]&&!m.authoritative&&m.value==m.raw&&m.uncertainty==2*radius&&!strcmp(m.source,"picked points"));
 CHECK(!lab_cad_measure_distance(p,cache,o,lab_vec(.0123,.0041,.005),radius,&m).code);
 CHECK(m.snapped[0]&&!m.snapped[1]&&m.uncertainty==radius&&!m.authoritative&&strstr(m.source,"one end snapped"));
 /* 5. the radius decides: 0.4 mm from a corner snaps at 0.5 mm and not at 0.3 mm */
 {LabSnap s;CHECK(!lab_cad_snap(p,cache,lab_vec(.0004,0,0),5e-4,&s).code&&s.kind==LAB_SNAP_VERTEX&&s.point.x==0&&s.point.y==0&&fabs(s.distance-4e-4)<1e-12&&s.part==1);
  CHECK(!lab_cad_snap(p,cache,lab_vec(.0004,0,0),3e-4,&s).code&&s.kind==LAB_SNAP_NONE&&s.point.x==.0004);
  /* the centre of the 2 mm circle (10 mm, 5 mm) on both faces */
  CHECK(!lab_cad_snap(p,cache,lab_vec(.0101,.0051,0),5e-4+1e-3,&s).code&&s.kind==LAB_SNAP_CENTER&&fabs(s.point.x-.01)<1e-15&&fabs(s.point.y-.005)<1e-15&&s.point.z==0);
  CHECK(!lab_cad_snap(p,cache,lab_vec(.0101,.0051,.0049),2e-3,&s).code&&s.kind==LAB_SNAP_CENTER&&fabs(s.point.z-.005)<1e-15);
  /* the seam of a full circle is not a vertex */
  CHECK(!lab_cad_snap(p,cache,lab_vec(.012,.005,0),1e-4,&s).code&&s.kind==LAB_SNAP_NONE);}
 /* 6. it follows the definition: a parameter edit moves the vertices and the stated value */
 run(e,"param.set 1 w length \"21 mm\"");CHECK(!lab_cad_update(cache,lab_project(e)).code);p=lab_project(e);
 CHECK(!lab_cad_measure_distance(p,cache,o,lab_vec(.021,0,0),radius,&m).code&&m.value==.021&&m.authoritative&&!strcmp(lab_parameter(p,m.parameter)->name,"w"));
 CHECK(!lab_cad_measure_distance(p,cache,o,x20,radius,&m).code&&!m.snapped[1]);   /* the old corner is gone: 1 mm from the new one is not within 1 mm */
 /* 7. it follows the placement of the Part: moved and rotated, the same edge */
 {LabTransform t=lab_transform_identity();t.position[0]=.5;t.position[1]=-.25;t.rotation[2]=LAB_PI/2;CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=1,.transform=t}).code);}
 CHECK(!lab_cad_update(cache,lab_project(e)).code);p=lab_project(e);
 {LabMatrix placement=lab_entity_matrix(p,1);LabVec3 a=lab_matrix_point(placement,o),b=lab_matrix_point(placement,lab_vec(.021,0,0));
  CHECK(!lab_cad_measure_distance(p,cache,a,b,radius,&m).code&&m.snapped[0]&&m.snapped[1]&&m.value==.021&&m.authoritative);}
 /* 8. a hidden Part is not measured */
 CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_DISPLAY,.id=1,.display={{.3,.3,.3},false}}).code);p=lab_project(e);
 {LabMatrix placement=lab_entity_matrix(p,1);LabSnap s;CHECK(!lab_cad_snap(p,cache,lab_matrix_point(placement,o),radius,&s).code&&s.kind==LAB_SNAP_NONE);}
 /* 9. arguments */
 {LabSnap s;CHECK(lab_cad_snap(NULL,cache,o,radius,&s).code==LAB_INVALID&&lab_cad_snap(p,NULL,o,radius,&s).code==LAB_INVALID&&lab_cad_snap(p,cache,o,radius,NULL).code==LAB_INVALID);
  CHECK(lab_cad_snap(p,cache,o,-1,&s).code==LAB_INVALID&&lab_cad_snap(p,cache,o,NAN,&s).code==LAB_INVALID&&lab_cad_snap(p,cache,lab_vec(NAN,0,0),radius,&s).code==LAB_INVALID);
  CHECK(lab_cad_measure_distance(p,cache,o,x20,radius,NULL).code==LAB_INVALID);}
 lab_cad_cache_destroy(cache);lab_editor_destroy(e);
 puts("PASS measuring: the float32 pointer pipeline reproduced, kernel-vertex snapping, tolerance rounding, stated parameter values, uncertainty of unsnapped picks, edits and placement followed");
 return 0;
}
