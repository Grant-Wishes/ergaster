#define _XOPEN_SOURCE 700
#include "lab/core.h"
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
/* Authoritative-thread process-local references to OS ownership locks. No model state. */
typedef struct {int fd;unsigned references;dev_t device;ino_t inode;} Ownership;
static Ownership owned[32];
int lab_project_writer_lock(const char *path){
    if(!path||!*path||strlen(path)>=PATH_MAX){errno=EINVAL;return -1;}
    char canonical[PATH_MAX],copy[PATH_MAX],parent[PATH_MAX],lock[PATH_MAX];
    if(!realpath(path,canonical)){
        strcpy(copy,path);size_t n=strlen(copy);while(n>1&&copy[n-1]=='/')copy[--n]=0;
        char *slash=strrchr(copy,'/');const char *name=slash?slash+1:copy;if(!*name||!strcmp(name,".")||!strcmp(name,".."))return -1;
        if(slash){*slash=0;if(!realpath(copy[0]?copy:"/",parent))return -1;}else if(!realpath(".",parent))return -1;
        if(snprintf(canonical,sizeof canonical,"%s/%s",parent,name)>=(int)sizeof canonical)return -1;
    }
    if(snprintf(lock,sizeof lock,"%s.writer.lock",canonical)>=(int)sizeof lock)return -1;
    struct stat st;if(!lstat(lock,&st)){
        if(!S_ISREG(st.st_mode))return -1;
        for(unsigned i=0;i<32;i++)if(owned[i].references&&owned[i].device==st.st_dev&&owned[i].inode==st.st_ino){owned[i].references++;return owned[i].fd;}
    }
    unsigned slot=0;while(slot<32&&owned[slot].references)slot++;if(slot==32)return -1;
    int fd=open(lock,O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);if(fd<0)return -1;
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||flock(fd,LOCK_EX|LOCK_NB)){close(fd);return -1;}
    owned[slot]=(Ownership){fd,1,st.st_dev,st.st_ino};return fd;
}
void lab_project_writer_unlock(int fd){for(unsigned i=0;i<32;i++)if(owned[i].references&&owned[i].fd==fd){if(!--owned[i].references){close(fd);owned[i]=(Ownership){0};}return;}}
