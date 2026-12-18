#ifndef LAB_TEST_REDUCED_FIXTURE_H
#define LAB_TEST_REDUCED_FIXTURE_H
#include "lab/reduced_structural.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>   /* mkdtemp: Apple's SDK declares it here, glibc in <stdlib.h> */
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"reduced:%d: %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct {LabEditor *editor;LabCadCache *cad;LabId study,region,section,idealization,material;double length,width,height;} ReducedFixture;
static inline LabId reduced_apply(LabEditor *e,LabCommand c){LabResult r=lab_apply(e,&c);if(r.code)fprintf(stderr,"command %d: %s\n",c.kind,r.message);REQUIRE(!r.code);return r.id;}
static inline void reduced_console(LabEditor *e,const char *s){char out[4096];LabResult r=lab_console(e,s,out,sizeof out);if(r.code)fprintf(stderr,"%s: %s\n",s,r.message);REQUIRE(!r.code);}
static inline ReducedFixture reduced_fixture(unsigned representation,unsigned family,double length,double width,double height,double web,double flange,double mesh){
 (void)mkdir("tmp",0700);(void)mkdir("tmp/phase18",0700);
 ReducedFixture f={.editor=lab_editor_create(),.cad=lab_cad_cache_create(),.length=length,.width=width,.height=height};REQUIRE(f.editor&&f.cad);
 reduced_console(f.editor,"part.create Reference");reduced_console(f.editor,"sketch.create 1 YZ Section");char line[256];
 if(family==2||family==3){
  double y=width/2,z=height/2,a=web/2,b=z-flange;
  double ip[12][2]={{-y,-z},{y,-z},{y,-b},{a,-b},{a,b},{y,b},{y,z},{-y,z},{-y,b},{-a,b},{-a,-b},{-y,-b}};
  double cp[8][2]={{-y,-z},{y,-z},{y,-b},{-y+web,-b},{-y+web,b},{y,b},{y,z},{-y,z}};
  unsigned count=family==2?12:8;for(unsigned i=0;i<count;i++){double *v=family==2?ip[i]:cp[i];snprintf(line,sizeof line,"sketch.point 2 \"%.17g m\" \"%.17g m\"",v[0],v[1]);reduced_console(f.editor,line);}
  strcpy(line,"sketch.polygon 2");for(unsigned i=0;i<count;i++){char id[16];snprintf(id,sizeof id," %u",i+3);strcat(line,id);}reduced_console(f.editor,line);
 }else{snprintf(line,sizeof line,"sketch.rect 2 \"%.17g m\" \"%.17g m\" \"%.17g m\" \"%.17g m\"",-width/2,-height/2,width,height);reduced_console(f.editor,line);}
 if(family==1&&web>0&&flange>0){snprintf(line,sizeof line,"sketch.rect 2 \"%.17g m\" \"%.17g m\" \"%.17g m\" \"%.17g m\"",-width/2+web,-height/2+flange,width-2*web,height-2*flange);reduced_console(f.editor,line);}
 snprintf(line,sizeof line,"feature.extrude 2 \"%.17g m\" Reference",length);reduced_console(f.editor,line);
 LabId base=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_MATERIAL,.material={.version=1,.density=7800,.name="Validation steel"}});
 f.material=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.structural_material={.version=1,.material=base,.young=2e11,.poisson=.3,.reference_temperature=293.15,.provenance="Analytic validation"}});
 LabStructuralStudy s=lab_structural_defaults();s.idealization=representation;s.size=mesh;s.tolerance=1e-8;s.iterations=10000;s.preconditioner=4;
 f.study=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=s});
 f.region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=f.study,.part=1,.material=f.material,.temperature=293.15}});
 f.section=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SECTION,.structural_section={.family=family,.width=width,.height=height,.web=web,.flange=flange,.name="Section"}});
 f.idealization=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_IDEALIZATION,.structural_idealization={.region=f.region,.section=f.section,.length=length,.ax=1,.yy=1}});
 return f;
}
static inline LabId reduced_bc(ReducedFixture *f,unsigned axis,double x,unsigned mask){return reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=1,.axis=axis,.coordinate=x,.mask=mask,.tolerance=1e-9}});}
/* Statically equivalent resultant on the walls that carry the shear in the load direction:
   vertical -> both webs, lateral -> both flanges. Type 6 spreads it uniformly over the selected
   boundary measure for beam, shell and solid alike. */
static inline void reduced_wall_resultant(ReducedFixture *f,double web,double flange,double fy,double fz){
 for(int sign=-1;sign<=1;sign+=2){
  LabStructuralLoad w={.study=f->study,.region=f->region,.selector=4,.type=6,.tolerance=1e-6,.px=f->length,.hx=1e-6};
  if(fz!=0){w.py=sign*(f->width-web)/2;w.hy=web/2+1e-7;w.hz=f->height/2;w.z=fz/2;}
  else{w.pz=sign*(f->height-flange)/2;w.hz=flange/2+1e-7;w.hy=f->width/2;w.y=fy/2;}
  reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load=w});
 }
}
static inline LabId reduced_load(ReducedFixture *f,unsigned type,double x,double y,double z){return reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f->study,.region=f->region,.selector=(type==3||type==5)?2:0,.role=1,.tolerance=1e-9,.type=type,.x=x,.y=y,.z=z}});}
static inline LabStructuralResult *reduced_solve(ReducedFixture *f){LabStructuralResult *r=NULL;LabResult s=lab_structural_solve_compute(lab_project(f->editor),f->cad,f->study,NULL,NULL,LAB_COMPUTE_CPU,&r);if(s.code)fprintf(stderr,"solve: %s\n",s.message);REQUIRE(!s.code&&r);return r;}
static inline void reduced_free(ReducedFixture *f){lab_cad_cache_destroy(f->cad);lab_editor_destroy(f->editor);}
#endif
