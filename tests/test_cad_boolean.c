/* v0.1 corners and Booleans (docs/GEOMETRY.md, "Corners" and "Booleans").
   1. fillets and chamfers: exact area, centroid, perimeter and volume against closed forms (convex and concave corners, two lines, polygon points,
      rectangle corners, four fillets that eat their lines into a circle), and the refusals with their messages;
   2. solid Booleans as profile Booleans: plate minus a through hole, L union a rectangle sharing an edge, two rectangles intersected, arcs
      (a quarter disk, a lens, a bite out of an edge), touching and collinear cases, a plug filling a hole, a micro-edge, coaxial revolutions, a
      pattern of holes, a cut of a cut, and every refused case with its reason;
   3. what consumes the result: the FEM sweep mesh of a filleted bracket and of plates with a cut hole (the volume of the tetrahedra against the
      analytic volume), the CFD classification of a cut plate, the tessellation (watertight, its volume) and STL, a support and a load on faces of
      the base body that still select after the cut, and a short Kirsch plate (K_t of a hole made by a cut). */
#include "lab/evaluate.h"
#include "lab/structural.h"
#include "lab/structural_metrics.h"
#include "lab/cfd.h"
#include "lab/fluid.h"
#include "lab/mechanics.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL test_cad_boolean:%d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define MM 1e-3
static LabEditor *e;static LabCadCache *cache;static unsigned checks;
static LabResult try_apply(LabCommand c){return lab_apply(e,&c);}
static LabId apply(LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"apply: %s\n",r.message);exit(1);}return r.id;}
static void fresh(void){if(cache)lab_cad_cache_destroy(cache);if(e)lab_editor_destroy(e);e=lab_editor_create();cache=lab_cad_cache_create();CHECK(e&&cache);}
static LabId part(const char *name){LabCommand c={.kind=LAB_CREATE_PART};snprintf(c.name,sizeof c.name,"%s",name);return apply(c);}
static LabId sketch_on(LabId p,LabPlane plane,LabId reference,const char *name){LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_SKETCH,.plane=plane,.reference=reference,.version=1}};snprintf(c.feature.name,sizeof c.feature.name,"%s",name);return apply(c);}
static LabId sketch(LabId p,const char *name){return sketch_on(p,LAB_XY,0,name);}
static LabId element(LabId s,LabElementType type,unsigned count,...){
 LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=type,.fixed_mask=(1u<<count)-1}};va_list a;va_start(a,count);
 for(unsigned i=0;i<count;i++)snprintf(c.element.expression[i],LAB_EXPR_CAP,"%s",va_arg(a,const char*));va_end(a);return apply(c);
}
static LabId rect(LabId s,const char *x,const char *y,const char *w,const char *h){return element(s,LAB_SKETCH_RECTANGLE,4,x,y,w,h);}
static LabId circle(LabId s,const char *x,const char *y,const char *r){return element(s,LAB_SKETCH_CIRCLE,3,x,y,r);}
static LabId point(LabId s,const char *x,const char *y){return element(s,LAB_SKETCH_POINT,2,x,y);}
static LabId line(LabId s,const char *x0,const char *y0,const char *x1,const char *y1){return element(s,LAB_SKETCH_LINE,4,x0,y0,x1,y1);}
static LabId polygon(LabId s,const LabId *points,unsigned n){LabCommand c={.kind=LAB_ADD_ELEMENT,.element={.sketch=s,.type=LAB_SKETCH_POLYGON,.point_count=n}};memcpy(c.element.points,points,n*sizeof *points);return apply(c);}
/* the L of docs/READABLE_MODEL.md: (0, 0) (100, 0) (100, 10) (10, 10) (10, 50) (0, 50) mm, 1400 mm^2; point 4 is the inner corner */
static LabId l_profile(LabId s,LabId points[6]){
 static const char *const xy[6][2]={{"0","0"},{"100 mm","0"},{"100 mm","10 mm"},{"10 mm","10 mm"},{"10 mm","50 mm"},{"0","50 mm"}};
 for(unsigned i=0;i<6;i++)points[i]=point(s,xy[i][0],xy[i][1]);return polygon(s,points,6);
}
static LabCommand corner_command(LabId s,LabConstraintType type,LabId a,unsigned ap,LabId b,unsigned bp,const char *size){
 LabCommand c={.kind=LAB_ADD_CONSTRAINT,.constraint={.sketch=s,.type=type,.a=a,.a_point=ap,.b=b,.b_point=bp}};snprintf(c.constraint.expression,LAB_EXPR_CAP,"%s",size);return c;
}
static LabId corner(LabId s,LabConstraintType type,LabId a,unsigned ap,LabId b,unsigned bp,const char *size){return apply(corner_command(s,type,a,ap,b,bp,size));}
static LabId feature(LabId p,LabFeatureType type,LabId input,LabId reference,const char *expression,const char *name){
 LabCommand c={.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=type,.input=input,.reference=reference,.version=1}};
 if(expression)snprintf(c.feature.expression[0],LAB_EXPR_CAP,"%s",expression);snprintf(c.feature.name,sizeof c.feature.name,"%s",name);return apply(c);
}
static LabId extrude(LabId p,LabId s,const char *d,const char *name){return feature(p,LAB_FEATURE_EXTRUDE,s,0,d,name);}
static LabId boolean(LabId p,LabFeatureType type,LabId a,LabId b,const char *name){return feature(p,type,a,b,NULL,name);}
static const LabEvaluatedFeature *evaluated(LabId id){LabResult r=lab_cad_update(cache,lab_project(e));CHECK(!r.code);const LabEvaluatedFeature *f=lab_cad_feature(cache,id);CHECK(f);return f;}
static const LabEvaluatedFeature *ok(LabId id){const LabEvaluatedFeature *f=evaluated(id);if(f->status.code){fprintf(stderr,"feature %llu: %s\n",(unsigned long long)id,f->status.message);exit(1);}return f;}
/* a refused feature: its status says `says` */
static void refused(LabId id,const char *says,const char *what){
 const LabEvaluatedFeature *f=evaluated(id);
 if(!f->status.code||!strstr(f->status.message,says)){fprintf(stderr,"%s: expected a refusal saying \"%s\", got %d \"%s\"\n",what,says,f->status.code,f->status.message);exit(1);}
 printf("  refused, %s: %s\n",what,f->status.message);checks++;
}
static double floor_scale=1e-300;   /* the absolute scale a zero target is compared at (a centroid on an axis: 1 mm) */
static void close_to(double got,double want,double relative,const char *what){
 if(!(fabs(got-want)<=relative*fmax(fabs(want),floor_scale))){fprintf(stderr,"%s: %.17g, want %.17g (relative %.3g)\n",what,got,want,fabs(got-want)/fabs(want));exit(1);}checks++;
}
#define EXACT 1e-12
static void profile_is(const LabProfile *p,double area_mm2,double cx_mm,double cy_mm,const char *what){
 char t[160];snprintf(t,sizeof t,"%s area",what);close_to(p->area,area_mm2*MM*MM,EXACT,t);
 if(!isnan(cx_mm)){floor_scale=MM;snprintf(t,sizeof t,"%s centroid x",what);close_to(p->mx/p->area,cx_mm*MM,EXACT,t);snprintf(t,sizeof t,"%s centroid y",what);close_to(p->my/p->area,cy_mm*MM,EXACT,t);floor_scale=1e-300;}
}
static double mesh_volume(const LabCadMesh *m){double v=0;for(size_t i=0;i<m->count;i++)v+=lab_dot(m->triangles[i].a,lab_cross(m->triangles[i].b,m->triangles[i].c))/6;return v;}
/* every directed edge of the triangle mesh has exactly one opposite edge (exact vertex coordinates: caps and sides share them) */
static int edge_cmp(const void *x,const void *y){const double *a=x,*b=y;for(unsigned i=0;i<6;i++)if(a[i]!=b[i])return a[i]<b[i]?-1:1;return 0;}
static void watertight(const LabCadMesh *m,const char *what){
 double *edges=malloc(m->count*3*6*sizeof *edges),*twins=malloc(m->count*3*6*sizeof *twins);CHECK(edges&&twins);
 for(size_t i=0;i<m->count;i++){LabVec3 p[3]={m->triangles[i].a,m->triangles[i].b,m->triangles[i].c};
  for(unsigned k=0;k<3;k++){LabVec3 a=p[k],b=p[(k+1)%3];double *x=edges+6*(3*i+k),*y=twins+6*(3*i+k);
   x[0]=a.x;x[1]=a.y;x[2]=a.z;x[3]=b.x;x[4]=b.y;x[5]=b.z;y[0]=b.x;y[1]=b.y;y[2]=b.z;y[3]=a.x;y[4]=a.y;y[5]=a.z;}}
 size_t n=m->count*3;qsort(edges,n,6*sizeof(double),edge_cmp);qsort(twins,n,6*sizeof(double),edge_cmp);
 for(size_t i=0;i<n;i++)if(edge_cmp(edges+6*i,twins+6*i)||(i+1<n&&!edge_cmp(edges+6*i,edges+6*(i+1)))){fprintf(stderr,"%s: the mesh is not watertight at edge %zu\n",what,i);exit(1);}
 free(edges);free(twins);checks++;
}
static double tet_volume(const LabFemMesh *m){double v=0;for(size_t i=0;i<m->element_count;i++)v+=m->elements[i].volume;return v;}

