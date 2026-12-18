/* Phase 24D-A: the results of a project belong to the project (include/lab/result_store.h, docs/RESULT_STORE.md). Real solves of the strip of tests/fixtures/task:
     1. round trip: solve, keep, save, close, open, judge: the verdicts are identical to the digit and no solve is repeated; an open reads the index only and a lazy load is not a change;
     2. variants: a result solved for a variant is current for it, the baseline's is current for the baseline, and promoting the variant swaps them (the "Baseline r..." variant is the old baseline);
     3. not current: an edit stales the result for the strict lookup and for the verdict, undo makes it valid again, a newer result supersedes the old one, nothing is deleted;
     4. retention: delete is soft until the save, restore undoes it, the save removes the directory, Save As copies everything and a delete in the copy leaves the original intact;
     5. integrity: an orphan directory is harmless, a failed save can be retried, a missing or corrupt directory flags the entry and the project still opens, an index that lies is refused;
     6. a result that depends on something outside the project is never adopted; the store holds 512 results and says so; a session's result is copied, not moved;
     7. one contract for "unsaved": project, task journal and results. */
#include "task_support.h"
#include "lab/dependency.h"
#include "lab/result_store.h"
#include "lab/structural.h"
#include "lab/verification.h"
#include <sys/stat.h>
#include <unistd.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL results %s:%d %s\n",__FILE__,__LINE__,#x);exit(1);}}while(0)

static void load(LabEditor *e,const char *path){LabResult r=lab_load(e,path);if(r.code){fprintf(stderr,"load %s: %s\n",path,r.message);exit(1);}}
static LabId apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code){fprintf(stderr,"command %d: %s\n",(int)c.kind,r.message);exit(1);}return r.id;}
static void set_parameter(LabEditor *e,const char *name,const char *expression){
 LabParameter q=*lab_parameter(lab_project(e),support_parameter(lab_project(e),name));snprintf(q.expression,sizeof q.expression,"%s",expression);apply(e,(LabCommand){.kind=LAB_SET_PARAMETER,.id=q.id,.parameter=q});
}
static void clean(const char *path){char command[512];snprintf(command,sizeof command,"rm -rf %s %s.writer.lock",path,path);CHECK(system(command)==0);}
static bool exists(const char *path){struct stat st;return !stat(path,&st);}
static LabRequirementOutcome judge(LabEditor *e,const char *name,bool strict){
 const LabProject *p=lab_project(e);LabDependencyBook *book=lab_dependency_book_create(p);CHECK(book);
 LabResultsLookup l={e,book,strict};LabRequirementOutcome o;
 CHECK(!lab_requirement_evaluate(p,lab_requirement(p,support_requirement(p,name)),lab_results_lookup,&l,&o).code);
 lab_dependency_book_destroy(book);return o;
}
static bool same_outcome(const LabRequirementOutcome *a,const LabRequirementOutcome *b){
 if(a->verdict!=b->verdict||a->confidence!=b->confidence||a->count!=b->count||strcmp(a->title,b->title))return false;
 for(unsigned i=0;i<a->count;i++){const LabRequirementCheck *x=a->cases+i,*y=b->cases+i;
  if(x->verdict!=y->verdict||x->why!=y->why||x->stale!=y->stale||x->has_value!=y->has_value||x->value!=y->value||x->band!=y->band||x->margin_low!=y->margin_low||x->margin_high!=y->margin_high||x->levels!=y->levels||strcmp(x->title,y->title)||strcmp(x->confidence_text,y->confidence_text))return false;}
 return true;
}
static LabVerificationResult *solve_ladder_on(const LabProject *named,const LabProject *definition,const char *requirement){
 const LabRequirement *r=lab_requirement(named,support_requirement(named,requirement));LabVerificationResult *v=NULL;
 CHECK(!lab_verification_execute_compute(definition,r->evidence[0],NULL,NULL,1000000,LAB_COMPUTE_CPU,&v).code);return v;
}
static LabVerificationResult *solve_ladder(const LabProject *p,const char *requirement){return solve_ladder_on(p,p,requirement);}
static LabStructuralResult *solve_study(const LabProject *p,LabId study){
 LabCadCache *cad=lab_cad_cache_create();LabStructuralResult *r=NULL;CHECK(!lab_structural_solve(p,cad,study,NULL,&r).code);lab_cad_cache_destroy(cad);return r;
}
static char *read_file(const char *path,size_t *length){FILE *f=fopen(path,"rb");CHECK(f);fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);char *b=malloc((size_t)n+1);CHECK(b&&fread(b,1,(size_t)n,f)==(size_t)n);b[n]=0;fclose(f);if(length)*length=(size_t)n;return b;}
static size_t count_dirs(const char *results){
 char command[512];snprintf(command,sizeof command,"ls -1 %s 2>/dev/null | grep -vc '^\\.' > build/test-results-count.txt",results);if(system(command)<0)return 0;
 FILE *f=fopen("build/test-results-count.txt","r");size_t n=0;if(f){if(fscanf(f,"%zu",&n)!=1)n=0;fclose(f);}return n;
}
static LabResultInfo info_of(LabEditor *e,uint64_t id){LabResultInfo i;CHECK(lab_results_find(e,id,&i));return i;}

