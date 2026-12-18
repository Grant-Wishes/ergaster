#include "lab/font.h"
#include "lab/platform.h"
#include "lab/utf8.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Text is rasterised on demand at the exact size in device pixels of the display it is drawn on (never scaled from a larger bitmap), with the baseline on a pixel row and, for small sizes,
   the pen on a pixel column: a stem then covers the same pixels wherever it occurs. The coverage goes through a curve chosen by the polarity of the text (light on dark is lifted, dark on
   light is left alone) because the framebuffer blends in the gamma encoding, where light text would otherwise look thinner than dark text of the same weight. The glyphs live in a shelf atlas
   that grows while the application runs; the platform uploads it again when lab_font_revision changes.
   Every face has a slot per weight: a weight whose own file is bundled is drawn from it (JetBrains Mono ships static Regular, Medium and SemiBold); a weight without its file is
   synthesised from the regular outlines (Inter is the variable file, whose default instance is the regular: static Inter-Medium.ttf and Inter-SemiBold.ttf dropped into
   assets/fonts are picked up without a code change). */
enum { SLOT_INTER,SLOT_INTER_MEDIUM,SLOT_INTER_SEMIBOLD,SLOT_MONO,SLOT_MONO_MEDIUM,SLOT_MONO_SEMIBOLD,SLOTS,ADV_N=0x3000,TABLE=1<<15,SHELVES=512 };
typedef struct { unsigned char *data;stbtt_fontinfo info;float upem_inv,ascent,xheight;bool ok;LabWeight weight;unsigned char known[ADV_N];float adv[ADV_N]; } Slot;
typedef struct { uint64_t key;int16_t x,y,bx,by;uint8_t w,h,state; } Entry;
typedef struct { int y,h,x; } Shelf;
static const char *const files[SLOTS]={"assets/fonts/Inter.ttf","assets/fonts/Inter-Medium.ttf","assets/fonts/Inter-SemiBold.ttf",
    "assets/fonts/JetBrainsMono-Regular.ttf","assets/fonts/JetBrainsMono-Medium.ttf","assets/fonts/JetBrainsMono-SemiBold.ttf"};
/* Stem widening per weight, as a fraction of the em, and the extra advance that goes with it. */
static const float embolden[LAB_WEIGHT_COUNT]={0,.011f,.024f},weight_advance[LAB_WEIGHT_COUNT]={0,.005f,.011f};
/* Coverage exponents (output = coverage ^ exponent) for dark text on light and light text on dark. */
static float gamma_dark=.90f,gamma_light=.72f;
static unsigned references;
static unsigned char *atlas,lut[2][256];
static Slot slots[SLOTS];
static Entry *table;static unsigned used;
static Shelf shelves[SHELVES];static unsigned shelf_count;static int next_shelf_y;
static unsigned revision;static bool reset_pending;