/* ---- 1. fillets and chamfers ---- */
static double spandrel(double r){return r*r*(1-LAB_PI/4);}                          /* the area a fillet of a right-angle corner removes or adds */
static double spandrel_offset(double r){return r*(10-3*LAB_PI)/(3*(4-LAB_PI));}      /* its centroid from the two sides of the corner */
static void test_corners(void){
 puts("corners:");
 /* a rectangle 100 x 50 mm with its corner 3 (top right) rounded, r 10 mm, extruded 8 mm */
 fresh();LabId p=part("Plate"),s=sketch(p,"Plate profile"),r=rect(s,"0","0","100 mm","50 mm");corner(s,LAB_FILLET,r,2,0,0,"10 mm");
 LabId body=extrude(p,s,"8 mm","Plate");
 double as=spandrel(10),d=spandrel_offset(10),area=5000-as;
 profile_is(&ok(s)->profile,area,(5000*50-as*(100-d))/area,(5000*25-as*(50-d))/area,"rectangle, fillet r 10 at corner 3");
 close_to(ok(s)->profile.perimeter,(300-20+5*LAB_PI)*MM,EXACT,"its perimeter");
 const LabBody *b=ok(body)->bodies;close_to(b->volume,area*8*MM*MM*MM,EXACT,"its volume");close_to(b->area,(2*area+(300-20+5*LAB_PI)*8)*MM*MM,EXACT,"its surface area");
 bool arc=false;for(size_t k=0;k<ok(s)->profile.loops[0].count;k++){const LabCurve *c=ok(s)->profile.loops[0].curves+k;if(c->arc){arc=true;CHECK(c->element!=r&&lab_constraint(lab_project(e),c->element));CHECK(fabs(c->radius-.01)<1e-15&&fabs(fabs(c->sweep)-LAB_PI/2)<1e-14);}}
 CHECK(arc);printf("  rectangle 100 x 50 mm, fillet r 10 mm at corner 3: area %.12g mm^2 (5000 - 100 (1 - pi/4)), volume exact, the arc carries the fillet's ID\n",ok(s)->profile.area/(MM*MM));
 /* the L: fillet r 5 at the inner (concave) corner adds material, chamfer 2 at the outer corner (100, 0) removes a triangle */
 fresh();p=part("L bracket");s=sketch(p,"L profile");LabId pts[6];l_profile(s,pts);
 corner(s,LAB_FILLET,pts[3],0,0,0,"5 mm");corner(s,LAB_CHAMFER,pts[1],0,0,0,"2 mm");body=extrude(p,s,"8 mm","Body");
 double ax=1000*50+400*5,ay=1000*5+400*30;   /* the L's first moments: arm 100 x 10 at (50, 5), upright 10 x 40 at (5, 30) */
 double add=spandrel(5),ad=spandrel_offset(5),cut=2;   /* the fillet's spandrel lies in the void at (10 + ad, 10 + ad); the chamfer's triangle has its centroid at (100 - 2/3, 2/3) */
 area=1400+add-cut;
 profile_is(&ok(s)->profile,area,(ax+add*(10+ad)-cut*(100-2.0/3))/area,(ay+add*(10+ad)-cut*(2.0/3))/area,"L, fillet r 5 at point 4, chamfer 2 at point 2");
 close_to(ok(body)->bodies[0].volume,area*8*1e-9,EXACT,"the bracket volume");
 printf("  L profile: concave fillet r 5 mm at point 4 (+25 (1 - pi/4) mm^2), chamfer 2 mm at point 2 (-2 mm^2): area %.12g mm^2, centroid exact\n",ok(s)->profile.area/(MM*MM));
 /* two lines of a 3-4-5 triangle: a fillet r 3 mm at the 36.87 deg corner, named by line 1 end and line 2 start */
 fresh();p=part("Triangle");s=sketch(p,"Triangle profile");
 LabId l1=line(s,"0","0","40 mm","0"),l2=line(s,"40 mm","0","0","30 mm");line(s,"0","30 mm","0","0");
 corner(s,LAB_FILLET,l1,1,l2,0,"3 mm");
 double phi=atan2(30,40),removed=9/tan(phi/2)-9*(LAB_PI-phi)/2;
 profile_is(&ok(s)->profile,600-removed,NAN,NAN,"3-4-5 triangle, fillet r 3 at the 36.87 deg corner");
 printf("  3-4-5 triangle of lines, fillet r 3 mm between line 1 end and line 2: area %.12g mm^2 (600 - r^2/tan(phi/2) + r^2 (pi - phi)/2)\n",ok(s)->profile.area/(MM*MM));
 /* four fillets r 5 on a 10 mm square eat every line: a circle */
 fresh();p=part("Disc");s=sketch(p,"Square");r=rect(s,"0","0","10 mm","10 mm");for(unsigned k=0;k<4;k++)corner(s,LAB_FILLET,r,k,0,0,"5 mm");
 profile_is(&ok(s)->profile,25*LAB_PI,5,5,"10 mm square with four fillets r 5");close_to(ok(s)->profile.perimeter,10*LAB_PI*MM,EXACT,"its perimeter");CHECK(ok(s)->profile.loops[0].count==4);
 puts("  10 mm square, four fillets r 5 mm: the lines are consumed, four arcs, area 25 pi mm^2 and perimeter 10 pi mm exact");
 /* refusals */
 fresh();p=part("Refusals");s=sketch(p,"Too large");r=rect(s,"0","0","100 mm","50 mm");corner(s,LAB_FILLET,r,0,0,0,"60 mm");refused(s,"too large","fillet r 60 mm on a 50 mm side");
 fresh();p=part("Refusals");s=sketch(p,"Micro");r=rect(s,"0","0","10 mm","10 mm");corner(s,LAB_FILLET,r,0,0,0,"9.9995 mm");refused(s,"shorter than 1 um","fillet leaving 0.5 um of line");
 fresh();p=part("Refusals");s=sketch(p,"Zero");r=rect(s,"0","0","10 mm","10 mm");corner(s,LAB_CHAMFER,r,1,0,0,"0 mm");refused(s,"at least 1 um","chamfer of 0 mm");
 fresh();p=part("Refusals");s=sketch(p,"D shape");LabId straight=line(s,"0","0","20 mm","0");element(s,LAB_SKETCH_ARC,5,"10 mm","0","10 mm","0 deg","180 deg");
 corner(s,LAB_FILLET,straight,1,0,0,"2 mm");refused(s,"joins an arc","fillet of a line-arc corner (v0.1)");
 fresh();p=part("Refusals");s=sketch(p,"Loose point");rect(s,"0","0","10 mm","10 mm");LabId loose=point(s,"5 mm","5 mm");corner(s,LAB_FILLET,loose,0,0,0,"1 mm");refused(s,"not a vertex","fillet at a point that is not a corner");
 fresh();p=part("Refusals");s=sketch(p,"Circle");LabId round=circle(s,"0","0","5 mm");
 LabResult v=try_apply(corner_command(s,LAB_FILLET,round,0,0,0,"1 mm"));CHECK(v.code&&strstr(v.message,"line-line"));printf("  refused, fillet on a circle (validation): %s\n",v.message);
 l1=line(s,"20 mm","0","30 mm","0");v=try_apply(corner_command(s,LAB_CHAMFER,l1,1,round,0,"1 mm"));CHECK(v.code&&strstr(v.message,"two lines"));printf("  refused, chamfer between a line and a circle (validation): %s\n",v.message);
 checks+=2;
}