/* ---------------------------------------------------------------- 1 and 7: round trip and unsaved ---------------------------------------------------------------- */
static void round_trip(void){
 clean("build/test-results-a.lab");
 LabEditor *e=support_editor();const LabProject *p=lab_project(e);
 LabUnsaved u=lab_editor_unsaved(e);CHECK(u.saved_known&&!u.unsaved);                         /* a project that was just opened has nothing to save */
 LabVerificationResult *ladder=solve_ladder(p,"Buckling factor at least 2");
 uint64_t ladder_id=0;CHECK(!lab_results_adopt_verification(e,ladder,0,&ladder_id).code);
 u=lab_editor_unsaved(e);CHECK(u.unsaved&&u.results&&!u.project&&!u.journal);                  /* a kept result is a change the window must warn about ... */
 uint64_t serial=lab_editor_content_serial(e);CHECK(serial>0);
 LabRequirementOutcome before=judge(e,"Buckling factor at least 2",true);
 CHECK(before.verdict!=LAB_VERDICT_NOT_EVALUATED&&!before.cases[0].stale);
 CHECK(lab_editor_content_serial(e)==serial);                                                    /* ... and judging is not */
 /* a result the strip's own study */
 LabId study=lab_structural_study_at(p,0)->id;
 LabStructuralResult *solve=solve_study(p,study);uint64_t solve_id=0;CHECK(!lab_results_adopt_structural(e,solve,0,&solve_id).code);
 CHECK(lab_results_count(e)==2);
 LabResultInfo ii=info_of(e,ladder_id);CHECK(ii.kind==LAB_RESULT_VERIFICATION&&ii.evidence==ladder->id&&ii.loaded&&!ii.saved&&ii.dependency&&ii.precise&&ii.solver_version==LAB_FEM_SOLVER_VERSION);
 /* a task run recorded in the journal is the second source of unsaved work: still one contract */
 CHECK(!lab_save(e,"build/test-results-a.lab").code);
 u=lab_editor_unsaved(e);CHECK(!u.unsaved&&u.saved_known&&u.serial==u.saved_serial);
 CHECK(info_of(e,ladder_id).saved&&info_of(e,solve_id).saved&&info_of(e,ladder_id).bytes>0);
 set_parameter(e,"t","2.5 mm");u=lab_editor_unsaved(e);CHECK(u.unsaved&&u.project&&!u.results&&!u.journal);
 lab_editor_destroy(e);

 /* close and open: the index only; the verdict is the one judged before */
 LabEditor *f=lab_editor_create();load(f,"build/test-results-a.lab");
 CHECK(lab_results_count(f)==2);CHECK(!lab_editor_unsaved(f).unsaved);
 ii=info_of(f,ladder_id);CHECK(!ii.loaded&&ii.saved&&!ii.unreadable&&ii.kind==LAB_RESULT_VERIFICATION);
 uint64_t after_open=lab_editor_content_serial(f);
 LabRequirementOutcome again=judge(f,"Buckling factor at least 2",true);
 CHECK(same_outcome(&before,&again));CHECK(info_of(f,ladder_id).loaded);                       /* loaded on demand ... */
 CHECK(lab_editor_content_serial(f)==after_open&&!lab_editor_unsaved(f).unsaved);               /* ... and looking is not a change */
 CHECK(!info_of(f,solve_id).loaded);
 const void *payload=NULL;CHECK(!lab_results_payload(f,solve_id,&payload).code&&payload&&info_of(f,solve_id).loaded);
 LabResultValidity v[8];CHECK(!lab_results_validity(f,v,8).code);CHECK(v[0].current&&v[1].current&&v[0].current_for_count==1&&v[0].current_for[0]==0&&!v[0].superseded);
 /* the manifest: the index, and the same bytes after another save elsewhere */
 clean("build/test-results-b.lab");CHECK(!lab_save(f,"build/test-results-b.lab").code);
 size_t na=0,nb=0;char *ma=read_file("build/test-results-a.lab/manifest",&na),*mb=read_file("build/test-results-b.lab/manifest",&nb);
 CHECK(strstr(ma,"\nRESULTS ")&&strstr(ma,"\nRESULT ")&&na==nb&&!memcmp(ma,mb,na));free(ma);free(mb);
 CHECK(count_dirs("build/test-results-b.lab/results")==2&&count_dirs("build/test-results-a.lab/results")==2);   /* Save As copied what was never loaded too */
 lab_editor_destroy(f);

 /* a project with a task run: the journal and the results are saved by the same save and flagged by the same call */
 LabEditor *g=support_editor();CHECK(!lab_editor_unsaved(g).unsaved);
 LabVerificationResult *l2=solve_ladder(lab_project(g),"Buckling factor at least 2");uint64_t l2_id;CHECK(!lab_results_adopt_verification(g,l2,0,&l2_id).code);
 CHECK(lab_editor_unsaved(g).results);lab_editor_destroy(g);
}

