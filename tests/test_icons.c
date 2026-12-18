/* The icon set and its rasteriser (src/ui/icons.c, the table generated from assets/icons by tools/generate_icons.py): every name draws a shape, every shape draws at the sizes of
   the interface and stays inside its grid, holes are holes (the mask of the filled style, the even-odd rule), edges on the pixel grid are exact (no blur at 16 points), the area of
   a shape is right, and the quad lands on whole device pixels at scale 1 and 2. */
#include "lab/icons.h"
#include "lab/font.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"icons:%d %s\n",__LINE__,#x);exit(1);}}while(0)

static unsigned char *raster(const LabIconShape *s,int px){unsigned char *c=malloc((size_t)px*px);CHECK(c&&s&&lab_icon_raster(s->layers,s->count,px,c));return c;}
static unsigned at(const unsigned char *c,int px,float ux,float uy){int i=(int)floorf(ux*px/24),j=(int)floorf(uy*px/24);return c[(size_t)j*px+i];}   /* the pixel under a point of the grid */
static double area(const unsigned char *c,int px){double s=0;for(int i=0;i<px*px;i++)s+=c[i]/255.;return s;}
static unsigned partial(const unsigned char *c,int px){unsigned n=0;for(int i=0;i<px*px;i++)n+=c[i]>0&&c[i]<255;return n;}

static void table(void){
    CHECK(lab_icon_shape_count()==95);   /* the 93 of the set and pause, step */
    for(unsigned i=0;i<lab_icon_shape_count();i++){const LabIconShape *s=lab_icon_shape_at(i);CHECK(s&&s->count>0&&lab_icon_shape_named(s->name)==s);
        for(unsigned j=0;j<i;j++)CHECK(strcmp(s->name,lab_icon_shape_at(j)->name));
        for(unsigned k=0;k<s->count;k++){const LabIconLayer *l=&s->layers[k];CHECK(l->verbs[0]=='M'&&l->opacity>0&&l->opacity<=1&&(l->flags&(LAB_ICON_LAYER_FILL|LAB_ICON_LAYER_STROKE)));
            if(l->flags&LAB_ICON_LAYER_STROKE)CHECK(l->stroke_width>.5f&&l->stroke_width<4);}}
    CHECK(!lab_icon_shape(LAB_ICON_NONE)&&!lab_icon_shape(LAB_ICON_COUNT));
    for(unsigned i=1;i<LAB_ICON_COUNT;i++){CHECK(lab_icon_shape((LabIcon)i)!=NULL);CHECK(lab_icon_lookup(lab_icon_name((LabIcon)i))==i);}
    CHECK(lab_icon_shape(LAB_ICON_DOWN)==lab_icon_shape_named("chevron-down")&&lab_icon_shape(LAB_ICON_PLAY)==lab_icon_shape_named("run")&&lab_icon_shape(LAB_ICON_MEETS)==lab_icon_shape_named("meets"));
    /* every shape of the set is reachable by a name of the interface */
    for(unsigned i=0;i<lab_icon_shape_count();i++){bool used=false;for(unsigned k=1;k<LAB_ICON_COUNT&&!used;k++)used=lab_icon_shape((LabIcon)k)==lab_icon_shape_at(i);if(!used)fprintf(stderr,"unused shape %s\n",lab_icon_shape_at(i)->name);CHECK(used);}
}
/* The box of a shape in grid units: its points (control points included, so the curve is inside) grown by the half width of each stroke. */
static void bounds(const LabIconShape *s,float b[4]){
    b[0]=b[1]=1e9f;b[2]=b[3]=-1e9f;
    for(unsigned k=0;k<s->count;k++){const LabIconLayer *l=&s->layers[k];if(l->flags&LAB_ICON_LAYER_KNOCK)continue;size_t n=0;for(const char *v=l->verbs;*v;v++)n+=*v=='C'?3:*v=='Z'?0:1;
        float g=l->flags&LAB_ICON_LAYER_STROKE?l->stroke_width*.5f:0;
        for(size_t i=0;i<n;i++){float x=l->points[2*i],y=l->points[2*i+1];b[0]=fminf(b[0],x-g);b[1]=fminf(b[1],y-g);b[2]=fmaxf(b[2],x+g);b[3]=fmaxf(b[3],y+g);}}
}
/* Every shape at the sizes of the interface: something drawn, and nothing beyond its own box (no pixel whose centre is more than half a pixel outside it); the boxes keep to the grid
   (the set draws in 2..22; strokes, caps and the hatch of a wall reach a little beyond, never more than half a unit out of it). */