static unsigned char *read_font(const char *leaf){
    char path[LAB_PATH_CAP];if(!lab_resource_path(path,sizeof path,leaf))return NULL;
    FILE *f=fopen(path,"rb");if(!f)return NULL;
    if(fseek(f,0,SEEK_END)){fclose(f);return NULL;}long size=ftell(f);
    if(size<=0||size>4*1024*1024||fseek(f,0,SEEK_SET)){fclose(f);return NULL;}
    unsigned char *data=malloc((size_t)size);
    if(data&&fread(data,1,(size_t)size,f)!=(size_t)size){free(data);data=NULL;}
    fclose(f);return data;
}
static bool load_slot(unsigned i){
    Slot *s=&slots[i];if(s->ok)return true;
    unsigned char *data=read_font(files[i]);if(!data)return false;
    if(!stbtt_InitFont(&s->info,data,stbtt_GetFontOffsetForIndex(data,0))){free(data);return false;}
    s->data=data;s->upem_inv=stbtt_ScaleForMappingEmToPixels(&s->info,1);s->weight=(LabWeight)(i%LAB_WEIGHT_COUNT);
    int a,d,gap;stbtt_GetFontVMetrics(&s->info,&a,&d,&gap);s->ascent=a*s->upem_inv;
    int x0,y0,x1,y1;s->xheight=stbtt_GetCodepointBox(&s->info,'x',&x0,&y0,&x1,&y1)?y1*s->upem_inv:.5f;
    memset(s->known,0,sizeof s->known);s->ok=true;return true;
}
static void clear_atlas(void){
    memset(atlas,0,(size_t)LAB_ATLAS_W*LAB_ATLAS_H);memset(table,0,TABLE*sizeof *table);used=0;shelf_count=0;
    /* Reserved opaque texels let solid geometry share one bounded draw stream; the first shelf starts after them. */
    atlas[0]=atlas[1]=atlas[LAB_ATLAS_W]=atlas[LAB_ATLAS_W+1]=255;
    shelves[0]=(Shelf){0,4,4};shelf_count=1;next_shelf_y=4;reset_pending=false;revision++;
}
bool lab_font_acquire(void){
    if(references){references++;return true;}
    atlas=malloc((size_t)LAB_ATLAS_W*LAB_ATLAS_H);table=calloc(TABLE,sizeof *table);
    if(!atlas||!table||!load_slot(SLOT_INTER)||!load_slot(SLOT_MONO)){free(atlas);free(table);atlas=NULL;table=NULL;for(unsigned i=0;i<SLOTS;i++){free(slots[i].data);memset(&slots[i],0,sizeof slots[i]);}return false;}
    for(unsigned i=0;i<SLOTS;i++)if(i!=SLOT_INTER&&i!=SLOT_MONO)(void)load_slot(i);   /* the weights that have their own file; the others are synthesised */
    for(unsigned c=0;c<256;c++){float v=c/255.f;lut[0][c]=(unsigned char)(255*powf(v,gamma_dark)+.5f);lut[1][c]=(unsigned char)(255*powf(v,gamma_light)+.5f);}
    clear_atlas();references=1;return true;
}
void lab_font_release(void){
    if(references&&!--references){free(atlas);free(table);atlas=NULL;table=NULL;for(unsigned i=0;i<SLOTS;i++){free(slots[i].data);memset(&slots[i],0,sizeof slots[i]);}used=0;}
}
void lab_font_frame(void){if(atlas&&reset_pending)clear_atlas();}
const unsigned char *lab_font_pixels(int *w,int *h){if(w)*w=LAB_ATLAS_W;if(h)*h=LAB_ATLAS_H;return atlas;}
unsigned lab_font_revision(void){return revision;}

/* The slot of a face at a weight: its own file when bundled, else the regular one (the weight is then synthesised). */
static Slot *face_slot(unsigned base,LabWeight weight){
    if(weight>LAB_WEIGHT_REGULAR&&weight<LAB_WEIGHT_COUNT&&slots[base+weight].ok)return &slots[base+weight];
    return slots[base].ok?&slots[base]:NULL;
}
static Slot *slot_for(LabFontFace face,LabWeight weight){
    if(face>LAB_FONT_MONO||!atlas)return NULL;
    return face_slot(face==LAB_FONT_MONO?SLOT_MONO:SLOT_INTER,weight);
}
static bool has_glyph(Slot *s,uint32_t cp){return cp>=32&&stbtt_FindGlyphIndex(&s->info,(int)cp)!=0;}
static unsigned slot_index(const Slot *s){return (unsigned)(s-slots);}
static bool is_inter(const Slot *s){return slot_index(s)<SLOT_MONO;}
/* The slot that draws a character: the face's own, else the other face at the same weight (JetBrains Mono has the arrows, the triangles, ⋯, ✓, ✕, ⌂ and ⌘ that Inter lacks; Inter the
   letters the monospaced face lacks). A character neither has is drawn as the box of a missing glyph. */