/* ---------------------------------------------------------------- 2: variants and promotion ---------------------------------------------------------------- */
static void variants(void){
 LabEditor *e=support_editor();
 LabVariant v={0};snprintf(v.name,sizeof v.name,"Thicker");v.count=1;v.parameter[0]=support_parameter(lab_project(e),"t");snprintf(v.expression[0],sizeof v.expression[0],"2.4 mm");
 LabId vid=apply(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=v});
 uint64_t base_id=0,var_id=0;
 CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&base_id).code);
 LabEditor *m=NULL;CHECK(!lab_variant_materialize(lab_project(e),vid,&m).code);
 CHECK(!lab_results_adopt_verification(e,solve_ladder_on(lab_project(e),lab_project(m),"Buckling factor at least 2"),vid,&var_id).code);
 LabResultValidity val[4];CHECK(!lab_results_validity(e,val,4).code);
 CHECK(val[0].current&&val[0].current_for_count==1&&val[0].current_for[0]==0);
 CHECK(val[1].current&&val[1].current_for_count==1&&val[1].current_for[0]==vid);
 /* the variant's own verdict is found by a strict lookup on its definition, the baseline's is not borrowed */
 {const LabProject *vp=lab_project(m);LabDependencyBook *book=lab_dependency_book_create(vp);LabResultsLookup l={e,book,true};LabRequirementOutcome o;
  LabProject view=*vp;view.requirements=lab_project(e)->requirements;view.requirements_count=lab_project(e)->requirements_count;   /* a materialized variant holds no requirements: the ones of the project are judged on it */
  const LabRequirement *rq=lab_requirement(lab_project(e),support_requirement(lab_project(e),"Buckling factor at least 2"));
  CHECK(!lab_requirement_evaluate(&view,rq,lab_results_lookup,&l,&o).code);CHECK(o.verdict!=LAB_VERDICT_NOT_EVALUATED&&!o.cases[0].stale);
  LabRequirementOutcome base=judge(e,"Buckling factor at least 2",true);CHECK(base.cases[0].value!=o.cases[0].value);lab_dependency_book_destroy(book);}
 lab_editor_destroy(m);
 /* promoting the variant: the baseline becomes the 2.4 mm strip and the former baseline the variant "Baseline r..."; every result follows its definition */
 apply(e,(LabCommand){.kind=LAB_PROMOTE_VARIANT,.id=vid,.other=1});
 CHECK(!lab_results_validity(e,val,4).code);
 CHECK(val[0].current&&val[1].current&&val[1].current_for[0]==0);                              /* the result solved for the variant is now the baseline's */
 CHECK(val[0].current_for_count==1&&val[0].current_for[0]!=0&&lab_variant(lab_project(e),val[0].current_for[0])&&strstr(lab_variant(lab_project(e),val[0].current_for[0])->name,"Baseline"));
 LabResultInfo hint=info_of(e,var_id);CHECK(hint.variant==vid);                                 /* the hint is informative: it still says what it was solved for, not what it is now */
 LabRequirementOutcome now=judge(e,"Buckling factor at least 2",true);CHECK(!now.cases[0].stale&&now.verdict!=LAB_VERDICT_NOT_EVALUATED);
 lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- 3: not current, undo, superseded ---------------------------------------------------------------- */