/* ---- 2. Booleans ---- */
typedef struct {LabId part,a,b,result;} Pair;
/* A: rectangle (x, y, w, h) extruded `da`; B: rectangle or circle extruded `db`; the Boolean `type` of A with B */
static Pair rects(LabFeatureType type,const char *a[4],const char *bb[4],const char *da,const char *db){
 fresh();Pair q;q.part=part("Part");LabId sa=sketch(q.part,"A profile");rect(sa,a[0],a[1],a[2],a[3]);q.a=extrude(q.part,sa,da,"A");
 LabId sb=sketch(q.part,"B profile");if(bb[3])rect(sb,bb[0],bb[1],bb[2],bb[3]);else circle(sb,bb[0],bb[1],bb[2]);q.b=extrude(q.part,sb,db,"B");
 q.result=boolean(q.part,type,q.a,q.b,type==LAB_FEATURE_UNION?"A with B":type==LAB_FEATURE_CUT?"A without B":"A and B");return q;
}
static const LabProfile *result_profile(const Pair *q){const LabEvaluatedFeature *f=ok(q->result);CHECK(f->body_count==1&&f->bodies[0].profile==&f->profile&&f->bodies[0].generator==q->a);return &f->profile;}
static void test_booleans(void){
 puts("Booleans:");
 const char *plate[4]={"0","0","100 mm","50 mm"};
 /* plate minus a through hole: the result is one sweep of the profile with a hole, generator the plate */
 const char *hole[4]={"50 mm","25 mm","5 mm",NULL};
 Pair q=rects(LAB_FEATURE_CUT,plate,hole,"10 mm","10 mm");const LabProfile *pr=result_profile(&q);
 profile_is(pr,5000-25*LAB_PI,50,25,"plate minus a hole r 5");CHECK(pr->count==2);
 const LabBody *b=ok(q.result)->bodies;close_to(b->volume,(5000-25*LAB_PI)*10*1e-9,EXACT,"its volume");close_to(b->centroid.z,5*MM,EXACT,"its centroid z");
 LabMeasurements m;CHECK(!lab_cad_measure(cache,q.part,&m).code&&m.bodies==1);close_to(m.volume,b->volume,EXACT,"the part measures only the result");
 printf("  plate 100 x 50 x 10 mm minus a through hole r 5 mm: area %.12g mm^2, volume %.12g mm^3, one body (A and B are not terminal)\n",pr->area*1e6,m.volume*1e9);
 /* the cache: an unrelated edit re-evaluates nothing; a new hole radius re-evaluates its sketch, its extrude and the cut, nothing else */
 size_t builds=lab_cad_evaluation_count(cache);apply((LabCommand){.kind=LAB_SET_PARAMETER,.parameter={.part=q.part,.name="unused",.kind=LAB_LENGTH,.expression="1 mm"}});
 CHECK(!lab_cad_update(cache,lab_project(e)).code&&lab_cad_evaluation_count(cache)==builds);
 LabId hole_circle=0;for(size_t i=0;i<lab_element_count(lab_project(e));i++)if(lab_element_at(lab_project(e),i)->type==LAB_SKETCH_CIRCLE)hole_circle=lab_element_at(lab_project(e),i)->id;
 LabSketchElement grown=*lab_element(lab_project(e),hole_circle);strcpy(grown.expression[2],"6 mm");apply((LabCommand){.kind=LAB_EDIT_ELEMENT,.id=hole_circle,.element=grown});
 CHECK(!lab_cad_update(cache,lab_project(e)).code&&lab_cad_evaluation_count(cache)==builds+3);profile_is(&ok(q.result)->profile,5000-36*LAB_PI,50,25,"the plate after the hole grew to r 6");
 checks+=2;puts("  cache: an unrelated edit re-evaluates nothing; a new hole radius re-evaluates the hole sketch, the hole extrude and the cut (3), the plate is kept");
 /* a tool longer than the plate on both sides is still through */
 q=rects(LAB_FEATURE_CUT,plate,hole,"10 mm","30 mm");LabFeature f=*lab_feature(lab_project(e),q.b);f.symmetric=true;apply((LabCommand){.kind=LAB_EDIT_FEATURE,.id=q.b,.feature=f});
 profile_is(result_profile(&q),5000-25*LAB_PI,50,25,"a symmetric 30 mm tool through a 10 mm plate");
 /* L union a rectangle that shares part of its bottom edge (a collinear overlap, same direction) */
 fresh();LabId p=part("Bracket"),s=sketch(p,"L profile");LabId pts[6];l_profile(s,pts);LabId la=extrude(p,s,"5 mm","L");
 LabId sb=sketch(p,"Foot");rect(sb,"80 mm","0","40 mm","30 mm");LabId lb=extrude(p,sb,"5 mm","Foot block");LabId u=boolean(p,LAB_FEATURE_UNION,la,lb,"Bracket");
 const LabProfile *up=&ok(u)->profile;double area=1400+1200-200,mx=1000*50+400*5+1200*100-200*90,my=1000*5+400*30+1200*15-200*5;
 profile_is(up,area,mx/area,my/area,"L union a rectangle");CHECK(up->count==1);
 printf("  L (1400 mm^2) union a 40 x 30 mm rectangle overlapping 200 mm^2 along the bottom edge: %.12g mm^2 in one loop of %zu curves\n",up->area*1e6,up->loops[0].count);
 /* two rectangles intersected */
 const char *other[4]={"60 mm","20 mm","100 mm","50 mm"};q=rects(LAB_FEATURE_INTERSECT,plate,other,"10 mm","10 mm");profile_is(result_profile(&q),1200,80,35,"two rectangles intersected");
 /* arcs: a quarter disk, a lens, a bite out of an edge */
 const char *corner_disk[4]={"0","0","20 mm",NULL};q=rects(LAB_FEATURE_INTERSECT,plate,corner_disk,"10 mm","10 mm");
 profile_is(result_profile(&q),100*LAB_PI,80/(3*LAB_PI),80/(3*LAB_PI),"rectangle and a circle at its corner: a quarter disk");
 const char *disk[4]={"0","0","10 mm",NULL},*disk2[4]={"10 mm","0","10 mm",NULL};
 fresh();p=part("Lens");LabId s1=sketch(p,"Disk 1");circle(s1,disk[0],disk[1],disk[2]);LabId e1=extrude(p,s1,"1 mm","D1");LabId s2=sketch(p,"Disk 2");circle(s2,disk2[0],disk2[1],disk2[2]);LabId e2=extrude(p,s2,"1 mm","D2");
 LabId lens=boolean(p,LAB_FEATURE_INTERSECT,e1,e2,"Lens"),both=boolean(p,LAB_FEATURE_UNION,e1,e2,"Both");
 double lens_area=200*acos(.5)-5*sqrt(300);
 profile_is(&ok(lens)->profile,lens_area,5,0,"two circles r 10, 10 apart: the lens");profile_is(&ok(both)->profile,200*LAB_PI-lens_area,5,0,"their union");
 const char *bite[4]={"50 mm","50 mm","10 mm",NULL};q=rects(LAB_FEATURE_CUT,plate,bite,"10 mm","10 mm");
 profile_is(result_profile(&q),5000-50*LAB_PI,50,(5000*25-50*LAB_PI*(50-40/(3*LAB_PI)))/(5000-50*LAB_PI),"a half disk bitten out of the top edge");
 puts("  arcs: quarter disk (100 pi mm^2, centroid 4r/3pi), lens and union of two circles, a half disk bitten out of an edge: exact");
 /* degenerate cases: a shared edge, a collinear partial overlap, coincident edges in a cut, a plug that fills a hole */
 const char *sq[4]={"0","0","10 mm","10 mm"},*right[4]={"10 mm","0","10 mm","10 mm"},*half[4]={"5 mm","0","10 mm","10 mm"},*long_a[4]={"0","0","20 mm","10 mm"},*long_b[4]={"10 mm","0","20 mm","10 mm"};
 q=rects(LAB_FEATURE_UNION,sq,right,"1 mm","1 mm");pr=result_profile(&q);profile_is(pr,200,10,5,"two squares sharing an edge");CHECK(pr->count==1);
 q=rects(LAB_FEATURE_UNION,sq,half,"1 mm","1 mm");pr=result_profile(&q);profile_is(pr,150,7.5,5,"two squares overlapping along collinear edges");CHECK(pr->count==1&&pr->loops[0].count==6);   /* collinear lines of A and of B stay two faces */
 q=rects(LAB_FEATURE_CUT,long_a,long_b,"1 mm","1 mm");pr=result_profile(&q);profile_is(pr,100,5,5,"a cut sharing two edges in the same direction");CHECK(pr->count==1&&pr->loops[0].count==4);
 fresh();p=part("Plugged");LabId sh=sketch(p,"Plate with hole");rect(sh,"0","0","100 mm","50 mm");circle(sh,"50 mm","25 mm","5 mm");LabId ph=extrude(p,sh,"10 mm","Holed plate");
 LabId sp=sketch(p,"Plug");circle(sp,"50 mm","25 mm","5 mm");LabId pl=extrude(p,sp,"10 mm","Plug");LabId filled=boolean(p,LAB_FEATURE_UNION,ph,pl,"Filled");
 profile_is(&ok(filled)->profile,5000,50,25,"a plug filling the hole exactly");CHECK(ok(filled)->profile.count==1);
 puts("  shared edge, collinear overlap (each source's pieces merged back: 6 lines, A's and B's), a cut along coincident edges (4 lines), a plug filling a hole (coincident circles): exact, one loop each");
 /* touching results are refused: a hole tangent to the edge, two squares meeting at a corner; a near-miss leaves a micro-edge */
 const char *tangent[4]={"50 mm","10 mm","10 mm",NULL};q=rects(LAB_FEATURE_CUT,plate,tangent,"10 mm","10 mm");refused(q.result,"touches itself","a hole tangent to the plate edge");
 const char *diagonal[4]={"10 mm","10 mm","10 mm","10 mm"};q=rects(LAB_FEATURE_UNION,sq,diagonal,"1 mm","1 mm");refused(q.result,"touches itself","two squares meeting at a corner");
 const char *sliver[4]={"5 mm","0.0005 mm","10 mm","9.9995 mm"};q=rects(LAB_FEATURE_UNION,sq,sliver,"1 mm","1 mm");refused(q.result,"shorter than 1 um","a union leaving a 0.5 um step");
 const char *shifted[4]={"0.000005 mm","0","10 mm","10 mm"};q=rects(LAB_FEATURE_UNION,sq,shifted,"1 mm","1 mm");refused(q.result,"nearly coincide","a square on a square moved by 5 nm");
 const char *apart[4]={"200 mm","0","10 mm","10 mm"};q=rects(LAB_FEATURE_INTERSECT,plate,apart,"10 mm","10 mm");refused(q.result,"empty","two rectangles that do not overlap");
 const char *all[4]={"-1 mm","-1 mm","102 mm","52 mm"};q=rects(LAB_FEATURE_CUT,plate,all,"10 mm","10 mm");refused(q.result,"empty","a cut that removes everything");
 /* the extents: a blind pocket, a boss, B above A */
 q=rects(LAB_FEATURE_CUT,plate,hole,"10 mm","5 mm");refused(q.result,"blind pocket is v0.2","a hole 5 mm deep in a 10 mm plate");
 q=rects(LAB_FEATURE_UNION,plate,other,"10 mm","20 mm");refused(q.result,"a boss is v0.2","a union with a taller block");
 fresh();p=part("Stack");LabId sa=sketch(p,"A");rect(sa,"0","0","10 mm","10 mm");LabId a=extrude(p,sa,"10 mm","Low");
 LabId high=feature(p,LAB_FEATURE_PLANE,0,0,"20 mm","High plane");LabId sk=sketch_on(p,LAB_XY,high,"B");rect(sk,"0","0","10 mm","10 mm");LabId bh=extrude(p,sk,"10 mm","High");
 refused(boolean(p,LAB_FEATURE_INTERSECT,a,bh,"Nothing"),"do not overlap along the extrusion","two blocks one above the other");
 LabId sx=sketch_on(p,LAB_XZ,0,"Side");rect(sx,"0","0","10 mm","10 mm");LabId side=extrude(p,sx,"10 mm","Side block");refused(boolean(p,LAB_FEATURE_UNION,a,side,"Crossed"),"another plane","a block sketched on XZ with one on XY");
 LabId sr=sketch_on(p,LAB_XZ,0,"Turned");rect(sr,"20 mm","0","5 mm","5 mm");LabId ring=feature(p,LAB_FEATURE_REVOLVE,sr,0,"360 deg","Ring");
 {LabCommand c={.kind=LAB_EDIT_FEATURE,.id=ring,.feature=*lab_feature(lab_project(e),ring)};c.feature.axis=LAB_AXIS_Z;apply(c);}
 refused(boolean(p,LAB_FEATURE_CUT,side,ring,"Mixed"),"an extrusion combines with extrusions","an extrusion cut by a revolution");
 /* validation: the first body must be a sweep, B must be a solid, no expressions */
 LabResult v=try_apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_CUT,.input=sa,.reference=a,.version=1,.name="From a sketch"}});CHECK(v.code);printf("  refused, a Boolean of a sketch (validation): %s\n",v.message);
 v=try_apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_CUT,.input=a,.reference=sk,.version=1,.name="With a sketch"}});CHECK(v.code);printf("  refused, a Boolean with a sketch (validation): %s\n",v.message);
 v=try_apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_UNION,.input=a,.reference=a,.version=1,.name="Self"}});CHECK(v.code);printf("  refused, a Boolean of a body with itself (validation): %s\n",v.message);
 v=try_apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_UNION,.input=a,.reference=bh,.version=1,.name="Expr",.expression={"1 mm"}}});CHECK(v.code);printf("  refused, a Boolean with an expression (validation): %s\n",v.message);
 checks+=4;
 /* coaxial revolutions: a cylinder minus a bore is a tube; a partial groove is refused */
 fresh();p=part("Tube");LabId so=sketch_on(p,LAB_XZ,0,"Outer");rect(so,"0","0","20 mm","40 mm");LabId outer=feature(p,LAB_FEATURE_REVOLVE,so,0,"360 deg","Cylinder");
 LabId si=sketch_on(p,LAB_XZ,0,"Inner");rect(si,"0","-10 mm","5 mm","60 mm");LabId inner=feature(p,LAB_FEATURE_REVOLVE,si,0,"360 deg","Bore");
 for(unsigned k=0;k<2;k++){LabId id=k?inner:outer;LabCommand c={.kind=LAB_EDIT_FEATURE,.id=id,.feature=*lab_feature(lab_project(e),id)};c.feature.axis=LAB_AXIS_Z;apply(c);}
 LabId tube=boolean(p,LAB_FEATURE_CUT,outer,inner,"Bored");b=ok(tube)->bodies;close_to(b->volume,LAB_PI*(400-25)*40*1e-9,EXACT,"tube volume");close_to(b->centroid.z,20*MM,1e-12,"tube centroid z");
 printf("  coaxial revolutions: cylinder r 20 minus a through bore r 5: volume %.12g mm^3 = pi (20^2 - 5^2) 40\n",b->volume*1e9);
 LabFeature g=*lab_feature(lab_project(e),inner);strcpy(g.expression[0],"90 deg");apply((LabCommand){.kind=LAB_EDIT_FEATURE,.id=inner,.feature=g});refused(tube,"a partial groove is v0.2","a bore revolved 90 deg only");
 /* a pattern of holes, then a cut of the cut */
 fresh();p=part("Drilled");LabId splate=sketch(p,"Plate profile");LabId prect=rect(splate,"0","0","100 mm","50 mm");LabId pe=extrude(p,splate,"10 mm","Plate");
 LabId shole=sketch(p,"Hole profile");circle(shole,"20 mm","25 mm","4 mm");LabId he=extrude(p,shole,"10 mm","Hole");
 LabId row=apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_LINEAR,.input=he,.axis=LAB_AXIS_X,.version=1,.name="Holes",.expression={"3","30 mm"}}});
 LabId drilled=boolean(p,LAB_FEATURE_CUT,pe,row,"Drilled plate");profile_is(&ok(drilled)->profile,5000-48*LAB_PI,50,25,"a plate minus a pattern of 3 holes");CHECK(ok(drilled)->profile.count==4);
 LabId sq2=sketch(p,"Slot");rect(sq2,"45 mm","5 mm","10 mm","10 mm");LabId slot=extrude(p,sq2,"10 mm","Slot");LabId again=boolean(p,LAB_FEATURE_CUT,drilled,slot,"Slotted plate");
 profile_is(&ok(again)->profile,5000-48*LAB_PI-100,(5000*50-48*LAB_PI*50-100*50)/(5000-48*LAB_PI-100),(5000*25-48*LAB_PI*25-100*10)/(5000-48*LAB_PI-100),"then a square slot cut from the result");
 CHECK(ok(again)->bodies[0].generator==pe);
 /* the faces: the plate's sides keep (rectangle, side) on every piece; the hole walls carry the hole's circle; the copies share it */
 LabReference ref={.part=p,.feature=again,.generator=pe,.element=prect,.side=1,.role=LAB_SURFACE_SIDE};CHECK(!lab_reference_resolve(cache,ref,NULL).code);
 ref.role=LAB_SURFACE_START;ref.element=0;ref.side=0;CHECK(!lab_reference_resolve(cache,ref,NULL).code);
 unsigned walls=0;const LabProfile *dp=&ok(again)->profile;for(size_t i=0;i<dp->count;i++)for(size_t k=0;k<dp->loops[i].count;k++)if(lab_element(lab_project(e),dp->loops[i].curves[k].element)->sketch==shole)walls++;CHECK(walls==3);
 printf("  plate minus a linear pattern of 3 holes r 4, then minus a 10 mm slot: %.12g mm^2, generator the plate, its sides and caps resolve on the last cut\n",dp->area*1e6);
 checks+=4;
}

