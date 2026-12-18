#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
/* Compile project objects with these redirects for fault tests on both linkers.
   Test harness/real adapters are compiled normally. No production allocator ABI. */
#include <stdlib.h>
#include <unistd.h>
void *__wrap_malloc(size_t);
void *__wrap_calloc(size_t,size_t);
void *__wrap_realloc(void *,size_t);
int __wrap_fsync(int);
#define malloc __wrap_malloc
#define calloc __wrap_calloc
#define realloc __wrap_realloc
#define fsync __wrap_fsync
