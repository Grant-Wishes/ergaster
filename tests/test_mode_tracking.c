#include "reduced_fixture.h"
#include "lab/mode_tracking.h"
#include "lab/verification.h"
#include <string.h>
#include "lab/platform.h"
/* Mode correlation: the same physical shape must be paired across meshes whatever its eigenvalue
   index, its sign or its amplitude; weak or ambiguous correlation must never be certified. */
#define PI 3.14159265358979323846
#define GX 24
#define GY 12
static double shape(unsigned m,unsigned n,unsigned i,unsigned j){return sin(m*PI*(i+.5)/GX)*sin(n*PI*(j+.5)/GY);}
static uint64_t rng_state=88172645463325252ull;
static double noise(void){rng_state^=rng_state<<13;rng_state^=rng_state>>7;rng_state^=rng_state<<17;return ((rng_state>>11)*(1.0/9007199254740992.0))-.5;}
/* One synthetic level: modes[k] = {m,n,sign,mix_m,mix_n}, optionally mixed with a second shape. */
typedef struct {unsigned m,n;double sign,amplitude,factor,mix,mix_m,mix_n;} Spec;
static LabModeSet synth(const Spec *specs,unsigned count,double level_noise){
 LabModeSet s={.modes=count,.components=3,.samples=GX*GY,.buckling=true};
 s.vectors=calloc((size_t)count*3*GX*GY,sizeof(double));s.weights=calloc(GX*GY,sizeof(double));s.span=calloc(GX*GY,sizeof(double));for(unsigned i=0;i<GX;i++)for(unsigned j=0;j<GY;j++)s.span[i*GY+j]=(i+.5)/GX;s.values=calloc(count,sizeof(double));s.residuals=calloc(count,sizeof(double));REQUIRE(s.vectors&&s.weights&&s.values&&s.residuals);
 for(unsigned k=0;k<GX*GY;k++)s.weights[k]=1;
 for(unsigned k=0;k<count;k++){s.values[k]=specs[k].factor;s.residuals[k]=1e-9;
  for(unsigned i=0;i<GX;i++)for(unsigned j=0;j<GY;j++){
   double v=shape(specs[k].m,specs[k].n,i,j)+specs[k].mix*shape((unsigned)specs[k].mix_m,(unsigned)specs[k].mix_n,i,j);
   s.vectors[((size_t)k*GX*GY+i*GY+j)*3+2]=specs[k].sign*specs[k].amplitude*(v+level_noise*noise());
  }}
 return s;
}
static void synthetic(void){
 /* Physical mode P=(2,1). Level order changes: P is mode #2 on the coarse mesh, #1 then #0 later. */
 Spec l0[]={{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.80},{.m=2,.n=1,.sign=-1,.amplitude=3,.factor=4.84},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=7.9},{.m=1,.n=2,.sign=1,.amplitude=1,.factor=11}};
 Spec l1[]={{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.62},{.m=2,.n=1,.sign=1,.amplitude=2,.factor=4.58},{.m=3,.n=1,.sign=-1,.amplitude=1,.factor=7.3},{.m=1,.n=2,.sign=1,.amplitude=1,.factor=10.5}};
 Spec l2[]={{.m=2,.n=1,.sign=-1,.amplitude=.5,.factor=4.50},{.m=1,.n=1,.sign=1,.amplitude=2,.factor=4.52},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=6.9},{.m=1,.n=2,.sign=1,.amplitude=1,.factor=10.1}};
 Spec l3[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.49},{.m=1,.n=1,.sign=-1,.amplitude=1,.factor=4.51},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=6.8},{.m=1,.n=2,.sign=1,.amplitude=1,.factor=10.0}};
 LabModeSet sets[4]={synth(l0,4,.02),synth(l1,4,.02),synth(l2,4,.02),synth(l3,4,.02)};LabModeTrack t;
 REQUIRE(!lab_mode_track(sets,4,&t).code);
 REQUIRE(t.first==0&&t.rank[3]==0&&t.rank[2]==0&&t.rank[1]==1&&t.rank[0]==1);
 REQUIRE(fabs(t.value[0]-4.84)<1e-12&&fabs(t.value[1]-4.58)<1e-12&&fabs(t.value[2]-4.50)<1e-12&&fabs(t.value[3]-4.49)<1e-12);
 REQUIRE(t.mac_previous[3]>.95&&t.mac_previous[2]>.95&&t.mac_previous[1]>.95&&t.flags[1]==LAB_MODE_FLAG_SWITCHED);
 REQUIRE((t.flags[2]&LAB_MODE_FLAG_SWITCHED)==0&&(t.flags[1]&LAB_MODE_FLAG_SWITCHED)&&t.lowest[0]==4.80&&t.lowest[1]==4.62);
 /* MAC is sign and amplitude invariant, zero for orthogonal shapes, 1 for itself. */
 /* mode (2,1) is symmetric about mid-span; (1,1)... centroid of a half-sine is the middle */
 REQUIRE(fabs(lab_mode_span_centroid(sets+3,0)-.5)<2e-2);
 REQUIRE(fabs(lab_mode_mac(sets+3,0,sets+3,0)-1)<1e-12&&lab_mode_mac(sets+3,0,sets+3,2)<1e-2&&lab_mode_mac(sets+3,0,sets+2,0)>.95);
 Spec scaled[]={{.m=2,.n=1,.sign=-37,.amplitude=.001,.factor=1}};LabModeSet big=synth(scaled,1,0),one=synth((Spec[]){{.m=2,.n=1,.sign=1,.amplitude=1,.factor=1}},1,0);REQUIRE(fabs(lab_mode_mac(&big,0,&one,0)-1)<1e-12);
 lab_mode_set_free(&big);lab_mode_set_free(&one);
 for(unsigned k=0;k<4;k++)lab_mode_set_free(sets+k);
 /* Two non-orthogonal coarse candidates (MAC 0.96 and 0.83) at 4.80 and 4.55 while the finer level reads 4.49. The identity window is the uncertainty
    of the lowest factor on the finest levels (2.7 % here), not the larger error of the coarse level (6.9 % off): the two candidates are 5 % apart, different
    values, and the finer level has no other mode that explains the second one: ambiguous, never merged into a cluster whose minimum would flatten the series. */
 Spec fine[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.49}};Spec near_pair[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.55,.mix=.45,.mix_m=1,.mix_n=1},{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.80,.mix=.2,.mix_m=1,.mix_n=1}};
 LabModeSet pair[2]={synth(near_pair,2,0),synth(fine,1,0)};REQUIRE(!lab_mode_track(pair,2,&t).code);
 REQUIRE(t.first==0&&t.rank[0]==1&&(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS)&&!(t.flags[1]&LAB_MODE_FLAG_CLUSTER)&&t.mac_previous[1]>.9&&t.mac_second[1]>.8&&fabs(t.value[0]-4.80)<1e-12);
 lab_mode_set_free(pair);lab_mode_set_free(pair+1);
 /* Review scenario: the best coarse match sits 20 % above the finer factor and a second candidate (MAC 0.78) 14 % below it. A larger error of the coarse level
    must not widen the span: ambiguous. */
 Spec fine30[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=30.0}};Spec wide[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=31.0,.mix=.53,.mix_m=1,.mix_n=1},{.m=2,.n=1,.sign=1,.amplitude=1,.factor=36.0,.mix=.2,.mix_m=1,.mix_n=1}};
 LabModeSet far[2]={synth(wide,2,0),synth(fine30,1,0)};REQUIRE(!lab_mode_track(far,2,&t).code);
 REQUIRE(t.first==0&&(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS)&&!(t.flags[1]&LAB_MODE_FLAG_CLUSTER)&&fabs(t.value[0]-36.0)<1e-12);
 lab_mode_set_free(far);lab_mode_set_free(far+1);
 /* The same two candidates when the level barely changed the factor (4.50 -> 4.49): ambiguous as well. */
 Spec close_best[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.50,.mix=.2,.mix_m=1,.mix_n=1},{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.95,.mix=.45,.mix_m=1,.mix_n=1}};
 LabModeSet ambiguous[2]={synth(close_best,2,0),synth(fine,1,0)};REQUIRE(!lab_mode_track(ambiguous,2,&t).code);
 REQUIRE(t.first==0&&t.rank[0]==0&&(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS)&&!(t.flags[1]&LAB_MODE_FLAG_CLUSTER)&&t.mac_previous[1]>.9&&t.mac_second[1]>.8);
 lab_mode_set_free(ambiguous);lab_mode_set_free(ambiguous+1);
 /* Reciprocity: the coarse best match (MAC 0.907) of the tracked finer mode A is itself far better explained by the finer neighbour B (0.982): it is not A's partner. */
 {
  Spec c_fine[]={{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.50,.mix=.3,.mix_m=2,.mix_n=1},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.52,.mix=.3,.mix_m=3,.mix_n=1},{.m=2,.n=2,.sign=1,.amplitude=1,.factor=7}};
  Spec c_coarse[]={{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.60,.mix=.14,.mix_m=2,.mix_n=1},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.62,.mix=.3,.mix_m=3,.mix_n=1},{.m=2,.n=2,.sign=1,.amplitude=1,.factor=7.2}};
  /* f0 = C + 0.14 S1 + 0.28 S2: built from two mixes, so add the second one directly into the vectors */
  LabModeSet nr[2]={synth(c_coarse,3,0),synth(c_fine,3,0)};
  for(unsigned i=0;i<GX;i++)for(unsigned j=0;j<GY;j++)nr[0].vectors[((size_t)i*GY+j)*3+2]+=.28*shape(3,1,i,j);
  double to_a=lab_mode_mac(nr+1,0,nr,0),to_b=lab_mode_mac(nr+1,1,nr,0);REQUIRE(to_a>.90&&to_b>to_a+.05);
  REQUIRE(!lab_mode_track(nr,2,&t).code&&t.first==0&&(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS));
  lab_mode_set_free(nr);lab_mode_set_free(nr+1);
 }
 /* A coarse level that returned a single mode cannot exclude competitors next to a finer level that has a neighbour: not a clean link. */
 Spec single_mode[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.60}};Spec two[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.50},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.52,.mix=.3,.mix_m=2,.mix_n=1}};
 LabModeSet partial[2]={synth(single_mode,1,0),synth(two,2,0)};REQUIRE(!lab_mode_track(partial,2,&t).code&&(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS));
 lab_mode_set_free(partial);lab_mode_set_free(partial+1);