/* placements of B in the frame of A: a radial pattern (a turn in the plane), a mirror across YZ (a reflection in the plane), a mirror across XY
   (the extrusion flipped), a tool on an offset plane, and an intersection of a body extruded downwards */
static void test_placements(void){
 puts("placements:");
 fresh();LabId p=part("Flange"),sd=sketch(p,"Disc");circle(sd,"0","0","50 mm");LabId disc=extrude(p,sd,"10 mm","Disc");
 LabId sh=sketch(p,"Bolt hole");circle(sh,"35 mm","0","4 mm");LabId bolt=extrude(p,sh,"10 mm","Bolt");
 LabId ring=apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_RADIAL,.input=bolt,.axis=LAB_AXIS_Z,.version=1,.name="Bolt circle",.expression={"6","60 deg"}}});
 LabId flange=boolean(p,LAB_FEATURE_CUT,disc,ring,"Flange");profile_is(&ok(flange)->profile,2500*LAB_PI-96*LAB_PI,0,0,"a disc minus a radial pattern of 6 holes");CHECK(ok(flange)->profile.count==7);
 puts("  a disc r 50 minus a radial pattern of 6 holes r 4 on a 70 mm circle: 2404 pi mm^2, centroid on the axis");
 fresh();p=part("Mirrored");LabId sa=sketch(p,"Plate");rect(sa,"-50 mm","0","100 mm","50 mm");LabId a=extrude(p,sa,"10 mm","Plate");
 LabId sb=sketch(p,"Hole");circle(sb,"20 mm","25 mm","5 mm");LabId b=extrude(p,sb,"10 mm","Hole");
 LabId across=apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_MIRROR,.input=b,.plane=LAB_YZ,.version=1,.name="Mirror hole",.expression={"0"}}});
 LabId flipped=apply((LabCommand){.kind=LAB_CREATE_FEATURE,.feature={.part=p,.type=LAB_FEATURE_MIRROR,.input=b,.plane=LAB_XY,.version=1,.name="Flipped hole",.expression={"5 mm"}}});
 double area=5000-25*LAB_PI;
 LabId c1=boolean(p,LAB_FEATURE_CUT,a,across,"Cut left");profile_is(&ok(c1)->profile,area,-25*LAB_PI*(-20)/area,(5000*25-25*LAB_PI*25)/area,"a plate minus a hole mirrored across YZ");
 LabId c2=boolean(p,LAB_FEATURE_CUT,a,flipped,"Cut flipped");profile_is(&ok(c2)->profile,area,-25*LAB_PI*20/area,(5000*25-25*LAB_PI*25)/area,"a plate minus a hole mirrored across XY at 5 mm (the extrusion flipped onto itself)");
 LabId low=feature(p,LAB_FEATURE_PLANE,0,0,"-5 mm","Below");LabId so=sketch_on(p,LAB_XY,low,"Offset hole");circle(so,"0","25 mm","5 mm");LabId deep=extrude(p,so,"20 mm","Deep hole");
 LabId c3=boolean(p,LAB_FEATURE_CUT,a,deep,"Cut from below");profile_is(&ok(c3)->profile,area,0,25,"a tool sketched 5 mm below the plate, 20 mm long");
 LabId sd2=sketch(p,"Down");rect(sd2,"-50 mm","0","100 mm","50 mm");LabId down=extrude(p,sd2,"-10 mm","Down plate");
 LabId mid=feature(p,LAB_FEATURE_PLANE,0,0,"-5 mm","Middle");LabId sm=sketch_on(p,LAB_XY,mid,"Window");rect(sm,"0","0","10 mm","10 mm");LabId win=extrude(p,sm,"20 mm","Window");
 LabId c4=boolean(p,LAB_FEATURE_INTERSECT,down,win,"Corner block");const LabBody *body=ok(c4)->bodies;CHECK(body->extent<0);
 close_to(body->volume,10*10*5*1e-9,EXACT,"a body extruded -10 mm intersected with one from -5 mm: 5 mm thick");close_to(body->centroid.z,-2.5*MM,EXACT,"its centroid z");
 puts("  mirror across YZ (a reflection in the sketch plane), mirror across XY (the extrusion flipped), a tool on a plane 5 mm below, an intersection with a body extruded -10 mm: exact");
 /* the union of the L and a block, meshed: tessellation watertight, the tetrahedra hold the volume exactly (lines only), mass properties */
 fresh();p=part("Bracket");LabId s=sketch(p,"L profile");LabId pts[6];
 static const char *const xy[6][2]={{"0","0"},{"100 mm","0"},{"100 mm","10 mm"},{"10 mm","10 mm"},{"10 mm","50 mm"},{"0","50 mm"}};
 for(unsigned i=0;i<6;i++)pts[i]=point(s,xy[i][0],xy[i][1]);polygon(s,pts,6);LabId la=extrude(p,s,"5 mm","L");
 LabId sf=sketch(p,"Foot");rect(sf,"80 mm","0","40 mm","30 mm");LabId lb=extrude(p,sf,"5 mm","Foot block");LabId u=boolean(p,LAB_FEATURE_UNION,la,lb,"Bracket");
 double exact=ok(u)->bodies[0].volume;close_to(exact,2400*5*1e-9,EXACT,"the bracket volume");
 const LabCadMesh *tm;CHECK(!lab_cad_mesh(cache,u,0,&tm).code);watertight(tm,"union tessellation");close_to(mesh_volume(tm),exact,1e-12,"the union tessellation volume");
 LabId mat=apply((LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Steel"}});apply((LabCommand){.kind=LAB_ASSIGN_MATERIAL,.material_link={.entity=p,.material=mat}});
 LabRigidBodyDefinition rb={.entity=p,.version=1,.motion=LAB_DYNAMIC,.mass_policy=LAB_MASS_AUTO};LabMassProperties mp;LabResult r=lab_mass_properties(lab_project(e),cache,&rb,&mp);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);
 close_to(mp.mass,7800*exact,1e-10,"the bracket mass");
 double mx=1000*50+400*5+1200*100-200*90;close_to(mp.center.x,mx/2400*MM,1e-10,"the bracket centre of mass x");
 printf("  L union a block: tessellation watertight and its volume exact (%zu triangles); mass %.9g kg, centre of mass x %.9g mm\n",tm->count,mp.mass,mp.center.x/MM);
}

