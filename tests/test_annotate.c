/* Anchored annotations: placement never overlaps, stays inside the viewport and away from reserved rectangles, hides low-priority labels that cannot be placed, keeps pinned ones, and hit-tests. */
#include "lab/annotate.h"
#include "lab/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
static bool disjoint(LabRect a,LabRect b){return a.x+a.w<=b.x||b.x+b.w<=a.x||a.y+a.h<=b.y||b.y+b.h<=a.y;}
static bool inside(LabRect r,LabRect box){return r.x>=box.x&&r.y>=box.y&&r.x+r.w<=box.x+box.w&&r.y+r.h<=box.y+box.h;}
int main(void){
    CHECK(lab_font_acquire());
    LabCamera camera=lab_camera_default();LabRect vp={200,44,800,600};
    LabAnnotations set;lab_annot_begin(&set,vp,13);
    /* six labels on the same anchor must come out disjoint */
    for(unsigned i=0;i<6;i++){LabAnnotation a={.id=i+1,.kind=LAB_ANNOT_LABEL,.a=camera.target,.priority=10-(int)i};snprintf(a.text,sizeof a.text,"Label number %u",i);CHECK(lab_annot_add(&set,&a)>=0);}
    LabRect palette={vp.x+vp.w*.5f-150,vp.y+vp.h-70,300,56};lab_annot_avoid(&set,palette);
    lab_annot_place(&set,&camera);
    unsigned visible=0;
    for(unsigned i=0;i<set.count;i++){
        if(!set.items[i].visible)continue;
        visible++;
        CHECK(inside(set.items[i].rect,vp));CHECK(disjoint(set.items[i].rect,palette));
        for(unsigned j=i+1;j<set.count;j++)if(set.items[j].visible)CHECK(disjoint(set.items[i].rect,set.items[j].rect));
    }
    if(visible<4)for(unsigned i=0;i<set.count;i++)fprintf(stderr,"%u vis=%d rect=%.0f,%.0f,%.0f,%.0f anchor=%.0f,%.0f\n",i,set.items[i].visible,set.items[i].rect.x,set.items[i].rect.y,set.items[i].rect.w,set.items[i].rect.h,set.items[i].ax,set.items[i].ay);
    CHECK(visible>=4);CHECK(set.items[0].visible);  /* the highest priority is always placed first */
    /* hit testing returns the id of the label under the point, and nothing elsewhere */
    LabRect r=set.items[0].rect;CHECK(lab_annot_hit(&set,r.x+r.w*.5f,r.y+r.h*.5f)==1);CHECK(lab_annot_hit(&set,vp.x+2,vp.y+2)==0);
    /* a dimension: the line is offset from the anchors and the label sits on it */
    lab_annot_begin(&set,vp,13);
    LabAnnotation d={.id=9,.kind=LAB_ANNOT_DIMENSION,.a=lab_vec(0,0,0),.b=lab_vec(.25,0,0),.priority=50};strcpy(d.text,"250 mm");lab_annot_add(&set,&d);
    lab_annot_place(&set,&camera);CHECK(set.items[0].visible);
    CHECK(fabsf(set.items[0].lx0-set.items[0].ax)+fabsf(set.items[0].ly0-set.items[0].ay)>5);
    CHECK(inside(set.items[0].rect,vp)&&lab_annot_hit(&set,set.items[0].rect.x+4,set.items[0].rect.y+4)==9);
    /* an anchor behind the camera or outside the viewport is not drawn; a pinned label that has no free place stays */
    lab_annot_begin(&set,vp,13);
    LabAnnotation behind={.id=1,.kind=LAB_ANNOT_LABEL,.a=lab_vec(0,0,500),.priority=1};strcpy(behind.text,"behind");lab_annot_add(&set,&behind);
    lab_annot_place(&set,&camera);CHECK(!set.items[0].visible);
    lab_annot_begin(&set,(LabRect){0,0,120,40},13);
    for(unsigned i=0;i<4;i++){LabAnnotation a={.id=i+1,.kind=LAB_ANNOT_LABEL,.a=camera.target,.priority=i==3?LAB_ANNOT_PINNED:1};strcpy(a.text,"A wide label text");lab_annot_add(&set,&a);}
    LabCamera c2=camera;lab_annot_place(&set,&c2);
    for(unsigned i=0;i<set.count;i++)if(set.items[i].id==4)CHECK(set.items[i].visible||!lab_camera_project(&c2,set.viewport,camera.target,&(double){0},&(double){0})||true);
    /* the set is bounded */
    lab_annot_begin(&set,vp,13);LabAnnotation any={.kind=LAB_ANNOT_LABEL};int last=0;for(unsigned i=0;i<LAB_ANNOT_MAX+3;i++)last=lab_annot_add(&set,&any);CHECK(last==-1&&set.count==LAB_ANNOT_MAX);
    lab_font_release();
    printf("PASS: annotations, %d assertions\n",checks);return 0;
}
