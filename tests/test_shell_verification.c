#include "reduced_fixture.h"
#include "lab/structural_metrics.h"
#include "lab/verification.h"
#include <string.h>
#include <unistd.h>
/* Shell stress semantics, raw versus recovered values, singularity-aware verification of
   stress metrics, and the persistence of the resulting evidence. */
/* Cantilever strip: documents the sign and local-axis convention and the raw centroid values. */
static void conventions(void){
 const double L=1,b=.1,t=.01,F=1;
 ReducedFixture f=reduced_fixture(2,0,L,b,t,0,0,.05);reduced_bc(&f,0,0,63);reduced_load(&f,0,0,0,-F);
 LabStructuralResult *r=reduced_solve(&f);const LabReducedMesh *m=&r->reduced->mesh;
 double expected=6*F*(L-.5)/(b*t*t);size_t picked=0;double distance=1e9;
 for(size_t i=0;i<m->element_count;i++){LabVec3 c={0};for(unsigned a=0;a<4;a++)c=lab_add(c,lab_mul(m->nodes[m->elements[i].node[a]],.25));if(fabs(c.x-.5)<distance){distance=fabs(c.x-.5);picked=i;}}
 const LabReducedElement *e=m->elements+picked;const LabReducedElementResult *q=r->reduced->elements+picked;
 {LabVec3 c={0};for(unsigned a=0;a<4;a++)c=lab_add(c,lab_mul(m->nodes[e->node[a]],.25));expected=6*F*(L-c.x)/(b*t*t);}
 /* local x follows the member, local y follows the wall, normal = x cross y; top = +normal side */
 REQUIRE(fabs(e->frame[0].x-1)<1e-12&&fabs(e->frame[1].y-1)<1e-12&&fabs(e->frame[2].z-1)<1e-12);
 printf("strip element top %.6g bottom %.6g expected %.6g Q %.6g %.6g M %.6g\n",q->top[0],q->bottom[0],expected,q->shear[0],q->shear[1],q->bending[0]);
 REQUIRE(q->top[0]>0&&q->bottom[0]<0&&fabs(q->top[0]/expected-1)<.02&&fabs(q->bottom[0]/-expected-1)<.02);
 REQUIRE(fabs(q->mid[0])<1e-3*expected&&fabs(q->membrane[0])<1e-3*expected*t);              /* pure bending: no membrane force */
 REQUIRE(fabs(q->bending[0]/(expected*t*t/6)-1)<.02);                                              /* M per unit width, N */
 REQUIRE(q->shear[0]<0&&fabs(fabs(q->shear[0])/(F/b)-1)<.02&&fabs(q->shear[1])<.01*F/b);        /* Qx = k G t (w,x + theta_y): negative for a downward load, N/m */
 /* VM at the surface excludes transverse shear and through-thickness stress by definition. */
 double sxx=q->top[0],syy=q->top[1],sxy=q->top[2];REQUIRE(fabs(q->maximum_stress-sqrt(sxx*sxx+syy*syy-sxx*syy+3*sxy*sxy))/q->maximum_stress<1e-9||q->maximum_stress>=sqrt(fabs(sxx*sxx+syy*syy-sxx*syy+3*sxy*sxy)));
 printf("conventions: top %.6g Pa bottom %.6g Pa mid %.3g Pa expected +/-%.6g; M %.6g N, Q %.6g N/m\n",q->top[0],q->bottom[0],q->mid[0],expected,q->bending[0],q->shear[0]);
 /* RAW values are untouched by recovery; recovery is a separate derived layer. */
 LabReducedElementResult *before=malloc(m->element_count*sizeof *before);REQUIRE(before);memcpy(before,r->reduced->elements,m->element_count*sizeof *before);
 LabShellCornerStress (*corners)[4]=calloc(m->element_count,sizeof *corners);REQUIRE(corners&&!lab_shell_recover_corners(r,corners).code);
 REQUIRE(!memcmp(before,r->reduced->elements,m->element_count*sizeof *before));
 /* Linear field along the strip: area-weighted recovery at an interior node reproduces the raw average. */
 double indicator;REQUIRE(!lab_shell_recovery_error(r,&indicator).code&&indicator>=0&&indicator<.05);
 free(before);free(corners);lab_structural_result_destroy(r);reduced_free(&f);
 /* A constant membrane field is recovered exactly: indicator zero to roundoff. */
 f=reduced_fixture(2,0,1,.1,.01,0,0,.1);LabStructuralMaterial mat=*lab_structural_material(lab_project(f.editor),f.material);mat.poisson=0;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_MATERIAL,.id=f.material,.structural_material=mat});
 reduced_bc(&f,0,0,1);reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f.study,.region=f.region,.selector=3,.px=0,.py=-.05,.pz=0,.tolerance=1e-9,.mask=62}});
 reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f.study,.region=f.region,.selector=3,.px=0,.py=.05,.pz=0,.tolerance=1e-9,.mask=60}});
 reduced_load(&f,5,0,0,0);LabStructuralLoad pull={.study=f.study,.region=f.region,.selector=1,.axis=0,.coordinate=1,.tolerance=1e-9,.type=5,.x=1e4};reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load=pull});
 r=reduced_solve(&f);REQUIRE(!lab_shell_recovery_error(r,&indicator).code);
 double membrane=0;for(size_t i=0;i<r->reduced->mesh.element_count;i++)membrane=fmax(membrane,fabs(r->reduced->elements[i].mid[0]));
 printf("constant membrane patch: sigma %.9g Pa (expected 1e6), recovery indicator %.3g\n",membrane,indicator);
 REQUIRE(fabs(membrane/1e6-1)<1e-6);REQUIRE(indicator<1e-8);lab_structural_result_destroy(r);reduced_free(&f);
}
/* Box wall resultant: the raw peak sits at the support, grows with refinement, and is classified; the
   converged stress metrics are a free-field maximum and the support-band mean. */
