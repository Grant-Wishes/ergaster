#include "lab/platform.h"
#include "lab/task.h"
#include "text.h"
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* `identity`: the text the model hash is taken of (lab_definition_hash). It leaves out what does not influence the solve of a study - the format line, the ID allocator, the verification
   studies (a refinement study measures a result, it does not change one; evidence results compare their own verification record, requirement.c), the requirements and the variants -
   so that adding a convergence study, editing a limit or defining a variant never makes a result stale (Phase 24B). A saved manifest is the full text. */
static void write_project(FILE *f,const LabProject *p,bool identity,const LabTaskJournal *journal,const LabResultStore *results) {
    if(!identity)fprintf(f,"LAB %u\nNEXT %" PRIu64 "\n",p->structural_dynamics_count||p->thermal_phases_count?LAB_DOCUMENT_VERSION_DYNAMIC:LAB_DOCUMENT_VERSION,p->next_id);
    for(size_t i=0;i<p->entities_count;i++) {
        const LabEntity *e=&p->entities[i];
        fprintf(f,"ENTITY %" PRIu64 " %u %" PRIu64 " ",e->id,(unsigned)e->type,e->parent); lab_write_string(f,e->name); fputc('\n',f);
        for(int k=LAB_TRANSFORM;k<=LAB_DISPLAY;k++) {
            const LabComponent *c=lab_component(p,e->id,(LabComponentType)k); if(!c) continue;
            if(k==LAB_TRANSFORM) {
                fprintf(f,"TRANSFORM %" PRIu64,e->id);
                for(int j=0;j<3;j++) fprintf(f," %.17g",c->value.transform.position[j]);
                for(int j=0;j<3;j++) fprintf(f," %.17g",c->value.transform.rotation[j]);
                for(int j=0;j<3;j++) fprintf(f," %.17g",c->value.transform.scale[j]);
                fputc('\n',f);
            } else if(k==LAB_GEOMETRY) fprintf(f,"BOX %" PRIu64 " %.17g %.17g %.17g\n",e->id,c->value.box.size[0],c->value.box.size[1],c->value.box.size[2]);
            else fprintf(f,"DISPLAY %" PRIu64 " %.17g %.17g %.17g %u\n",e->id,c->value.display.color[0],c->value.display.color[1],c->value.display.color[2],c->value.display.visible?1:0);
        }
    }
    for(size_t i=0;i<p->graphs_count;i++) { const LabGraph *g=&p->graphs[i]; fprintf(f,"GRAPH %" PRIu64 " %u ",g->id,g->acyclic?1:0); lab_write_string(f,g->name); fputc('\n',f); }
    for(size_t i=0;i<p->nodes_count;i++) fprintf(f,"NODE %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",p->nodes[i].id,p->nodes[i].graph,p->nodes[i].entity);
    for(size_t i=0;i<p->ports_count;i++) { fprintf(f,"PORT %" PRIu64 " %" PRIu64 " ",p->ports[i].id,p->ports[i].node); lab_write_string(f,p->ports[i].name); fputc('\n',f); }
    for(size_t i=0;i<p->connections_count;i++) fprintf(f,"CONNECT %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",p->connections[i].id,p->connections[i].from,p->connections[i].to);
    lab_cad_write(f,p);
    lab_mechanics_write(f,p);
    lab_electrical_write(f,p);
    lab_thermal_write(f,p);
    lab_structural_write(f,p);
    lab_fluid_write(f,p);
    lab_thermal_fem_write(f,p);
    if(!identity){lab_verification_write(f,p);lab_requirement_write(f,p);lab_variant_write(f,p);lab_task_write(f,p);if(journal)lab_task_journal_write(f,journal);lab_results_write(f,results);}
    fputs("END\n",f);
}
static LabResult save_owned(const LabEditor *e,const char *directory) {
    if(!e || !directory || !*directory) return lab_result(LAB_INVALID,0,"invalid save arguments");
    if(e->transaction) return lab_result(LAB_CONFLICT,0,"commit or rollback before saving");
    LabResult r=lab_validate(&e->project); if(r.code) return r;
    if(mkdir(directory,0700) && errno!=EEXIST) return lab_result(LAB_IO,0,"cannot create project directory");
    int dir=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(dir<0) return lab_result(LAB_IO,0,"cannot open project directory");
    r=lab_results_publish(e->results,directory);   /* the results the manifest will list are on disk before it is renamed: a crash leaves orphan directories, never a manifest that points at nothing */
    if(r.code) { close(dir); return r; }
    char temp[64]; snprintf(temp,sizeof temp,".manifest.%ld.tmp",(long)getpid());
    int fd=openat(dir,temp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if(fd<0) { close(dir); return lab_result(LAB_IO,0,"cannot create temporary manifest"); }
    FILE *f=fdopen(fd,"w");
    if(!f) { close(fd); unlinkat(dir,temp,0); close(dir); return lab_result(LAB_IO,0,"cannot open manifest stream"); }
    locale_t loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);
    if(!loc) { fclose(f); unlinkat(dir,temp,0); close(dir); return lab_result(LAB_OOM,0,"numeric locale allocation failed"); }
    locale_t old=uselocale(loc); write_project(f,&e->project,false,&e->journal,e->results); uselocale(old); freelocale(loc);
    bool ok=!ferror(f); if(fflush(f)) ok=false; if(lab_sync_file(fd)) ok=false; if(fclose(f)) ok=false;
    if(ok && renameat(dir,temp,dir,"manifest")) ok=false;
    if(ok && lab_sync_directory(dir)) ok=false;
    if(!ok) unlinkat(dir,temp,0);
    if(ok) lab_results_committed(e->results,directory,e->revision,e->journal.serial);
    close(dir); return lab_result(ok?LAB_OK:LAB_IO,0,ok?"project saved":"save failed; inspect filesystem");
}
LabResult lab_save(const LabEditor *e,const char *directory){
    if(!e||!directory||!*directory)return lab_result(LAB_INVALID,0,"invalid save arguments");
    int lock=lab_project_writer_lock(directory);if(lock<0)return lab_result(errno==EWOULDBLOCK?LAB_CONFLICT:LAB_IO,0,"project owned by another writer or ownership lock unavailable");
    LabResult r=save_owned(e,directory);lab_project_writer_unlock(lock);return r;
}
static bool name_copy(char *dst,const char *src) {
    if(strlen(src)>=LAB_NAME_CAP || !lab_name_valid(src)) return false;
    strcpy(dst,src); return true;
}
static LabResult record(LabProject *p,LabTaskJournal *journal,LabResultStore *results,const LabTokens *t) {
#define IS(tag,n) (!strcmp(t->token[0],tag) && t->count==(n))
#define ID(i,v) do { if(!lab_parse_id(t->token[i],&(v))) goto bad; } while(0)
#define NUM(i,v) do { if(!lab_parse_double(t->token[i],&(v))) goto bad; } while(0)
#define ADD(table,v) return lab_append_##table(p,&(v))
    if(IS("ENTITY",5)) {
        LabEntity e={0}; LabId type; ID(1,e.id); ID(2,type); ID(3,e.parent);
        if(type>LAB_ASSEMBLY || !name_copy(e.name,t->token[4]) || (p->entities_count && e.id<=p->entities[p->entities_count-1].id) || p->entities_count>=LAB_LIMIT) goto bad;
        e.type=(LabEntityType)type; ADD(entities,e);
    }
    if(IS("TRANSFORM",11)) {
        LabComponent c={.type=LAB_TRANSFORM}; ID(1,c.entity);
        for(int k=0;k<3;k++) { NUM(2+k,c.value.transform.position[k]); NUM(5+k,c.value.transform.rotation[k]); NUM(8+k,c.value.transform.scale[k]); }
        ADD(components,c);
    }
    if(IS("BOX",5)) { LabComponent c={.type=LAB_GEOMETRY}; ID(1,c.entity); for(int k=0;k<3;k++) NUM(2+k,c.value.box.size[k]); ADD(components,c); }
    if(IS("DISPLAY",6)) { LabComponent c={.type=LAB_DISPLAY}; LabId visible; ID(1,c.entity); ID(5,visible); if(visible>1) goto bad; c.value.display.visible=visible!=0; for(int k=0;k<3;k++) NUM(2+k,c.value.display.color[k]); ADD(components,c); }
    if(IS("GRAPH",4)) { LabGraph g={0}; LabId acyclic; ID(1,g.id); ID(2,acyclic); if(acyclic>1 || !name_copy(g.name,t->token[3]) || (p->graphs_count && g.id<=p->graphs[p->graphs_count-1].id)) goto bad; g.acyclic=acyclic!=0; ADD(graphs,g); }
    if(IS("NODE",4)) { LabNode n={0}; ID(1,n.id); ID(2,n.graph); ID(3,n.entity); if(p->nodes_count && n.id<=p->nodes[p->nodes_count-1].id) goto bad; ADD(nodes,n); }
    if(IS("PORT",4)) { LabPort port={0}; ID(1,port.id); ID(2,port.node); if(!name_copy(port.name,t->token[3]) || (p->ports_count && port.id<=p->ports[p->ports_count-1].id)) goto bad; ADD(ports,port); }
    if(IS("CONNECT",4)) { LabConnection c={0}; ID(1,c.id); ID(2,c.from); ID(3,c.to); if(p->connections_count && c.id<=p->connections[p->connections_count-1].id) goto bad; ADD(connections,c); }
    if(!strcmp(t->token[0],"VERIFICATION_STUDY"))return lab_verification_read(p,t);
    if(!strcmp(t->token[0],"REQUIREMENT"))return lab_requirement_read(p,t);
    if(!strncmp(t->token[0],"TASK",4))return lab_task_read(p,journal,t);
    if(!strcmp(t->token[0],"RESULTS")||!strcmp(t->token[0],"RESULT"))return lab_results_read_record(results,t);
    if(!strcmp(t->token[0],"VARIANT")||!strcmp(t->token[0],"VARIANT_OVERRIDE"))return lab_variant_read(p,t);
    if(!strncmp(t->token[0],"THERMAL_FEM_",12))return lab_thermal_fem_read(p,t);
    if(!strncmp(t->token[0],"FLUID_",6))return lab_fluid_read(p,t);
    if(!strncmp(t->token[0],"STRUCTURAL_",11))return lab_structural_read(p,t);
    if(!strncmp(t->token[0],"THERMAL_",8))return lab_thermal_read(p,t);
    if((!strcmp(t->token[0],"ENET")||!strcmp(t->token[0],"DEVICE")||!strcmp(t->token[0],"TERMINAL")||!strcmp(t->token[0],"SYMBOL")||!strcmp(t->token[0],"EWIRE")||!strcmp(t->token[0],"CONTROLLER")||!strcmp(t->token[0],"PIN")||!strcmp(t->token[0],"SIGNAL")||!strcmp(t->token[0],"LOGIC")||!strcmp(t->token[0],"SENSOR")||!strcmp(t->token[0],"ELECTRICAL")))return lab_electrical_read(p,t);
        if((!strcmp(t->token[0],"MATERIAL")||!strcmp(t->token[0],"PAIR")||!strcmp(t->token[0],"MATERIAL_LINK")||!strcmp(t->token[0],"BODY")||!strcmp(t->token[0],"COLLIDER")||!strcmp(t->token[0],"JOINT")||!strcmp(t->token[0],"ACTUATOR")||!strcmp(t->token[0],"SIMULATION"))) return lab_mechanics_read(p,t);
    return lab_cad_read(p,t);
bad: return lab_result(LAB_MALFORMED,0,"invalid record");
#undef IS
#undef ID
#undef NUM
#undef ADD
}
static LabResult read_project(FILE *f,LabProject *p,LabTaskJournal *journal,LabResultStore *results) {
    char line[LAB_LINE_CAP]; size_t lineno=0; bool ended=false; LabResult r=lab_result(LAB_OK,0,"loaded");
    while(fgets(line,sizeof line,f)) {
        lineno++; LabTokens t;
        if(lineno>100000 || !strchr(line,'\n') || !lab_tokenize(line,&t) || !t.count || ended) goto malformed;
        if(lineno==1) {
            LabId version;
            if(t.count<2 || strcmp(t.token[0],"LAB") || !lab_parse_id(t.token[1],&version)) goto malformed;
            if(version!=LAB_DOCUMENT_VERSION&&version!=LAB_DOCUMENT_VERSION_DYNAMIC) return lab_result(LAB_PROJECT_FORMAT_UNSUPPORTED,0,"supported project formats: LAB 20 (Phase 25A), LAB 21 (Phase 25B transient dynamics)");
            if(t.count!=2) goto malformed;
        } else if(lineno==2) {
            if(t.count!=2 || strcmp(t.token[0],"NEXT") || !lab_parse_id(t.token[1],&p->next_id)) goto malformed;
        } else if(t.count==1 && !strcmp(t.token[0],"END")) ended=true;
        else { r=record(p,journal,results,&t); if(r.code) { if(r.code==LAB_OOM) return r; goto malformed; } }
    }
    if(ferror(f)) return lab_result(LAB_IO,0,"manifest read failed");
    if(!ended || lineno<3) goto malformed;
    r=lab_task_journal_check(journal);if(r.code)return r;
    r=lab_results_check(results);if(r.code)return r;
    r=lab_reindex(p);if(r.code) { if(r.code!=LAB_OOM) r.code=LAB_MALFORMED;return r; }
    r=lab_validate(p); if(r.code && r.code!=LAB_OOM && r.code!=LAB_VERSION) r.code=LAB_MALFORMED;
    return r;
malformed:
    r=lab_result(LAB_MALFORMED,0,"malformed manifest"); snprintf(r.message,sizeof r.message,"malformed manifest at line %zu",lineno); return r;
}
LabResult lab_load(LabEditor *e,const char *directory) {
    if(!e || !directory || !*directory) return lab_result(LAB_INVALID,0,"invalid load arguments");
    if(e->transaction) return lab_result(LAB_CONFLICT,0,"cannot load during transaction");
    int dir=open(directory,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(dir<0) return lab_result(LAB_IO,0,"cannot open project directory");
    int fd=openat(dir,"manifest",O_RDONLY|O_NOFOLLOW|O_NONBLOCK); close(dir);
    if(fd<0) return lab_result(LAB_IO,0,"cannot open manifest");
    struct stat st;
    if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size>32*1024*1024) { close(fd); return lab_result(LAB_MALFORMED,0,"manifest must be a regular file of at most 32 MiB"); }
    FILE *f=fdopen(fd,"r"); if(!f) { close(fd); return lab_result(LAB_IO,0,"cannot open manifest stream"); }
    locale_t loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);
    if(!loc) { fclose(f); return lab_result(LAB_OOM,0,"numeric locale allocation failed"); }
    LabProject p={0}; LabTaskJournal journal={0}; LabResultStore *results=lab_results_create(); if(!results) { fclose(f); freelocale(loc); return lab_result(LAB_OOM,0,"result store allocation failed"); }
    locale_t old=uselocale(loc); LabResult r=read_project(f,&p,&journal,results); uselocale(old); freelocale(loc);
    if(fclose(f) && !r.code) r=lab_result(LAB_IO,0,"manifest close failed");
    if(r.code) { lab_project_free(&p); lab_task_journal_free(&journal); lab_results_free(results); }
    else { lab_project_free(&e->project); e->project=p;e->project.revision=++e->revision; lab_history_free(e->undo); lab_history_free(e->redo); e->undo=e->redo=NULL;
        lab_task_journal_free(&e->journal); e->journal=journal; (void)lab_task_journal_recover(e);
        lab_results_free(e->results); e->results=results; lab_results_loaded(results,directory,e->revision,e->journal.serial); }
    return r;
}

uint64_t lab_definition_hash(const LabProject *p){
 char *text=NULL;size_t length=0;FILE *f=open_memstream(&text,&length);if(!f)return 0;
 locale_t loc=newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);if(!loc){fclose(f);free(text);return 0;}
 locale_t old=uselocale(loc);write_project(f,p,true,NULL,NULL);uselocale(old);freelocale(loc);
 if(fclose(f)){free(text);return 0;}
 uint64_t h=UINT64_C(14695981039346656037);for(size_t i=0;i<length;i++){h^=(unsigned char)text[i];h*=UINT64_C(1099511628211);}free(text);return h;
}
