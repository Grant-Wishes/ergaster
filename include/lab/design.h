#ifndef LAB_DESIGN_H
#define LAB_DESIGN_H
#include "lab/render.h"
typedef enum { LAB_THEME_SYSTEM,LAB_THEME_DARK,LAB_THEME_LIGHT } LabThemeMode;
/* The text size setting: every size, control height and row height of the UI-1 surfaces comes from the tokens, so one switch resizes them together. */
typedef enum { LAB_TEXT_STANDARD,LAB_TEXT_LARGE,LAB_TEXT_SIZE_COUNT } LabTextSize;
typedef struct {
    LabColor window,surface,secondary,raised,border,border_strong,text,muted,disabled;
    LabColor accent,selection,hover,active,success,warning,error,info;
    LabColor viewport,grid_major,grid_minor,axis[3],plot[6],solid,edge,shadow;
    float tiny,small,normal,large,padding,row,section,radius,border_width,control;
    float body,small_text,heading,title,mono,numeric;
    /* UI-1 tokens, logical points. Type scale (Standard): display 30 (one key number or verdict word per screen), title 20, headline 16, body 14, caption 13 (the floor, never smaller), mono 14 (numbers in fields, tables and code: the same optical size as the body in Inter);
       Large: 34 / 24 / 18 / 16 / 15 / 16. Lead (line height over size) 1.35. Grid of 4. Controls 28 (compact) / 32 / 40 (primary), taller with Large text: they come from the tokens, never from literals.
       Cards 12, controls 8. Semantic colours are shared by all surfaces; a status is never colour alone (the kit always adds a word). Every foreground meets 4.5:1 on the backgrounds it is drawn on (3:1 for disabled text
       and for the border of a control): tests/test_design.c checks the tokens of both themes. */
    float t_display,t_title,t_headline,t_body,t_caption,t_mono,lead,h_pill,h_row;
    float s1,s2,s3,s4,s5,s6,s7;
    float r_control,r_card,h_compact,h_control,h_primary,toolbar_h,status_h;
    LabColor primary,primary_hover,primary_active,on_primary,scrim,ghost;
    LabColor success_bg,warning_bg,error_bg,info_bg,neutral_bg;
    bool dark;
} LabDesign;
const LabDesign *lab_design(void);
void lab_text_size_set(LabTextSize size);
LabTextSize lab_text_size_mode(void);
const char *lab_text_size_name(LabTextSize size);
LabTextSize lab_text_size_load(void);
bool lab_text_size_save(LabTextSize size);
void lab_theme_set(LabThemeMode mode,bool system_dark);
LabThemeMode lab_theme_mode(void);
const char *lab_theme_name(LabThemeMode mode);
LabThemeMode lab_theme_load(void);
bool lab_theme_save(LabThemeMode mode);
/* Small sequential layout subset, in logical units. Negative space never escapes. */
typedef struct { LabRect rect;float cursor,gap;bool vertical; } LabLayout;
LabRect lab_inset(LabRect rect,float padding);
LabLayout lab_layout(LabRect rect,bool vertical,float gap,float padding);
LabRect lab_layout_next(LabLayout *layout,float size);
LabRect lab_layout_remaining(const LabLayout *layout);
LabRect lab_layout_cell(LabRect rect,unsigned index,unsigned count,float gap);
typedef struct { LabRect navigation,workspace,inspector,status,command;float left,right; } LabShell;
LabShell lab_shell_layout(float width,float height,float left,float right,bool console);
typedef struct { double x0,x1,y0,y1;LabRect rect; } LabPlotTransform;
bool lab_plot_point(const LabPlotTransform *t,double x,double y,float *px,float *py);
bool lab_plot_value(const LabPlotTransform *t,float px,float py,double *x,double *y);
void lab_format_quantity(char *out,size_t capacity,double value,const char *unit);
void lab_format_quantity_range(char *out,size_t capacity,double lo,double hi,const char *unit);
void lab_format_percent_change(char *out,size_t capacity,double before,double after);
double lab_plot_tick_step(double span,unsigned intervals);
/* Bare values use the authoritative unit; explicit suffixes accept SI prefixes. */
bool lab_parse_quantity(const char *text,const char *unit,double *value);
#endif