/* ---- 3. consumers ---- */
static LabId study_on(LabId p,double h,unsigned order,LabId *region){
 LabId mat=apply((LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Steel"}});
 LabId elastic=apply((LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=mat,.young=210e9,.poisson=.3,.expansion=1.2e-5,.reference_temperature=293.15,.provenance="Kirsch benchmark constants"}});
 LabStructuralStudy def=lab_structural_defaults();def.size=h;def.element_order=order;LabId study=apply((LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=def});
 *region=apply((LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=study,.part=p,.material=elastic,.temperature=293.15}});return study;
}
static size_t selected(const LabFemMesh *m,LabId generator,LabId element,unsigned side,LabSurfaceRole role){
 size_t n=0;for(size_t i=0;i<m->facet_count;i++){const LabReference *r=&m->facets[i].reference;if(r->generator==generator&&r->role==role&&(!element||(r->element==element&&r->side==side)))n++;}return n;
}
static void test_consumers(void){
 puts("consumers:");
 /* FEM sweep mesh of the filleted L bracket: the fillet arc is sampled, so the tetrahedra hold the volume to the chord error */
 fresh();LabId p=part("L bracket"),s=sketch(p,"L profile");LabId pts[6];l_profile(s,pts);LabId fillet=corner(s,LAB_FILLET,pts[3],0,0,0,"5 mm");LabId body=extrude(p,s,"8 mm","Body");
 LabId region,study=study_on(p,.004,1,&region);LabFemMesh mesh;LabResult r=lab_fem_mesh(lab_project(e),cache,study,&mesh);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);
 double exact=ok(body)->bodies[0].volume;close_to(tet_volume(&mesh),exact,3e-4,"filleted bracket: tetrahedra against the analytic volume");
 size_t fillet_facets=selected(&mesh,body,fillet,0,LAB_SURFACE_SIDE);CHECK(fillet_facets>0);
 apply((LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=0,.generator=body,.element=fillet,.role=LAB_SURFACE_SIDE,.mask=7,.tolerance=1e-9}});   /* a support on the fillet face is a valid reference */
 printf("  filleted L bracket, h 4 mm: %zu tetrahedra, volume %.9g of the analytic (chords of the arc), %zu boundary facets on the fillet face; a support on it validates\n",mesh.element_count,tet_volume(&mesh)/exact,fillet_facets);
 lab_fem_mesh_free(&mesh);
 /* plates with a cut hole: a square hole (exact) and a round one (chords) */
 for(unsigned round=0;round<2;round++){
  fresh();p=part("Plate");LabId sa=sketch(p,"Plate profile");LabId rr=rect(sa,"0","0","100 mm","50 mm");LabId a=extrude(p,sa,"10 mm","Plate");
  LabId sb=sketch(p,"Hole profile");LabId hole=round?circle(sb,"50 mm","25 mm","8 mm"):rect(sb,"42 mm","17 mm","16 mm","16 mm");LabId b=extrude(p,sb,"10 mm","Hole");
  study=study_on(p,.005,1,&region);
  /* supports and loads on faces of A, written before the cut */
  apply((LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=study,.region=region,.selector=0,.generator=a,.element=rr,.side=3,.role=LAB_SURFACE_SIDE,.mask=7,.tolerance=1e-9}});
  apply((LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=0,.generator=a,.element=rr,.side=1,.role=LAB_SURFACE_SIDE,.type=1,.x=1e6,.tolerance=1e-9}});
  CHECK(!lab_fem_mesh(lab_project(e),cache,study,&mesh).code);size_t before[3]={selected(&mesh,a,rr,3,LAB_SURFACE_SIDE),selected(&mesh,a,rr,1,LAB_SURFACE_SIDE),selected(&mesh,a,0,0,LAB_SURFACE_START)};lab_fem_mesh_free(&mesh);
  LabId cut=boolean(p,LAB_FEATURE_CUT,a,b,"Drilled");
  r=lab_fem_mesh(lab_project(e),cache,study,&mesh);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code);
  exact=ok(cut)->bodies[0].volume;close_to(exact,(5000-(round?64*LAB_PI:256))*10*1e-9,EXACT,"the cut plate volume");
  close_to(tet_volume(&mesh),exact,round?5e-4:1e-11,round?"plate with a round hole: tetrahedra (chords)":"plate with a square hole: tetrahedra, exact");
  size_t after[3]={selected(&mesh,a,rr,3,LAB_SURFACE_SIDE),selected(&mesh,a,rr,1,LAB_SURFACE_SIDE),selected(&mesh,a,0,0,LAB_SURFACE_START)},wall=selected(&mesh,a,hole,round?0:2,LAB_SURFACE_SIDE);
  CHECK(after[0]>0&&after[1]>0&&after[2]>0&&wall>0);
  LabReference ref={.part=p,.feature=cut,.generator=a,.element=rr,.side=3,.role=LAB_SURFACE_SIDE};CHECK(!lab_reference_resolve(cache,ref,NULL).code);
  printf("  plate minus a %s hole: %zu tetrahedra, volume %s; the support on side 4 of A selects %zu facets (%zu before the cut), the load on side 2 %zu (%zu), the start face %zu (%zu), the hole wall %zu\n",
   round?"round":"square",mesh.element_count,round?"to the chords":"exact",after[0],before[0],after[1],before[1],after[2],before[2],wall);
  lab_fem_mesh_free(&mesh);
  if(round){
   /* the tessellation: watertight, its volume; STL */
   const LabCadMesh *tm;CHECK(!lab_cad_mesh(cache,cut,1,&tm).code);watertight(tm,"cut plate tessellation");close_to(mesh_volume(tm),exact,2e-3,"tessellated volume");
   CHECK(!lab_stl_export(cache,p,1,1000,"build/cad-boolean-plate.stl").code);FILE *file=fopen("build/cad-boolean-plate.stl","rb");CHECK(file);fseek(file,0,SEEK_END);long size=ftell(file);fclose(file);
   CHECK(size==84+50*(long)tm->count);printf("  tessellation of the cut plate: %zu triangles, watertight, volume %.9g of the analytic; STL of the part %ld bytes (only the result)\n",tm->count,mesh_volume(tm)/exact,size);
   /* CFD: the plate as an obstacle on a 50 x 25 grid of 2 mm cells: the hole is fluid */
   LabId medium=apply((LabCommand){.kind=LAB_SET_FLUID_MEDIUM,.fluid_medium={.version=1,.density=1,.viscosity=.01,.specific_heat=1,.conductivity=.01,.temperature=300,.name="Air",.provenance="test"}});
   LabFluidStudy fs=lab_fluid_defaults();fs.medium=medium;fs.obstacle=p;fs.nx=50;fs.ny=25;fs.x=0;fs.y=0;fs.z=.005;fs.width=.1;fs.height=.05;fs.depth=.01;LabId fid=apply((LabCommand){.kind=LAB_SET_FLUID_STUDY,.fluid_study=fs});
   LabCfd *c=NULL;r=lab_cfd_create(lab_project(e),fid,&c);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code&&c);const LabCfdGrid *grid=lab_cfd_grid(c);size_t solid=0,wrong=0;
   for(unsigned j=0;j<grid->ny;j++)for(unsigned i=0;i<grid->nx;i++){double x=(i+.5)*.002,y=(j+.5)*.002;bool in_hole=hypot(x-.05,y-.025)<.008;solid+=grid->solid[j*grid->nx+i];if(grid->solid[j*grid->nx+i]==in_hole)wrong++;}
   CHECK(!wrong);printf("  CFD classification of the cut plate (50 x 25 cells): %zu solid, %zu fluid cells in the hole, every cell as the analytic profile says\n",solid,(size_t)(grid->nx*grid->ny)-solid);checks++;
   lab_cfd_destroy(c);
  }
 }
}
/* a quarter plate in tension with the quarter hole made by a cut: K_t at (r, 0), against Heywood's finite-width value; the supports and the load are
   on faces of the plate extrude, written before the cut */
