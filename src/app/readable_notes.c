#include "readable_ui.h"
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* UI-4 step 4b (docs/READABLE_MODEL.md, "Notes and comments"): what the person writes that is not the model, kept in a sidecar `readable.notes` in the project directory, beside
   the manifest. It is not part of the project format: the model hash, the manifest and the Engineering API never see it (lab_save writes only its manifest and its results,
   so the file stays). It holds the notes tab and the comments of the model text, with the anchoring rule of src/text/comments.c: each comment is attached to the record
   written after it (by ID), taken again from the text after every edit of the person, and put back above its record whenever the text is written again. */
static struct LabReadableUi *R(const LabApp *a){return a->readable;}
#define NOTES_PAUSE 0.8
#define FILE_NAME "readable.notes"
#define MAGIC "laboratory readable notes 1"

static void clear_comments(struct LabReadableUi *r){lab_readable_comments_free(r->comment,r->comment_count);r->comment=NULL;r->comment_count=0;}
size_t lab_readable_comment_count(const LabApp *a){return R(a)?R(a)->comment_count:0;}

/* ---------- the comments of the person's text (the rule: src/text/comments.c) ---------- */
void lab_readable_comments_capture(LabApp *a){
    struct LabReadableUi *r=R(a);if(!r)return;LabTextDoc *doc=lab_readable_doc(a);uint64_t rev=lab_textdoc_revision(doc);if(rev==r->comments_doc)return;r->comments_doc=rev;
    LabReadableComment *list;size_t count;if(!lab_readable_comments(lab_project(a->editor),lab_textdoc_text(doc),r->base,&list,&count))return;
    if(lab_readable_comments_equal(list,count,r->comment,r->comment_count)){lab_readable_comments_free(list,count);return;}
    clear_comments(r);r->comment=list;r->comment_count=count;r->notes_dirty=true;r->notes_changed=lab_monotonic_seconds();
}
char *lab_readable_comments_restore(LabApp *a,const char *text){struct LabReadableUi *r=R(a);return r?lab_readable_comments_place(lab_project(a->editor),text,r->comment,r->comment_count):NULL;}