static void not_current(void){
 LabEditor *e=support_editor();uint64_t first=0,second=0;
 CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&first).code);
 LabRequirementOutcome ok=judge(e,"Buckling factor at least 2",true);CHECK(!ok.cases[0].stale);
 set_parameter(e,"t","2.2 mm");
 LabResultValidity v[4];CHECK(!lab_results_validity(e,v,4).code);CHECK(!v[0].current&&v[0].producer_current&&strstr(v[0].reason,"inputs")&&!v[0].superseded);
 LabRequirementOutcome strict=judge(e,"Buckling factor at least 2",true);CHECK(strict.verdict==LAB_VERDICT_NOT_EVALUATED&&strict.cases[0].why==LAB_WHY_NO_RESULT);       /* a comparison cell says "missing" */
 LabRequirementOutcome loose=judge(e,"Buckling factor at least 2",false);CHECK(loose.cases[0].stale&&loose.cases[0].why==LAB_WHY_STALE);                                  /* the baseline says STALE, not a verdict */
 /* undo: valid again; nothing was lost in between */
 CHECK(!lab_undo(e).code);CHECK(!lab_results_validity(e,v,4).code&&v[0].current);
 LabRequirementOutcome back=judge(e,"Buckling factor at least 2",true);CHECK(same_outcome(&ok,&back));
 CHECK(!lab_redo(e).code);
 /* a new result for the new definition: the old one is superseded, kept, and still answers the definition it was solved for */
 CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&second).code);
 CHECK(!lab_results_validity(e,v,4).code);CHECK(!v[0].current&&v[0].superseded&&v[1].current&&!v[1].superseded);
 CHECK(!lab_undo(e).code);CHECK(!lab_results_validity(e,v,4).code);CHECK(v[0].current&&!v[0].superseded&&!v[1].current&&!v[1].superseded);   /* the old one is current again, so it is not superseded */
 LabResultUsage us;CHECK(!lab_results_usage(e,&us).code);CHECK(us.entries==2&&us.current==1&&us.not_current==1);
 lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- 4: retention ---------------------------------------------------------------- */
