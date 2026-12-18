#include "lab/core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static int checks;
#define CHECK(x) do { checks++; if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
static LabId box(LabEditor *e,const char *name,LabId parent) {
    LabCommand c={.kind=LAB_CREATE,.entity_type=LAB_PART,.parent=parent,.box={{1,2,3}}}; snprintf(c.name,sizeof c.name,"%s",name);
    LabResult r=lab_apply(e,&c); CHECK(r.code==LAB_OK); return r.id;
}
static void model_history(void) {
    LabEditor *e=lab_editor_create(); CHECK(e);
    LabId a=box(e,"A",0), b=box(e,"B",a); CHECK(a && b>a);
    LabId ids[2]; CHECK(lab_children(lab_project(e),a,ids,2)==1 && ids[0]==b);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_REPARENT,.id=a,.parent=b}).code==LAB_CONFLICT);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=a,.name="Renamed"}).code==LAB_OK);
    CHECK(lab_entity(lab_project(e),a)->id==a);
    CHECK(lab_undo(e).code==LAB_OK && !strcmp(lab_entity(lab_project(e),a)->name,"A"));
    CHECK(lab_redo(e).code==LAB_OK && !strcmp(lab_entity(lab_project(e),a)->name,"Renamed"));
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_REPARENT,.id=b,.parent=0}).code==LAB_OK);
    CHECK(lab_undo(e).code==LAB_OK && lab_entity(lab_project(e),b)->parent==a);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE,.id=a}).code==LAB_OK && lab_entity_count(lab_project(e))==0);
    CHECK(lab_undo(e).code==LAB_OK && lab_entity(lab_project(e),b)->parent==a);
    CHECK(lab_redo(e).code==LAB_OK && lab_entity_count(lab_project(e))==0);
    CHECK(lab_undo(e).code==LAB_OK);
    CHECK(lab_begin(e).code==LAB_OK);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=a,.name="Transaction"}).code==LAB_OK);
    LabTransform t=lab_transform_identity(); t.position[0]=0.125;
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=b,.transform=t}).code==LAB_OK);
    CHECK(lab_commit(e).code==LAB_OK);
    CHECK(lab_undo(e).code==LAB_OK && !strcmp(lab_entity(lab_project(e),a)->name,"Renamed"));
    CHECK(lab_component(lab_project(e),b,LAB_TRANSFORM)->value.transform.position[0]==0);
    CHECK(lab_redo(e).code==LAB_OK && lab_component(lab_project(e),b,LAB_TRANSFORM)->value.transform.position[0]==0.125);
    CHECK(lab_begin(e).code==LAB_OK);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_RENAME,.id=a,.name="Rollback"}).code==LAB_OK);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_REPARENT,.id=a,.parent=b}).code==LAB_CONFLICT);
    CHECK(!lab_in_transaction(e) && !strcmp(lab_entity(lab_project(e),a)->name,"Transaction"));
    CHECK(lab_undo(e).code==LAB_OK);
    LabId c=box(e,"C",0); CHECK(c>b); CHECK(lab_redo(e).code==LAB_NOT_FOUND);
    CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE,.id=999}).code==LAB_NOT_FOUND);
    t.position[1]=NAN; CHECK(lab_apply(e,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=a,.transform=t}).code==LAB_INVALID);
    CHECK(lab_validate(lab_project(e)).code==LAB_OK);
    CHECK(lab_undo(e).code==LAB_OK); LabId d=box(e,"D",0); CHECK(d>c);
    lab_editor_destroy(e);
}
static void graphs(void) {
    for(int acyclic=0;acyclic<2;acyclic++) {
        LabEditor *e=lab_editor_create(); CHECK(e); LabId a=box(e,"A",0),b=box(e,"B",0);
        LabResult g=lab_apply(e,&(LabCommand){.kind=LAB_GRAPH_CREATE,.name="Domain",.acyclic=acyclic}); CHECK(!g.code);
        LabResult n=lab_apply(e,&(LabCommand){.kind=LAB_NODE_CREATE,.id=a,.parent=g.id}); CHECK(!n.code);
        LabResult m=lab_apply(e,&(LabCommand){.kind=LAB_NODE_CREATE,.id=b,.parent=g.id}); CHECK(!m.code);
        LabResult p=lab_apply(e,&(LabCommand){.kind=LAB_PORT_CREATE,.parent=n.id,.name="P"}); CHECK(!p.code);
        LabResult q=lab_apply(e,&(LabCommand){.kind=LAB_PORT_CREATE,.parent=m.id,.name="Q"}); CHECK(!q.code);
        CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_CONNECT,.id=p.id,.other=q.id}).code);
        CHECK(lab_apply(e,&(LabCommand){.kind=LAB_CONNECT,.id=q.id,.other=p.id}).code==(acyclic?LAB_INVALID:LAB_OK));
        CHECK(lab_apply(e,&(LabCommand){.kind=LAB_DELETE,.id=a}).code==LAB_CONFLICT);
        CHECK(!lab_validate(lab_project(e)).code); lab_editor_destroy(e);
    }
}

