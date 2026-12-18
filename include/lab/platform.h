#ifndef LAB_PLATFORM_H
#define LAB_PLATFORM_H
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
/* Product identity is centralized here and read by bundle tooling. */
#define LAB_PRODUCT_NAME "Ergaster"
#define LAB_PRODUCT_ID "org.laboratory.development"
#define LAB_PRODUCT_VERSION "0.1.0"
#define LAB_PATH_CAP 4096
/* No Cocoa, X11, Metal or Sokol types cross this interface. */
typedef struct { int logical_width,logical_height,pixel_width,pixel_height; float scale_x,scale_y; } LabDisplayMetrics;
LabDisplayMetrics lab_display_metrics(int pixels_w,int pixels_h,float dpi);
void lab_display_point(const LabDisplayMetrics *m,float *x,float *y);
typedef enum { LAB_ACTION_NONE,LAB_ACTION_UNDO,LAB_ACTION_REDO,LAB_ACTION_SAVE,LAB_ACTION_SELECT_ALL,LAB_ACTION_COPY,LAB_ACTION_PASTE } LabAction;
LabAction lab_shortcut(bool mac,int key,bool ctrl,bool command,bool shift);
double lab_monotonic_seconds(void);
/* The resources this process may really use. Inside a container the host's figures lie: on a RunPod pod /proc/meminfo said 430 GiB available and
   sysconf 96 processors, while the container's cgroup allowed 46.6 GiB and 7.65 CPUs. lab_cgroup_memory_headroom: the bytes the cgroups of this process
   (v2 memory.max, v1 memory.limit_in_bytes, the tightest level) still allow, counting their inactive file cache as free; false when no limit applies.
   lab_available_cpus: the processors of the affinity mask, capped by the cgroup CPU quota (v2 cpu.max, v1 cfs quota), rounded up; at least 1. */
bool lab_cgroup_memory_headroom(double *bytes);
unsigned lab_available_cpus(void);
const char *lab_platform_os(void);
const char *lab_platform_arch(void);
const char *lab_platform_renderer(void);
const char *lab_platform_primary_modifier(void);
bool lab_default_state_path(char *out,size_t cap,bool mac,const char *home,const char *xdg);
bool lab_paths_init(const char *executable);
bool lab_path_join(char *out,size_t cap,const char *base,const char *leaf);
bool lab_state_path(char *out,size_t cap,const char *leaf);
bool lab_resource_path(char *out,size_t cap,const char *leaf);
bool lab_mkdirs(const char *path);
int lab_sync_file(int fd);
int lab_sync_directory(int fd);
ssize_t lab_socket_send(int fd,const void *data,size_t size);
typedef struct { pid_t pid; int input,output; } LabProcess;
bool lab_process_start(LabProcess *process,const char *const argv[]);
void lab_process_stop(LabProcess *process);
/* Secret references are local, never engineering document fields. Keychain
   backend is reserved; v1 environment reads are explicit and bounded. */
typedef enum { LAB_SECRET_ENVIRONMENT,LAB_SECRET_KEYCHAIN } LabSecretBackend;
bool lab_secret_read(LabSecretBackend backend,const char *reference,char *out,size_t capacity);
/* Native UI-only services; all calls on the native main thread. */
bool lab_native_preflight(void);
void lab_native_error(const char *message);
bool lab_native_dark_appearance(void);
void lab_native_gpu_info(void);
/* macOS development aid: LAB_WINDOW_DISPLAY=secondary moves the window to the display that is not the main one (scripted runs stay off the display the owner works on). No effect elsewhere or when unset. */
void lab_native_place_window(void);
/* The visible area of the main screen in points (without the menu bar and the Dock); false when it is not known. */
bool lab_native_screen_size(int *width,int *height);
bool lab_native_read_pixels(unsigned char *rgb,int width,int height);
bool lab_native_choose_project(char *path,size_t capacity,bool save);
void lab_native_copy(const char *text);
const char *lab_native_paste(void);
/* Opens a file with the application the system associates with it (Docs of the two-pane screen); false when it cannot. */
bool lab_native_open_document(const char *path);
/* UI-4 v0.1, a development aid: a rendered texture of the GPU (id<MTLTexture>, BGRA8, read through `queue`, an id<MTLCommandQueue>) written as a PNG. With LAB_CAPTURE_SELF=1 the acceptance holds and
   the `shot` of LAB_UX_SCRIPT photograph the window this way instead of waiting for tools/mac_window_shots.py: a window that a tiling window manager keeps on a hidden workspace is not drawn or
   composited by the system (screencapture returns a stale picture), but its frame can still be drawn offscreen. false where it is not available (Linux). */
bool lab_native_save_texture_png(const void *texture,const void *queue,const char *path);
#endif