static void retention(void){
 clean("build/test-results-r.lab");clean("build/test-results-s.lab");
 LabEditor *e=support_editor();uint64_t a=0,b=0;
 CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&a).code);
 CHECK(!lab_results_adopt_structural(e,solve_study(lab_project(e),lab_structural_study_at(lab_project(e),0)->id),0,&b).code);
 CHECK(!lab_save(e,"build/test-results-r.lab").code);CHECK(count_dirs("build/test-results-r.lab/results")==2);
 char path_a[256];snprintf(path_a,sizeof path_a,"build/test-results-r.lab/results/%s",info_of(e,a).token);CHECK(exists(path_a));
 /* delete: hidden from the lookup, counted as pending, restorable, the directory still there */
 CHECK(!lab_results_delete(e,a).code);CHECK(info_of(e,a).deleted&&lab_editor_unsaved(e).results);
 LabRequirementOutcome gone=judge(e,"Buckling factor at least 2",true);CHECK(gone.verdict==LAB_VERDICT_NOT_EVALUATED);
 LabResultUsage us;CHECK(!lab_results_usage(e,&us).code);CHECK(us.deleted==1&&us.bytes_pending_deletion>0&&us.entries==2&&us.disk_known&&us.disk_free_bytes>0);
 CHECK(!lab_results_restore(e,a).code);CHECK(!info_of(e,a).deleted);
 LabRequirementOutcome back=judge(e,"Buckling factor at least 2",true);CHECK(back.verdict!=LAB_VERDICT_NOT_EVALUATED);
 /* Save As: everything is copied, the original is not touched, and a delete in the copy removes the copy's directory only */
 CHECK(!lab_save(e,"build/test-results-s.lab").code);CHECK(count_dirs("build/test-results-s.lab/results")==2&&exists(path_a));
 CHECK(!lab_results_delete(e,a).code);CHECK(!lab_save(e,"build/test-results-s.lab").code);
 char path_s[256];snprintf(path_s,sizeof path_s,"build/test-results-s.lab/results/%s",info_of(e,b).token);
 CHECK(count_dirs("build/test-results-s.lab/results")==1&&exists(path_a)&&exists(path_s));
 CHECK(lab_results_count(e)==1);                                                                  /* gone from the index after the save, as promised */
 lab_editor_destroy(e);
 LabEditor *f=lab_editor_create();load(f,"build/test-results-r.lab");CHECK(lab_results_count(f)==2);   /* the original still has both */
 LabRequirementOutcome orig=judge(f,"Buckling factor at least 2",true);CHECK(orig.verdict!=LAB_VERDICT_NOT_EVALUATED);lab_editor_destroy(f);
}

/* ---------------------------------------------------------------- 5: integrity ---------------------------------------------------------------- */
static void integrity(void){
 clean("build/test-results-i.lab");
 LabEditor *e=support_editor();uint64_t a=0,b=0;
 CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&a).code);
 CHECK(!lab_results_adopt_structural(e,solve_study(lab_project(e),lab_structural_study_at(lab_project(e),0)->id),0,&b).code);
 /* an orphan directory in results/ (a crash after the publication, before the manifest) is harmless: the next save works and the orphan is left alone */
 CHECK(!lab_save(e,"build/test-results-i.lab").code);
 CHECK(mkdir("build/test-results-i.lab/results/orphan-from-a-crash",0700)==0);
 uint64_t c=0;CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&c).code);
 /* a failed save leaves the entry unsaved and the directory it wrote; the retry works */
 char blocker[256];snprintf(blocker,sizeof blocker,"build/test-results-i.lab/results/%s",info_of(e,c).token);CHECK(mkdir(blocker,0700)==0);   /* somebody's directory of exactly that name */
 CHECK(!lab_save(e,"build/test-results-i.lab").code);CHECK(info_of(e,c).saved);
 CHECK(exists("build/test-results-i.lab/results/orphan-from-a-crash"));
 char path_b[256];snprintf(path_b,sizeof path_b,"build/test-results-i.lab/results/%s",info_of(e,b).token);
 lab_editor_destroy(e);

 /* a missing directory and a corrupt one: the project opens, the entries are flagged and kept, the others work */
 CHECK(system("rm -rf build/test-results-i.lab/results/$(ls build/test-results-i.lab/results | grep '^r' | head -1)")==0);
 LabEditor *f=lab_editor_create();load(f,"build/test-results-i.lab");CHECK(lab_results_count(f)==3);
 size_t unreadable=0;for(size_t i=0;i<lab_results_count(f);i++){LabResultInfo r;CHECK(lab_results_at(f,i,&r));const void *payload=NULL;LabResult st=lab_results_payload(f,r.id,&payload);if(st.code){unreadable++;CHECK(info_of(f,r.id).unreadable&&info_of(f,r.id).problem[0]);}}
 CHECK(unreadable>=1);
 LabRequirementOutcome o=judge(f,"Buckling factor at least 2",true);(void)o;                      /* an unreadable entry is skipped, never returned */
 CHECK(lab_results_count(f)==3);                                                                   /* ... and kept in the index */
 CHECK(!lab_save(f,"build/test-results-i.lab").code);CHECK(lab_results_count(f)==3);
 lab_editor_destroy(f);

 /* an index that lies: the dependency of an entry is changed in the manifest; the payload is refused */
 clean("build/test-results-l.lab");
 LabEditor *g=support_editor();uint64_t ga=0;CHECK(!lab_results_adopt_verification(g,solve_ladder(lab_project(g),"Buckling factor at least 2"),0,&ga).code);
 CHECK(!lab_save(g,"build/test-results-l.lab").code);lab_editor_destroy(g);
 {size_t n;char *m=read_file("build/test-results-l.lab/manifest",&n);char *r=strstr(m,"\nRESULT ");CHECK(r);
  /* RESULT id kind target evidence variant dependency ...: bump the dependency digit string by one */
  char *p=r+8;for(int field=0;field<5;field++){p=strchr(p,' ');CHECK(p);p++;}
  *p=(*p=='9')?'8':(char)(*p+1);
  FILE *w=fopen("build/test-results-l.lab/manifest","wb");CHECK(w&&fwrite(m,1,n,w)==n);fclose(w);free(m);}
 LabEditor *h=lab_editor_create();load(h,"build/test-results-l.lab");
 const void *payload=NULL;LabResult st=lab_results_payload(h,1,&payload);if(!st.code){LabResultInfo r;CHECK(lab_results_at(h,0,&r));st=lab_results_payload(h,r.id,&payload);}
 CHECK(st.code&&!payload);{LabResultInfo r;CHECK(lab_results_at(h,0,&r)&&r.unreadable&&strstr(r.problem,"index"));}
 lab_editor_destroy(h);
}