static void write_bad(const char *text) {
    (void)mkdir("build/test-bad.lab",0700);
    FILE *f=fopen("build/test-bad.lab/manifest","w"); CHECK(f); CHECK(fputs(text,f)>=0); CHECK(!fclose(f));
}
static void persistence(void) {
    LabEditor *e=lab_editor_create(),*loaded=lab_editor_create(); CHECK(e && loaded);
    LabId a=box(e,"Quoted \\\" name",0), b=box(e,"Child",a);
    LabTransform t=lab_transform_identity(); t.position[0]=0.12345678901234567; t.rotation[2]=1.2; t.scale[2]=2.3;
    CHECK(!lab_apply(e,&(LabCommand){.kind=LAB_SET_TRANSFORM,.id=b,.transform=t}).code);
    char out[4096]; CHECK(!lab_console(e,"graph.create \"Circuit\" cyclic",out,sizeof out).code);
    CHECK(!lab_console(e,"graph.node 3 1",out,sizeof out).code);
    CHECK(!lab_console(e,"graph.port 4 \"Terminal\"",out,sizeof out).code);
    CHECK(!lab_console(e,"graph.connect 5 5",out,sizeof out).code);
    CHECK(!lab_save(e,"build/test-roundtrip.lab").code);
    CHECK(!lab_load(loaded,"build/test-roundtrip.lab").code);
    CHECK(lab_entity_count(lab_project(loaded))==2 && lab_entity(lab_project(loaded),b)->parent==a);
    CHECK(!strcmp(lab_entity(lab_project(e),a)->name,lab_entity(lab_project(loaded),a)->name));
    CHECK(lab_component(lab_project(loaded),b,LAB_TRANSFORM)->value.transform.position[0]==t.position[0]);
    CHECK(lab_next_id(lab_project(loaded))==7 && lab_connection_count(lab_project(loaded))==1);
    CHECK(!lab_save(loaded,"build/test-copy.lab").code);
    FILE *f=fopen("build/test-roundtrip.lab/manifest","rb"),*g=fopen("build/test-copy.lab/manifest","rb"); CHECK(f && g);
    int x,y; bool identical=true; do { x=fgetc(f); y=fgetc(g); if(x!=y) identical=false; } while(x!=EOF); fclose(f); fclose(g); CHECK(identical);
    const char *invalid[]={"", "LAB 20\nNEXT 1\n", "LAB 20\nNEXT 1\nBOGUS\nEND\n", "LAB 20\nNEXT 0\nEND\n", "LAB 20\nNEXT 1\nEND\nTRAIL\n", "LAB 20\nNEXT -1\nEND\n", "LAB 20\nNEXT 18446744073709551616\nEND\n", "LAB 20\nNEXT 2\nENTITY 1 1 0 \"A\"\nEND\n", "LAB 20\nNEXT 2\nENTITY 1 1 0 \"A\nEND\n", "LAB 20\nNEXT 2\nTRANSFORM 1 nan 0 0 0 0 0 1 1 1\nEND\n", "LAB 20\nNEXT 1\nEND"};
    for(size_t i=0;i<sizeof invalid/sizeof invalid[0];i++) { write_bad(invalid[i]); CHECK(lab_load(loaded,"build/test-bad.lab").code==LAB_MALFORMED); CHECK(lab_entity_count(lab_project(loaded))==2); }
    for(unsigned v=1;v<=9;v++) {char text[96];snprintf(text,sizeof text,"LAB %u %u 4\nNEXT 1\nEND\n",v,v);write_bad(text);uint64_t revision=lab_project_revision(lab_project(loaded));CHECK(lab_load(loaded,"build/test-bad.lab").code==LAB_PROJECT_FORMAT_UNSUPPORTED);CHECK(lab_project_revision(lab_project(loaded))==revision&&lab_entity_count(lab_project(loaded))==2);}

    CHECK(!lab_console(loaded,"begin",out,sizeof out).code);
    CHECK(!lab_console(loaded,"entity.rename 1 \"Temporary\"",out,sizeof out).code);
    CHECK(lab_console(loaded,"entity.move 1 5 rubbish 0",out,sizeof out).code==LAB_INVALID);
    CHECK(!lab_in_transaction(loaded)); CHECK(!strcmp(lab_entity(lab_project(loaded),a)->name,lab_entity(lab_project(e),a)->name));
    CHECK(lab_console(loaded,"entity.delete -1",out,sizeof out).code==LAB_INVALID);
    CHECK(!lab_console(loaded,"entity.move 1 0.1 0 0",out,sizeof out).code);
    CHECK(lab_component(lab_project(loaded),a,LAB_TRANSFORM)->value.transform.position[0]==0.1);
    char tiny[8]; CHECK(lab_console(loaded,"list",tiny,sizeof tiny).code==LAB_CONFLICT);
    CHECK(lab_console(loaded,"inspect 1",tiny,sizeof tiny).code==LAB_CONFLICT);
    CHECK(lab_console(loaded,"help",tiny,sizeof tiny).code==LAB_CONFLICT);
    lab_editor_destroy(e); lab_editor_destroy(loaded);
}
int main(void) { model_history(); graphs(); persistence(); printf("PASS: 3 model/history/domain/persistence/console cases, %d assertions\n",checks); return 0; }