static void sizes(void){
    static const int px[]={11,12,14,16,20,22,24,32,48,96};
    for(unsigned i=0;i<lab_icon_shape_count();i++){const LabIconShape *s=lab_icon_shape_at(i);float b[4];bounds(s,b);
        if(b[0]<-.5f||b[1]<-.5f||b[2]>24.5f||b[3]>24.5f)fprintf(stderr,"%s: box %.2f %.2f %.2f %.2f\n",s->name,b[0],b[1],b[2],b[3]);CHECK(b[0]>=-.5f&&b[1]>=-.5f&&b[2]<=24.5f&&b[3]<=24.5f);
        for(unsigned z=0;z<sizeof px/sizeof *px;z++){int n=px[z];float k=n/24.f;unsigned char *c=raster(s,n);double a=area(c,n);CHECK(a>n*n*.02);
            for(int j=0;j<n;j++)for(int x=0;x<n;x++)if(c[j*n+x]&&(x+.5f<b[0]*k-.5f||x+.5f>b[2]*k+.5f||j+.5f<b[1]*k-.5f||j+.5f>b[3]*k+.5f)){fprintf(stderr,"%s at %d: ink at %d,%d out of its box\n",s->name,n,x,j);CHECK(!"ink out of the box");}
            free(c);}}
    unsigned char one;CHECK(!lab_icon_raster(lab_icon_shape(LAB_ICON_ADD)->layers,lab_icon_shape(LAB_ICON_ADD)->count,0,&one));
    unsigned char *big=malloc(257*257);CHECK(!lab_icon_raster(lab_icon_shape(LAB_ICON_ADD)->layers,1,257,big));free(big);
    LabIconLayer bad={"MQ",(const float[]){0,0,1,1},0,1,LAB_ICON_LAYER_FILL};unsigned char out[16*16];CHECK(!lab_icon_raster(&bad,1,16,out));   /* a verb the table never has */
}
/* Holes: what the mask of the filled style cuts out is transparent, whatever is behind. */
static void holes(void){
    unsigned char *c=raster(lab_icon_shape(LAB_ICON_MEETS),48);   /* a disc with the check cut out */
    CHECK(at(c,48,10.8f,15.1f)==0&&at(c,48,13.5f,12.4f)<40);      /* on the check: a hole */
    CHECK(at(c,48,12,6)==255&&at(c,48,6,12)==255&&at(c,48,12,19)==255);   /* the disc around it */
    CHECK(at(c,48,1,1)==0&&at(c,48,22.6f,22.6f)==0);free(c);
    c=raster(lab_icon_shape(LAB_ICON_SETTINGS),48);                 /* the gear: its hub cut out, its ring drawn back */
    CHECK(at(c,48,12,12)==0&&at(c,48,12.4f,9.05f)==255&&at(c,48,12,5.5f)==255);free(c);
    c=raster(lab_icon_shape(LAB_ICON_FAILS),48);                    /* the square with the cross cut out */
    CHECK(at(c,48,12,12)==0&&at(c,48,6,6)==255&&at(c,48,18,6)==255);free(c);
    c=raster(lab_icon_shape(LAB_ICON_UNDETERMINED),48);             /* the diamond with the question mark cut out: its dot */
    CHECK(at(c,48,12,15.8f)==0&&at(c,48,7,12)==255);free(c);
    /* the fill rules: two squares in one path, the same turn */
    static const float rings[]={2,2,22,2,22,22,2,22,7,7,17,7,17,17,7,17},reverse[]={2,2,22,2,22,22,2,22,7,7,7,17,17,17,17,7};unsigned char out[24*24];
    LabIconLayer l={"MLLLZMLLLZ",rings,0,1,LAB_ICON_LAYER_FILL};CHECK(lab_icon_raster(&l,1,24,out));CHECK(at(out,24,12,12)==255&&at(out,24,4,12)==255&&at(out,24,1,1)==0);
    l.flags|=LAB_ICON_LAYER_EVENODD;CHECK(lab_icon_raster(&l,1,24,out));CHECK(at(out,24,12,12)==0&&at(out,24,4,12)==255&&at(out,24,1,1)==0);
    l=(LabIconLayer){"MLLLZMLLLZ",reverse,0,1,LAB_ICON_LAYER_FILL};CHECK(lab_icon_raster(&l,1,24,out));CHECK(at(out,24,12,12)==0&&at(out,24,4,12)==255);   /* non-zero, the inner square turning back */
    /* a knock layer takes away only what is under it, a half-opaque layer paints half */
    LabIconLayer two[2]={{"MLLLZ",rings,0,1,LAB_ICON_LAYER_FILL},{"MLLLZ",rings+8,0,1,LAB_ICON_LAYER_FILL|LAB_ICON_LAYER_KNOCK}};CHECK(lab_icon_raster(two,2,24,out));CHECK(at(out,24,12,12)==0&&at(out,24,4,4)==255);
    two[1].flags=LAB_ICON_LAYER_FILL;two[0].opacity=.5f;two[1].opacity=.5f;CHECK(lab_icon_raster(two,2,24,out));CHECK(abs((int)at(out,24,4,4)-128)<=1&&abs((int)at(out,24,12,12)-191)<=1);   /* .5 over .5 = .75 */
}
/* Crisp: an edge on the pixel grid is exact (no partial pixel at all), a stroke's round caps end where they should, and the area is the area. */
static void crisp(void){
    static const float square[]={3,3,21,3,21,21,3,21};unsigned char out[48*48];LabIconLayer l={"MLLLZ",square,0,1,LAB_ICON_LAYER_FILL};
    CHECK(lab_icon_raster(&l,1,16,out));CHECK(partial(out,16)==0&&fabs(area(out,16)-144)<1e-9);   /* 3..21 units are 2..14 pixels at 16 */
    CHECK(lab_icon_raster(&l,1,24,out));CHECK(partial(out,24)==0&&fabs(area(out,24)-324)<1e-9);
    CHECK(lab_icon_raster(&l,1,32,out));CHECK(partial(out,32)==0&&fabs(area(out,32)-576)<1e-9);
    /* stop: a square 6..18 with corners of 2.2, stroked 2 wide: 14 units across with corners of 3.2, an area of 196 - (4 - pi) 3.2^2 */
    double expected=196-(4-LAB_PI)*3.2*3.2;
    unsigned char *c=raster(lab_icon_shape(LAB_ICON_STOP),24);CHECK(fabs(area(c,24)-expected)<expected*.01);
    for(int j=0;j<24;j++)for(int i=0;i<24;i++){bool in=i>=6&&i<18&&j>=6&&j<18,out_=i<4||i>=20||j<4||j>=20;if(in)CHECK(c[j*24+i]==255);if(out_)CHECK(c[j*24+i]==0);}
    free(c);
    c=raster(lab_icon_shape(LAB_ICON_STOP),16);CHECK(fabs(area(c,16)-expected*16*16/576)<expected*16*16/576*.015);CHECK(partial(c,16)<=4*12);   /* only the ring of edge pixels is partial */
    for(int j=4;j<12;j++)for(int i=4;i<12;i++)CHECK(c[j*16+i]>=250);   /* full inside (beside a rounded corner the chords of the flattened arc may take a hundredth) */
    free(c);
    /* add: two bars 5..19 stroked 2.25 with round caps, so the ink ends at 3.875 and 20.125 */
    c=raster(lab_icon_shape(LAB_ICON_ADD),24);
    for(int j=0;j<24;j++)for(int i=0;i<24;i++)if(i<3||i>20||j<3||j>20)CHECK(c[j*24+i]==0);
    CHECK(c[11*24+12]==255&&c[12*24+12]==255&&c[11*24+5]==255&&c[11*24+18]==255&&c[11*24+3]>0&&c[11*24+3]<64);
    free(c);
}
/* The quad: one icon is six vertices in the colour asked, on whole device pixels, texel exact, centred in its box, at scale 1 and 2; a clipped icon draws nothing. */
static void quad(void){
    LabCanvas c;CHECK(lab_canvas_init(&c,4096));
    for(int scale=1;scale<=2;scale++){
        c.scale=(float)scale;lab_canvas_reset(&c,400,200);   /* the canvas is in points, its scale the device pixels per point */LabColor ink={.2f,.4f,.6f,1};
        lab_icon(&c,LAB_ICON_PLAY,(LabRect){10.3f,20.7f,16,16},ink);CHECK(c.count==6&&!c.overflow);
        float x0=1e9f,y0=1e9f,x1=-1e9f,y1=-1e9f;
        for(size_t i=0;i<c.count;i++){const LabVertex *v=&c.vertices[i];CHECK(v->color[0]==ink.r&&v->color[1]==ink.g&&v->color[2]==ink.b&&v->color[3]==1);
            float x=(v->position[0]+1)*.5f*400*scale,y=(1-v->position[1])*.5f*200*scale;CHECK(fabsf(x-roundf(x))<1e-3f&&fabsf(y-roundf(y))<1e-3f);
            x0=fminf(x0,x);y0=fminf(y0,y);x1=fmaxf(x1,x);y1=fmaxf(y1,y);
            float u=v->uv[0]*LAB_ATLAS_W,w=v->uv[1]*LAB_ATLAS_H;CHECK(fabsf(u-roundf(u))<1e-2f&&fabsf(w-roundf(w))<1e-2f);}
        CHECK(fabsf(x1-x0-16*scale)<1e-3f&&fabsf(y1-y0-16*scale)<1e-3f);
        CHECK(fabsf((x0+x1)*.5f-18.3f*scale)<=.5f&&fabsf((y0+y1)*.5f-28.7f*scale)<=.5f);
        /* the atlas holds the coverage of the rasteriser (through the polarity curve of the text: zero stays zero) */
        int aw,ah;const unsigned char *atlas=lab_font_pixels(&aw,&ah);float u0=1e9f,v0=1e9f;for(size_t i=0;i<6;i++){u0=fminf(u0,c.vertices[i].uv[0]);v0=fminf(v0,c.vertices[i].uv[1]);}
        int ax=(int)lroundf(u0*aw),ay=(int)lroundf(v0*ah),px=16*scale;unsigned char *r=raster(lab_icon_shape(LAB_ICON_PLAY),px);
        for(int j=0;j<px;j++)for(int i=0;i<px;i++){unsigned char a=atlas[(size_t)(ay+j)*aw+ax+i],b=r[j*px+i];CHECK((a==0)==(b==0)&&(b<255||a==255));}
        free(r);
        /* the same icon again: the cached bitmap, the same texels */
        float uv0=c.vertices[0].uv[0];lab_icon(&c,LAB_ICON_PLAY,(LabRect){100,20,16,16},ink);CHECK(c.count==12&&c.vertices[6].uv[0]==uv0);
        /* outside the clip: nothing; NONE and a transparent colour: nothing */
        c.clip=(LabRect){0,0,50,50};size_t before=c.count;lab_icon(&c,LAB_ICON_ADD,(LabRect){200,100,16,16},ink);lab_icon(&c,LAB_ICON_NONE,(LabRect){10,10,16,16},ink);
        lab_icon(&c,LAB_ICON_ADD,(LabRect){10,10,16,16},(LabColor){0,0,0,0});CHECK(c.count==before);
        /* half inside the clip: the quad is cut at the clip, still texel exact */
        lab_icon(&c,LAB_ICON_ADD,(LabRect){42,10,16,16},ink);CHECK(c.count==before+6);
        for(size_t i=before;i<c.count;i++){float x=(c.vertices[i].position[0]+1)*.5f*400*scale;CHECK(x<=50*scale+1e-3f);}
    }
    lab_canvas_destroy(&c);
}
int main(void){
    table();sizes();holes();crisp();quad();
    printf("PASS icons: %u assertions (table of %u shapes, sizes, holes, fill rules, crisp edges and areas, the atlas quad at scale 1 and 2)\n",checks,lab_icon_shape_count());return 0;
}