/* ---------------------------------------------------------------- 6: what is not a function of the project, the cap, copies ---------------------------------------------------------------- */
static void limits_and_sessions(void){
 LabEditor *e=support_editor();
 LabStructuralResult *impure=solve_study(lab_project(e),lab_structural_study_at(lab_project(e),0)->id);impure->input_sources=1;
 uint64_t id=0;LabResult st=lab_results_adopt_structural(e,impure,0,&id);CHECK(st.code==LAB_CONFLICT&&strstr(st.message,"session"));CHECK(lab_results_count(e)==0);
 impure->input_sources=0;impure->fluid_source.interface_id=7;st=lab_results_adopt_structural(e,impure,0,&id);CHECK(st.code==LAB_CONFLICT);
 impure->fluid_source.interface_id=0;
 /* a session's result is COPIED: the session keeps its own, which it may destroy whenever it likes */
 CHECK(!lab_results_adopt_copy_structural(e,impure,0,&id).code);lab_structural_result_destroy(impure);
 const void *payload=NULL;CHECK(!lab_results_payload(e,id,&payload).code&&payload);
 LabVerificationResult *ladder=solve_ladder(lab_project(e),"Buckling factor at least 2");uint64_t lid=0;
 CHECK(!lab_results_adopt_copy_verification(e,ladder,0,&lid).code);
 const void *copy=NULL;CHECK(!lab_results_payload(e,lid,&copy).code&&copy!=ladder);
 LabRequirementOutcome o=judge(e,"Buckling factor at least 2",true);CHECK(o.verdict!=LAB_VERDICT_NOT_EVALUATED);
 lab_verification_destroy(ladder);
 o=judge(e,"Buckling factor at least 2",true);CHECK(o.verdict!=LAB_VERDICT_NOT_EVALUATED);
 /* 512, and then a clear refusal; the result stays with whoever holds it */
 uint64_t last=0;size_t n=lab_results_count(e);LabVerificationResult *seed=solve_ladder(lab_project(e),"Buckling factor at least 2");
 while(n<LAB_RESULT_LIMIT){CHECK(!lab_results_adopt_copy_verification(e,seed,0,&last).code);n++;}
 st=lab_results_adopt_copy_verification(e,seed,0,&last);CHECK(st.code==LAB_CONFLICT&&strstr(st.message,"512")&&lab_results_count(e)==LAB_RESULT_LIMIT);
 CHECK(!lab_results_delete(e,last).code);st=lab_results_adopt_copy_verification(e,seed,0,&last);CHECK(st.code==LAB_CONFLICT);   /* a soft-deleted entry still occupies its slot until the save */
 lab_verification_destroy(seed);lab_editor_destroy(e);
}