/* Three NON-orthogonal neighbours (mutual MAC 0.84, a common component) on both levels: the runner-up of the lowest mode correlates
    0.84 with it only because the modes are parallel, and each runner-up is explained by its own finer partner. Not ambiguity (Phase 19 flagged it). */
 Spec parallel_coarse[]={{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.60,.mix=.3,.mix_m=2,.mix_n=1},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.72,.mix=.3,.mix_m=3,.mix_n=1},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.90,.mix=.3,.mix_m=1,.mix_n=2},{.m=2,.n=2,.sign=1,.amplitude=1,.factor=7.0}};
 Spec parallel_fine[]={{.m=1,.n=1,.sign=-1,.amplitude=2,.factor=4.52,.mix=.3,.mix_m=2,.mix_n=1},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.64,.mix=.3,.mix_m=3,.mix_n=1},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.82,.mix=.3,.mix_m=1,.mix_n=2},{.m=2,.n=2,.sign=1,.amplitude=1,.factor=6.9}};
 LabModeSet parallel[2]={synth(parallel_coarse,4,.005),synth(parallel_fine,4,.005)};REQUIRE(!lab_mode_track(parallel,2,&t).code);
 REQUIRE(lab_mode_mac(parallel,0,parallel,1)>.80&&lab_mode_mac(parallel+1,0,parallel,1)>.80); /* the runner-up really is a high MAC */
 REQUIRE(t.first==0&&t.rank[0]==0&&!(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS)&&t.mac_previous[1]>.98&&t.mac_second[1]>.80&&fabs(t.value[0]-4.60)<1e-12);
 lab_mode_set_free(parallel);lab_mode_set_free(parallel+1);
