#include "../src/app/app.h"
#include "lab/font.h"
#include "lab/utf8.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"design:%d %s\n",__LINE__,#x);exit(1);}}while(0)
static double linear(double n){return n<=.04045?n/12.92:pow((n+.055)/1.055,2.4);}
static double luminance(LabColor c){return .2126*linear(c.r)+.7152*linear(c.g)+.0722*linear(c.b);}
static double contrast(LabColor a,LabColor b){double x=luminance(a),y=luminance(b);return (fmax(x,y)+.05)/(fmin(x,y)+.05);}
/* UI-1b: every foreground meets 4.5:1 on the backgrounds it is drawn on, disabled text and control borders 3:1, in both themes (the tokens are the single source of the colours). */
static void contrast_tokens(void){
    for(unsigned th=LAB_THEME_DARK;th<=LAB_THEME_LIGHT;th++){
        lab_theme_set((LabThemeMode)th,false);const LabDesign *d=lab_design();
        const LabColor *fg[]={&d->text,&d->muted,&d->accent,&d->success,&d->warning,&d->error,&d->info};
        const LabColor *bg[]={&d->window,&d->surface,&d->secondary,&d->raised,&d->viewport,&d->hover,&d->selection};
        for(unsigned i=0;i<sizeof fg/sizeof *fg;i++)for(unsigned j=0;j<sizeof bg/sizeof *bg;j++){if(contrast(*fg[i],*bg[j])<4.5)fprintf(stderr,"theme %u fg %u on bg %u: %.2f\n",th,i,j,contrast(*fg[i],*bg[j]));CHECK(contrast(*fg[i],*bg[j])>=4.5);}
        CHECK(contrast(d->text,d->active)>=4.5);
        CHECK(contrast(d->success,d->success_bg)>=4.5&&contrast(d->warning,d->warning_bg)>=4.5&&contrast(d->error,d->error_bg)>=4.5&&contrast(d->info,d->info_bg)>=4.5&&contrast(d->accent,d->info_bg)>=4.5);
        CHECK(contrast(d->muted,d->neutral_bg)>=4.5&&contrast(d->text,d->neutral_bg)>=4.5);
        CHECK(contrast(d->on_primary,d->primary)>=4.5&&contrast(d->on_primary,d->primary_hover)>=4.5&&contrast(d->on_primary,d->primary_active)>=4.5);
        for(unsigned j=0;j<sizeof bg/sizeof *bg;j++){if(contrast(d->disabled,*bg[j])<3)fprintf(stderr,"theme %u disabled on bg %u: %.2f\n",th,j,contrast(d->disabled,*bg[j]));CHECK(contrast(d->disabled,*bg[j])>=3);}
        CHECK(contrast(d->border_strong,d->surface)>=3&&contrast(d->border_strong,d->raised)>=3&&contrast(d->border_strong,d->secondary)>=3);
    }
}
/* The type scale: nothing under 13 points, the base text 14 (Standard) or 16 (Large), and the controls grow with the text. */
static void type_scale(void){
    for(unsigned m=LAB_TEXT_STANDARD;m<LAB_TEXT_SIZE_COUNT;m++){
        lab_text_size_set((LabTextSize)m);const LabDesign *d=lab_design();
        CHECK(d->t_caption>=13&&d->t_mono>=13&&d->t_body>=14&&d->t_headline>d->t_body&&d->t_title>d->t_headline&&d->t_display>d->t_title&&d->t_body>d->t_caption);
        CHECK(d->h_compact>=d->t_body*1.9f&&d->h_control>=d->t_body*2&&d->h_primary>d->h_control&&d->lead>=1.3f);
    }
    lab_text_size_set(LAB_TEXT_LARGE);float big=lab_design()->t_body,control=lab_design()->h_control;lab_text_size_set(LAB_TEXT_STANDARD);CHECK(big>lab_design()->t_body&&control>lab_design()->h_control);
}
/* ui7: Inter and JetBrains Mono. Every character the interface writes is drawn by one of the two faces at every weight (a character a face lacks comes from the other: Inter has no ▸ ▾ ⋯ ✕ ⌂,
   JetBrains Mono has them), so no box of a missing glyph; the monospaced face keeps its 0.6 em advance at every weight because each weight is its own static file (a synthesised weight
   would be wider), and its weights draw different stems. */
