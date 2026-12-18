#define _XOPEN_SOURCE 700
#include "lab/result_store.h"
#include "lab/variant.h"
#include "lab/fluid_transfer.h"
#include "lab/platform.h"
#include "internal.h"
#include "text.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Phase 24D-A. The store of the results of a project (include/lab/result_store.h has the contract, docs/RESULT_STORE.md the reasoning). Everything here runs on the authoritative thread. */
typedef struct {LabResultInfo info;void *payload;bool published_now;uint64_t pending_bytes;} Entry;
struct LabResultStore {
 Entry **entries;size_t count,capacity;
 uint64_t next_id,next_sequence,serial,token_counter;
 char *home;bool has_home,publish_same_home;
 uint64_t saved_revision,saved_journal,saved_results;bool saved_known;
};

const char *lab_result_kind_name(LabResultKind kind){static const char *n[]={"structural","verification","thermal_fem"};return (unsigned)kind<LAB_RESULT_KINDS?n[kind]:"unknown";}
LabResultStore *lab_results_create(void){return calloc(1,sizeof(LabResultStore));}
/* a new project: nothing is saved, and the revision it starts at is not a change */
void lab_results_mark_new(LabResultStore *s,uint64_t revision){if(s){s->saved_revision=revision;s->saved_journal=0;s->saved_results=0;s->saved_known=false;}}
static void entry_free(Entry *e){
 if(!e)return;
 if(e->payload){
  if(e->info.kind==LAB_RESULT_STRUCTURAL)lab_structural_result_destroy(e->payload);
  else if(e->info.kind==LAB_RESULT_VERIFICATION)lab_verification_destroy(e->payload);
  else lab_thermal_fem_destroy(e->payload);
 }
 free(e);
}
void lab_results_free(LabResultStore *s){if(!s)return;for(size_t i=0;i<s->count;i++)entry_free(s->entries[i]);free(s->entries);free(s->home);free(s);}
static void set_home(LabResultStore *s,const char *real){char *copy=strdup(real);if(!copy)return;free(s->home);s->home=copy;s->has_home=true;}
static uint64_t fnv(uint64_t h,const void *data,size_t n){const unsigned char *b=data;for(size_t i=0;i<n;i++){h^=b[i];h*=UINT64_C(1099511628211);}return h;}
static bool token_valid(const char *t){size_t n=strlen(t);if(!n||n>=sizeof((LabResultInfo){0}.token))return false;for(size_t i=0;i<n;i++){char c=t[i];if(!((c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='-'||c=='_'))return false;}return true;}
static void make_token(LabResultStore *s,uint64_t id,char out[32]){
 struct timespec ts;clock_gettime(CLOCK_REALTIME,&ts);uint64_t h=UINT64_C(14695981039346656037);long pid=(long)getpid();
 h=fnv(h,&pid,sizeof pid);h=fnv(h,&ts,sizeof ts);h=fnv(h,&id,sizeof id);uint64_t c=++s->token_counter;h=fnv(h,&c,sizeof c);
 snprintf(out,32,"r%" PRIu64 "-%012" PRIx64,id%100000,h&UINT64_C(0xffffffffffff));
}
static Entry *find(const LabResultStore *s,uint64_t id){if(s)for(size_t i=0;i<s->count;i++)if(s->entries[i]->info.id==id)return s->entries[i];return NULL;}
static LabResult res(LabCode code,LabId id,const char *message){return lab_result(code,id,message);}

/* ---- the files of one result: copy, remove, measure. Flat directories with at most one level below (the frozen definition); never follows a link ---- */
#define TREE_DEPTH 4
static bool copy_file(const char *from,const char *to){
 int in=open(from,O_RDONLY|O_NOFOLLOW);if(in<0)return false;
 int out=open(to,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);if(out<0){close(in);return false;}
 char buffer[1<<16];bool ok=true;
 for(;;){ssize_t n=read(in,buffer,sizeof buffer);if(n<0){ok=false;break;}if(!n)break;for(ssize_t done=0;done<n;){ssize_t w=write(out,buffer+done,(size_t)(n-done));if(w<=0){ok=false;break;}done+=w;}if(!ok)break;}
 if(ok&&(fsync(out)))ok=false;
 close(in);if(close(out))ok=false;return ok;
}
static bool ends_with(const char *s,const char *suffix){size_t a=strlen(s),b=strlen(suffix);return a>=b&&!strcmp(s+a-b,suffix);}
static bool copy_tree(const char *from,const char *to,unsigned depth){
 if(depth>TREE_DEPTH)return false;
 if(mkdir(to,0700))return false;
 DIR *d=opendir(from);if(!d)return false;bool ok=true;struct dirent *e;
 while(ok&&(e=readdir(d))){
  if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
  if(ends_with(e->d_name,".writer.lock"))continue;   /* the lock of a save is not part of a result */
  char a[LAB_PATH_CAP],b[LAB_PATH_CAP];if(!lab_path_join(a,sizeof a,from,e->d_name)||!lab_path_join(b,sizeof b,to,e->d_name)){ok=false;break;}
  struct stat st;if(lstat(a,&st)){ok=false;break;}
  if(S_ISDIR(st.st_mode))ok=copy_tree(a,b,depth+1);else if(S_ISREG(st.st_mode))ok=copy_file(a,b);else ok=false;
 }
 closedir(d);return ok;
}
static void remove_tree(const char *path,unsigned depth){
 if(depth>TREE_DEPTH)return;
 struct stat st;if(lstat(path,&st))return;
 if(!S_ISDIR(st.st_mode)){unlink(path);return;}
 DIR *d=opendir(path);if(d){struct dirent *e;while((e=readdir(d))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;char c[LAB_PATH_CAP];if(lab_path_join(c,sizeof c,path,e->d_name))remove_tree(c,depth+1);}closedir(d);}
 rmdir(path);
}
static uint64_t tree_bytes(const char *path,unsigned depth){
 if(depth>TREE_DEPTH)return 0;
 struct stat st;if(lstat(path,&st))return 0;
 if(!S_ISDIR(st.st_mode))return S_ISREG(st.st_mode)?(uint64_t)st.st_size:0;
 uint64_t total=0;DIR *d=opendir(path);if(!d)return 0;struct dirent *e;
 while((e=readdir(d))){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;char c[LAB_PATH_CAP];if(lab_path_join(c,sizeof c,path,e->d_name))total+=tree_bytes(c,depth+1);}
 closedir(d);return total;
}
static bool entry_path(const LabResultStore *s,const char *root,const Entry *e,char out[LAB_PATH_CAP]){
 char results[LAB_PATH_CAP];return s&&root&&token_valid(e->info.token)&&lab_path_join(results,sizeof results,root,"results")&&lab_path_join(out,LAB_PATH_CAP,results,e->info.token);
}

/* ---- accessors ---- */
static LabResultStore *store_of(const LabEditor *e){return e?e->results:NULL;}
size_t lab_results_count(const LabEditor *e){const LabResultStore *s=store_of(e);return s?s->count:0;}
bool lab_results_at(const LabEditor *e,size_t index,LabResultInfo *out){const LabResultStore *s=store_of(e);if(!s||index>=s->count||!out)return false;*out=s->entries[index]->info;out->loaded=s->entries[index]->payload!=NULL;return true;}
bool lab_results_find(const LabEditor *e,uint64_t id,LabResultInfo *out){const Entry *x=find(store_of(e),id);if(!x||!out)return false;*out=x->info;out->loaded=x->payload!=NULL;return true;}
uint64_t lab_results_serial(const LabEditor *e){const LabResultStore *s=store_of(e);return s?s->serial:0;}

/* ---- the index in the manifest ---- */
void lab_results_write(FILE *f,const struct LabResultStore *s){
 if(!s)return;
 size_t live=0;for(size_t i=0;i<s->count;i++)live+=!s->entries[i]->info.deleted;
 if(!live)return;
 fprintf(f,"RESULTS %" PRIu64 " %" PRIu64 "\n",s->next_id,s->next_sequence);
 for(size_t i=0;i<s->count;i++){
  const LabResultInfo *r=&s->entries[i]->info;if(r->deleted)continue;
  uint64_t bytes=s->entries[i]->pending_bytes?s->entries[i]->pending_bytes:r->bytes;
  fprintf(f,"RESULT %" PRIu64 " %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %u %" PRIu64 " %u %u %u %" PRIu64 " %.0f ",r->id,(unsigned)r->kind,r->target,r->evidence,r->variant,r->dependency,r->precise?1u:0u,r->sequence,r->mesher_version,r->solver_version,r->model_version,bytes,r->created);
  lab_write_string(f,r->token);fputc('\n',f);
 }
}
LabResult lab_results_read_record(struct LabResultStore *s,const LabTokens *t){
#define NUMBER(i,v) do{if(!lab_parse_id(t->token[i],&(v)))goto bad;}while(0)
 if(!strcmp(t->token[0],"RESULTS")&&t->count==3){NUMBER(1,s->next_id);NUMBER(2,s->next_sequence);return res(LAB_OK,0,"results header");}
 if(!strcmp(t->token[0],"RESULT")&&t->count==15){
  if(s->count>=LAB_RESULT_LIMIT)goto bad;
  Entry *e=calloc(1,sizeof *e);if(!e)return res(LAB_OOM,0,"result entry");LabResultInfo *r=&e->info;
  uint64_t kind,precise,mesher,solver,model,bytes;double created;
  if(!lab_parse_id(t->token[1],&r->id)||!lab_parse_id(t->token[2],&kind)||!lab_parse_id(t->token[3],&r->target)||!lab_parse_id(t->token[4],&r->evidence)||!lab_parse_id(t->token[5],&r->variant)||!lab_parse_id(t->token[6],&r->dependency)||!lab_parse_id(t->token[7],&precise)||!lab_parse_id(t->token[8],&r->sequence)||!lab_parse_id(t->token[9],&mesher)||!lab_parse_id(t->token[10],&solver)||!lab_parse_id(t->token[11],&model)||!lab_parse_id(t->token[12],&bytes)||!lab_parse_double(t->token[13],&created)){free(e);goto bad;}
  if(kind>=LAB_RESULT_KINDS||precise>1||mesher>UINT32_MAX||solver>UINT32_MAX||model>UINT32_MAX||!isfinite(created)||created<0||!token_valid(t->token[14])||!r->id||!r->dependency||(kind==LAB_RESULT_VERIFICATION)!=(r->evidence!=0)){free(e);goto bad;}
  r->kind=(LabResultKind)kind;r->precise=precise!=0;r->mesher_version=(unsigned)mesher;r->solver_version=(unsigned)solver;r->model_version=(unsigned)model;r->bytes=bytes;r->created=created;snprintf(r->token,sizeof r->token,"%s",t->token[14]);r->saved=true;
  if(s->count==s->capacity){size_t n=s->capacity?s->capacity*2:16;Entry **g=realloc(s->entries,n*sizeof *g);if(!g){free(e);return res(LAB_OOM,0,"result index");}s->entries=g;s->capacity=n;}
  s->entries[s->count++]=e;return res(LAB_OK,r->id,"result entry");
 }
bad:
 return res(LAB_MALFORMED,0,"invalid result record");
#undef NUMBER
}
LabResult lab_results_check(const LabResultStore *s){
 if(!s)return res(LAB_OK,0,"no results");
 for(size_t i=0;i<s->count;i++){
  const LabResultInfo *a=&s->entries[i]->info;
  if(a->id>s->next_id||a->sequence>s->next_sequence)return res(LAB_MALFORMED,a->id,"result id or sequence beyond the counters");
  for(size_t j=0;j<i;j++){const LabResultInfo *b=&s->entries[j]->info;if(a->id==b->id||!strcmp(a->token,b->token))return res(LAB_MALFORMED,a->id,"duplicate result id or directory");}
 }
 return res(LAB_OK,0,"results checked");
}
/* the editor installs a freshly read store: the home is the directory it was read from, and what is in the store is by definition saved */
void lab_results_loaded(LabResultStore *s,const char *directory,uint64_t revision,uint64_t journal){
 char real[PATH_MAX];if(realpath(directory,real))set_home(s,real);
 s->saved_revision=revision;s->saved_journal=journal;s->saved_results=s->serial;s->saved_known=true;
}

/* ---- saving: write what is not on disk yet before the manifest, clean up after it ---- */
static LabResult store_payload(const Entry *e,const char *directory){
 switch(e->info.kind){
  case LAB_RESULT_STRUCTURAL:return lab_structural_store(e->payload,directory);
  case LAB_RESULT_VERIFICATION:return lab_verification_store(e->payload,directory);
  default:return lab_thermal_fem_store(e->payload,directory);
 }
}
LabResult lab_results_publish(const LabResultStore *constant,const char *directory){
 LabResultStore *s=(LabResultStore *)constant;   /* the store is behind a pointer of the editor: saving a const editor updates its bookkeeping */
 if(!s)return res(LAB_OK,0,"no results");
 size_t live=0;for(size_t i=0;i<s->count;i++){s->entries[i]->published_now=false;s->entries[i]->pending_bytes=0;live+=!s->entries[i]->info.deleted;}
 s->publish_same_home=false;
 if(!live)return res(LAB_OK,0,"no results to write");
 char real[PATH_MAX];if(!realpath(directory,real))return res(LAB_IO,0,"project directory path");
 bool same=s->has_home&&!strcmp(real,s->home);s->publish_same_home=same;
 char results[LAB_PATH_CAP];if(!lab_path_join(results,sizeof results,real,"results"))return res(LAB_IO,0,"results path");
 if(mkdir(results,0700)&&errno!=EEXIST)return res(LAB_IO,0,"cannot create the results directory");
 LabResult status=res(LAB_OK,0,"results written");
 for(size_t i=0;i<s->count&&!status.code;i++){
  Entry *e=s->entries[i];if(e->info.deleted)continue;
  if(same&&e->info.saved)continue;                                 /* already there */
  char final[LAB_PATH_CAP],temp[LAB_PATH_CAP],name[64];
  if(!entry_path(s,real,e,final))return res(LAB_INVALID,e->info.id,"result token");
  snprintf(name,sizeof name,".tmp-%s",e->info.token);if(!lab_path_join(temp,sizeof temp,results,name))return res(LAB_IO,0,"results path");
  struct stat st;
  for(unsigned attempt=0;!lstat(final,&st)&&attempt<8;attempt++){   /* a directory of that name exists (the orphan of a save that failed after the publication, or somebody's): never touch it, take another name */
   make_token(s,e->info.id,e->info.token);if(!entry_path(s,real,e,final))return res(LAB_INVALID,e->info.id,"result token");
   snprintf(name,sizeof name,".tmp-%s",e->info.token);if(!lab_path_join(temp,sizeof temp,results,name))return res(LAB_IO,0,"results path");
  }
  if(!lstat(final,&st)){status=res(LAB_CONFLICT,e->info.id,"no free name for a result directory");break;}
  remove_tree(temp,0);
  if(e->payload)status=store_payload(e,temp);
  else if(e->info.saved&&s->has_home&&!e->info.unreadable){
   char source[LAB_PATH_CAP];if(!entry_path(s,s->home,e,source)||!copy_tree(source,temp,0)){remove_tree(temp,0);
    e->info.unreadable=true;snprintf(e->info.problem,sizeof e->info.problem,"its directory could not be copied from the previous location of the project");continue;}   /* kept in the index, flagged: nothing is dropped silently */
  }else continue;                                                   /* unreadable already: it stays an index entry */
  if(status.code){remove_tree(temp,0);break;}
  if(rename(temp,final)){remove_tree(temp,0);status=res(LAB_IO,e->info.id,"cannot publish a result directory");break;}
  e->published_now=true;e->pending_bytes=tree_bytes(final,0);
 }
 return status;
}
void lab_results_committed(LabResultStore *s,const char *directory,uint64_t revision,uint64_t journal){
 if(!s)return;
 char real[PATH_MAX];bool known=realpath(directory,real)!=NULL;
 bool same=s->publish_same_home;
 /* deleted results: their directories go only when they live in the directory just saved (never in a project the save was copied from) */
 size_t kept=0;
 for(size_t i=0;i<s->count;i++){
  Entry *e=s->entries[i];
  if(e->info.deleted){
   if(same&&e->info.saved&&known){char path[LAB_PATH_CAP];if(entry_path(s,real,e,path))remove_tree(path,0);}
   entry_free(e);continue;
  }
  if(e->published_now){e->info.saved=true;e->info.bytes=e->pending_bytes;}
  e->published_now=false;e->pending_bytes=0;
  s->entries[kept++]=e;
 }
 s->count=kept;
 if(known)set_home(s,real);
 s->saved_revision=revision;s->saved_journal=journal;s->saved_results=s->serial;s->saved_known=true;
}

/* ---- adoption ---- */
static LabResult add_entry(LabEditor *e,LabResultKind kind,void *payload,LabId target,LabId evidence,LabId variant,LabDependency dep,unsigned mesher,unsigned solver,unsigned model,uint64_t bytes,uint64_t *out_id){
 LabResultStore *s=e->results;if(!s)return res(LAB_INVALID,0,"no result store");
 if(!dep.known)return res(LAB_CONFLICT,0,"the dependency of the result cannot be computed");
 size_t live=0;for(size_t i=0;i<s->count;i++)live+=!s->entries[i]->info.deleted;
 if(s->count>=LAB_RESULT_LIMIT||live>=LAB_RESULT_LIMIT)return res(LAB_CONFLICT,0,"the project already holds 512 results: delete some (result.delete) before keeping more");
 Entry *x=calloc(1,sizeof *x);if(!x)return res(LAB_OOM,0,"result entry");
 if(s->count==s->capacity){size_t n=s->capacity?s->capacity*2:16;Entry **g=realloc(s->entries,n*sizeof *g);if(!g){free(x);return res(LAB_OOM,0,"result index");}s->entries=g;s->capacity=n;}
 LabResultInfo *r=&x->info;r->id=++s->next_id;r->kind=kind;r->target=target;r->evidence=evidence;r->variant=variant;r->dependency=dep.hash;r->precise=dep.precise;r->sequence=++s->next_sequence;
 r->mesher_version=mesher;r->solver_version=solver;r->model_version=model;r->bytes=bytes;r->created=(double)time(NULL);make_token(s,r->id,r->token);x->payload=payload;
 s->entries[s->count++]=x;s->serial++;if(out_id)*out_id=r->id;
 return res(LAB_OK,r->id,"result kept in the project");
}
static LabResult need_definition(const LabEditor *definition,const char *what){return definition?res(LAB_OK,0,"definition"):res(LAB_INVALID,0,what);}
static LabResult structural_pure(const LabStructuralResult *r){
 if(r->input_sources||r->fluid_source.interface_id||r->temperature_field)return res(LAB_CONFLICT,r->study,"the result depends on a thermal runtime or field or a mapped fluid load, which are not part of the project: it stays with the session that computed it");
 return res(LAB_OK,0,"pure");
}
LabResult lab_results_adopt_structural(LabEditor *e,LabStructuralResult *r,LabId variant,uint64_t *id){
 if(!e||!r)return res(LAB_INVALID,0,"invalid result");
 LabResult st=need_definition(r->definition,"the result carries no frozen definition");if(st.code)return st;
 st=structural_pure(r);if(st.code)return st;
 LabDependency dep=lab_study_dependency(lab_project(r->definition),r->study);
 return add_entry(e,LAB_RESULT_STRUCTURAL,r,r->study,0,variant,dep,r->mesher_version?r->mesher_version:LAB_FEM_MESHER_VERSION,LAB_FEM_SOLVER_VERSION,LAB_STRUCTURAL_MODEL_VERSION,(uint64_t)lab_structural_result_bytes(r),id);
}
LabResult lab_results_adopt_verification(LabEditor *e,LabVerificationResult *r,LabId variant,uint64_t *id){
 if(!e||!r)return res(LAB_INVALID,0,"invalid result");
 LabResult st=need_definition(r->definition,"the evidence carries no frozen definition");if(st.code)return st;
 LabDependency dep=lab_verification_dependency(lab_project(r->definition),r->id);
 unsigned solver=r->study.count?r->study.levels[r->study.count-1].solver_version:LAB_FEM_SOLVER_VERSION,model=r->study.count?r->study.levels[r->study.count-1].model_version:LAB_STRUCTURAL_MODEL_VERSION;
 return add_entry(e,LAB_RESULT_VERIFICATION,r,r->study.target,r->id,variant,dep,LAB_FEM_MESHER_VERSION,solver,model,(uint64_t)sizeof *r+(uint64_t)(24u<<10),id);
}
LabResult lab_results_adopt_thermal_fem(LabEditor *e,LabThermalFemResult *r,LabId variant,uint64_t *id){
 if(!e||!r)return res(LAB_INVALID,0,"invalid result");
 LabResult st=need_definition(r->definition,"the result carries no frozen definition");if(st.code)return st;
 if(r->plastic_source||r->fluid_source.interface_id)return res(LAB_CONFLICT,r->study,"the heat result depends on a plastic work or a mapped fluid load, which are not part of the project: it stays with the session that computed it");
 LabDependencyContext *c=lab_dependency_context_create(lab_project(r->definition));LabDependency dep=lab_dependency_thermal_fem(c,r->study);lab_dependency_context_destroy(c);
 return add_entry(e,LAB_RESULT_THERMAL_FEM,r,r->study,0,variant,dep,0,0,LAB_THERMAL_MODEL_VERSION,(uint64_t)sizeof *r+(uint64_t)r->mesh.node_count*3*sizeof(double),id);
}
/* A copy through the stored format: the only deep copy of a result that exists, and the one the project keeps anyway. */
static bool scratch(char out[LAB_PATH_CAP]){
 const char *base=getenv("TMPDIR");if(!base||!*base)base="/tmp";
 if(snprintf(out,LAB_PATH_CAP,"%s/lab-result-XXXXXX",base)>=LAB_PATH_CAP)return false;
 return mkdtemp(out)!=NULL;
}
LabResult lab_results_adopt_copy_structural(LabEditor *e,const LabStructuralResult *r,LabId variant,uint64_t *id){
 if(!e||!r||!r->definition)return res(LAB_INVALID,0,"invalid result");
 LabResult st=structural_pure(r);if(st.code)return st;
 char root[LAB_PATH_CAP],dir[LAB_PATH_CAP];if(!scratch(root)||!lab_path_join(dir,sizeof dir,root,"r"))return res(LAB_IO,0,"scratch directory for the copy");
 LabStructuralResult *copy=NULL;st=lab_structural_store(r,dir);if(!st.code)st=lab_structural_load_result(dir,&copy);remove_tree(root,0);
 if(st.code)return st;
 st=lab_results_adopt_structural(e,copy,variant,id);if(st.code)lab_structural_result_destroy(copy);return st;
}
LabResult lab_results_adopt_copy_verification(LabEditor *e,const LabVerificationResult *r,LabId variant,uint64_t *id){
 if(!e||!r||!r->definition)return res(LAB_INVALID,0,"invalid result");
 char root[LAB_PATH_CAP],dir[LAB_PATH_CAP];if(!scratch(root)||!lab_path_join(dir,sizeof dir,root,"r"))return res(LAB_IO,0,"scratch directory for the copy");
 LabVerificationResult *copy=NULL;LabResult st=lab_verification_store(r,dir);if(!st.code)st=lab_verification_load(dir,&copy);remove_tree(root,0);
 if(st.code)return st;
 st=lab_results_adopt_verification(e,copy,variant,id);if(st.code)lab_verification_destroy(copy);return st;
}
LabResult lab_results_adopt_copy_thermal_fem(LabEditor *e,const LabThermalFemResult *r,LabId variant,uint64_t *id){
 if(!e||!r||!r->definition)return res(LAB_INVALID,0,"invalid result");
 char root[LAB_PATH_CAP],dir[LAB_PATH_CAP];if(!scratch(root)||!lab_path_join(dir,sizeof dir,root,"r"))return res(LAB_IO,0,"scratch directory for the copy");
 LabThermalFemResult *copy=NULL;LabResult st=lab_thermal_fem_store(r,dir);if(!st.code)st=lab_thermal_fem_load(dir,&copy);remove_tree(root,0);
 if(st.code)return st;
 st=lab_results_adopt_thermal_fem(e,copy,variant,id);if(st.code)lab_thermal_fem_destroy(copy);return st;
}

/* ---- payload: loaded when asked for, and checked against the index ---- */
LabResult lab_results_payload(LabEditor *editor,uint64_t id,const void **payload){
 LabResultStore *s=store_of(editor);Entry *e=find(s,id);if(!e||!payload)return res(LAB_NOT_FOUND,id,"no such result");
 *payload=NULL;
 if(e->payload){*payload=e->payload;return res(LAB_OK,id,"result in memory");}
 if(e->info.unreadable)return res(LAB_IO,id,e->info.problem[0]?e->info.problem:"the result is unreadable");
 if(!e->info.saved||!s->has_home){e->info.unreadable=true;snprintf(e->info.problem,sizeof e->info.problem,"the result is not on disk and not in memory");return res(LAB_IO,id,e->info.problem);}
 char path[LAB_PATH_CAP];if(!entry_path(s,s->home,e,path)){e->info.unreadable=true;snprintf(e->info.problem,sizeof e->info.problem,"invalid result directory name");return res(LAB_IO,id,e->info.problem);}
 void *loaded=NULL;LabResult st;LabDependency dep={0};bool matches=false;
 switch(e->info.kind){
  case LAB_RESULT_STRUCTURAL:{LabStructuralResult *r=NULL;st=lab_structural_load_result(path,&r);loaded=r;
   if(!st.code){dep=r->definition?lab_study_dependency(lab_project(r->definition),r->study):(LabDependency){0};matches=r->study==e->info.target;}break;}
  case LAB_RESULT_VERIFICATION:{LabVerificationResult *r=NULL;st=lab_verification_load(path,&r);loaded=r;
   if(!st.code){dep=r->definition?lab_verification_dependency(lab_project(r->definition),r->id):(LabDependency){0};matches=r->id==e->info.evidence&&r->study.target==e->info.target;}break;}
  default:{LabThermalFemResult *r=NULL;st=lab_thermal_fem_load(path,&r);loaded=r;
   if(!st.code){LabDependencyContext *c=r->definition?lab_dependency_context_create(lab_project(r->definition)):NULL;dep=c?lab_dependency_thermal_fem(c,r->study):(LabDependency){0};lab_dependency_context_destroy(c);matches=r->study==e->info.target;}break;}
 }
 if(st.code){e->info.unreadable=true;snprintf(e->info.problem,sizeof e->info.problem,"%.90s",st.message);return res(st.code,id,e->info.problem);}
 if(!matches||!dep.known||dep.hash!=e->info.dependency){
  if(e->info.kind==LAB_RESULT_STRUCTURAL)lab_structural_result_destroy(loaded);else if(e->info.kind==LAB_RESULT_VERIFICATION)lab_verification_destroy(loaded);else lab_thermal_fem_destroy(loaded);
  e->info.unreadable=true;snprintf(e->info.problem,sizeof e->info.problem,"the stored result does not match its index entry");return res(LAB_MALFORMED,id,e->info.problem);
 }
 e->payload=loaded;*payload=loaded;return res(LAB_OK,id,"result loaded");   /* a lazy load does not move the serial: looking at a result is not a change */
}

/* ---- validity ---- */
static bool producer_current(const LabProject *p,const LabResultInfo *r){
 if(r->kind==LAB_RESULT_VERIFICATION){
  const LabVerificationDefinition *v=lab_verification_study(p,r->evidence);
  if(!v||r->mesher_version!=LAB_FEM_MESHER_VERSION)return false;
  switch(v->domain){
   case 1:return r->solver_version==LAB_THERMAL_SOLVER_VERSION&&r->model_version==LAB_THERMAL_MODEL_VERSION;
   case 2:return r->solver_version==LAB_CFD_SOLVER_VERSION&&r->model_version==LAB_FLUID_MODEL_VERSION;
   case 3:return r->solver_version==2&&r->model_version==1; /* coupled time refinement */
  }
 }
 switch(r->kind){
  case LAB_RESULT_STRUCTURAL:
  case LAB_RESULT_VERIFICATION:return r->mesher_version==LAB_FEM_MESHER_VERSION&&r->solver_version==LAB_FEM_SOLVER_VERSION&&r->model_version==LAB_STRUCTURAL_MODEL_VERSION;
  default:return r->model_version==LAB_THERMAL_MODEL_VERSION;
 }
}
static LabDependency dependency_in(LabDependencyContext *c,const LabResultInfo *r){
 return r->kind==LAB_RESULT_STRUCTURAL?lab_dependency_structural(c,r->target):r->kind==LAB_RESULT_VERIFICATION?lab_dependency_verification(c,r->evidence):lab_dependency_thermal_fem(c,r->target);
}
/* The definitions of the live project the results are compared with: the baseline, then every variant that materializes. */
typedef struct {LabEditor *editors[LAB_VARIANT_LIMIT];LabDependencyContext *contexts[LAB_RESULT_DEFINITIONS];LabId ids[LAB_RESULT_DEFINITIONS];size_t count;} Definitions;
static void definitions_open(Definitions *d,const LabProject *p){
 memset(d,0,sizeof *d);
 d->contexts[d->count]=lab_dependency_context_create(p);d->ids[d->count++]=0;
 for(size_t i=0;i<lab_variant_count(p)&&i<LAB_VARIANT_LIMIT;i++){
  const LabVariant *v=lab_variant_at(p,i);LabEditor *m=NULL;if(lab_variant_materialize(p,v->id,&m).code)continue;
  d->editors[i]=m;d->contexts[d->count]=lab_dependency_context_create(lab_project(m));d->ids[d->count++]=v->id;
 }
}
static void definitions_close(Definitions *d){for(size_t i=0;i<d->count;i++)lab_dependency_context_destroy(d->contexts[i]);for(size_t i=0;i<LAB_VARIANT_LIMIT;i++)lab_editor_destroy(d->editors[i]);}
LabResult lab_results_validity(const LabEditor *editor,LabResultValidity *out,size_t capacity){
 const LabResultStore *s=store_of(editor);size_t n=s?s->count:0;if(n>capacity||(n&&!out))return res(LAB_INVALID,0,"validity capacity");
 if(n)memset(out,0,n*sizeof *out);   /* a project without results passes no array: memset(NULL, 0, 0) is undefined */
 Definitions defs;definitions_open(&defs,lab_project(editor));
 for(size_t i=0;i<n;i++){
  const LabResultInfo *r=&s->entries[i]->info;LabResultValidity *v=out+i;
  v->producer_current=producer_current(lab_project(editor),r);
  if(!v->producer_current)snprintf(v->reason,sizeof v->reason,"produced by another mesher, solver or model than this build (mesher %u solver %u model %u): solve again",r->mesher_version,r->solver_version,r->model_version);
  for(size_t d=0;d<defs.count&&defs.contexts[d];d++){
   LabDependency now=dependency_in(defs.contexts[d],r);if(now.known)v->dependency_known=true;
   if(v->producer_current&&now.known&&now.hash==r->dependency&&v->current_for_count<LAB_RESULT_DEFINITIONS)v->current_for[v->current_for_count++]=defs.ids[d];
  }
  v->current=v->current_for_count>0&&!r->deleted;
  if(!v->current&&v->producer_current)snprintf(v->reason,sizeof v->reason,v->dependency_known?"the inputs of the study changed since this result was computed (geometry, material, supports, loads, idealization or the settings of the study): solve again":"the study or its evidence no longer exists");
 }
 /* superseded: a newer entry for the same quantity exists, and this one is current for nothing or the newer one answers the same dependency */
 for(size_t i=0;i<n;i++){
  const LabResultInfo *a=&s->entries[i]->info;if(a->deleted)continue;
  for(size_t j=0;j<n;j++){
   const LabResultInfo *b=&s->entries[j]->info;
   if(i==j||b->deleted||b->kind!=a->kind||b->target!=a->target||b->evidence!=a->evidence||b->sequence<=a->sequence)continue;
   if(!out[i].current||b->dependency==a->dependency){out[i].superseded=true;break;}
  }
 }
 definitions_close(&defs);return res(LAB_OK,0,"validity computed");
}

/* ---- a session's result becomes the project's when it is current for a definition of the project ---- */
static LabResult keep(LabEditor *e,LabResultKind kind,const void *result,LabId target,LabId evidence,const LabEditor *frozen,uint64_t *id){
 if(!e||!result||!frozen)return res(LAB_INVALID,0,"invalid result");
 LabResultInfo probe={.kind=kind,.target=target,.evidence=evidence};LabDependency dep;
 { LabDependencyContext *c=lab_dependency_context_create(lab_project(frozen));
   dep=!c?(LabDependency){0}:kind==LAB_RESULT_STRUCTURAL?lab_dependency_structural(c,target):kind==LAB_RESULT_VERIFICATION?lab_dependency_verification(c,evidence):lab_dependency_thermal_fem(c,target);
   lab_dependency_context_destroy(c); }
 if(!dep.known)return res(LAB_CONFLICT,target,"the dependency of the result cannot be computed");
 Definitions defs;definitions_open(&defs,lab_project(e));LabId variant=0;bool found=false;
 for(size_t d=0;d<defs.count&&defs.contexts[d];d++){LabDependency now=dependency_in(defs.contexts[d],&probe);if(now.known&&now.hash==dep.hash){variant=defs.ids[d];found=true;break;}}
 definitions_close(&defs);
 if(!found)return res(LAB_CONFLICT,target,"the result is not current for the baseline or for any variant of the project: it stays with its session");
 switch(kind){
  case LAB_RESULT_STRUCTURAL:return lab_results_adopt_copy_structural(e,result,variant,id);
  case LAB_RESULT_VERIFICATION:return lab_results_adopt_copy_verification(e,result,variant,id);
  default:return lab_results_adopt_copy_thermal_fem(e,result,variant,id);
 }
}
LabResult lab_results_keep_structural(LabEditor *e,const LabStructuralResult *r,uint64_t *id){return r?keep(e,LAB_RESULT_STRUCTURAL,r,r->study,0,r->definition,id):res(LAB_INVALID,0,"invalid result");}
LabResult lab_results_keep_verification(LabEditor *e,const LabVerificationResult *r,uint64_t *id){return r?keep(e,LAB_RESULT_VERIFICATION,r,r->study.target,r->id,r->definition,id):res(LAB_INVALID,0,"invalid result");}
LabResult lab_results_keep_thermal_fem(LabEditor *e,const LabThermalFemResult *r,uint64_t *id){return r?keep(e,LAB_RESULT_THERMAL_FEM,r,r->study,0,r->definition,id):res(LAB_INVALID,0,"invalid result");}

/* ---- retention ---- */
LabResult lab_results_delete(LabEditor *editor,uint64_t id){
 LabResultStore *s=store_of(editor);Entry *e=find(s,id);if(!e)return res(LAB_NOT_FOUND,id,"no such result");
 if(e->info.deleted)return res(LAB_OK,id,"already deleted");
 e->info.deleted=true;s->serial++;return res(LAB_OK,id,"result deleted (restorable until the project is saved)");
}
LabResult lab_results_restore(LabEditor *editor,uint64_t id){
 LabResultStore *s=store_of(editor);Entry *e=find(s,id);if(!e)return res(LAB_NOT_FOUND,id,"no such result");
 if(!e->info.deleted)return res(LAB_OK,id,"not deleted");
 size_t live=0;for(size_t i=0;i<s->count;i++)live+=!s->entries[i]->info.deleted;
 if(live>=LAB_RESULT_LIMIT)return res(LAB_CONFLICT,id,"the project already holds 512 results");
 e->info.deleted=false;s->serial++;return res(LAB_OK,id,"result restored");
}
LabResult lab_results_usage(const LabEditor *editor,LabResultUsage *out){
 if(!out)return res(LAB_INVALID,0,"usage output");
 memset(out,0,sizeof *out);out->limit=LAB_RESULT_LIMIT;
 const LabResultStore *s=store_of(editor);if(!s)return res(LAB_OK,0,"no results");
 LabResultValidity *v=s->count?calloc(s->count,sizeof *v):NULL;if(s->count&&!v)return res(LAB_OOM,0,"usage");
 if(s->count&&lab_results_validity(editor,v,s->count).code){free(v);return res(LAB_OOM,0,"usage");}
 for(size_t i=0;i<s->count;i++){
  const LabResultInfo *r=&s->entries[i]->info;out->entries++;
  if(r->deleted){out->deleted++;out->bytes_pending_deletion+=r->bytes;continue;}
  out->bytes[r->kind]+=r->bytes;out->bytes_total+=r->bytes;
  if(r->unreadable)out->unreadable++;
  if(!r->saved)out->unsaved++;
  if(s->entries[i]->payload&&!r->saved)out->bytes_in_memory+=r->bytes;
  if(v[i].current)out->current++;else{out->not_current++;out->bytes_not_current+=r->bytes;}
  if(v[i].superseded)out->superseded++;
 }
 free(v);
 if(s->has_home){struct statvfs vfs;if(!statvfs(s->home,&vfs)){out->disk_known=true;out->disk_free_bytes=(uint64_t)vfs.f_bavail*(uint64_t)vfs.f_frsize;}}
 return res(LAB_OK,0,"results usage");
}

/* ---- judging ---- */
bool lab_results_lookup(void *user,LabId study,LabId evidence,LabRequirementSource *out){
 LabResultsLookup *l=user;memset(out,0,sizeof *out);
 LabResultStore *s=store_of(l->editor);if(!s||!l->book)return false;
 LabResultKind wanted_kinds[2]={evidence?LAB_RESULT_VERIFICATION:LAB_RESULT_STRUCTURAL,LAB_RESULT_THERMAL_FEM};size_t kinds=evidence?1:2;
 LabDependencyContext *now=lab_dependency_book_judged(l->book);
 for(size_t k=0;k<kinds;k++){
  Entry *best=NULL,*newest=NULL;
  for(size_t i=0;i<s->count;i++){
   Entry *e=s->entries[i];const LabResultInfo *r=&e->info;
   if(r->deleted||r->unreadable||r->kind!=wanted_kinds[k]||r->target!=study||(evidence&&r->evidence!=evidence)||!producer_current(lab_project(l->editor),r))continue;
   if(!newest||r->sequence>newest->info.sequence)newest=e;
   LabDependency d=dependency_in(now,r);
   if(d.known&&d.hash==r->dependency&&(!best||r->sequence>best->info.sequence))best=e;
  }
  Entry *pick=best?best:l->strict?NULL:newest;if(!pick)continue;
  const void *payload=NULL;if(lab_results_payload(l->editor,pick->info.id,&payload).code)continue;
  if(pick->info.kind==LAB_RESULT_STRUCTURAL)out->result=payload;else if(pick->info.kind==LAB_RESULT_VERIFICATION)out->evidence=payload;else out->thermal=payload;
  return true;
 }
 return false;
}

/* ---- memory ---- */
uint64_t lab_results_loaded_bytes(const LabEditor *e){
 const LabResultStore *s=store_of(e);uint64_t bytes=0;
 if(s)for(size_t i=0;i<s->count;i++)if(s->entries[i]->payload)bytes+=s->entries[i]->info.bytes;
 return bytes;
}
uint64_t lab_results_unload_saved(LabEditor *e){
 LabResultStore *s=store_of(e);uint64_t freed=0;
 if(s)for(size_t i=0;i<s->count;i++){
  Entry *x=s->entries[i];if(!x->payload||!x->info.saved||x->info.unreadable)continue;   /* an entry that is only in memory is the only copy: it stays */
  freed+=x->info.bytes;
  if(x->info.kind==LAB_RESULT_STRUCTURAL)lab_structural_result_destroy(x->payload);else if(x->info.kind==LAB_RESULT_VERIFICATION)lab_verification_destroy(x->payload);else lab_thermal_fem_destroy(x->payload);
  x->payload=NULL;
 }
 return freed;
}

/* ---- unsaved changes ---- */
LabUnsaved lab_editor_unsaved(const LabEditor *e){
 LabUnsaved u={0};if(!e)return u;const LabResultStore *s=e->results;
 u.serial=lab_editor_content_serial(e);if(!s){u.project=true;u.unsaved=true;return u;}
 u.saved_known=s->saved_known;u.project=e->revision!=s->saved_revision;u.journal=e->journal.serial!=s->saved_journal;u.results=s->serial!=s->saved_results;
 u.saved_serial=s->saved_revision+s->saved_journal+s->saved_results;u.unsaved=u.project||u.journal||u.results;return u;
}
