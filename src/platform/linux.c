#include "lab/platform.h"
#include "sokol_config.h"
#include "sokol_app.h"
#include <GL/gl.h>
#include <X11/Xlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
bool lab_native_preflight(void){
    if(!getenv("DISPLAY")){fputs("No DISPLAY available; use labctl or an X11 session.\n",stderr);return false;}
    Display *display=XOpenDisplay(NULL);if(!display){fputs("Cannot connect to DISPLAY.\n",stderr);return false;}XCloseDisplay(display);return true;
}
void lab_native_gpu_info(void){printf("GPU: %s / %s\n",glGetString(GL_VENDOR),glGetString(GL_RENDERER));}
bool lab_native_read_pixels(unsigned char *rgb,int w,int h){glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,rgb);return glGetError()==GL_NO_ERROR;}
bool lab_native_choose_project(char *path,size_t capacity,bool save){(void)path;(void)capacity;(void)save;return false;}
void lab_native_copy(const char *text){sapp_set_clipboard_string(text);}
const char *lab_native_paste(void){return sapp_get_clipboard_string();}
bool lab_native_open_document(const char *path){(void)path;return false;}
bool lab_native_save_texture_png(const void *texture,const void *queue,const char *path){(void)texture;(void)queue;(void)path;return false;}
bool lab_native_screen_size(int *width,int *height){(void)width;(void)height;return false;}   /* no desktop integration on Linux yet */

/* Explicit desktop override; dark is the portable SYSTEM fallback. */
bool lab_native_dark_appearance(void){const char *theme=getenv("LAB_SYSTEM_THEME");return !theme||strcmp(theme,"light");}

void lab_native_error(const char *message){fprintf(stderr,LAB_PRODUCT_NAME " could not start: %s\n",message);}