static void test_kirsch(void){
 const double R=.01,HW=.1,T=.0005,S0=100e6,dw=2*R/(2*HW),target=(2+pow(1-dw,3))/(1-dw);
 fresh();LabId p=part("Kirsch plate");LabId sa=sketch(p,"Quarter plate");LabId rr=rect(sa,"0","0","100 mm","200 mm");LabId a=extrude(p,sa,"0.5 mm","Plate thickness");
 LabId sb=sketch(p,"Hole");circle(sb,"0","0","10 mm");LabId b=extrude(p,sb,"2 mm","Hole tool");
 {LabFeature f=*lab_feature(lab_project(e),b);f.symmetric=true;apply((LabCommand){.kind=LAB_EDIT_FEATURE,.id=b,.feature=f});}
 LabId region,study=study_on(p,.02,2,&region);
 LabStructuralStudy def=*lab_structural_study(lab_project(e),study);def.local_x=R;def.local_y=0;def.local_z=T/2;def.local_radius=.02;def.local_size=.002;def.tolerance=1e-10;def.iterations=40000;
 apply((LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=study,.structural_study=def});
 LabStructuralBC bc={.study=study,.region=region,.selector=0,.generator=a,.element=rr,.role=LAB_SURFACE_SIDE,.tolerance=1e-9};
 bc.side=3;bc.mask=1;apply((LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=bc});        /* x = 0: ux */
 bc.side=0;bc.mask=2;apply((LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=bc});        /* y = 0: uy */
 bc.element=0;bc.side=0;bc.role=LAB_SURFACE_START;bc.mask=4;apply((LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc=bc});   /* z = 0: uz */
 apply((LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=study,.region=region,.selector=0,.generator=a,.element=rr,.side=2,.role=LAB_SURFACE_SIDE,.type=1,.y=S0,.tolerance=1e-9}});
 LabId cut=boolean(p,LAB_FEATURE_CUT,a,b,"Quarter plate with hole");
 profile_is(&ok(cut)->profile,100*200-25*LAB_PI,NAN,NAN,"the quarter plate with the quarter hole");
 LabStructuralResult *result=NULL;LabResult r=lab_structural_solve(lab_project(e),cache,study,NULL,&result);if(r.code)fprintf(stderr,"%s\n",r.message);CHECK(!r.code&&result);
 double start[3]={R,0,T/2},end[3]={R+1e-5,0,T/2},axial[3]={0,0,1};LabSclResult scl;CHECK(!lab_structural_scl(result,start,end,axial,0,&scl).code);
 const double *basis[3]={scl.axial,scl.tangent,scl.normal},*m=scl.membrane;double S[3][3]={{m[0],m[3],m[5]},{m[3],m[1],m[4]},{m[5],m[4],m[2]}},syy=0;
 for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)syy+=basis[i][1]*S[i][j]*basis[j][1];
 double kt=syy/S0;printf("  Kirsch quarter plate (hole by a cut, supports on faces of the plate extrude), T10, h 20 mm, 2 mm at the hole: %zu nodes, K_t %.4f against Heywood %.4f (%.2f %%)\n",result->mesh.node_count,kt,target,100*(kt-target)/target);
 CHECK(fabs(kt-target)/target<.05);checks++;
 lab_structural_result_destroy(result);
}
/* the project file keeps corners (a rectangle corner up to 3) and Booleans: save, load, the same records and the same evaluated profile */
static void test_persistence(void){
 fresh();LabId p=part("Saved"),s=sketch(p,"Plate profile"),r=rect(s,"0","0","100 mm","50 mm");corner(s,LAB_FILLET,r,2,0,0,"5 mm");LabId ch=corner(s,LAB_CHAMFER,r,3,0,0,"3 mm");
 LabId a=extrude(p,s,"10 mm","Plate");LabId sh=sketch(p,"Hole profile");circle(sh,"30 mm","25 mm","6 mm");LabId b=extrude(p,sh,"10 mm","Hole");LabId cut=boolean(p,LAB_FEATURE_CUT,a,b,"Drilled");
 double area=ok(cut)->profile.area;close_to(area,(5000-spandrel(5)-4.5-36*LAB_PI)*MM*MM,EXACT,"saved plate area");
 CHECK(!lab_save(e,"build/cad-boolean.lab").code);LabEditor *copy=lab_editor_create();CHECK(copy&&!lab_load(copy,"build/cad-boolean.lab").code);
 const LabSketchConstraint *c=lab_constraint(lab_project(copy),ch);CHECK(c&&c->type==LAB_CHAMFER&&c->a_point==3&&!strcmp(c->expression,"3 mm"));
 const LabFeature *f=lab_feature(lab_project(copy),cut);CHECK(f&&f->type==LAB_FEATURE_CUT&&f->input==a&&f->reference==b);
 LabCadCache *other=lab_cad_cache_create();CHECK(other&&!lab_cad_update(other,lab_project(copy)).code);const LabEvaluatedFeature *v=lab_cad_feature(other,cut);CHECK(v&&!v->status.code&&v->profile.area==area);
 lab_cad_cache_destroy(other);lab_editor_destroy(copy);checks+=3;
 puts("  persistence: a fillet at rectangle corner 3, a chamfer at corner 4 and a cut saved and loaded: the same records, the same profile to the bit");
}
int main(void){
 test_corners();test_persistence();test_booleans();test_placements();test_consumers();test_kirsch();
 lab_cad_cache_destroy(cache);lab_editor_destroy(e);
 printf("PASS cad boolean: %u checks: fillets and chamfers exact, profile Booleans exact (arcs, touching, collinear, coincident circles), one-sweep solid Booleans and every refusal, FEM, CFD, STL, supports after a cut, Kirsch\n",checks);
 return 0;
}
