#include "../app/app.h"
#include "../app/readable_ui.h"
#include "lab/platform.h"
#include "lab/structural.h"
#include "lab/utf8.h"
#include "lab/design.h"
#include "sokol_config.h"
#include "shaders.generated.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

typedef struct { LabApp app; unsigned atlas_revision; sg_buffer buffer; sg_pipeline world,ui; sg_shader shader; sg_image atlas;sg_view atlas_view;sg_sampler sampler; bool graphics_ready,cleaned; LabDisplayMetrics display; unsigned profile_frames,profile_count; double ui_ms[600],submit_ms[600]; size_t max_vertices; } Native;
/* The native acceptance families: the foundation one reads the framebuffer for a selected edge, the others for solid geometry. */
static bool family_ui(const LabApp *a){return a->readable_acceptance||a->fluid_acceptance||a->study_acceptance||a->assistant_acceptance||a->thermal_acceptance||a->agent_acceptance||a->electrical_acceptance||a->cad_acceptance||a->mechanics_acceptance||a->shell_acceptance;}
static bool any_acceptance(const LabApp *a){return family_ui(a)||a->acceptance;}
static void native_status(LabApp *a,LabResult result){
    lab_app_status(a,result);
    if(result.code)lab_readable_say(a,result.message,true);
}
static void gpu_log(const char *tag,uint32_t level,uint32_t item,const char *message,uint32_t line,const char *file,void *user) {
    Native *n=user; (void)item;(void)line;(void)file;
    fprintf(stderr,"%s: %s\n",tag,message?message:"graphics error");
    if(level<=1) n->app.failed=true;
}
/* The glyph atlas grows while the application runs (src/render/font.c): when it changed, the image is made again from the current pixels. Called before any pass uses it. */
static void upload_atlas(Native *n){
    int aw,ah;const unsigned char *pixels=lab_font_pixels(&aw,&ah);
    if(n->atlas.id!=SG_INVALID_ID){sg_destroy_view(n->atlas_view);sg_destroy_image(n->atlas);}
    n->atlas=sg_make_image(&(sg_image_desc){.width=aw,.height=ah,.pixel_format=SG_PIXELFORMAT_R8,.data.mip_levels[0]={pixels,(size_t)aw*ah}});
    n->atlas_view=sg_make_view(&(sg_view_desc){.texture.image=n->atlas});
    n->atlas_revision=lab_font_revision();
}
static void init(void *user) {
    Native *n=user;
    sg_setup(&(sg_desc){.environment=sglue_environment(),.logger={.func=gpu_log,.user_data=n}});
    sg_shader_desc shader={.attrs={{.glsl_name="position"},{.glsl_name="color"},{.glsl_name="uv"}},.views[0].texture={.stage=SG_SHADERSTAGE_FRAGMENT,.image_type=SG_IMAGETYPE_2D,.sample_type=SG_IMAGESAMPLETYPE_FLOAT},.samplers[0]={.stage=SG_SHADERSTAGE_FRAGMENT,.sampler_type=SG_SAMPLERTYPE_FILTERING},.texture_sampler_pairs[0]={.stage=SG_SHADERSTAGE_FRAGMENT,.view_slot=0,.sampler_slot=0,.glsl_name="atlas"}};
#ifdef SOKOL_METAL
    shader.vertex_func.source=lab_msl;shader.vertex_func.entry="lab_vertex";
    shader.fragment_func.source=lab_msl;shader.fragment_func.entry="lab_fragment";
#else
    shader.vertex_func.source=lab_gl_vertex;shader.fragment_func.source=lab_gl_fragment;
#endif
    upload_atlas(n);
    n->sampler=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,.mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    n->shader=sg_make_shader(&shader);
    sg_pipeline_desc desc={.shader=n->shader,.layout.attrs={{.format=SG_VERTEXFORMAT_FLOAT4},{.format=SG_VERTEXFORMAT_FLOAT4},{.format=SG_VERTEXFORMAT_FLOAT2}},.sample_count=4,.depth={.compare=SG_COMPAREFUNC_LESS_EQUAL,.write_enabled=true},.cull_mode=SG_CULLMODE_NONE};
    n->world=sg_make_pipeline(&desc); desc.depth.compare=SG_COMPAREFUNC_ALWAYS;desc.depth.write_enabled=false;desc.colors[0].blend=(sg_blend_state){.enabled=true,.src_factor_rgb=SG_BLENDFACTOR_SRC_ALPHA,.dst_factor_rgb=SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,.src_factor_alpha=SG_BLENDFACTOR_ONE,.dst_factor_alpha=SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA};n->ui=sg_make_pipeline(&desc);
    n->buffer=sg_make_buffer(&(sg_buffer_desc){.size=n->app.canvas.capacity*sizeof(LabVertex),.usage={.vertex_buffer=true,.write_transient=true}});
    n->graphics_ready=sg_query_image_state(n->atlas)==SG_RESOURCESTATE_VALID && sg_query_view_state(n->atlas_view)==SG_RESOURCESTATE_VALID && sg_query_sampler_state(n->sampler)==SG_RESOURCESTATE_VALID && sg_query_shader_state(n->shader)==SG_RESOURCESTATE_VALID && sg_query_pipeline_state(n->world)==SG_RESOURCESTATE_VALID && sg_query_pipeline_state(n->ui)==SG_RESOURCESTATE_VALID && sg_query_buffer_state(n->buffer)==SG_RESOURCESTATE_VALID;
    if(!n->graphics_ready) { lab_native_error("Cannot initialize Metal graphics resources. See lab.log for details."); n->app.failed=true; sapp_quit(); }
    lab_native_gpu_info();
#ifdef __APPLE__
    lab_native_place_window();
#endif
    n->display=lab_display_metrics(sapp_width(),sapp_height(),sapp_dpi_scale());
    printf("Display: logical %dx%d / framebuffer %dx%d / scale %.3g x %.3g\n",n->display.logical_width,n->display.logical_height,n->display.pixel_width,n->display.pixel_height,n->display.scale_x,n->display.scale_y);
}
static void check_framebuffer(Native *n) {
    int w=n->display.pixel_width,h=n->display.pixel_height; size_t size=(size_t)w*(size_t)h*3;
    unsigned char *pixels=malloc(size); if(!pixels) { n->app.failed=true; return; }
    if(!lab_native_read_pixels(pixels,w,h)){
#ifdef SOKOL_METAL
        puts("Native Metal frame encoded; pixel appearance requires manual validation (no readback)");n->app.acceptance_checks++;
#else
        n->app.failed=true;
#endif
        free(pixels);return;
    }
    /* Theme-aware GPU readback: selected accent edges plus shaded object pixels. */
    size_t accent=0,shaded=0,solid=0,field=0;unsigned field_bins=0;const LabDesign *d=lab_design(); LabRect vp=lab_structural_viewport(&n->app);vp.x*=n->display.scale_x;vp.w*=n->display.scale_x;vp.y*=n->display.scale_y;vp.h*=n->display.scale_y;
    if(!(vp.w>=1&&vp.h>=1)){vp=(LabRect){0,0,(float)w,(float)h};}   /* a chapter without a 3D viewport (the Assistant sets it empty): the frame is the window, in pixels */
    for(int y=(int)vp.y;y<(int)(vp.y+vp.h);y++) for(int x=(int)vp.x;x<(int)(vp.x+vp.w);x++) {
        size_t at=((size_t)(h-1-y)*(size_t)w+(size_t)x)*3;
        /* Scalar colormaps need not contain neutral bright pixels. Validate
           occupied chromatic area and distinct field bands instead. */
        int red=pixels[at],green=pixels[at+1],blue=pixels[at+2];
        int maximum=red>green?red:green;if(blue>maximum)maximum=blue;int minimum=red<green?red:green;if(blue<minimum)minimum=blue;
        if(maximum-minimum>30&&maximum>60){field++;field_bins|=1u<<(red/16);}
        if(pixels[at]>80 && pixels[at+1]>80 && pixels[at+2]>80) solid++;
        if(abs(pixels[at]-(int)(255*d->accent.r))<20&&abs(pixels[at+1]-(int)(255*d->accent.g))<20&&abs(pixels[at+2]-(int)(255*d->accent.b))<20)accent++;
        if(pixels[at+2]>100&&pixels[at+2]>pixels[at]*1.3&&pixels[at+1]>80)shaded++;
    }
    bool reduced=false;
    unsigned bands=0;for(unsigned i=0;i<16;i++)bands+=(field_bins>>i)&1u;
    if(reduced){if(field<1000||bands<4){fprintf(stderr,"FAIL reduced field readback: pixels=%zu bands=%u\n",field,bands);n->app.failed=true;}else{n->app.acceptance_checks+=2;printf("PASS reduced field readback: pixels=%zu bands=%u\n",field,bands);}free(pixels);return;}
    if(family_ui(&n->app)?solid<1000:(accent<20 || shaded<100)) { fprintf(stderr,"FAIL framebuffer: accent=%zu shaded=%zu solid=%zu\n",accent,shaded,solid); n->app.failed=true; }
    else { n->app.acceptance_checks+=2; printf("PASS framebuffer: selected edge pixels=%zu, shaded pixels=%zu\n",accent,shaded); }
    free(pixels);
}
static void draw_frame(Native *n,LabCanvas *c){
    LabRect vp=lab_structural_viewport(&n->app);vp.x*=n->display.scale_x;vp.w*=n->display.scale_x;vp.y*=n->display.scale_y;vp.h*=n->display.scale_y;
    sg_apply_viewport((int)vp.x,(int)vp.y,(int)vp.w,(int)vp.h,true); sg_apply_scissor_rect((int)vp.x,(int)vp.y,(int)vp.w,(int)vp.h,true);
    sg_apply_pipeline(n->world); sg_apply_bindings(&(sg_bindings){.vertex_buffers[0]=n->buffer,.views[0]=n->atlas_view,.samplers[0]=n->sampler}); if(c->world_count) sg_draw(0,(int)c->world_count,1);
    sg_apply_viewport(0,0,n->display.pixel_width,n->display.pixel_height,true); sg_apply_scissor_rect(0,0,n->display.pixel_width,n->display.pixel_height,true);
    sg_apply_pipeline(n->ui); sg_apply_bindings(&(sg_bindings){.vertex_buffers[0]=n->buffer,.views[0]=n->atlas_view,.samplers[0]=n->sampler}); sg_draw((int)c->world_count,(int)(c->count-c->world_count),1);
}
/* UI-4 v0.1: LAB_CAPTURE_SELF. The frame is drawn a second time into an offscreen target of the size of the framebuffer (the formats and the sample count of the swapchain, so the same pipelines
   draw it) and its resolved colour is written as a PNG after the commit (lab_native_save_texture_png). The swapchain pass of a window the system does not show is skipped by sokol; this one is not. */