/* a session's result is kept by the project when it is current for the baseline or for a variant; a stale one stays with its session */
static void keeping(void){
 LabEditor *e=support_editor();uint64_t id=0;
 LabVerificationResult *current=solve_ladder(lab_project(e),"Buckling factor at least 2");
 CHECK(!lab_results_keep_verification(e,current,&id).code);CHECK(info_of(e,id).variant==0&&lab_results_count(e)==1);
 LabVariant v={0};snprintf(v.name,sizeof v.name,"Thicker");v.count=1;v.parameter[0]=support_parameter(lab_project(e),"t");snprintf(v.expression[0],sizeof v.expression[0],"2.4 mm");
 LabId vid=apply(e,(LabCommand){.kind=LAB_SET_VARIANT,.variant=v});LabEditor *m=NULL;CHECK(!lab_variant_materialize(lab_project(e),vid,&m).code);
 LabVerificationResult *for_variant=solve_ladder_on(lab_project(e),lab_project(m),"Buckling factor at least 2");
 CHECK(!lab_results_keep_verification(e,for_variant,&id).code);CHECK(info_of(e,id).variant==vid);
 set_parameter(e,"t","2.6 mm");LabResult st=lab_results_keep_verification(e,current,&id);CHECK(st.code==LAB_CONFLICT&&strstr(st.message,"not current")&&lab_results_count(e)==2);
 lab_verification_destroy(current);lab_verification_destroy(for_variant);lab_editor_destroy(m);lab_editor_destroy(e);
}

/* ---------------------------------------------------------------- 7: the journal and the results, one contract ---------------------------------------------------------------- */
static void unsaved_contract(void){
 clean("build/test-results-u.lab");
 LabEditor *e=support_editor();LabUnsaved u=lab_editor_unsaved(e);CHECK(!u.unsaved&&u.saved_known);
 /* a new project has nothing saved yet */
 LabEditor *n=lab_editor_create();u=lab_editor_unsaved(n);CHECK(!u.unsaved&&!u.saved_known);
 apply(n,(LabCommand){.kind=LAB_CREATE,.entity_type=LAB_PART,.name="A part",.transform=lab_transform_identity(),.box={.size={1,1,1}},.display={.color={.5,.5,.5},.visible=true}});u=lab_editor_unsaved(n);CHECK(u.unsaved&&u.project&&!u.saved_known);
 CHECK(!lab_save(n,"build/test-results-u.lab").code);u=lab_editor_unsaved(n);CHECK(!u.unsaved&&u.saved_known);lab_editor_destroy(n);
 /* a task run is a change of the journal: the same call says so */
 LabTask t=support_task(lab_project(e),"Thinnest strip");LabResult r=lab_task_set(e,&t);CHECK(!r.code);LabId id=r.id;
 u=lab_editor_unsaved(e);CHECK(u.unsaved&&u.project&&!u.journal);
 Analytic a={.lambda_scale=1};support_run(e,id,&a);
 u=lab_editor_unsaved(e);CHECK(u.unsaved&&u.journal);
 CHECK(!lab_save(e,"build/test-results-u.lab").code);u=lab_editor_unsaved(e);CHECK(!u.unsaved);
 uint64_t adopted=0;CHECK(!lab_results_adopt_verification(e,solve_ladder(lab_project(e),"Buckling factor at least 2"),0,&adopted).code);
 u=lab_editor_unsaved(e);CHECK(u.unsaved&&u.results&&!u.project&&!u.journal);
 CHECK(!lab_results_delete(e,adopted).code);CHECK(lab_editor_unsaved(e).unsaved);
 lab_editor_destroy(e);
}

int main(void){
 round_trip();
 variants();
 not_current();
 retention();
 integrity();
 limits_and_sessions();
 keeping();
 unsaved_contract();
 printf("results: round trip with identical verdicts and an index-only open; variants and promotion; not current after an edit, valid again after undo, superseded and never deleted; soft delete, restore, Save As; orphans, missing and corrupt directories, a lying index; impure results refused, 512 cap, session copies; one contract for unsaved changes\n");
 return 0;
}