/* ---------- the sidecar ---------- */
/* The sidecar of the project the notes belong to: the directory open when they were read (a project opened later has its own), or the one a new project is first saved to. */
static bool notes_path(const LabApp *a,char *out,size_t cap){
    struct LabReadableUi *r=R(a);if(!r->notes_path[0]&&a->path[0])snprintf(r->notes_path,sizeof r->notes_path,"%s",a->path);
    struct stat sb;if(!r->notes_path[0]||stat(r->notes_path,&sb)||!S_ISDIR(sb.st_mode))return false;
    int n=snprintf(out,cap,"%s/%s",r->notes_path,FILE_NAME);return n>0&&(size_t)n<cap;
}
static void put_lines(FILE *f,const char *tag,const char *text){size_t n=1;for(const char *p=text;*p;p++)n+=*p=='\n';fprintf(f,"%s %zu\n%s\n",tag,n,text);}
static bool save(LabApp *a){
    struct LabReadableUi *r=R(a);char path[LAB_PATH_CAP],temp[LAB_PATH_CAP+32];if(!notes_path(a,path,sizeof path))return false;
    snprintf(temp,sizeof temp,"%s.%ld.tmp",path,(long)getpid());FILE *f=fopen(temp,"w");if(!f)return false;
    fprintf(f,"%s\n",MAGIC);put_lines(f,"notes",lab_textdoc_text(lab_textpane_doc(r->notes)));
    for(size_t i=0;i<r->comment_count;i++){const LabReadableComment *c=&r->comment[i];fprintf(f,"comment %s %" PRIu64 " %u\nkey %s\n",c->record[0]?c->record:"-",c->id,c->occurrence,c->key);put_lines(f,"lines",c->lines);}
    fputs("end\n",f);bool ok=!ferror(f);if(fclose(f))ok=false;
    if(!ok||rename(temp,path)){unlink(temp);return false;}
    return true;
}
typedef struct { char *data;size_t size,cap;bool failed; } Out;
static void put(Out *o,const char *s,size_t n){if(o->failed)return;if(o->size+n+1>o->cap){size_t c=o->cap?o->cap:4096;while(c<o->size+n+1)c*=2;char *q=realloc(o->data,c);if(!q){o->failed=true;return;}o->data=q;o->cap=c;}memcpy(o->data+o->size,s,n);o->size+=n;o->data[o->size]=0;}
/* the next `count` lines of the file as one text */
static char *read_lines(FILE *f,size_t count){
    Out o={0};put(&o,"",0);char *line=NULL;size_t cap=0;
    for(size_t i=0;i<count;i++){ssize_t got=getline(&line,&cap,f);if(got<0)break;if(got&&line[got-1]=='\n')got--;if(i)put(&o,"\n",1);put(&o,line,(size_t)got);}
    free(line);if(o.failed){free(o.data);return NULL;}return o.data;
}
void lab_readable_notes_open(LabApp *a){
    struct LabReadableUi *r=R(a);clear_comments(r);r->notes_dirty=false;r->notes_loaded=true;snprintf(r->notes_path,sizeof r->notes_path,"%s",a->path);
    LabTextDoc *nd=lab_textpane_doc(r->notes);char path[LAB_PATH_CAP];FILE *f=notes_path(a,path,sizeof path)?fopen(path,"r"):NULL;
    if(!f){lab_textdoc_replace(nd,"");r->notes_doc=lab_textdoc_revision(nd);r->comments_doc=0;return;}
    char *line=NULL;size_t cap=0;ssize_t got=getline(&line,&cap,f);
    if(got>0&&!strncmp(line,MAGIC,strlen(MAGIC))){
        LabReadableComment c={0};
        while((got=getline(&line,&cap,f))>0){
            if(line[got-1]=='\n')line[--got]=0;size_t count;char record[64];LabId id;unsigned occ;
            if(sscanf(line,"notes %zu",&count)==1){char *t=read_lines(f,count);if(t){lab_textdoc_replace(nd,t);free(t);}}
            else if(sscanf(line,"comment %63s %" SCNu64 " %u",record,&id,&occ)==3){c=(LabReadableComment){.id=id,.occurrence=occ};snprintf(c.record,sizeof c.record,"%s",strcmp(record,"-")?record:"");}
            else if(!strncmp(line,"key ",4))snprintf(c.key,sizeof c.key,"%s",line+4);
            else if(sscanf(line,"lines %zu",&count)==1){char *t=read_lines(f,count);if(!t)break;
                LabReadableComment *q=realloc(r->comment,(r->comment_count+1)*sizeof *q);if(!q){free(t);break;}r->comment=q;c.lines=t;r->comment[r->comment_count++]=c;c=(LabReadableComment){0};}
            else if(!strcmp(line,"end"))break;
        }
    }
    free(line);fclose(f);r->notes_doc=lab_textdoc_revision(nd);r->comments_doc=0;
}
bool lab_readable_notes_pending(const LabApp *a){
    const struct LabReadableUi *r=a->readable;
    return r&&r->notes_loaded&&(r->notes_dirty||lab_textdoc_revision(lab_textpane_doc(r->notes))!=r->notes_doc);
}
void lab_readable_notes_flush(LabApp *a){
    struct LabReadableUi *r=R(a);if(!lab_readable_notes_pending(a))return;
    r->notes_doc=lab_textdoc_revision(lab_textpane_doc(r->notes));
    r->notes_dirty=!save(a);
    if(r->notes_dirty){r->notes_changed=lab_monotonic_seconds();lab_readable_say(a,"Notes could not be saved",true);}
}
void lab_readable_notes_tick(LabApp *a,double now){
    struct LabReadableUi *r=R(a);if(!r)return;uint64_t nr=lab_textdoc_revision(lab_textpane_doc(r->notes));
    if(nr!=r->notes_doc){r->notes_doc=nr;r->notes_dirty=true;r->notes_changed=now;}
    if(r->notes_dirty&&now-r->notes_changed>=NOTES_PAUSE&&notes_path(a,(char[LAB_PATH_CAP]){0},LAB_PATH_CAP))lab_readable_notes_flush(a);
}