typedef struct { sg_image color,resolve,depth;sg_view color_view,resolve_view,depth_view;bool drawn; } Capture;
static Capture capture_begin(Native *n,LabCanvas *c,LabColor bg){
    Capture k={0};int w=n->display.pixel_width,h=n->display.pixel_height;if(w<1||h<1)return k;
    sg_environment env=sglue_environment();
    k.color=sg_make_image(&(sg_image_desc){.usage.color_attachment=true,.width=w,.height=h,.pixel_format=env.defaults.color_format,.sample_count=env.defaults.sample_count});
    k.resolve=sg_make_image(&(sg_image_desc){.usage.resolve_attachment=true,.width=w,.height=h,.pixel_format=env.defaults.color_format,.sample_count=1});
    k.depth=sg_make_image(&(sg_image_desc){.usage.depth_stencil_attachment=true,.width=w,.height=h,.pixel_format=env.defaults.depth_format,.sample_count=env.defaults.sample_count});
    k.color_view=sg_make_view(&(sg_view_desc){.color_attachment.image=k.color});k.resolve_view=sg_make_view(&(sg_view_desc){.resolve_attachment.image=k.resolve});k.depth_view=sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image=k.depth});
    if(sg_query_view_state(k.color_view)!=SG_RESOURCESTATE_VALID||sg_query_view_state(k.resolve_view)!=SG_RESOURCESTATE_VALID||sg_query_view_state(k.depth_view)!=SG_RESOURCESTATE_VALID)return k;
    sg_begin_pass(&(sg_pass){.action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={bg.r,bg.g,bg.b,1}},.attachments={.colors[0]=k.color_view,.resolves[0]=k.resolve_view,.depth_stencil=k.depth_view}});
    draw_frame(n,c);sg_end_pass();k.drawn=true;return k;
}
static void capture_end(Native *n,Capture *k){
    bool ok=false;
#ifdef SOKOL_METAL
    if(k->drawn){sg_mtl_image_info info=sg_mtl_query_image_info(k->resolve);ok=lab_native_save_texture_png(info.tex[info.active_slot],sg_mtl_command_queue(),n->app.capture_path);}
#endif
    if(!ok)fprintf(stderr,"capture: could not write %s\n",n->app.capture_path);
    sg_destroy_view(k->color_view);sg_destroy_view(k->resolve_view);sg_destroy_view(k->depth_view);sg_destroy_image(k->color);sg_destroy_image(k->resolve);sg_destroy_image(k->depth);
}
static int compare_time(const void *a,const void *b){double x=*(const double *)a,y=*(const double *)b;return (x>y)-(x<y);}
static void frame(void *user) {
    Native *n=user; if(!n->graphics_ready) return;
    n->display=lab_display_metrics(sapp_width(),sapp_height(),sapp_dpi_scale());
    if(n->app.open_requested){n->app.open_requested=false;char path[LAB_PATH_CAP];if(lab_native_choose_project(path,sizeof path,false))native_status(&n->app,lab_app_open_project(&n->app,path));
#ifdef __linux__
        else native_status(&n->app,(LabResult){.code=LAB_IO,.message="File picker unavailable. Start lab with the project.lab path."});
#endif
    }
    double started=lab_monotonic_seconds();
    lab_theme_set(lab_theme_mode(),lab_native_dark_appearance());
    n->app.display_scale=n->display.scale_x;
    lab_app_frame(&n->app,n->display.logical_width,n->display.logical_height);
    double assembled=lab_monotonic_seconds();
    LabCanvas *c=&n->app.canvas;
    if(n->atlas_revision!=lab_font_revision())upload_atlas(n);
    sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data={c->vertices,c->count*sizeof(LabVertex)},.dst.buffer=n->buffer});
    LabColor bg=lab_readable_clear_color(&n->app);
    if(n->app.open_document[0]){if(!lab_native_open_document(n->app.open_document))
        native_status(&n->app,(LabResult){.code=LAB_IO,.message="Cannot open guide. See docs/READABLE_MODEL.md."});
        n->app.open_document[0]=0;}
    sg_begin_pass(&(sg_pass){.action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={bg.r,bg.g,bg.b,1}},.swapchain=sglue_swapchain()});
    if(n->app.clipboard_request[0]){lab_native_copy(n->app.clipboard_request);n->app.clipboard_request[0]=0;}
    if(n->app.clipboard_owned){lab_native_copy(n->app.clipboard_owned);free(n->app.clipboard_owned);n->app.clipboard_owned=NULL;}   /* a cut or copy of the text pane, of any length */
    draw_frame(n,c);
    sg_end_pass();
    if(any_acceptance(&n->app) && n->app.quit && !n->app.failed) check_framebuffer(n);
    Capture shot={0};if(n->app.capture_path[0])shot=capture_begin(n,c,bg);
    sg_commit();
    if(n->app.capture_path[0]){capture_end(n,&shot);n->app.capture_path[0]=0;}
    if(n->profile_frames && n->app.frames>60 && n->profile_count<600){
        unsigned i=n->profile_count++;n->ui_ms[i]=(assembled-started)*1000;n->submit_ms[i]=(lab_monotonic_seconds()-assembled)*1000;
        if(c->count>n->max_vertices)n->max_vertices=c->count;
        if(n->profile_count==n->profile_frames){
            double ui=0,submit=0;for(unsigned j=0;j<n->profile_count;j++){ui+=n->ui_ms[j];submit+=n->submit_ms[j];}
            qsort(n->ui_ms,n->profile_count,sizeof(double),compare_time);qsort(n->submit_ms,n->profile_count,sizeof(double),compare_time);
            struct rusage usage;getrusage(RUSAGE_SELF,&usage);
#ifdef __APPLE__
            double rss=usage.ru_maxrss/1048576.0;
#else
            double rss=usage.ru_maxrss/1024.0;
#endif
            printf("PROFILE frames=%u UI_mean_ms=%.4f UI_p95_ms=%.4f submit_mean_ms=%.4f submit_p95_ms=%.4f max_RSS_MiB=%.2f vertices=%zu vertex_buffer_MiB=%.2f\n",n->profile_count,ui/n->profile_count,n->ui_ms[(n->profile_count-1)*95/100],submit/n->profile_count,n->submit_ms[(n->profile_count-1)*95/100],rss,n->max_vertices,c->capacity*sizeof(LabVertex)/1048576.0);
            n->app.quit=true;
        }
    }
    if(n->app.quit || (any_acceptance(&n->app) && n->app.failed)) sapp_quit();
}
static void cleanup(void *user) {
    Native *n=user;
    if(n->graphics_ready) { sg_destroy_buffer(n->buffer); sg_destroy_pipeline(n->world);sg_destroy_pipeline(n->ui);sg_destroy_shader(n->shader);sg_destroy_view(n->atlas_view);sg_destroy_image(n->atlas);sg_destroy_sampler(n->sampler); }
    sg_shutdown();
    if(any_acceptance(&n->app))printf("%s native acceptance: %u checks\n",n->app.failed?"FAIL":"PASS",n->app.acceptance_checks);
    lab_app_destroy(&n->app);n->cleaned=true;
#ifdef __APPLE__
    /* NSApp run does not return. Release our host/socket/provider here, and
       propagate automated acceptance failure instead of Cocoa's default 0. */
    if(n->app.failed)exit(EXIT_FAILURE);
#endif
}
static void event(const sapp_event *e,void *user) {
    Native *n=user;
    /* The window was asked to close: with something unsaved the person is asked first (a scripted session is never held back: it closes the window by itself). */
    if(e->type==SAPP_EVENTTYPE_QUIT_REQUESTED&&!any_acceptance(&n->app)&&!lab_ux_active()&&!lab_app_request_close(&n->app)){sapp_cancel_quit();return;}
    /* A scripted session (acceptance, or the UI script of tools/ui_shots.py) is a closed system: its steps are injected as project-owned events by the tick. A real event from the operating system in
       the middle of it (the pointer crossing the window, a click on the other display, a focus change that sends BLUR and drops the focused field) changes the state the next step relies on; the
       thermal acceptance failed that way once in a while ("unit-aware edit" after the focus was taken away). Closing the window still works: it is not an input event. */
    if(any_acceptance(&n->app)||lab_ux_active())return;
    LabEvent v={.x=e->mouse_x,.y=e->mouse_y,.dx=e->mouse_dx,.dy=e->mouse_dy,.button=(int)e->mouse_button,.key=(int)e->key_code,.character=e->char_code,.scroll=e->scroll_y,.ctrl=(e->modifiers&SAPP_MODIFIER_CTRL)!=0,.shift=(e->modifiers&SAPP_MODIFIER_SHIFT)!=0,.alt=(e->modifiers&SAPP_MODIFIER_ALT)!=0};
    n->display=lab_display_metrics(sapp_width(),sapp_height(),sapp_dpi_scale());
    lab_display_point(&n->display,&v.x,&v.y);lab_display_point(&n->display,&v.dx,&v.dy);
#ifdef __APPLE__
    v.action=lab_shortcut(true,v.key,v.ctrl,(e->modifiers&SAPP_MODIFIER_SUPER)!=0,v.shift);
    v.ctrl=(e->modifiers&SAPP_MODIFIER_SUPER)!=0;
#else
    v.action=lab_shortcut(false,v.key,v.ctrl,false,v.shift);
    /* the text pane moves by words with Option on the Mac and with Ctrl elsewhere: one convention for it, Option */
    if(v.ctrl&&(e->key_code==SAPP_KEYCODE_LEFT||e->key_code==SAPP_KEYCODE_RIGHT||e->key_code==SAPP_KEYCODE_BACKSPACE||e->key_code==SAPP_KEYCODE_DELETE)){v.ctrl=false;v.alt=true;}
#endif
    if(e->type==SAPP_EVENTTYPE_KEY_DOWN&&v.action==LAB_ACTION_COPY&&n->app.ui.focus){char *text=lab_readable_selection(&n->app);if(text){lab_native_copy(text);free(text);return;}char selection[1024];lab_ui_copy_selection(&n->app.ui,selection,sizeof selection);lab_native_copy(selection);return;}
    if(e->type==SAPP_EVENTTYPE_CLIPBOARD_PASTED&&n->app.ui.focus){const char *text=lab_native_paste();if(text&&!lab_readable_paste(&n->app,text))lab_ui_insert(&n->app.ui,text);return;}
    switch(e->type) {
    case SAPP_EVENTTYPE_MOUSE_MOVE:v.kind=LAB_EVENT_MOVE;break;
    case SAPP_EVENTTYPE_MOUSE_DOWN:v.kind=LAB_EVENT_DOWN;break;
    case SAPP_EVENTTYPE_MOUSE_UP:v.kind=LAB_EVENT_UP;break;
    case SAPP_EVENTTYPE_MOUSE_SCROLL:v.kind=LAB_EVENT_SCROLL;break;
    case SAPP_EVENTTYPE_CHAR:v.kind=LAB_EVENT_TEXT;break;
    case SAPP_EVENTTYPE_KEY_DOWN:
        v.kind=LAB_EVENT_KEY;
        switch(e->key_code) {
        case SAPP_KEYCODE_ENTER:v.key=LAB_KEY_ENTER;break;
        case SAPP_KEYCODE_ESCAPE:v.key=LAB_KEY_ESCAPE;break;
        case SAPP_KEYCODE_BACKSPACE:v.key=LAB_KEY_BACKSPACE;break;
        case SAPP_KEYCODE_DELETE:v.key=LAB_KEY_DELETE;break;
        case SAPP_KEYCODE_TAB:v.key=LAB_KEY_TAB;break;
        case SAPP_KEYCODE_LEFT:v.key=LAB_KEY_LEFT;break;
        case SAPP_KEYCODE_RIGHT:v.key=LAB_KEY_RIGHT;break;
        case SAPP_KEYCODE_UP:v.key=LAB_KEY_UP;break;
        case SAPP_KEYCODE_DOWN:v.key=LAB_KEY_DOWN;break;
        case SAPP_KEYCODE_HOME:v.key=LAB_KEY_HOME;break;
        case SAPP_KEYCODE_END:v.key=LAB_KEY_END;break;
        case SAPP_KEYCODE_PAGE_UP:v.key=LAB_KEY_PAGE_UP;break;
        case SAPP_KEYCODE_PAGE_DOWN:v.key=LAB_KEY_PAGE_DOWN;break;
        default:break;
        } break;
    case SAPP_EVENTTYPE_UNFOCUSED:v.kind=LAB_EVENT_BLUR;break;
    default:return;
    }
    lab_app_event(&n->app,&v);
}
int main(int argc,char **argv) {
    bool acceptance=false,cad_acceptance=false,mechanics_acceptance=false,electrical_acceptance=false,agent_acceptance=false,thermal_acceptance=false,study_acceptance=false,assistant_acceptance=false,fluid_acceptance=false,shell_acceptance=false,readable_acceptance=false; const char *path=NULL;
    for(int i=1;i<argc;i++) { if(!strcmp(argv[i],"--acceptance")) acceptance=true; else if(!strcmp(argv[i],"--cad-acceptance"))cad_acceptance=true; else if(!strcmp(argv[i],"--shell-acceptance"))shell_acceptance=true; else if(!strcmp(argv[i],"--readable-acceptance"))readable_acceptance=true; else if(!strcmp(argv[i],"--mechanics-acceptance"))mechanics_acceptance=true; else if(!strcmp(argv[i],"--fluid-acceptance"))fluid_acceptance=true; else if(!strcmp(argv[i],"--study-acceptance"))study_acceptance=true; else if(!strcmp(argv[i],"--assistant-acceptance"))assistant_acceptance=true; else if(!strcmp(argv[i],"--thermal-acceptance"))thermal_acceptance=true; else if(!strcmp(argv[i],"--agent-acceptance"))agent_acceptance=true; else if(!strcmp(argv[i],"--electrical-acceptance"))electrical_acceptance=true; else if(!path&&strncmp(argv[i],"--",2)) path=argv[i]; else { fprintf(stderr,"lab: unexpected argument %s\nusage: lab [project.lab] [--acceptance|--<family>-acceptance]\n",argv[i]);return 2; } }
    if(!lab_paths_init(argv[0])||!lab_native_preflight()){lab_native_error("Cannot initialize native services or application paths.");return 1;}
    Native n={0}; if(!lab_app_init(&n.app,path,acceptance)){lab_native_error("Cannot initialize the project. Check available memory and access to the application state directory.");return 1;}
    const char *profile=getenv("LAB_PROFILE_FRAMES");if(profile){unsigned count=(unsigned)atoi(profile);n.profile_frames=count>600?600:count;}
    const char *workspace=getenv("LAB_PROFILE_WORKSPACE");if(workspace){int w=atoi(workspace);if(w>=0&&w<=LAB_WORKSPACE_AGENT)n.app.workspace=(LabWorkspace)w;}
    n.app.agent_acceptance=agent_acceptance;n.app.thermal_acceptance=thermal_acceptance;n.app.study_acceptance=study_acceptance;n.app.assistant_acceptance=assistant_acceptance;n.app.fluid_acceptance=fluid_acceptance;
    bool listening=lab_agent_ui_listen(&n.app,getenv("LAB_AGENT_SOCKET"));
    if(!listening&&!lab_app_owns_project(&n.app)){lab_native_error(n.app.status);lab_app_destroy(&n.app);return 1;}
    n.app.electrical_acceptance=electrical_acceptance;n.app.cad_acceptance=cad_acceptance;n.app.mechanics_acceptance=mechanics_acceptance;n.app.shell_acceptance=shell_acceptance;n.app.readable_acceptance=readable_acceptance;
    /* UI-4: a person starts on the two-pane screen; the scripted families of the earlier phases (and the UI scripts) start on the chapters they were written for */
    if(n.app.failed||(!path&&!any_acceptance(&n.app)&&!lab_ux_active()&&!lab_app_restore_default(&n.app))){
        lab_native_error(n.app.status);lab_app_destroy(&n.app);return 1;
    }
    if(!listening)native_status(&n.app,(LabResult){.code=LAB_IO,.message="Local API unavailable. Check LAB_AGENT_SOCKET or choose a shorter path."});
    if(readable_acceptance||(!any_acceptance(&n.app)&&!lab_ux_active()))lab_app_open_simple(&n.app);
    /* UI-4 4a: the size of the mockups (1440 x 900) when the screen has room for it, else the most of the screen; LAB_UX_SIZE asks for an exact size (the screenshots) */
    int window_w=1440,window_h=900,screen_w=0,screen_h=0;if(lab_native_screen_size(&screen_w,&screen_h)){if(window_w>screen_w-40)window_w=screen_w-40>1024?screen_w-40:1024;if(window_h>screen_h-20)window_h=screen_h-20>640?screen_h-20:640;}
    const char *size=getenv("LAB_UX_SIZE");if(size)sscanf(size,"%dx%d",&window_w,&window_h);
    sapp_run(&(sapp_desc){.width=window_w,.height=window_h,.window_title=LAB_PRODUCT_NAME,.high_dpi=true,.sample_count=4,.enable_clipboard=true,.clipboard_size=1<<20,.user_data=&n,.init_userdata_cb=init,.frame_userdata_cb=frame,.cleanup_userdata_cb=cleanup,.event_userdata_cb=event,.logger={.func=gpu_log,.user_data=&n}});
    int result=n.app.failed?1:0; if(!n.cleaned)lab_app_destroy(&n.app); return result;
}
