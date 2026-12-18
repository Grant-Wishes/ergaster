/* Native Cocoa services only. Shared lifecycle/render/UI remains C. */
#include "lab/platform.h"
#include "sokol_config.h"
#include "sokol_app.h"
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
bool lab_native_preflight(void){return [NSThread isMainThread];}
void lab_native_gpu_info(void){id<MTLDevice> device=(__bridge id<MTLDevice>)sapp_get_environment().metal.device;const char *name=device.name.UTF8String;printf("GPU: Metal / %s\n",name?name:"unavailable");}
bool lab_native_screen_size(int *width,int *height){
    @autoreleasepool {NSScreen *screen=NSScreen.mainScreen;if(!screen)return false;NSRect area=screen.visibleFrame;*width=(int)area.size.width;*height=(int)area.size.height;return *width>0&&*height>0;}
}
void lab_native_place_window(void){
    /* UI-4 4a: a window asked for at an exact size (LAB_UX_SIZE, the screenshots of the acceptance) keeps it: a tiling window manager leaves a window that cannot be resized
       floating, at its own size; it is centred on its screen. */
    const char *exact=getenv("LAB_UX_SIZE");
    if(exact){@autoreleasepool {NSWindow *window=(__bridge NSWindow *)sapp_macos_get_window();int w=0,h=0;
        if(window&&sscanf(exact,"%dx%d",&w,&h)==2&&w>0&&h>0){window.styleMask&=~NSWindowStyleMaskResizable;[window setContentSize:NSMakeSize(w,h)];[window center];window.level=NSFloatingWindowLevel;[window orderFrontRegardless];}}}   /* above the tiled windows, so that it is drawn and photographed; it does not take the keyboard from the person */
    const char *want=getenv("LAB_WINDOW_DISPLAY");if(!want||strcmp(want,"secondary"))return;
    @autoreleasepool {
        NSWindow *window=(__bridge NSWindow *)sapp_macos_get_window();if(!window)return;
        NSScreen *target=nil;for(NSScreen *screen in NSScreen.screens)if(screen!=NSScreen.screens.firstObject){target=screen;break;}
        if(!target||window.screen==target)return;
        NSRect area=target.visibleFrame,frame=window.frame;
        [window setFrameOrigin:NSMakePoint(area.origin.x+fmax(0,(area.size.width-frame.size.width)/2),area.origin.y+fmax(0,area.size.height-frame.size.height))];
    }
}
bool lab_native_read_pixels(unsigned char *rgb,int w,int h){
    /* Sokol's drawable is framebufferOnly. Do not smuggle a GL readback into
       Metal or call an unverified blank buffer a rendered-image test. Native
       acceptance validates pipelines/frames; pixels remain an interactive gate. */
    (void)rgb;(void)w;(void)h;return false;
}
bool lab_native_choose_project(char *path,size_t capacity,bool save){
    if(![NSThread isMainThread]||!path||!capacity)return false;
    @autoreleasepool {
        NSSavePanel *panel;
        if(save){panel=[NSSavePanel savePanel];panel.nameFieldStringValue=@"project.lab";}
        else {NSOpenPanel *open=[NSOpenPanel openPanel];open.canChooseFiles=NO;open.canChooseDirectories=YES;open.allowsMultipleSelection=NO;panel=open;}
        if([panel runModal]!=NSModalResponseOK)return false;
        const char *value=panel.URL.path.fileSystemRepresentation;
        if(!value||strlen(value)>=capacity)return false;strcpy(path,value);return true;
    }
}
void lab_native_copy(const char *text){sapp_set_clipboard_string(text);}
bool lab_native_open_document(const char *path){
    if(!path||!*path)return false;
    @autoreleasepool {NSString *p=[NSString stringWithUTF8String:path];if(!p)return false;return [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:p]];}
}
const char *lab_native_paste(void){return sapp_get_clipboard_string();}
bool lab_native_save_texture_png(const void *texture,const void *queue,const char *path){
    if(!texture||!queue||!path)return false;
    @autoreleasepool {
        id<MTLTexture> tex=(__bridge id<MTLTexture>)texture;id<MTLCommandQueue> q=(__bridge id<MTLCommandQueue>)queue;
        if(tex.pixelFormat!=MTLPixelFormatBGRA8Unorm&&tex.pixelFormat!=MTLPixelFormatBGRA8Unorm_sRGB)return false;
        NSUInteger w=tex.width,h=tex.height,row=w*4;id<MTLBuffer> buffer=[q.device newBufferWithLength:row*h options:MTLResourceStorageModeShared];if(!buffer)return false;
        id<MTLCommandBuffer> cb=[q commandBuffer];id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];   /* after the frame's own commands on the same queue */
        [blit copyFromTexture:tex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(w,h,1) toBuffer:buffer destinationOffset:0 destinationBytesPerRow:row destinationBytesPerImage:row*h];
        [blit endEncoding];[cb commit];[cb waitUntilCompleted];if(cb.status!=MTLCommandBufferStatusCompleted)return false;
        NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:(NSInteger)w pixelsHigh:(NSInteger)h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:(NSInteger)row bitsPerPixel:32];
        if(!rep)return false;
        const unsigned char *src=buffer.contents;unsigned char *dst=rep.bitmapData;
        for(NSUInteger i=0;i<w*h;i++){dst[4*i]=src[4*i+2];dst[4*i+1]=src[4*i+1];dst[4*i+2]=src[4*i];dst[4*i+3]=255;}   /* BGRA -> RGBA, opaque */
        NSData *png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        return png&&[png writeToFile:[NSString stringWithUTF8String:path] atomically:YES];
    }
}

bool lab_native_dark_appearance(void){@autoreleasepool {NSAppearanceName match=[NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua,NSAppearanceNameDarkAqua]];return [match isEqualToString:NSAppearanceNameDarkAqua];}}

void lab_native_error(const char *message){
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        if(!NSApp.running)[NSApp finishLaunching];
        [NSApp activateIgnoringOtherApps:YES];
        char path[LAB_PATH_CAP]={0};lab_state_path(path,sizeof path,"lab.log");
        NSAlert *alert=[[NSAlert alloc] init];alert.alertStyle=NSAlertStyleCritical;
        alert.messageText=@LAB_PRODUCT_NAME " could not start";
        alert.informativeText=[NSString stringWithFormat:@"%s\n\nDetails: %s",message?message:"Startup failed",path];
        [alert addButtonWithTitle:@"Close"];[alert runModal];
    }
}
