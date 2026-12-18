#define _GNU_SOURCE
#define _XOPEN_SOURCE 700
#include "lab/platform.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifdef __linux__
#include <sched.h>
#endif
extern char **environ;
static char state[LAB_PATH_CAP],resources[LAB_PATH_CAP];
const char *lab_platform_os(void){
#ifdef __APPLE__
    return "macOS";
#else
    return "Linux";
#endif
}
const char *lab_platform_arch(void){
#if defined(__aarch64__) || defined(__arm64__)
    return "arm64";
#elif defined(__x86_64__)
    return "x86_64";
#else
    return "unknown";
#endif
}
const char *lab_platform_renderer(void){
#ifdef __APPLE__
    return "Sokol/Metal";
#else
    return "Sokol/OpenGL";
#endif
}
const char *lab_platform_primary_modifier(void){
#ifdef __APPLE__
    return "CMD";
#else
    return "CTRL";
#endif
}
#ifdef __linux__
static bool read_text(const char *path,char *out,size_t cap){
    FILE *f=fopen(path,"r");if(!f)return false;
    size_t n=fread(out,1,cap-1,f);fclose(f);out[n]=0;return n>0;
}
/* The cgroup v2 path of this process ("0::/path" in /proc/self/cgroup), as a directory under /sys/fs/cgroup; false on a v1-only host. */
static bool cgroup2_dir(char *out,size_t cap){
    char text[4096];if(!read_text("/proc/self/cgroup",text,sizeof text))return false;
    char *line=strstr(text,"0::");if(!line)return false;
    line+=3;char *end=strchr(line,'\n');if(end)*end=0;
    int n=snprintf(out,cap,"/sys/fs/cgroup%s",strcmp(line,"/")?line:"");
    return n>0&&(size_t)n<cap;
}
static bool parent_dir(char *dir){   /* "/sys/fs/cgroup/a/b" -> "/sys/fs/cgroup/a"; false at /sys/fs/cgroup */
    if(!strcmp(dir,"/sys/fs/cgroup"))return false;
    char *slash=strrchr(dir,'/');if(!slash||slash==dir)return false;
    *slash=0;return strlen(dir)>=strlen("/sys/fs/cgroup");
}
static double stat_field(const char *path,const char *key){
    char text[16384];if(!read_text(path,text,sizeof text))return 0;
    size_t k=strlen(key);
    for(char *line=text;line&&*line;){
        if(!strncmp(line,key,k)&&line[k]==' ')return strtod(line+k+1,NULL);
        line=strchr(line,'\n');if(line)line++;
    }
    return 0;
}
#endif
bool lab_cgroup_memory_headroom(double *bytes){
#ifdef __linux__
    double best=-1;char dir[LAB_PATH_CAP],path[LAB_PATH_CAP+32],text[64];
    if(cgroup2_dir(dir,sizeof dir)){
        do{
            snprintf(path,sizeof path,"%s/memory.max",dir);
            if(read_text(path,text,sizeof text)&&strncmp(text,"max",3)){
                double limit=strtod(text,NULL),current=0;
                snprintf(path,sizeof path,"%s/memory.current",dir);
                if(read_text(path,text,sizeof text))current=strtod(text,NULL);
                snprintf(path,sizeof path,"%s/memory.stat",dir);
                double room=limit-current+stat_field(path,"inactive_file");
                if(room<0)room=0;
                if(limit>0&&(best<0||room<best))best=room;
            }
        }while(parent_dir(dir));
    }
    if(read_text("/sys/fs/cgroup/memory/memory.limit_in_bytes",text,sizeof text)){
        double limit=strtod(text,NULL);
        if(limit>0&&limit<1e18){
            double usage=read_text("/sys/fs/cgroup/memory/memory.usage_in_bytes",text,sizeof text)?strtod(text,NULL):0;
            double room=limit-usage+stat_field("/sys/fs/cgroup/memory/memory.stat","total_inactive_file");
            if(room<0)room=0;
            if(best<0||room<best)best=room;
        }
    }
    if(best>=0){if(bytes)*bytes=best;return true;}
#endif
    (void)bytes;return false;
}
unsigned lab_available_cpus(void){
    long online=sysconf(_SC_NPROCESSORS_ONLN);
    double cpus=online>0?(double)online:1;
#ifdef __linux__
    cpu_set_t set;
    if(!sched_getaffinity(0,sizeof set,&set)){int n=CPU_COUNT(&set);if(n>0&&n<cpus)cpus=n;}
    char dir[LAB_PATH_CAP],path[LAB_PATH_CAP+32],text[64];
    if(cgroup2_dir(dir,sizeof dir)){
        do{
            snprintf(path,sizeof path,"%s/cpu.max",dir);
            if(read_text(path,text,sizeof text)&&strncmp(text,"max",3)){
                double quota=0,period=0;
                if(sscanf(text,"%lf %lf",&quota,&period)==2&&quota>0&&period>0&&quota/period<cpus)cpus=quota/period;
            }
        }while(parent_dir(dir));
    }
    if(read_text("/sys/fs/cgroup/cpu/cpu.cfs_quota_us",text,sizeof text)){
        double quota=strtod(text,NULL),period=read_text("/sys/fs/cgroup/cpu/cpu.cfs_period_us",text,sizeof text)?strtod(text,NULL):0;
        if(quota>0&&period>0&&quota/period<cpus)cpus=quota/period;
    }
#endif
    unsigned n=(unsigned)cpus;if((double)n<cpus)n++;
    return n<1?1:n;
}
double lab_monotonic_seconds(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return (double)t.tv_sec+t.tv_nsec*1e-9;}
bool lab_mkdirs(const char *path){
    char p[LAB_PATH_CAP];if(!path||!*path||strlen(path)>=sizeof p)return false;strcpy(p,path);
    for(char *s=p+1;;s++)if(*s=='/'||!*s){char c=*s;*s=0;struct stat st;if(mkdir(p,0700)&&errno!=EEXIST)return false;if(stat(p,&st)||!S_ISDIR(st.st_mode))return false;*s=c;if(!c)break;}
    return true;
}
bool lab_paths_init(const char *executable){
    const char *override=getenv("LAB_STATE_DIR"),*home=getenv("HOME");
    if(override&&*override){if(strlen(override)>=sizeof state)return false;strcpy(state,override);}
    else {
#ifdef __APPLE__
        const bool mac=true;
#else
        const bool mac=false;
#endif
        if(!lab_default_state_path(state,sizeof state,mac,home,getenv("XDG_STATE_HOME")))return false;
    }
    override=getenv("LAB_RESOURCE_DIR");
    if(override&&*override){if(strlen(override)>=sizeof resources)return false;strcpy(resources,override);return true;}
    char exe[LAB_PATH_CAP]={0};
#ifdef __APPLE__
    uint32_t size=sizeof exe;if(_NSGetExecutablePath(exe,&size))return false;
#else
    if(executable&&strchr(executable,'/')){if(!realpath(executable,exe))return false;}
    else if(executable){const char *path=getenv("PATH");char paths[LAB_PATH_CAP];if(path&&strlen(path)<sizeof paths){strcpy(paths,path);char *save=NULL;for(char *p=strtok_r(paths,":",&save);p;p=strtok_r(NULL,":",&save)){char candidate[LAB_PATH_CAP];if(lab_path_join(candidate,sizeof candidate,p,executable)&&!access(candidate,X_OK)&&realpath(candidate,exe))break;}}}
#endif
    (void)executable;
    if(!exe[0]){if(!getcwd(resources,sizeof resources))return false;return true;}
    char *slash=strrchr(exe,'/');if(slash)*slash=0;
    /* Bundle first, then installed share directory, then source checkout ancestors. */
    const char *suffixes[]={"../Resources",("../share/" LAB_PRODUCT_ID),".","..","../.."};
    for(size_t i=0;i<sizeof suffixes/sizeof *suffixes;i++){char candidate[LAB_PATH_CAP],test[LAB_PATH_CAP];if(lab_path_join(candidate,sizeof candidate,exe,suffixes[i])&&lab_path_join(test,sizeof test,candidate,"tools/agent_provider.py")&&!access(test,R_OK)&&realpath(candidate,resources))return true;}
    strcpy(resources,exe);return true; /* optional cloud resource may be absent */
}
static bool ready(void){return state[0]||lab_paths_init(NULL);}
bool lab_state_path(char *out,size_t cap,const char *leaf){if(!ready()||!lab_mkdirs(state))return false;return lab_path_join(out,cap,state,leaf);}
bool lab_resource_path(char *out,size_t cap,const char *leaf){return ready()&&lab_path_join(out,cap,resources,leaf);}
int lab_sync_file(int fd){
    if(fsync(fd))return -1;
#ifdef __APPLE__
    return fcntl(fd,F_FULLFSYNC);
#else
    return 0;
#endif
}
int lab_sync_directory(int fd){return fsync(fd);}
ssize_t lab_socket_send(int fd,const void *data,size_t size){
#ifdef __APPLE__
    int one=1;if(setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof one))return -1;
    return send(fd,data,size,0);
