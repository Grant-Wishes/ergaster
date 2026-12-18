#include <stdlib.h>
#include <unistd.h>
void *__real_malloc(size_t n){return malloc(n);}
void *__real_calloc(size_t n,size_t size){return calloc(n,size);}
void *__real_realloc(void *p,size_t n){return realloc(p,n);}
int __real_fsync(int fd){return fsync(fd);}
/* GCC and Apple Clang support weak definitions. Mechanics overrides this hook. */
__attribute__((weak)) int __wrap_fsync(int fd){return fsync(fd);}