/* Degenerate pair: orthogonal rotations (A+B)/sqrt2 and (A-B)/sqrt2, 0.4% apart, jointly explain A. */
 Spec rotated[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.52,.mix=1,.mix_m=1,.mix_n=1},{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.54,.mix=-1,.mix_m=1,.mix_n=1},{.m=1,.n=3,.sign=1,.amplitude=1,.factor=6.5}};
 LabModeSet cluster[2]={synth(rotated,3,0),synth(fine,1,0)};REQUIRE(!lab_mode_track(cluster,2,&t).code);
 REQUIRE(t.first==0&&(t.flags[1]&LAB_MODE_FLAG_CLUSTER)&&!(t.flags[1]&LAB_MODE_FLAG_AMBIGUOUS)&&t.mac_previous[1]>.99&&fabs(t.value[0]-4.52)<1e-12&&fabs(lab_mode_mac(cluster+1,0,cluster,0)-.5)<1e-9);
 lab_mode_set_free(cluster);lab_mode_set_free(cluster+1);
 /* The same pair 20% apart is not a cluster: the mode is lost rather than guessed. */
 Spec apart[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.0,.mix=1,.mix_m=1,.mix_n=1},{.m=2,.n=1,.sign=1,.amplitude=1,.factor=5.2,.mix=-1,.mix_m=1,.mix_n=1}};LabModeSet far_pair[2]={synth(apart,2,0),synth(fine,1,0)};
 REQUIRE(!lab_mode_track(far_pair,2,&t).code&&t.first==1);lab_mode_set_free(far_pair);lab_mode_set_free(far_pair+1);
 /* A coarse level with nothing resembling the finest mode loses it: levels before it are dropped. */
 Spec far_coarse[]={{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.4},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=5.0},{.m=1,.n=2,.sign=1,.amplitude=1,.factor=9.0}};Spec near_fine[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.5},{.m=1,.n=1,.sign=1,.amplitude=1,.factor=4.6}};
 LabModeSet lost[2]={synth(far_coarse,3,.01),synth(near_fine,2,.01)};REQUIRE(!lab_mode_track(lost,2,&t).code&&t.first==1);
 lab_mode_set_free(lost);lab_mode_set_free(lost+1);
 puts("PASS synthetic mode tracking: permuted order, sign, amplitude, noise, ambiguity and lost-mode handling");
}
/* A mode "rot(theta)" of the degenerate pair (A,B): the eigenvector basis inside a (nearly) degenerate eigenspace is arbitrary. */
static LabModeSet pair_level(double theta,double lambda,double split,double noise_level,unsigned extra){
 const double c=tan(theta);
 Spec specs[6]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=lambda,.mix=c,.mix_m=3,.mix_n=1},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=lambda*(1+split),.mix=-c,.mix_m=2,.mix_n=1},
  {.m=1,.n=2,.sign=1,.amplitude=1,.factor=lambda*1.25},{.m=4,.n=1,.sign=1,.amplitude=1,.factor=lambda*1.40},{.m=1,.n=3,.sign=1,.amplitude=1,.factor=lambda*1.7},{.m=2,.n=2,.sign=1,.amplitude=1,.factor=lambda*2}};
 return synth(specs,2+extra,noise_level);
}
static void clusters(void){
 LabModeTrack t;
 /* 1. Basis rotation inside a two-mode cluster 0.3 % apart: individual MAC collapses, the subspace does not. */
 LabModeSet rot[4]={pair_level(0,4.70,.003,.02,2),pair_level(.61,4.62,.003,.02,2),pair_level(1.05,4.54,.003,.02,2),pair_level(1.30,4.51,.003,.02,2)};
 REQUIRE(!lab_mode_track(rot,4,&t).code);
 double single_low=1;for(unsigned k=0;k<3;k++){double best=0;for(unsigned j=0;j<2;j++)best=fmax(best,lab_mode_mac(rot+3,0,rot+k,j));single_low=fmin(single_low,best);}
 REQUIRE(single_low<.80);                                   /* no single coarse vector matches the finest one: one-to-one MAC alone would lose the mode */
 REQUIRE(t.first==0&&t.finest_cluster==2&&t.complete);
 for(unsigned k=1;k<3;k++)REQUIRE((t.flags[k]&LAB_MODE_FLAG_CLUSTER)&&t.mac_previous[k]>.99&&t.subspace_min[k]>.99&&t.subspace_mean[k]>.99&&t.cluster[k-1]==2);
 REQUIRE(!(t.flags[3]&LAB_MODE_FLAG_CLUSTER)&&t.mac_previous[3]>=.90&&t.mac_previous[3]<.95&&t.subspace_min[3]>.99);   /* 14 degrees apart: one-to-one still works, the subspace says more */
 REQUIRE(fabs(t.value[0]-4.70)<1e-12&&fabs(t.value[3]-4.51)<1e-12); /* the cluster MINIMUM is followed, never an average */
 for(unsigned k=0;k<4;k++)lab_mode_set_free(rot+k);
 /* 2. Negative controls. A coarse pair of another physical family inside the window explains nothing: the mode is lost. */
 Spec other[]={{.m=1,.n=2,.sign=1,.amplitude=1,.factor=4.60},{.m=4,.n=1,.sign=1,.amplitude=1,.factor=4.62},{.m=1,.n=3,.sign=1,.amplitude=1,.factor=7.0}};
 LabModeSet lost[2]={synth(other,3,.01),pair_level(.5,4.55,.003,.01,2)};REQUIRE(!lab_mode_track(lost,2,&t).code&&t.first==1);
 lab_mode_set_free(lost);lab_mode_set_free(lost+1);
 /* A partial overlap (83 % of the finest mode in the coarse span) is uncertain, never correlated. */
 Spec half[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.60,.mix=.45,.mix_m=1,.mix_n=2},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=4.61,.mix=.45,.mix_m=1,.mix_n=3},{.m=2,.n=2,.sign=1,.amplitude=1,.factor=7.0}};
 LabModeSet part[2]={synth(half,3,0),pair_level(0,4.55,.003,0,2)};REQUIRE(!lab_mode_track(part,2,&t).code);
 REQUIRE(t.first==0&&(t.flags[1]&LAB_MODE_FLAG_CLUSTER)&&t.mac_previous[1]>=.80&&t.mac_previous[1]<.90);
 LabNumericalEvidence unused;(void)unused;
 lab_mode_set_free(part);lab_mode_set_free(part+1);
 /* 3. Completeness: a cluster that fills every computed mode may be missing members. */
 Spec dense[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.50},{.m=3,.n=1,.sign=1,.amplitude=1,.factor=4.51},{.m=1,.n=2,.sign=1,.amplitude=1,.factor=4.52},{.m=4,.n=1,.sign=1,.amplitude=1,.factor=4.53}};
 LabModeSet full[2]={synth(dense,4,0),synth(dense,4,0)};REQUIRE(!lab_mode_track(full,2,&t).code&&t.finest_cluster==4&&!t.complete);
 lab_mode_set_free(full);lab_mode_set_free(full+1);
 /* 4. Split and merge are events, not failures: the cluster loses or gains a member between two levels with a stable subspace. */
 LabModeSet merged[3]={pair_level(0,4.80,.050,0,2),pair_level(0,4.62,.0045,0,2),pair_level(0,4.55,.003,0,2)};
 REQUIRE(!lab_mode_track(merged,3,&t).code&&t.first==0&&t.cluster[0]==1&&t.cluster[2]==2&&t.merges==1&&(t.flags[1]&LAB_MODE_FLAG_MERGED)&&t.splits==0);
 for(unsigned k=0;k<3;k++)lab_mode_set_free(merged+k);
 LabModeSet split[3]={pair_level(0,4.80,.003,0,2),pair_level(0,4.62,.003,0,2),pair_level(0,4.55,.08,0,2)};
 REQUIRE(!lab_mode_track(split,3,&t).code&&t.first==0&&t.cluster[0]==2&&t.cluster[2]==1&&t.splits==1&&t.merges==0);
 for(unsigned k=0;k<3;k++)lab_mode_set_free(split+k);
 /* 5. Primitives: rotation, sign and permutation invariance; dependent directions; orthogonal and identical subspaces. */
 LabModeSet a=pair_level(0,4.5,.003,0,2),b=pair_level(.7,4.5,.003,0,2),c=pair_level(0,4.5,.003,0,2);double mn,mean;unsigned ra,rb;const unsigned both[2]={0,1},first[1]={0},third[1]={2};
 REQUIRE(!lab_mode_subspace(&a,both,2,&b,both,2,&mn,&mean,&ra,&rb).code&&ra==2&&rb==2&&mn>1-1e-9&&mean>1-1e-9);
 REQUIRE(!lab_mode_subspace(&a,both,2,&c,third,1,&mn,&mean,&ra,&rb).code&&mn<1e-9&&rb==1);                       /* the pair is orthogonal to a third family */
 REQUIRE(!lab_mode_subspace(&a,first,1,&b,both,2,&mn,&mean,&ra,&rb).code&&mn>1-1e-9&&ra==1);  /* A lies in the plane of the rotated pair: one angle, zero */
 REQUIRE(fabs(lab_mode_capture(&a,both,2,&b,0)-1)<1e-9&&fabs(lab_mode_capture(&a,first,1,&b,0)-cos(.7)*cos(.7))<1e-9&&lab_mode_capture(&a,third,1,&b,0)<1e-9);
 Spec twin[]={{.m=2,.n=1,.sign=1,.amplitude=1,.factor=4.5,.mix=.0001,.mix_m=3,.mix_n=1},{.m=2,.n=1,.sign=-5,.amplitude=1,.factor=4.5,.mix=.0002,.mix_m=3,.mix_n=1}};LabModeSet dependent=synth(twin,2,0);
 REQUIRE(!lab_mode_subspace(&dependent,both,2,&dependent,both,2,&mn,&mean,&ra,&rb).code&&ra==1&&rb==1&&isfinite(mn)&&mn>1-1e-9);   /* two parallel vectors are one direction, no NaN */
 REQUIRE(lab_mode_capture(&dependent,both,2,&dependent,0)>1-1e-6);
 REQUIRE(lab_mode_capture(&a,both,9,&b,0)==0&&lab_mode_subspace(&a,both,2,&b,both,0,&mn,&mean,&ra,&rb).code==LAB_INVALID);
 lab_mode_set_free(&a);lab_mode_set_free(&b);lab_mode_set_free(&c);lab_mode_set_free(&dependent);
 /* 6. Load-introduction zone: a mode that lives in the last 25 % of the span is flagged by its energy, a global mode is not. */
 LabModeSet zone=pair_level(0,4.5,.003,0,2);zone.zone_start=.75;REQUIRE(lab_mode_zone_energy(&zone,0)<.35);
 for(unsigned i=0;i<GX;i++)for(unsigned j=0;j<GY;j++)if(zone.span[i*GY+j]<.75)zone.vectors[((size_t)i*GY+j)*3+2]=0;
 REQUIRE(lab_mode_zone_energy(&zone,0)>.999&&lab_mode_zone_energy(&zone,99)==0);lab_mode_set_free(&zone);
 puts("PASS cluster tracking: basis rotation (single MAC < 0.8, subspace > 0.99), lost/uncertain controls, completeness, split/merge, dependent vectors, load zone");
}
/* Simply supported plate under uniaxial compression, aspect ratio just above sqrt(2): the lowest
   physical mode has two half waves, but the coarse Q4 mesh makes the one-half-wave mode lower. */
