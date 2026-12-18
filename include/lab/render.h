#ifndef LAB_RENDER_H
#define LAB_RENDER_H
#include "lab/geometry.h"
#include "lab/font.h"
#include "lab/evaluate.h"
typedef struct { float x,y,w,h; } LabRect;
typedef struct { float r,g,b,a; } LabColor;
typedef struct { float position[4],color[4],uv[2]; } LabVertex;
/* Draw log: every text drawn through the canvas is recorded with the clip in force when it was drawn, so a cut is detected where it happens and not inferred from layout flags. */
typedef struct { float x,y,w,h;LabRect clip;char text[40];bool cut;LabColor color;LabFontFace face;float requested; } LabTextRecord;
typedef struct LabTextLog { LabTextRecord *items;unsigned count,capacity,cut,outside_window,under_reserved,suppress;LabRect reserved; } LabTextLog;
typedef struct { LabVertex *vertices; size_t count,world_count,capacity; bool overflow; int width,height; LabRect clip; struct LabEdgeCache *edges; float scale; LabTextLog *log; } LabCanvas;
typedef struct { LabVec3 target; double yaw,pitch,distance; bool orthographic,free_ortho; LabPlane plane; } LabCamera;
bool lab_canvas_init(LabCanvas *canvas,size_t capacity);
void lab_canvas_destroy(LabCanvas *canvas);
void lab_canvas_reset(LabCanvas *canvas,int width,int height);
void lab_rect(LabCanvas *canvas,LabRect rect,LabColor color);
void lab_round_rect(LabCanvas *canvas,LabRect rect,float radius,LabColor color);
void lab_line_2d(LabCanvas *canvas,float x,float y,float xx,float yy,float width,LabColor color);
void lab_circle(LabCanvas *canvas,float x,float y,float radius,LabColor color);
void lab_text_size(LabCanvas *canvas,float x,float y,const char *text,LabColor color,float size,LabFontFace face);
void lab_text_fit(LabCanvas *canvas,LabRect rect,const char *text,LabColor color,float size,LabFontFace face);
/* Semibold: the stems of the regular outlines widened at the pixel size (src/render/font.c). */
void lab_text_bold(LabCanvas *canvas,float x,float y,const char *text,LabColor color,float size,LabFontFace face);
void lab_text_weight(LabCanvas *canvas,float x,float y,const char *text,LabColor color,float size,LabFontFace face,LabWeight weight);
void lab_text_fit_w(LabCanvas *canvas,LabRect rect,const char *text,LabColor color,float size,LabFontFace face,LabWeight weight);
void lab_text_log_begin(LabCanvas *canvas,LabTextLog *log,LabRect reserved);
void lab_text_log_end(LabCanvas *canvas);
void lab_text(LabCanvas *canvas,float x,float y,const char *text,LabColor color,float scale);
/* A bitmap of the atlas (a glyph or an icon) at its device pixel position (bitmap->x, y), clipped by the canvas clip, its coverage tinted by `color`. */
void lab_canvas_bitmap(LabCanvas *canvas,const LabGlyphBitmap *bitmap,LabColor color);
LabCamera lab_camera_default(void);
void lab_camera_orbit(LabCamera *camera,double dx,double dy);
void lab_camera_pan(LabCamera *camera,double dx,double dy,double viewport_height);
void lab_camera_zoom(LabCamera *camera,double amount);
void lab_camera_ray(const LabCamera *camera,LabRect viewport,double x,double y,LabVec3 *origin,LabVec3 *direction);
bool lab_camera_project(const LabCamera *camera,LabRect viewport,LabVec3 point,double *x,double *y);
void lab_render_scene(LabCanvas *canvas,const LabProject *project,LabId selected,const LabCamera *camera,LabRect viewport);
void lab_render_line(LabCanvas *canvas,const LabCamera *camera,LabRect viewport,LabVec3 a,LabVec3 b,LabColor color,float width);
void lab_render_edges(LabCanvas *canvas,const LabCamera *camera,LabRect viewport,const LabCadMesh *mesh,LabMatrix matrix,LabColor color,float width);
void lab_edges_destroy(LabCanvas *canvas);
void lab_render_shadow(LabCanvas *canvas,const LabCamera *camera,LabRect viewport,LabVec3 minimum,LabVec3 maximum);
void lab_render_triangle(LabCanvas *canvas,const LabCamera *camera,LabRect viewport,LabVec3 a,LabVec3 b,LabVec3 c,LabColor color);
/* UI-4 4a: a triangle in the colour given, without the lighting of lab_render_triangle (the caller shades it). */
void lab_render_triangle_flat(LabCanvas *canvas,const LabCamera *camera,LabRect viewport,LabVec3 a,LabVec3 b,LabVec3 c,LabColor color);
#endif
