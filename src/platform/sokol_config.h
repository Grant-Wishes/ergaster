#ifndef LAB_SOKOL_CONFIG_H
#define LAB_SOKOL_CONFIG_H
#define SOKOL_NO_ENTRY
#ifdef __APPLE__
#define SOKOL_METAL
#else
#define SOKOL_GLCORE
#endif
#endif