#else
    return send(fd,data,size,MSG_NOSIGNAL);
#endif
}
bool lab_process_start(LabProcess *p,const char *const argv[]){
    if(!p||!argv||!argv[0])return false;
    *p=(LabProcess){.input=-1,.output=-1};int in[2],out[2];
    if(socketpair(AF_UNIX,SOCK_STREAM,0,in))return false;
    if(pipe(out)){close(in[0]);close(in[1]);return false;}
    for(int i=0;i<2;i++){fcntl(in[i],F_SETFD,FD_CLOEXEC);fcntl(out[i],F_SETFD,FD_CLOEXEC);}
    posix_spawn_file_actions_t actions;posix_spawnattr_t attr;
    int error=posix_spawn_file_actions_init(&actions);if(error)goto close_all;
    error=posix_spawnattr_init(&attr);if(error){posix_spawn_file_actions_destroy(&actions);goto close_all;}
    error=posix_spawn_file_actions_adddup2(&actions,in[0],STDIN_FILENO);
    if(!error)error=posix_spawn_file_actions_adddup2(&actions,out[1],STDOUT_FILENO);
    if(!error)error=posix_spawn_file_actions_addopen(&actions,STDERR_FILENO,"/dev/null",O_WRONLY,0);
    #ifdef __APPLE__
    if(!error)error=posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP|POSIX_SPAWN_CLOEXEC_DEFAULT);
#else
    if(!error)error=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    if(!error)error=posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP);
#endif
    if(!error)error=posix_spawnattr_setpgroup(&attr,0);
    if(!error)error=posix_spawnp(&p->pid,argv[0],&actions,&attr,(char *const*)argv,environ);
    posix_spawnattr_destroy(&attr);posix_spawn_file_actions_destroy(&actions);
close_all:
    close(in[0]);close(out[1]);if(error){close(in[1]);close(out[0]);return false;}
    p->input=in[1];p->output=out[0];fcntl(p->input,F_SETFL,O_NONBLOCK);fcntl(p->output,F_SETFL,O_NONBLOCK);return true;
}
void lab_process_stop(LabProcess *p){if(!p)return;if(p->input>=0)close(p->input);if(p->output>=0)close(p->output);if(p->pid>0){kill(-p->pid,SIGKILL);kill(p->pid,SIGKILL);while(waitpid(p->pid,NULL,0)<0&&errno==EINTR){}}*p=(LabProcess){.input=-1,.output=-1};}