static Slot *slot_for_char(LabFontFace face,LabWeight weight,uint32_t cp){
    Slot *s=slot_for(face,weight);if(!s||has_glyph(s,cp))return s;
    Slot *other=face_slot(is_inter(s)?SLOT_MONO:SLOT_INTER,weight);return other&&has_glyph(other,cp)?other:s;
}
/* A weight drawn from the regular outlines of a slot (the stems widened at the pixel size) */
static bool synthesised(const Slot *s,LabWeight weight){return s->weight!=weight;}
/* Inter's dynamic metrics (rsms.me/inter/dynamic-metrics): tracking in em as a function of the size. The bundled file is the text master, so the larger the size the tighter it wants to be. */
static float tracking_em(const Slot *s,float size){return is_inter(s)?-.0223f+.185f*expf(-.1745f*size):0;}
static float advance_em(Slot *s,uint32_t cp,bool *missing){
    if(cp<ADV_N&&s->known[cp]){*missing=s->known[cp]==2;return s->adv[cp];}
    int g=cp<32?0:stbtt_FindGlyphIndex(&s->info,(int)cp),aw=0,lsb;float v;bool miss=!g;
    if(g){stbtt_GetGlyphHMetrics(&s->info,g,&aw,&lsb);v=aw*s->upem_inv;}else v=.7f;
    if(cp<ADV_N){s->known[cp]=miss?2:1;s->adv[cp]=v;}
    *missing=miss;return v;
}
LabGlyph lab_font_glyph_w(LabFontFace face,uint32_t cp,float size,LabWeight weight){
    if(weight>=LAB_WEIGHT_COUNT)weight=LAB_WEIGHT_REGULAR;Slot *s=slot_for_char(face,weight,cp);if(!s||size<=0)return (LabGlyph){0};
    bool missing;float a=advance_em(s,cp,&missing);
    return (LabGlyph){.advance=(a+tracking_em(s,size)+(synthesised(s,weight)?weight_advance[weight]:0))*size,.missing=missing};
}
LabGlyph lab_font_glyph(LabFontFace face,uint32_t cp,float size){return lab_font_glyph_w(face,cp,size,LAB_WEIGHT_REGULAR);}
float lab_font_width_w(LabFontFace face,const char *text,float size,LabWeight weight){
    float width=0,line=0;size_t n=strlen(text);
    for(size_t i=0;i<n;){uint32_t cp;size_t b=lab_utf8_decode(text+i,n-i,&cp);if(!b){b=1;cp=0xfffd;}i+=b;
        if(cp=='\n'){if(line>width)width=line;line=0;}else line+=lab_font_glyph_w(face,cp,size,weight).advance;}
    return line>width?line:width;
}
float lab_font_width(LabFontFace face,const char *text,float size){return lab_font_width_w(face,text,size,LAB_WEIGHT_REGULAR);}
size_t lab_font_fit_w(LabFontFace face,const char *text,float size,float width,LabWeight weight){
    size_t i=0,n=strlen(text);float x=0;
    while(i<n){uint32_t cp;size_t b=lab_utf8_decode(text+i,n-i,&cp);if(!b){b=1;cp=0xfffd;}float advance=lab_font_glyph_w(face,cp,size,weight).advance;if(x+advance>width)break;x+=advance;i+=b;}
    return i;
}
size_t lab_font_fit(LabFontFace face,const char *text,float size,float width){return lab_font_fit_w(face,text,size,width,LAB_WEIGHT_REGULAR);}
float lab_font_ascent(LabFontFace face,float size){Slot *s=slot_for(face,LAB_WEIGHT_REGULAR);return s?s->ascent*size:size*.9f;}

