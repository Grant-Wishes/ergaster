/* Phase 24B-E. The canary of the ThreadSanitizer gate: two threads that really do race on one variable. Built and run by tools/tsan.py, which DEMANDS that ThreadSanitizer reports it and
   fails the gate if it does not: a clean report from a sanitizer that cannot see races proves nothing. Without a sanitizer it just runs (and prints a number nobody relies on). */
#include <pthread.h>
#include <stdio.h>
static volatile long shared;
static void *spin(void *sign){for(long i=0;i<200000;i++)shared+=*(const int*)sign;return NULL;}
int main(void){
 static const int up=1,down=-1;pthread_t a,b;
 if(pthread_create(&a,NULL,spin,(void*)&up)||pthread_create(&b,NULL,spin,(void*)&down))return 2;
 pthread_join(a,NULL);pthread_join(b,NULL);
 printf("canary finished (shared = %ld: a data race by design)\n",shared);
 return 0;
}