static LabVerificationResult *plate_study(double ratio,double h0,unsigned levels,ReducedFixture *f){
 const double b=1,a=ratio,t=.01;*f=reduced_fixture(2,0,a,b,t,0,0,h0);
 reduced_bc(f,0,0,4);reduced_bc(f,0,a,4);reduced_bc(f,1,-b/2,4);reduced_bc(f,1,b/2,4);reduced_bc(f,0,0,1);
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_BC,.structural_bc={.study=f->study,.region=f->region,.selector=3,.px=0,.py=-b/2,.pz=0,.tolerance=1e-9,.mask=2}});
 reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.structural_load={.study=f->study,.region=f->region,.selector=1,.axis=0,.coordinate=a,.tolerance=1e-9,.type=5,.x=-1}});
 LabStructuralStudy study=*lab_structural_study(lab_project(f->editor),f->study);study.type=3;study.modes=1;reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f->study,.structural_study=study});
 LabVerificationDefinition d={.version=1,.domain=0,.target=f->study,.kind=0,.levels=levels,.metric=6,.initial=h0,.ratio=2,.duration=1,.absolute_tolerance=1e-12,.relative_tolerance=.02,.name="plate buckling"};
 LabId id=reduced_apply(f->editor,(LabCommand){.kind=LAB_SET_VERIFICATION,.verification=d});LabVerificationResult *r=NULL;
 LabResult status=lab_verification_execute_compute(lab_project(f->editor),id,NULL,NULL,1000,LAB_COMPUTE_CPU,&r);if(status.code)fprintf(stderr,"verification: %s\n",status.message);REQUIRE(!status.code&&r);return r;
}
static void plate_switching(void){
 const double ratio=1.42,E=2e11,nu=.3,t=.01,D=E*t*t*t/(12*(1-nu*nu)),k2=pow(2/ratio+ratio/2,2),k1=pow(1/ratio+ratio,2),pi2=PI*PI;
 REQUIRE(k2<k1); /* physically, two half waves are lowest */
 ReducedFixture f;LabVerificationResult *r=plate_study(ratio,1.0/6,3,&f);const LabVerificationStudy *s=&r->study;const LabNumericalEvidence *e=&r->evidence;
 for(unsigned i=0;i<3;i++)printf("plate level %u h %.4f dofs %llu tracked rank %u tracked %.6f lowest %.6f MAC %.4f second %.4f flags %u residual %.2g\n",i,s->levels[i].resolution,(unsigned long long)s->levels[i].dofs,s->levels[i].mode_rank,s->levels[i].value/(pi2*D),s->levels[i].lowest_value/(pi2*D),s->levels[i].mac_previous,s->levels[i].mac_second,s->levels[i].mode_flags,s->levels[i].eigen_residual);
 REQUIRE(s->quantity==LAB_QUANTITY_TRACKED_MODE&&s->count==3&&s->dropped_levels==0);
 /* Coarse level: the lowest eigenvalue is the one-half-wave mode, the physical (two half wave) mode is #2. */
 REQUIRE(s->levels[0].mode_rank==1&&s->levels[0].lowest_value<s->levels[0].value&&(s->levels[0].mode_flags&LAB_MODE_FLAG_SWITCHED));
 REQUIRE(s->levels[1].mode_rank==0&&s->levels[2].mode_rank==0&&e->mode_status==LAB_MODE_ORDER_CHANGED&&e->mode_switches==1);
 REQUIRE(e->mode_minimum_mac>.9&&s->levels[1].mac_previous>.9&&s->levels[2].mac_previous>.9);
 /* The tracked series converges to the two-half-wave analytic factor, not to the one-half-wave one. */
 double fine=s->levels[2].value/(pi2*D);REQUIRE(fabs(fine/k2-1)<.003&&fabs(fine/k1-1)>.003);
 REQUIRE(e->trend==LAB_TREND_MONOTONIC);
 /* The achieved element edge is ceil-rounded per direction, so the ratio is irregular and the kernel withholds Richardson (by design); the tracked fine value is still compared with theory. */
 printf("plate tracking: tracked fine %.5f analytic m=2 %.5f (m=1 %.5f), MAC min %.4f, kernel extrapolation %s\n",fine,k2,k1,e->mode_minimum_mac,e->extrapolation_available?"available":"withheld (irregular ratio)");
 lab_verification_destroy(r);reduced_free(&f);
 /* A single-mode request is not enough to follow a physical mode: the runner asks for more and records it. */
 puts("PASS plate mode-order switch tracked by shape under mesh refinement");
}
/* Simply supported plate under uniaxial compression whose half-wave numbers m and m+1 are (nearly) degenerate: a/b = sqrt(6) has k(2) = k(3) = 25/6 exactly,
   2.42 and 2.47 are the two orders of the same pair 1 % apart. On a coarse mesh the order of the pair flips; the lowest factor is a cluster, never a single mode. */