static bool place(int w,int h,int *x,int *y){
    int hh=(h+3)&~3;w+=1;
    for(unsigned i=0;i<shelf_count;i++){Shelf *s=&shelves[i];if(s->h>=hh&&s->h<=hh+8&&s->x+w<=LAB_ATLAS_W){*x=s->x;*y=s->y;s->x+=w;return true;}}
    if(shelf_count>=SHELVES||next_shelf_y+hh>LAB_ATLAS_H||w>LAB_ATLAS_W)return false;
    shelves[shelf_count]=(Shelf){next_shelf_y,hh,w};*x=0;*y=next_shelf_y;next_shelf_y+=hh+1;shelf_count++;return true;
}
static unsigned phases_for(float px){return px<18?1:4;}
static Entry *find(uint64_t key,bool *fresh){
    unsigned i=(unsigned)((key*0x9e3779b97f4a7c15ull)>>49)&(TABLE-1);
    for(unsigned n=0;n<TABLE;n++,i=(i+1)&(TABLE-1)){Entry *e=&table[i];if(e->state&&e->key==key){*fresh=false;return e;}if(!e->state){*fresh=true;return e;}}
    return NULL;
}
static bool rasterise(Slot *s,uint32_t cp,float px,LabWeight weight,bool light,unsigned phase,unsigned phases,Entry *e){
    int g=cp<32?0:stbtt_FindGlyphIndex(&s->info,(int)cp);
    if(!g){e->state=2;return true;}
    float sx=px*s->upem_inv,sy=sx;
    /* Light vertical hinting: the x-height is brought to a whole number of pixels so that the horizontal strokes of most lower-case letters are crisp; the baseline is already on a pixel row. */
    if(px<=26){float xh=s->xheight*px,target=fmaxf(1,roundf(xh)),k=target/fmaxf(xh,.01f);if(k<.93f)k=.93f;if(k>1.07f)k=1.07f;sy*=k;}
    float emb=synthesised(s,weight)?embolden[weight]*px:0,shift=(float)phase/phases-emb*.5f;
    int x0,y0,x1,y1;stbtt_GetGlyphBitmapBoxSubpixel(&s->info,g,sx,sy,shift,0,&x0,&y0,&x1,&y1);
    int w=x1-x0,h=y1-y0;if(w<0)w=0;if(h<0)h=0;
    if(w>200||h>200)return false;
    if(w&&h){
        int bw=w+(emb>0?1:0);unsigned char *buf=calloc((size_t)bw*h,1);if(!buf)return false;
        stbtt_MakeGlyphBitmapSubpixel(&s->info,buf,w,h,bw,sx,sy,shift,0,g);
        if(emb>0){float f=emb>1?1:emb;for(int y=0;y<h;y++){unsigned char *row=buf+(size_t)y*bw;for(int x=bw-1;x>0;x--){float v=row[x]+f*row[x-1];row[x]=(unsigned char)(v>255?255:v+.5f);}}w=bw;}
        int ax,ay;if(!place(w,h,&ax,&ay)){free(buf);return false;}
        const unsigned char *map=lut[light?1:0];
        for(int y=0;y<h;y++)for(int x=0;x<w;x++)atlas[(size_t)(ay+y)*LAB_ATLAS_W+ax+x]=map[buf[(size_t)y*bw+x]];
        free(buf);e->x=(int16_t)ax;e->y=(int16_t)ay;revision++;
    }
    e->bx=(int16_t)x0;e->by=(int16_t)y0;e->w=(uint8_t)w;e->h=(uint8_t)h;e->state=1;return true;
}
bool lab_font_bitmap(LabFontFace face,uint32_t cp,float px,LabWeight weight,bool light,float pen_x,int baseline_y,LabGlyphBitmap *out){
    if(weight>=LAB_WEIGHT_COUNT)return false;Slot *s=slot_for_char(face,weight,cp);if(!s||px<=0||!table)return false;
    unsigned phases=phases_for(px);int ix=(int)floorf(pen_x);unsigned q=(unsigned)((pen_x-ix)*phases+.5f);if(q>=phases){q=0;ix++;}
    unsigned px8=(unsigned)(px*8+.5f);if(px8>4095)px8=4095;
    uint64_t key=(uint64_t)cp|((uint64_t)slot_index(s)<<21)|((uint64_t)weight<<24)|((uint64_t)(light?1:0)<<26)|((uint64_t)q<<27)|((uint64_t)px8<<29);   /* below bit 41: lab_font_atlas_bitmap keys have the top bit */
    bool fresh;Entry *e=find(key,&fresh);if(!e){reset_pending=true;return false;}
    if(fresh){
        if(used>TABLE/2){reset_pending=true;return false;}
        *e=(Entry){.key=key};
        if(!rasterise(s,cp,px,weight,light,q,phases,e)){memset(e,0,sizeof *e);reset_pending=true;return false;}
        used++;
    }
    if(e->state==2)return false;
    out->x=ix+e->bx;out->y=baseline_y+e->by;out->w=e->w;out->h=e->h;
    out->u0=e->x/(float)LAB_ATLAS_W;out->v0=e->y/(float)LAB_ATLAS_H;out->u1=(e->x+e->w)/(float)LAB_ATLAS_W;out->v1=(e->y+e->h)/(float)LAB_ATLAS_H;
    return true;
}
bool lab_font_atlas_bitmap(uint64_t key,int w,int h,bool light,LabAtlasFill fill,void *user,LabGlyphBitmap *out){
    if(!table||!fill||w<=0||h<=0||w>255||h>255)return false;
    key|=1ull<<63;bool fresh;Entry *e=find(key,&fresh);if(!e){reset_pending=true;return false;}
    if(fresh){
        if(used>TABLE/2){reset_pending=true;return false;}
        unsigned char *buf=calloc((size_t)w*h,1);if(!buf)return false;
        if(!fill(user,buf,w,h)){free(buf);return false;}
        int ax,ay;if(!place(w,h,&ax,&ay)){free(buf);reset_pending=true;return false;}
        const unsigned char *map=lut[light?1:0];
        for(int y=0;y<h;y++)for(int x=0;x<w;x++)atlas[(size_t)(ay+y)*LAB_ATLAS_W+ax+x]=map[buf[(size_t)y*w+x]];
        free(buf);*e=(Entry){.key=key,.x=(int16_t)ax,.y=(int16_t)ay,.w=(uint8_t)w,.h=(uint8_t)h,.state=1};used++;revision++;
    }
    out->x=out->y=0;out->w=e->w;out->h=e->h;
    out->u0=e->x/(float)LAB_ATLAS_W;out->v0=e->y/(float)LAB_ATLAS_H;out->u1=(e->x+e->w)/(float)LAB_ATLAS_W;out->v1=(e->y+e->h)/(float)LAB_ATLAS_H;
    return true;
}
size_t lab_font_memory(void){size_t m=atlas?(size_t)LAB_ATLAS_W*LAB_ATLAS_H+TABLE*sizeof(Entry):0;for(unsigned i=0;i<SLOTS;i++)if(slots[i].ok)m+=sizeof(Slot);return m;}
