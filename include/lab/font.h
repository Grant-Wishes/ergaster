#ifndef LAB_FONT_H
#define LAB_FONT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Glyph atlas shared by text and solid geometry (the opaque texels at the top left, see lab_font_pixels). */
#define LAB_ATLAS_W 2048
#define LAB_ATLAS_H 2048
/* UI: Inter. MONO: JetBrains Mono, for the text of the model, the numbers of fields and tables and code (its x-height is Inter's, its advance 0.6 em at every weight). */
typedef enum { LAB_FONT_UI, LAB_FONT_MONO } LabFontFace;
/* A weight is drawn from its own static file when one is bundled (JetBrains Mono Regular, Medium, SemiBold); otherwise it is synthesised from the regular outlines (Inter is a variable font and the
   rasteriser reads its default instance): the stems are widened by a fraction of the em at the pixel size, never by drawing twice. */
typedef enum { LAB_WEIGHT_REGULAR,LAB_WEIGHT_MEDIUM,LAB_WEIGHT_SEMIBOLD,LAB_WEIGHT_COUNT } LabWeight;
/* Layout metrics: logical units, linear in the size apart from the tracking curve of Inter, independent of the display scale. */
typedef struct { float advance;bool missing; } LabGlyph;
/* A glyph rasterised at the exact device pixel size and placed on the device pixel grid: x, y are device pixels (absolute), w, h the bitmap size, u/v the atlas rectangle (texel exact). */
typedef struct { int x,y,w,h;float u0,v0,u1,v1; } LabGlyphBitmap;
/* Trusted bundled fonts only. Rasterization is isolated from UI/core. */
bool lab_font_acquire(void);
void lab_font_release(void);
/* Start of a frame: a full atlas is emptied here, never in the middle of a frame (the vertices already emitted refer to it). */
void lab_font_frame(void);
const unsigned char *lab_font_pixels(int *width,int *height);
/* Changes whenever the atlas gained glyphs (or was emptied): the platform uploads it again. */
unsigned lab_font_revision(void);
LabGlyph lab_font_glyph(LabFontFace face,uint32_t codepoint,float size);
LabGlyph lab_font_glyph_w(LabFontFace face,uint32_t codepoint,float size,LabWeight weight);
float lab_font_width(LabFontFace face,const char *text,float size);
float lab_font_width_w(LabFontFace face,const char *text,float size,LabWeight weight);
size_t lab_font_fit(LabFontFace face,const char *text,float size,float width);
size_t lab_font_fit_w(LabFontFace face,const char *text,float size,float width,LabWeight weight);
/* Distance from the top of the text box to the baseline, logical units. */
float lab_font_ascent(LabFontFace face,float size);
/* The bitmap of a glyph for a pen at pen_x (device pixels, fractional) on the integer device row baseline_y. `px` is the em size in device pixels (logical size times the display scale). Returns false for a glyph the face does not have, or when the atlas is full this frame. */
bool lab_font_bitmap(LabFontFace face,uint32_t codepoint,float px,LabWeight weight,bool light_on_dark,float pen_x,int baseline_y,LabGlyphBitmap *out);
/* A bitmap that is not a glyph (an icon, src/ui/icons.c) in the same atlas, cached under `key` (the caller's; it never meets a glyph's key): `fill` writes its w*h coverage (0..255, rows from
   the top) the first time; the polarity curve of the text is applied as for a glyph. `out` gets the size and the atlas rectangle; its x, y are the caller's to set. False when the atlas is
   full this frame (it is emptied at the next one) or `fill` fails. */
typedef bool (*LabAtlasFill)(void *user,unsigned char *coverage,int w,int h);
bool lab_font_atlas_bitmap(uint64_t key,int w,int h,bool light_on_dark,LabAtlasFill fill,void *user,LabGlyphBitmap *out);
size_t lab_font_memory(void);
#endif