static void plate_cluster(double ratio){
 const double E=2e11,nu=.3,t=.01,D=E*t*t*t/(12*(1-nu*nu)),pi2=PI*PI;double k[6],kmin=1e30;
 for(unsigned m=1;m<=5;m++){k[m]=pow(m/ratio+ratio/m,2);kmin=fmin(kmin,k[m]);}
 ReducedFixture f;LabVerificationResult *r=plate_study(ratio,1.0/6,3,&f);const LabVerificationStudy *s=&r->study;const LabNumericalEvidence *e=&r->evidence;
 for(unsigned i=0;i<s->count;i++)printf("  plate a/b %.4f level %u h %.4f dofs %llu k %.5f lowest %.5f rank %u match %.4f cluster %u span %u flags %u subspace %.4f\n",ratio,i,s->levels[i].resolution,(unsigned long long)s->levels[i].dofs,s->levels[i].value/(pi2*D),s->levels[i].lowest_value/(pi2*D),s->levels[i].mode_rank,s->levels[i].mac_previous,s->levels[i].cluster_size,s->levels[i].identity_span,s->levels[i].mode_flags,s->levels[i].subspace_min);
 const double fine=s->levels[s->count-1].value/(pi2*D),last=fabs(s->levels[s->count-1].value-s->levels[s->count-2].value)/(pi2*D),bound=fine-2*last;
 printf("plate a/b %.4f: status %s, finest cluster %u (window %.2f %%, %s), splits %u merges %u, k fine %.5f (analytic min %.5f, m=2 %.5f m=3 %.5f), lower bound %.5f, verified %s\n",ratio,lab_mode_status_name(e->mode_status),s->finest_cluster,100*s->cluster_window,s->cluster_complete?"complete":"INCOMPLETE",e->cluster_splits,e->cluster_merges,fine,kmin,k[2],k[3],bound,lab_evidence_verified(s,e)?"yes":"no");
 REQUIRE(lab_mode_status_accepted(e->mode_status)&&s->cluster_complete&&s->finest_cluster>=1);
 REQUIRE(fabs(fine/kmin-1)<.006&&bound<=kmin*1.001);   /* converged to the analytic minimum; the conservative bound does not exceed it */
 REQUIRE(s->quantity==LAB_QUANTITY_TRACKED_MODE&&e->mode_minimum_mac>=.9);
 lab_verification_destroy(r);reduced_free(&f);
}
/* Overhead of mode correlation relative to the buckling solve it follows (not part of the regression run). */
static void benchmark(void){
 const double L=.25,W=.0518963,H=.0597784,tw=.00141402,tf=.0016367;
 LabModeSet levels[3];double solves[3]={0};
 for(unsigned level=0;level<3;level++){
  ReducedFixture f=reduced_fixture(2,1,L,W,H,tw,tf,.01/(1<<level));reduced_bc(&f,0,0,63);reduced_wall_resultant(&f,tw,tf,0,-1000);
  LabStructuralStudy study=*lab_structural_study(lab_project(f.editor),f.study);study.type=3;study.modes=6;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=f.study,.structural_study=study});
  double t0=lab_monotonic_seconds();LabStructuralResult *r=reduced_solve(&f);double solve=lab_monotonic_seconds()-t0;solves[level]=solve;
  t0=lab_monotonic_seconds();LabModeSet a,b;REQUIRE(!lab_mode_sample(r,&a).code&&!lab_mode_sample(r,&b).code);double sample=lab_monotonic_seconds()-t0;
  t0=lab_monotonic_seconds();double sum=0;for(unsigned i=0;i<a.modes;i++)for(unsigned j=0;j<b.modes;j++)sum+=lab_mode_mac(&a,i,&b,j);double mac=lab_monotonic_seconds()-t0;
  printf("benchmark level %u: %zu DOFs, buckling solve (6 modes) %.4f s, sampling two sets %.5f s (%zu points), 6x6 MAC matrix %.5f s [%.3g]; correlation overhead %.3f%% of the solve\n",level,r->diagnostics.dofs,solve,sample,a.samples,mac,sum,100*(sample/2+mac)/solve);
  levels[level]=b;lab_mode_set_free(&a);lab_structural_result_destroy(r);reduced_free(&f);
 }
 /* Phase 20: the whole tracking (competitors, reciprocity, cluster capture, principal angles, split/merge) on the three real levels, repeated for a stable timing. */
 LabModeTrack t;double t0=lab_monotonic_seconds();const unsigned repeats=200;for(unsigned i=0;i<repeats;i++)REQUIRE(!lab_mode_track(levels,3,&t).code);
 double track=(lab_monotonic_seconds()-t0)/repeats,solve_total=solves[0]+solves[1]+solves[2];
 unsigned members[2]={0,1};double mn,mean;t0=lab_monotonic_seconds();for(unsigned i=0;i<repeats;i++)REQUIRE(!lab_mode_subspace(levels+1,members,2,levels+2,members,2,&mn,&mean,NULL,NULL).code);
 double angles=(lab_monotonic_seconds()-t0)/repeats;
 printf("benchmark tracking: lab_mode_track over 3 levels (6 modes each) %.6f s, one 2x2 principal-angle comparison %.6f s; %.4f%% of the three buckling solves (%.3f s)\n",track,angles,100*track/solve_total,solve_total);
 for(unsigned i=0;i<3;i++)lab_mode_set_free(levels+i);
}
int main(int argc,char **argv){if(argc>1&&!strcmp(argv[1],"--benchmark")){benchmark();return 0;}synthetic();clusters();plate_switching();plate_cluster(sqrt(6.));plate_cluster(2.42);plate_cluster(2.47);puts("PASS plate near-degenerate pairs (a/b = sqrt(6), 2.42, 2.47): cluster identity, completeness, analytic minimum");return 0;}