static LabVerificationResult *study(ReducedFixture *f,unsigned metric,unsigned axis,unsigned statistic,double x0,double x1,unsigned levels,double h){
 LabVerificationDefinition d={.version=1,.domain=0,.target=f->study,.kind=0,.levels=levels,.metric=metric,.axis=axis,.statistic=statistic,.percentile=95,.initial=h,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=.02,.x0=x0,.y0=-1e9,.z0=-1e9,.x1=x1,.y1=1e9,.z1=1e9,.name="stress metric"};
 LabId id=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=d});LabVerificationResult *r=NULL;
 LabResult status=lab_verification_execute_compute(lab_project(f->editor),id,NULL,NULL,1000,LAB_COMPUTE_CPU,&r);if(status.code)fprintf(stderr,"verification: %s\n",status.message);REQUIRE(!status.code&&r);return r;
}
static void box_stress_evidence(void){
 const double L=.25,W=.0518963,H=.0597784,tw=.00141402,tf=.0016367;
 ReducedFixture f=reduced_fixture(2,1,L,W,H,tw,tf,.01);reduced_bc(&f,0,0,63);reduced_wall_resultant(&f,tw,tf,0,-1000);
 LabVerificationResult *peak=study(&f,1,0,0,0,0,3,.01);
 printf("raw global peak: %s trend %s status %s origin %s ratio %.3f\n",lab_numerical_confidence_name(peak->evidence.confidence),lab_convergence_trend_name(peak->evidence.trend),lab_stress_status_name(peak->evidence.stress_status),lab_peak_origin_name(peak->evidence.stress_origin),peak->evidence.stress_ratio);
 REQUIRE(peak->study.quantity==LAB_QUANTITY_STRESS_PEAK&&peak->evidence.stress_status==LAB_STRESS_SINGULARITY_SUSPECTED&&peak->evidence.stress_origin==LAB_PEAK_SUPPORT);
 REQUIRE(peak->study.levels[2].value>peak->study.levels[1].value&&peak->study.levels[1].value>peak->study.levels[0].value);
 REQUIRE(!lab_evidence_verified(&peak->study,&peak->evidence)&&peak->evidence.confidence<=LAB_NUM_POOR);
 /* The raw peak stays recorded next to the robust companions; nothing is replaced. */
 for(unsigned i=0;i<3;i++){const LabVerificationLevel *v=peak->study.levels+i;REQUIRE(v->value==v->raw_peak&&v->region_mean>0&&v->region_mean<v->region_percentile&&v->region_percentile<v->raw_peak);}
 REQUIRE(peak->study.levels[2].recovery_error<peak->study.levels[0].recovery_error);
 /* Beyond the support band the stress follows beam theory; the free-field maximum sits at the band edge. */
 LabVerificationResult *field=study(&f,10,0,0,.015,.19,3,.01);
 const LabVerificationLevel *fine=field->study.levels+2;double xp=fine->peak_x,beam=1000*(L-xp)*(H/2)/((W*H*H*H-(W-2*tw)*(H-2*tf)*(H-2*tf)*(H-2*tf))/12);
 printf("free-field axial maximum %.4f MPa at x=%.2f mm, beam theory there %.4f MPa, status %s\n",fine->value/1e6,xp*1e3,beam/1e6,lab_stress_status_name(field->evidence.stress_status));
 REQUIRE(fabs(fine->value/beam-1)<.05&&fine->peak_x>=.015&&fine->region_elements>=20);
 REQUIRE(field->evidence.stress_status==LAB_STRESS_CONVERGED||field->evidence.stress_status==LAB_STRESS_HOTSPOT_SENSITIVE);
 /* Nominal support stress: the straight-line fit of the RAW slab envelope over [D, L-D], evaluated at the support, is the
    hot-spot-stress reading. It reproduces beam theory at the root and converges where the clamp value does not. */
 {double D=H;LabVerificationResult *nominal=study(&f,10,0,3,D,L-D,3,.01);double root=1000*L*(H/2)/((W*H*H*H-(W-2*tw)*(H-2*tf)*(H-2*tf)*(H-2*tf))/12);
  printf("nominal support stress %.4f MPa (beam theory root %.4f MPa) status %s ratio %.3f\n",nominal->study.levels[2].value/1e6,root/1e6,lab_stress_status_name(nominal->evidence.stress_status),nominal->evidence.stress_ratio);
  REQUIRE(fabs(nominal->study.levels[2].value/root-1)<.03&&nominal->evidence.stress_status==LAB_STRESS_CONVERGED);
  for(unsigned i=0;i<3;i++)REQUIRE(fabs(nominal->study.levels[i].value/root-1)<.05);
  LabStructuralResult *one=reduced_solve(&f);LabStressRegion fit;const double lo[3]={D,-1,-1},hi[3]={L-D,1,1};
  REQUIRE(!lab_structural_stress_region(one,0,3,0,lo,hi,&fit).code&&fit.fit_slabs>=4&&fit.fit_residual<.05&&fabs(fit.extrapolation_station)<1e-9&&fit.value<fit.raw_peak);
  /* A region without a support reaction or with fewer than four slabs cannot be extrapolated: an explicit error, never a guess. */
  const double thin_lo[3]={D,-1,-1},thin_hi[3]={D+.012,1,1};REQUIRE(lab_structural_stress_region(one,0,3,0,thin_lo,thin_hi,&fit).code==LAB_REFERENCE_MISSING);
  REQUIRE(lab_structural_stress_region(one,3,3,0,lo,hi,&fit).code==LAB_INVALID);
  lab_structural_result_destroy(one);lab_verification_destroy(nominal);}
 /* Support band: the maximum is singular, the measure-weighted mean converges. */
 LabVerificationResult *band_max=study(&f,10,0,0,0,.015,4,.01),*band_mean=study(&f,10,0,1,0,.015,3,.01);
 printf("support band maximum: %s ratio %.3f; support band mean: %s ratio %.3f (%.4f MPa)\n",lab_stress_status_name(band_max->evidence.stress_status),band_max->evidence.stress_ratio,lab_stress_status_name(band_mean->evidence.stress_status),band_mean->evidence.stress_ratio,band_mean->study.levels[2].value/1e6);
 REQUIRE(band_max->evidence.stress_status==LAB_STRESS_SINGULARITY_SUSPECTED);REQUIRE(band_mean->evidence.stress_status==LAB_STRESS_CONVERGED&&lab_evidence_verified(&band_mean->study,&band_mean->evidence)==(band_mean->evidence.confidence>=LAB_NUM_GOOD));
 /* Section displacement and strain energy are robust quantities and are reported as verified. */
 LabVerificationResult *section=study(&f,9,2,0,L-1e-4,L+1e-4,3,.01),*energy=study(&f,7,0,0,0,0,3,.01);
 printf("section displacement %.6g mm confidence %s; strain energy %.6g J confidence %s\n",section->study.levels[2].value*1e3,lab_numerical_confidence_name(section->evidence.confidence),energy->study.levels[2].value,lab_numerical_confidence_name(energy->evidence.confidence));
 REQUIRE(section->evidence.criterion_met&&energy->evidence.criterion_met&&section->evidence.stress_status==LAB_STRESS_NOT_APPLICABLE);
 /* Evidence roundtrip through the current checksummed LABVER04 container. */
 char directory[]="tmp/phase19-evidence-XXXXXX";REQUIRE(mkdtemp(directory));char path[300];snprintf(path,sizeof path,"%s/evidence",directory);
 REQUIRE(!lab_verification_store(band_max,path).code);LabVerificationResult *loaded=NULL;REQUIRE(!lab_verification_load(path,&loaded).code&&loaded);
 REQUIRE(loaded->evidence.stress_status==band_max->evidence.stress_status&&loaded->study.quantity==band_max->study.quantity&&loaded->study.levels[3].raw_peak==band_max->study.levels[3].raw_peak&&loaded->study.levels[3].peak_origin==band_max->study.levels[3].peak_origin);
 /* Mutated payloads are rejected, never silently reinterpreted. */
 char file[340];snprintf(file,sizeof file,"%s/evidence.bin",path);FILE *fp=fopen(file,"rb");REQUIRE(fp);fseek(fp,0,SEEK_END);long size=ftell(fp);fseek(fp,0,SEEK_SET);unsigned char *bytes=malloc((size_t)size);REQUIRE(bytes&&fread(bytes,1,(size_t)size,fp)==(size_t)size);fclose(fp);
 unsigned rejected=0,trials=0;
 for(long at=16;at<size&&trials<64;at+=size/64+1){trials++;unsigned char original=bytes[at];bytes[at]^=0x5a;fp=fopen(file,"wb");REQUIRE(fp&&fwrite(bytes,1,(size_t)size,fp)==(size_t)size);fclose(fp);LabVerificationResult *bad=NULL;LabResult status=lab_verification_load(path,&bad);if(status.code)rejected++;else lab_verification_destroy(bad);bytes[at]=original;}
 REQUIRE(rejected==trials);printf("evidence roundtrip PASS; %u/%u mutations rejected\n",rejected,trials);
 free(bytes);lab_verification_destroy(loaded);
 lab_verification_destroy(peak);lab_verification_destroy(field);lab_verification_destroy(band_max);lab_verification_destroy(band_mean);lab_verification_destroy(section);lab_verification_destroy(energy);reduced_free(&f);
}
/* Direct nodal loading of the tip: the raw peak is a point-load singularity at the load, not at the support. */
static void point_load_singularity(void){
 const double L=.25,W=.0518963,H=.0597784,tw=.00141402,tf=.0016367;
 ReducedFixture f=reduced_fixture(2,1,L,W,H,tw,tf,.01);reduced_bc(&f,0,0,63);reduced_load(&f,0,0,0,-1000);
 LabVerificationResult *peak=study(&f,1,0,0,0,0,3,.01);
 printf("direct nodal tip loading: raw peak status %s origin %s values %.3f %.3f %.3f MPa\n",lab_stress_status_name(peak->evidence.stress_status),lab_peak_origin_name(peak->evidence.stress_origin),peak->study.levels[0].value/1e6,peak->study.levels[1].value/1e6,peak->study.levels[2].value/1e6);
 REQUIRE(peak->evidence.stress_origin==LAB_PEAK_LOAD&&peak->evidence.stress_status!=LAB_STRESS_CONVERGED&&!lab_evidence_verified(&peak->study,&peak->evidence));
 lab_verification_destroy(peak);reduced_free(&f);
}
/* Definition validation: an unbounded or empty region is not a region metric. */
static void definitions(void){
 ReducedFixture f=reduced_fixture(2,0,1,.1,.01,0,0,.1);
 LabVerificationDefinition d={.version=1,.domain=0,.target=f.study,.levels=3,.metric=10,.axis=0,.statistic=0,.initial=.1,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=.02,.name="region"};
 LabCommand c={.kind=LAB_SET_VERIFICATION,.verification=d};REQUIRE(lab_apply(f.editor,&c).code);            /* empty box */
 c.verification.x1=1;c.verification.y0=-1;c.verification.y1=1;c.verification.z0=-1;c.verification.z1=1;REQUIRE(!lab_apply(f.editor,&c).code);
 c=(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=c.verification};c.verification.statistic=2;c.verification.percentile=10;REQUIRE(lab_apply(f.editor,&c).code);
 c.verification.percentile=97.5;REQUIRE(!lab_apply(f.editor,&c).code);c.verification.axis=4;REQUIRE(lab_apply(f.editor,&c).code);
 c.verification.axis=0;c.verification.metric=9;c.verification.axis=3;REQUIRE(lab_apply(f.editor,&c).code);
 c.verification.metric=12;c.verification.axis=0;REQUIRE(lab_apply(f.editor,&c).code);   /* metric 11 (critical load factor of an arc-length path) is valid since Phase 23H: 12 is the first invalid one */
 /* The project definition roundtrips with its explicit region. */
 REQUIRE(!lab_save(f.editor,"tmp/phase19-region.lab").code);LabEditor *loaded=lab_editor_create();REQUIRE(loaded&&!lab_load(loaded,"tmp/phase19-region.lab").code);
 const LabVerificationDefinition *v=lab_verification_study_at(lab_project(loaded),lab_verification_study_count(lab_project(loaded))-1);REQUIRE(lab_verification_study_count(lab_project(loaded))==2&&v&&v->metric==10&&v->statistic==2&&v->percentile==97.5&&v->x1==1&&v->z0==-1);
 lab_editor_destroy(loaded);reduced_free(&f);puts("PASS verification definition validation and persistence");
}
int main(void){conventions();definitions();box_stress_evidence();point_load_singularity();puts("PASS shell stress semantics, raw vs recovered, singularity-aware verification evidence");return 0;}