static void faces(void){
    CHECK(lab_font_acquire());
    static const char *const used[]={"·","×","≤","≥","±","°","²","³","ν","μ","→","←","▸","▾","▶","■","⋯","✓","✕","⌂","⌘","‹","›","…","—","–","Ω","π","≈","∞","√","Δ","σ","ε","τ","θ","é","Å"};
    for(unsigned f=LAB_FONT_UI;f<=LAB_FONT_MONO;f++)for(unsigned w=0;w<LAB_WEIGHT_COUNT;w++)for(size_t i=0;i<sizeof used/sizeof *used;i++){
        uint32_t cp;CHECK(lab_utf8_decode(used[i],strlen(used[i]),&cp));LabGlyph g=lab_font_glyph_w((LabFontFace)f,cp,14,(LabWeight)w);
        if(g.missing)fprintf(stderr,"face %u weight %u: no glyph for %s\n",f,w,used[i]);CHECK(!g.missing&&g.advance>0);
        LabGlyphBitmap b;CHECK(lab_font_bitmap((LabFontFace)f,cp,14,(LabWeight)w,false,5,100,&b)&&b.w>0&&b.h>0);}
    for(unsigned w=0;w<LAB_WEIGHT_COUNT;w++)CHECK(fabsf(lab_font_width_w(LAB_FONT_MONO,"0Il1O",14,(LabWeight)w)-5*.6f*14)<1e-3f);   /* JetBrains Mono: 600 units of 1000 */
    LabGlyphBitmap r,sb;CHECK(lab_font_bitmap(LAB_FONT_MONO,'l',28,LAB_WEIGHT_REGULAR,false,5,100,&r)&&lab_font_bitmap(LAB_FONT_MONO,'l',28,LAB_WEIGHT_SEMIBOLD,false,5,100,&sb));
    const unsigned char *atlas=lab_font_pixels(NULL,NULL);double ink[2]={0,0};const LabGlyphBitmap *bm[2]={&r,&sb};
    for(unsigned k=0;k<2;k++){int ax=(int)lroundf(bm[k]->u0*LAB_ATLAS_W),ay=(int)lroundf(bm[k]->v0*LAB_ATLAS_H);for(int y=0;y<bm[k]->h;y++)for(int x=0;x<bm[k]->w;x++)ink[k]+=atlas[(size_t)(ay+y)*LAB_ATLAS_W+ax+x];}
    CHECK(ink[1]>ink[0]*1.15);   /* the SemiBold file has heavier stems than the Regular one */
    lab_font_release();
}
/* B1: at scale 1 and 2 every glyph quad is made of whole device pixels and its texture rectangle is texel exact, so the glyph reaches the screen as it was rasterised; the glyph is rasterised at the device size. */
static void text_on_the_pixel_grid(void){
    CHECK(lab_font_acquire());
    for(unsigned scale=1;scale<=2;scale++){
        LabCanvas c;CHECK(lab_canvas_init(&c,65536));lab_canvas_reset(&c,400,200);c.scale=(float)scale;LabColor ink={1,1,1,1};
        lab_text_size(&c,10.3f,20.7f,"Hamburgefonts 250 mm ÅΩ",ink,14,LAB_FONT_UI);lab_text_weight(&c,12.4f,60.2f,"Hamburgefonts 250 mm",ink,13,LAB_FONT_MONO,LAB_WEIGHT_MEDIUM);lab_text_bold(&c,11.1f,100.9f,"Sketch",ink,20,LAB_FONT_UI);
        CHECK(c.count>=6*20);
        for(size_t i=0;i<c.count;i++){const LabVertex *v=&c.vertices[i];float dx=(v->position[0]+1)*.5f*400*scale,dy=(1-v->position[1])*.5f*200*scale;
            CHECK(fabsf(dx-roundf(dx))<2e-3f&&fabsf(dy-roundf(dy))<2e-3f);float u=v->uv[0]*LAB_ATLAS_W,t=v->uv[1]*LAB_ATLAS_H;CHECK(fabsf(u-roundf(u))<2e-3f&&fabsf(t-roundf(t))<2e-3f);}
        LabCanvas again;CHECK(lab_canvas_init(&again,65536));lab_canvas_reset(&again,400,200);again.scale=(float)scale;lab_text_size(&again,10.3f,20.7f,"Hamburgefonts 250 mm ÅΩ",ink,14,LAB_FONT_UI);
        for(size_t i=0;i<again.count;i++)CHECK(!memcmp(again.vertices[i].position,c.vertices[i].position,sizeof c.vertices[i].position));
        lab_canvas_destroy(&again);lab_canvas_destroy(&c);
    }
    LabGlyphBitmap b;CHECK(lab_font_bitmap(LAB_FONT_UI,'H',28,LAB_WEIGHT_REGULAR,false,5,100,&b));CHECK(b.h>=19&&b.h<=22&&b.y+b.h==100);   /* cap height .727 em at 28 px */
    CHECK(!lab_font_bitmap(LAB_FONT_UI,0x1f600,14,LAB_WEIGHT_REGULAR,false,5,100,&b));
    LabGlyphBitmap light;CHECK(lab_font_bitmap(LAB_FONT_UI,'l',14,LAB_WEIGHT_REGULAR,true,5,100,&light)&&lab_font_bitmap(LAB_FONT_UI,'l',14,LAB_WEIGHT_REGULAR,false,5,100,&b));
    CHECK(light.w==b.w&&light.h==b.h&&(light.u0!=b.u0||light.v0!=b.v0));  /* one bitmap per polarity */
    lab_font_release();
}
#include "ui_state.h"
int main(void){
    lab_test_ui_state();
    for(unsigned i=LAB_THEME_DARK;i<=LAB_THEME_LIGHT;i++){lab_theme_set(i,false);const LabDesign *d=lab_design();CHECK(contrast(d->text,d->surface)>7);CHECK(contrast(d->muted,d->surface)>4.5);CHECK(contrast(d->accent,d->selection)>4.5);CHECK(d->body>=16&&d->control>=32);}
    lab_theme_set(LAB_THEME_SYSTEM,true);CHECK(lab_design()->dark);lab_theme_set(LAB_THEME_SYSTEM,false);CHECK(!lab_design()->dark);
    for(unsigned width=1080;width<=1920;width+=210){LabShell s=lab_shell_layout(width,720,236,330,false);CHECK(s.workspace.w>=400&&s.navigation.x+s.navigation.w==s.workspace.x&&s.workspace.x+s.workspace.w==s.inspector.x);CHECK(s.status.y>=s.workspace.y+s.workspace.h);}
    LabLayout l=lab_layout((LabRect){0,0,100,80},true,8,10);LabRect r=lab_layout_next(&l,20);CHECK(r.x==10&&r.y==10&&r.w==80&&r.h==20);r=lab_layout_next(&l,100);CHECK(r.y==38&&r.h==32);CHECK(lab_layout_remaining(&l).h==0);
    char text[64];double n=0;lab_format_quantity(text,sizeof text,.08,"m");CHECK(!strcmp(text,"80 mm"));CHECK(lab_parse_quantity(text,"m",&n)&&fabs(n-.08)<1e-12);lab_format_quantity(text,sizeof text,.00018,"m3");CHECK(!strcmp(text,"180000 mm³"));CHECK(lab_parse_quantity("2500 mA","A",&n)&&n==2.5);CHECK(lab_parse_quantity("2 µF","F",&n)&&fabs(n-2e-6)<1e-15);CHECK(lab_parse_quantity("70 GPa","Pa",&n)&&n==70e9);CHECK(lab_parse_quantity("200 MPa","Pa",&n)&&n==200e6);CHECK(!lab_parse_quantity("12 V","A",&n));CHECK(!lab_parse_quantity("nan","V",&n));CHECK(!lab_parse_quantity("1e309","",&n));
    lab_format_quantity(text,sizeof text,250000000,"Pa");CHECK(!strcmp(text,"250 MPa"));
    lab_format_quantity(text,sizeof text,.0000021,"m");CHECK(!strcmp(text,"2.1 µm"));CHECK(lab_parse_quantity(text,"m",&n)&&fabs(n-2.1e-6)<1e-18);
    lab_format_percent_change(text,sizeof text,0,2);CHECK(strstr(text,"n/a"));lab_format_percent_change(text,sizeof text,1e-20,1);CHECK(strstr(text,"n/a"));lab_format_percent_change(text,sizeof text,1,1.25);CHECK(!strcmp(text,"+25%"));CHECK(lab_plot_tick_step(9,4)==2.5);
    LabCanvas clip;CHECK(lab_canvas_init(&clip,65536));lab_canvas_reset(&clip,400,300);clip.clip=(LabRect){100,80,120,100};LabColor ink={1,1,1,1};
    lab_circle(&clip,100,100,80,ink);lab_line_2d(&clip,0,0,400,300,15,ink);lab_round_rect(&clip,(LabRect){70,70,190,150},30,ink);lab_text_fit(&clip,(LabRect){0,85,390,30},"Scientific viewport content may not paint over panels",ink,14,LAB_FONT_UI);
    CHECK(clip.count>0&&!clip.overflow);for(size_t i=0;i<clip.count;i++){float x=(clip.vertices[i].position[0]+1)*200,y=(1-clip.vertices[i].position[1])*150;CHECK(x>=99.999&&x<=220.001&&y>=79.999&&y<=180.001);}lab_canvas_destroy(&clip);
    LabUi code={.focus=7300,.text_id=7300};CHECK(lab_ui_insert(&code,"s0 = dt;"));lab_ui_event(&code,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER});CHECK(strchr(code.edit,'\n')&&!code.commit);lab_ui_event(&code,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ENTER,.ctrl=true});CHECK(code.commit==7300);
    CHECK(lab_font_acquire());CHECK(lab_font_width(LAB_FONT_UI,"Wide",16)>lab_font_width(LAB_FONT_UI,"iii",16));float w=lab_font_width(LAB_FONT_UI,"μm",16);CHECK(fabs(lab_font_width(LAB_FONT_UI,"μm",32)-w*2)<.03*w*2&&fabs(lab_font_width(LAB_FONT_MONO,"mm",32)-2*lab_font_width(LAB_FONT_MONO,"mm",16))<1e-4);CHECK(lab_font_fit(LAB_FONT_UI,"μm",16,w-.1)==2);CHECK(lab_font_glyph(LAB_FONT_UI,0x4e2d,16).missing);int aw,ah;CHECK(lab_font_pixels(&aw,&ah)&&aw==LAB_ATLAS_W&&ah==LAB_ATLAS_H);CHECK(lab_font_memory()<8*1024*1024);lab_font_release();
    LabPlotTransform t={-2,8,-10,10,{20,30,500,200}};float x,y;CHECK(lab_plot_point(&t,3,5,&x,&y)&&x==270&&y==80);double X,Y;CHECK(lab_plot_value(&t,x,y,&X,&Y)&&X==3&&Y==5);t.x1=t.x0;CHECK(!lab_plot_point(&t,0,0,&x,&y));
    for(unsigned i=1;i<LAB_ICON_COUNT;i++)CHECK(lab_icon_lookup(lab_icon_name(i))==i);
    CHECK(lab_icon_lookup("unknown")==LAB_ICON_NONE);
    LabUi u={.focus=1};CHECK(lab_ui_insert(&u,"AμB"));lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_LEFT});lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_BACKSPACE});CHECK(!strcmp(u.edit,"AB")&&u.cursor==1);lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_RIGHT,.shift=true});char selection[16];lab_ui_copy_selection(&u,selection,sizeof selection);CHECK(!strcmp(selection,"B"));CHECK(lab_ui_insert(&u,"Ω"));CHECK(!strcmp(u.edit,"AΩ"));lab_ui_event(&u,&(LabEvent){.kind=LAB_EVENT_KEY,.key=LAB_KEY_ESCAPE});CHECK(!u.focus);
    LabApp a;CHECK(lab_app_init(&a,NULL,false));a.ui.focus=50;lab_app_switch_workspace(&a,LAB_WORKSPACE_CODE);CHECK(a.workspace==LAB_WORKSPACE_CODE&&!a.ui.focus);CHECK(!strcmp(lab_workspace_presentation(a.workspace)->name,"Code"));a.sketch_mode=true;lab_app_switch_workspace(&a,LAB_WORKSPACE_AGENT);CHECK(a.workspace==LAB_WORKSPACE_CODE);a.sketch_mode=false;lab_app_standard_view(&a,4);CHECK(a.camera.orthographic&&a.camera.free_ortho);char output[4096];CHECK(!lab_console(a.editor,"part.create Test",output,sizeof output).code);CHECK(!lab_console(a.editor,"sketch.create 1 XY Profile",output,sizeof output).code);CHECK(!lab_console(a.editor,"sketch.rect 2 0 0 \"300 mm\" \"30 mm\"",output,sizeof output).code);CHECK(!lab_cad_update(a.cad,lab_project(a.editor)).code);a.viewport=(LabRect){236,44,714,712};a.sketch_mode=true;a.selected_feature=2;a.camera.free_ortho=false;a.camera.plane=LAB_XY;lab_app_frame_selection(&a,false);double px,py;CHECK(lab_camera_project(&a.camera,a.viewport,lab_vec(.3,.03,0),&px,&py)&&px<a.viewport.x+a.viewport.w-60&&py>a.viewport.y+60);a.sketch_mode=false;a.saved_serial=lab_editor_content_serial(a.editor);LabEditor *old=a.editor;CHECK(lab_app_open_project(&a,".local/missing-phase7.lab").code&&a.editor==old);lab_app_destroy(&a);
    contrast_tokens();type_scale();text_on_the_pixel_grid();faces();
    printf("PASS design: %u assertions (theme, layout, fonts, units, icons, keyboard, presentation, plots, open rollback)\n",checks);return 0;
}
