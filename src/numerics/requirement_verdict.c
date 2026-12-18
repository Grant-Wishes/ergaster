#include "requirement_internal.h"
#include "lab/variant.h"
#include "lab/idealization.h"
#include "lab/evaluate.h"
#include "lab/dependency.h"
#include "lab/structural_metrics.h"
#include "lab/collapse.h"
#include "internal.h"
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Phase 24B-B. The verdict of a requirement, in C.

   The conservative logic is the logic of tools/autodesign/certification.py (usable, conservative, verdict_for, stress_gate, mode_gate and evidence.celik_gci), ported rule for rule: the
   core and AutoDesign must agree on the global gates of the Box (tests/test_requirement_autodesign.py compares them on the real thing, tests/test_requirement.c and test_requirement.py on
   golden vectors, edge cases included). Where the Python raises (a ratio of exactly 1 divides by zero) the C says "no bound" instead; where AutoDesign adds something that belongs to its
   problem (the nominal shear combined into the stress) the core does not, and the scope says so.
   The functions are pure: no global state, no clock, no allocation that outlives the call. */
#define BAND_LIMIT 0.25    /* certification.py BAND_LIMIT: an uncertainty above 25 % of the value is not evidence */
/* v0.1: the numbers of a verdict sentence are printed with the digits that keep each end on its own side of the limit (lab_format_precision_apart): 1.99982 and
   2.000001 used to read "2" next to a limit of 2 at %.4g. Four digits when that is enough. */
static int apart1(double value,double limit){return lab_format_precision_apart(value,limit,4);}
static int apart2(double a,double b,double limit){int x=apart1(a,limit),y=apart1(b,limit);return x>y?x:y;}

/* ---- Celik et al. (2008) GCI for three levels with a non-constant ratio (evidence.py celik_gci) ---- */
bool lab_celik_gci(const double *values,const double *resolutions,size_t count,double *order,double *gci_relative,double *gci_absolute){
 if(count<3)return false;
 double fc=values[count-3],fm=values[count-2],ff=values[count-1],hc=resolutions[count-3],hm=resolutions[count-2],hf=resolutions[count-1];
 double e32=fc-fm,e21=fm-ff;
 if(e21==0||e32==0||e32/e21<=0)return false;
 double r21=hm/hf,r32=hc/hm,s=1.0;   /* e32/e21 > 0 here, so s = +1 as in the Python */
 if(!(r21>0)||!(r32>0)||!isfinite(r21)||!isfinite(r32)||r21==1)return false;
 double p=fabs(log(fabs(e32/e21)))/log(r21);
 for(int k=0;k<200;k++){
  double q=log((pow(r21,p)-s)/(pow(r32,p)-s));
  double next=fabs(log(fabs(e32/e21))+q)/log(r21);
  if(fabs(next-p)<1e-10){p=next;break;}
  p=next;
 }
 if(!isfinite(p)||!(p>0.05&&p<8.0))return false;
 double rel=1.25*fabs((ff-fm)/ff)/(pow(r21,p)-1);
 if(!isfinite(rel))return false;
 if(order)*order=p;
 if(gci_relative)*gci_relative=rel;
 if(gci_absolute)*gci_absolute=rel*fabs(ff);
 return true;
}

/* ---- usable() and conservative() ---- */
static bool usable(const LabVerificationLevel *levels,size_t n,LabConvergenceTrend trend,char *why,size_t capacity){
 if(n<3){snprintf(why,capacity,"fewer than three correlated refinement levels");return false;}
 for(size_t i=0;i<n;i++)if(!levels[i].converged||!isfinite(levels[i].value)||levels[i].residual>levels[i].solver_tolerance){snprintf(why,capacity,"a solve did not converge to its recorded tolerance");return false;}
 if(trend==LAB_TREND_DIVERGING){snprintf(why,capacity,"refinement sequence diverges");return false;}
 return true;
}
static LabEvidenceBound bound_of(const LabVerificationLevel *levels,size_t n,double gci_absolute,LabConvergenceTrend trend,bool upper,bool magnitude,double absolute_tolerance,double relative_tolerance){
 LabEvidenceBound b={0};
 if(!usable(levels,n,trend,b.reason,sizeof b.reason))return b;
 double fine=levels[n-1].value,medium=levels[n-2].value;
 if(magnitude){fine=fabs(fine);medium=fabs(medium);}
 double band=fmax(2*fabs(fine-medium),gci_absolute>0?gci_absolute:0);
 /* Increments of one sign: cover the remaining geometric tail |d| R/(1-R) (x1.25), R the larger of the last two ratios, so an accelerating or slowly decaying sequence is not under-bounded.
    Increments that hardly decay (R >= 0.8) carry no bound. */
 double steps[LAB_VERIFICATION_LEVELS];size_t count=0;
 for(size_t i=0;i+1<n;i++)steps[count++]=magnitude?fabs(levels[i+1].value)-fabs(levels[i].value):levels[i+1].value-levels[i].value;
 if(count>=2&&steps[count-1]*steps[count-2]>0&&steps[count-2]!=0){
  double ratio=fabs(steps[count-1]/steps[count-2]);
  if(count>=3&&steps[count-2]*steps[count-3]>0&&steps[count-3]!=0)ratio=fmax(ratio,fabs(steps[count-2]/steps[count-3]));
  /* a ratio of exactly 1 has no geometric tail (the Python divides by zero): no bound, unless the two steps are zero changes of the study (solver noise of a ladder that is exact
     at every level, one ulp twice: lab_verification_evaluate reads them as zero, LAB_VERIFICATION_ZERO_CHANGE), which carry no tail either */
  bool zero=fabs(steps[count-1])<=fmax(64*DBL_EPSILON*fabs(fine),LAB_VERIFICATION_ZERO_CHANGE*(absolute_tolerance+relative_tolerance*fabs(fine)));
  if((ratio>=0.8&&fabs(steps[count-1])>1e-3*fmax(fabs(fine),1e-300))||(ratio==1&&!zero)){snprintf(b.reason,sizeof b.reason,"increments do not decay (ratio %.2f): no bound can be stated",ratio);return b;}
  if(ratio>2.0/3&&ratio<1)band=fmax(band,1.25*fabs(steps[count-1])*ratio/(1-ratio));
 }
 if(fine!=0&&band>BAND_LIMIT*fabs(fine)){snprintf(b.reason,sizeof b.reason,"discretization band %.3g exceeds %.0f %% of %.3g",band,BAND_LIMIT*100,fine);return b;}
 b.ok=true;b.fine=fine;b.band=band;b.optimistic=upper?fine-band:fine+band;b.conservative=upper?fine+band:fine-band;return b;
}
LabEvidenceBound lab_evidence_bound(const LabVerificationStudy *study,const LabNumericalEvidence *e,bool upper,bool magnitude){
 LabEvidenceBound none={0};
 if(!study||!e){snprintf(none.reason,sizeof none.reason,"no evidence");return none;}
 return bound_of(study->levels,study->count,e->extrapolation_available?e->gci_absolute:0,e->trend,upper,magnitude,study->absolute_tolerance,study->relative_tolerance);
}
LabEvidenceBound lab_evidence_bound_lowest_factor(const LabVerificationStudy *study,const LabNumericalEvidence *e,bool upper){
 LabEvidenceBound none={0};
 if(!study||!e||study->count>LAB_VERIFICATION_LEVELS){snprintf(none.reason,sizeof none.reason,"no evidence");return none;}
 LabVerificationLevel shadow[LAB_VERIFICATION_LEVELS];double values[LAB_VERIFICATION_LEVELS],resolutions[LAB_VERIFICATION_LEVELS];
 for(size_t i=0;i<study->count;i++){shadow[i]=study->levels[i];shadow[i].value=study->levels[i].lowest_value;values[i]=shadow[i].value;resolutions[i]=shadow[i].resolution;}
 double gci=0;
 if(!lab_celik_gci(values,resolutions,study->count,NULL,NULL,&gci))gci=0;
 return bound_of(shadow,study->count,gci,e->trend,upper,false,study->absolute_tolerance,study->relative_tolerance);
}

/* ---- names ---- */
const char *lab_verdict_name(LabVerdict v){static const char *n[]={"NOT_EVALUATED","MEETS","FAILS","UNDETERMINED"};return (unsigned)v<4?n[v]:"UNKNOWN";}
const char *lab_confidence_name(LabConfidence c){static const char *n[]={"NOT_ASSESSED","INDICATIVE","CONVERGED","VERIFIED"};return (unsigned)c<4?n[c]:"UNKNOWN";}
const char *lab_why_name(LabVerdictWhy w){
 static const char *n[LAB_WHY_COUNT]={"NONE","NO_RESULT","STALE","SOURCE_MISSING","SOURCE_UNAVAILABLE","EVIDENCE_INCOMPATIBLE","NO_EVIDENCE","EVIDENCE_UNUSABLE","STATUS_NOT_ACCEPTED","BAND_STRADDLES","SOLVE_NOT_CONVERGED","SIGN_CHANGE"};
 return (unsigned)w<LAB_WHY_COUNT?n[w]:"UNKNOWN";
}

/* ---- the gate of one refinement series: numeric_gate / stress_gate / mode_gate of certification.py ---- */
static bool meets(double value,double limit,bool upper);
static LabVerdict decide(bool bounded_ok,double optimistic,double conservative,double limit,bool upper,LabVerdictWhy *reason);
LabEvidenceGate lab_evidence_gate(const LabVerificationStudy *st,const LabNumericalEvidence *e,LabGateKind kind,double limit,bool upper,bool magnitude){
 LabEvidenceGate g={0};g.accepted=true;g.verdict=LAB_VERDICT_UNDETERMINED;
 LabEvidenceBound tracked=lab_evidence_bound(st,e,upper,magnitude),used=tracked;
 if(kind==LAB_GATE_MODE){
  /* the more conservative of the tracked series and the identity-free series of the lowest factor; the identity of the mode must be established */
  LabEvidenceBound lowest=lab_evidence_bound_lowest_factor(st,e,upper);
  if(tracked.ok&&lowest.ok)used=((tracked.conservative<=lowest.conservative)!=upper)?tracked:lowest;
  else{used=tracked;used.ok=false;if(!tracked.ok)snprintf(used.reason,sizeof used.reason,"%s",tracked.reason);else snprintf(used.reason,sizeof used.reason,"lowest-factor series: %.130s",lowest.reason);}
  if(!lab_mode_status_accepted(e->mode_status)){
   g.accepted=false;snprintf(g.reason,sizeof g.reason,"the critical mode is not identified (%s): a convergence band of the wrong mode is not evidence",lab_mode_status_name(e->mode_status));
  }
 }
 if(kind==LAB_GATE_STRESS){
  /* CONVERGED certifies with the band; HOTSPOT_SENSITIVE only through the geometric tail bound; a singularity or an unverified series never certifies, and it can establish a VIOLATION
     only when even the optimistic end violates the limit */
  LabStressStatus status=e->stress_status;
  if(status==LAB_STRESS_HOTSPOT_SENSITIVE&&used.ok&&e->stress_ratio>0&&e->stress_ratio<0.8){
   double ratio=e->stress_ratio,last=fabs(st->levels[st->count-1].value-st->levels[st->count-2].value);
   double band=fmax(used.band,1.25*last*ratio/(1-ratio));
   if(!isfinite(band)||band>BAND_LIMIT*fabs(used.fine)){
    used.ok=false;snprintf(used.reason,sizeof used.reason,"hotspot band exceeds 25 %% of the fine value");
   }else{
    used.band=band;used.conservative=upper?used.fine+band:used.fine-band;
    used.optimistic=upper?used.fine-band:used.fine+band;g.hotspot_bounded=true;
   }
  }
  if(status!=LAB_STRESS_CONVERGED&&!g.hotspot_bounded){g.accepted=false;snprintf(g.reason,sizeof g.reason,"the governing stress metric is %s",lab_stress_status_name(status));}
 }
 if(e->warnings&LAB_VERIFY_BALANCE_FAILED){
  g.accepted=false;g.why=LAB_WHY_STATUS_NOT_ACCEPTED;
  snprintf(g.reason,sizeof g.reason,"a measured balance exceeds its tolerance");return g;
 }
 if(used.ok){g.has_band=true;g.fine=used.fine;g.band=used.band;g.optimistic=used.optimistic;g.conservative=used.conservative;}
 if(!g.accepted){
  bool establishes=kind==LAB_GATE_STRESS&&(e->stress_status==LAB_STRESS_SINGULARITY_SUSPECTED||e->stress_status==LAB_STRESS_HOTSPOT_SENSITIVE);
  if(establishes&&used.ok&&!meets(used.optimistic,limit,upper)){g.verdict=LAB_VERDICT_FAILS;g.why=LAB_WHY_NONE;snprintf(g.reason,sizeof g.reason,"even the optimistic end of the band violates the limit (established although the series is not converged)");}
  else{g.verdict=LAB_VERDICT_UNDETERMINED;g.why=LAB_WHY_STATUS_NOT_ACCEPTED;}
  return g;
 }
 if(!used.ok){g.why=LAB_WHY_EVIDENCE_UNUSABLE;snprintf(g.reason,sizeof g.reason,"%s",used.reason);return g;}
 g.verdict=decide(true,used.optimistic,used.conservative,limit,upper,&g.why);
 if(g.why==LAB_WHY_BAND_STRADDLES){int d=apart2(used.conservative,used.optimistic,limit);snprintf(g.reason,sizeof g.reason,"the conservative end %.*g violates the limit %.*g while the optimistic end %.*g meets it",d,used.conservative,d,limit,d,used.optimistic);}
 else if(g.verdict==LAB_VERDICT_MEETS){int d=apart1(used.conservative,limit);snprintf(g.reason,sizeof g.reason,"the conservative end %.*g meets the limit %.*g",d,used.conservative,d,limit);}
 else{int d=apart1(used.optimistic,limit);snprintf(g.reason,sizeof g.reason,"even the optimistic end %.*g violates the limit %.*g",d,used.optimistic,d,limit);}
 return g;
}

/* ---- one case ---- */
static void why(LabRequirementCheck *c,LabVerdict verdict,LabVerdictWhy reason,const char *text){c->verdict=verdict;c->why=reason;snprintf(c->why_text,sizeof c->why_text,"%s",text);}
static const char *sense_symbol(const LabRequirement *r){return r->sense==LAB_REQ_AT_MOST?"\xE2\x89\xA4":"\xE2\x89\xA5";}
static bool meets(double value,double limit,bool upper){return upper?value<=limit:value>=limit;}
static void margins(LabRequirementCheck *c,const LabRequirement *r){
 bool upper=r->sense==LAB_REQ_AT_MOST;double v=c->value,b=c->has_band?c->band:0,L=c->limit;
 c->margin_ok=c->has_value&&c->limit_ok;if(!c->margin_ok)return;
 c->margin_difference=r->quantity==LAB_REQ_TEMPERATURE_MAX;
 if(c->margin_difference){   /* kelvin has no natural zero: a ratio of 350 K / 300 K means nothing */
  c->margin=upper?L-v:v-L;c->margin_low=upper?L-(v+b):(v-b)-L;c->margin_high=upper?L-(v-b):(v+b)-L;return;
 }
 if(upper){c->margin=v>0?L/v:INFINITY;c->margin_low=v+b>0?L/(v+b):INFINITY;c->margin_high=v-b>0?L/(v-b):INFINITY;}
 else{c->margin=v/L;c->margin_low=fmax(0,v-b)/L;c->margin_high=(v+b)/L;}
}
static void confidence_text(LabRequirementCheck *c,const char *text){snprintf(c->confidence_text,sizeof c->confidence_text,"%s",text);}
static bool has_flag(const LabNumericalEvidence *e,unsigned flag){return (e->warnings&flag)!=0;}
static unsigned requirement_metric_is_eigen(const LabRequirement *r){return r->quantity==LAB_REQ_BUCKLING_FACTOR||r->quantity==LAB_REQ_FREQUENCY;}

/* The value of one solve, when there is no refinement study. */
static bool single_value(const LabRequirement *r,const LabRequirementSource *src,double *value,LabVerdictWhy *reason,char *text,size_t capacity){
 const LabStructuralResult *s=src->result;
 const double lo[3]={r->x0,r->y0,r->z0},hi[3]={r->x1,r->y1,r->z1};
 *reason=LAB_WHY_NONE;
 switch(r->quantity){
 case LAB_REQ_TEMPERATURE_MAX:if(!src->thermal){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"no thermal FEM result");return false;}*value=src->thermal->maximum;return true;
 case LAB_REQ_BUCKLING_FACTOR:
  if(!s||!s->reduced||!s->reduced->buckling||!s->mode_count){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"no buckling result");return false;}
  if(!(s->reduced->factors[0]>0)){*reason=LAB_WHY_SIGN_CHANGE;snprintf(text,capacity,"the lowest buckling factor is not positive (the load would have to be reversed)");return false;}
  *value=s->reduced->factors[0];return true;
 case LAB_REQ_FREQUENCY:if(!s||!s->frequencies||!s->mode_count){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"no modal result");return false;}*value=s->frequencies[0];return true;
 case LAB_REQ_COLLAPSE_FACTOR:{LabCollapse k;if(!s||!s->nonlinear||lab_collapse_of(s,&k).code||!(k.collapse_load>0)){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"no elastoplastic shell path");return false;}*value=k.collapse_load;return true;}
 case LAB_REQ_DISPLACEMENT:{
  if(!s){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"no result");return false;}
  if(r->qualifier==LAB_REQ_DISPLACEMENT_MAGNITUDE){*value=s->diagnostics.maximum_displacement;return true;}
  uint64_t nodes;double v;LabResult q=lab_structural_region_displacement(s,r->qualifier-LAB_REQ_DISPLACEMENT_X,lo,hi,&v,&nodes);
  if(q.code){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"%s",q.message);return false;}*value=fabs(v);return true;}
 case LAB_REQ_STRESS:{
  if(!s){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"no result");return false;}
  if(r->qualifier==LAB_REQ_STRESS_VON_MISES_PEAK&&!r->region){*value=s->diagnostics.maximum_stress;return true;}
  LabStressRegion sr;LabResult q=r->qualifier==LAB_REQ_STRESS_NOMINAL?lab_structural_stress_region(s,r->axis,3,0,lo,hi,&sr):lab_structural_stress_region(s,3,0,0,lo,hi,&sr);
  if(q.code){*reason=LAB_WHY_NO_RESULT;snprintf(text,capacity,"%s",q.message);return false;}*value=fabs(sr.value);return true;}
 default:*reason=LAB_WHY_SOURCE_UNAVAILABLE;snprintf(text,capacity,"no source for this quantity");return false;
 }
}

static void describe_confidence(LabRequirementCheck *c,const LabVerificationStudy *st,const LabNumericalEvidence *e,const char *failed){
 char out[360];
 switch(c->confidence){
 case LAB_CONFIDENCE_VERIFIED:
  snprintf(out,sizeof out,"VERIFIED: %u refinement levels, all solves converged, %s trend, error band %.2g %% of the value; the validity checks that apply passed (%s)",c->levels,lab_convergence_trend_name(e->trend),c->has_band&&c->value!=0?100*c->band/fabs(c->value):0.0,
           e->stress_status!=LAB_STRESS_NOT_APPLICABLE?"stress status CONVERGED":e->mode_status!=LAB_MODE_NOT_APPLICABLE?"critical mode identified":"no model warning, balance measured and passing");
  break;
 case LAB_CONFIDENCE_CONVERGED:
  snprintf(out,sizeof out,"CONVERGED, not VERIFIED: %u refinement levels bound the discretization error to %.2g %% of the value, but %s",c->levels,c->has_band&&c->value!=0?100*c->band/fabs(c->value):0.0,failed&&*failed?failed:"a validity check that applies is not passed");
  break;
 case LAB_CONFIDENCE_INDICATIVE:
  if(st&&st->count>=2)snprintf(out,sizeof out,"INDICATIVE: %zu refinement levels exist but do not bound the error: %s",st->count,failed&&*failed?failed:"unusable evidence");
  else snprintf(out,sizeof out,"INDICATIVE: one solve; the numerical error is unknown until a refinement study is linked and run");
  break;
 default:snprintf(out,sizeof out,"NOT_ASSESSED: %s",failed&&*failed?failed:"nothing to assess");
 }
 confidence_text(c,out);
}

static void title(LabRequirementCheck *c,const LabRequirement *r){
 static const char *const verdict_words[]={"not evaluated","met","not met","undetermined"};
 char subject[96];
 switch(r->quantity){
 case LAB_REQ_STRESS:snprintf(subject,sizeof subject,"%s",r->qualifier==LAB_REQ_STRESS_NOMINAL?"Nominal normal stress at the support":r->qualifier==LAB_REQ_STRESS_LINEARIZED?"Linearized stress":r->region?"Raw von Mises stress in the region":"Raw von Mises stress, peak of the model");break;
 case LAB_REQ_DISPLACEMENT:snprintf(subject,sizeof subject,"%s",r->qualifier==LAB_REQ_DISPLACEMENT_MAGNITUDE?"Maximum displacement":"Mean displacement in the region");break;
 case LAB_REQ_BUCKLING_FACTOR:snprintf(subject,sizeof subject,"Linear critical load factor");break;
 case LAB_REQ_FREQUENCY:snprintf(subject,sizeof subject,"First natural frequency");break;
 case LAB_REQ_TEMPERATURE_MAX:snprintf(subject,sizeof subject,"Maximum temperature");break;
 case LAB_REQ_COLLAPSE_FACTOR:snprintf(subject,sizeof subject,"Elastoplastic collapse load factor");break;
 default:snprintf(subject,sizeof subject,"Mass");break;
 }
 LabFormatted limit={0};if(c->limit_ok)lab_format_value(lab_requirement_format_kind(r->quantity),c->limit,-1,&limit);
 /* the scope clause: the first things the verdict covers, so the title never says more than the experiment did */
 char scope[260]="";size_t n=0;
 for(unsigned i=0;i<c->scope.verified_count&&i<3;i++){LabScopeCode code=c->scope.verified[i];if(code==LAB_SCOPE_LISTED_LOAD_CASES||code==LAB_SCOPE_DISCRETIZATION_BOUNDED)continue;n+=(size_t)snprintf(scope+n,sizeof scope-n,"%s%s",n?", ":"",lab_scope_text(code));}
 snprintf(c->title,sizeof c->title,"%.80s %s %.30s: %s%s%s%s",subject,sense_symbol(r),limit.text,verdict_words[c->verdict],n?" (":"",scope,n?")":"");   /* three scope phrases are at most ~200 bytes: the clause is never cut */
}

static LabVerdict decide(bool bounded_ok,double optimistic,double conservative,double limit,bool upper,LabVerdictWhy *reason){
 if(!bounded_ok){*reason=LAB_WHY_EVIDENCE_UNUSABLE;return LAB_VERDICT_UNDETERMINED;}
 if(meets(conservative,limit,upper)){*reason=LAB_WHY_NONE;return LAB_VERDICT_MEETS;}
 if(meets(optimistic,limit,upper)){*reason=LAB_WHY_BAND_STRADDLES;return LAB_VERDICT_UNDETERMINED;}
 *reason=LAB_WHY_NONE;return LAB_VERDICT_FAILS;
}

/* Phase 24D-B. A result is current when the inputs that influence it are those of the definition being judged (lab_dependency), not when the whole project is the same text: adding a question or
   a requirement must not stale the results of the others. */
typedef LabDependencyBook Judge;
static bool result_is_current(Judge *j,const LabRequirementSource *src,const LabRequirementCheck *c){
 if(src->evidence)return lab_dependency_book_verification(j,src->evidence,c->evidence);
 if(src->result)return lab_dependency_book_structural(j,src->result,c->study);
 if(src->thermal)return lab_dependency_book_thermal_fem(j,src->thermal,c->study);
 return true;
}

/* ---- Phase 25A. The collapse requirement: the judgement of a mesh ladder of collapse load factors (metric 12) ----
   A level says what ended its path (a limit point, a loss of stability, the exhaustion of the allowable plastic strain, or nothing: the path stayed stable up to the load it reached) and the load factor of
   that event or the largest stable load. The rules, from the review of the design (docs/COLLAPSE_REQUIREMENT.md):
     * three levels at least, a level whose work balance is above 1 % or whose stability before the event is unknown does not count as evidence;
     * the levels must agree on what ends the path: CLEAN (a confirmed limit point, or the ductility) at every level, or CENSORED (nothing, a bifurcation, an unclassified inertia change) at every level;
     * CLEAN: the series of collapse loads is judged like any other quantity (band by the Celik index and the geometric tail, at least): MEETS if the conservative end reaches the limit, FAILS if even the optimistic
       end does not, UNDETERMINED otherwise;
     * CENSORED: nothing is estimated, only proved: MEETS if the load up to which every level was stable reaches the limit with a margin of COLLAPSE_MARGIN (the path was followed beyond the requirement on
       every mesh), otherwise UNDETERMINED - never FAILS: a bifurcation of the perfect-geometry path is not a proof of collapse, and a path that stopped early is not a proof of anything;
     * a plastic strain that grows by more than a factor 1.5 per refinement and would reach the allowable at the next level blocks a MEETS: it localizes. */
#define COLLAPSE_MARGIN .05
#define COLLAPSE_BALANCE .01
static bool collapse_clean(const LabVerificationLevel *l){return (l->collapse_event==LAB_COLLAPSE_LIMIT_POINT&&(l->collapse_flags&LAB_COLLAPSE_CONFIRMED))||l->collapse_event==LAB_COLLAPSE_DUCTILITY;}
static void collapse_judge(const LabRequirement *r,const LabVerificationResult *ev,LabRequirementCheck *c,bool *bounded){
 (void)r;const LabVerificationStudy *st=&ev->study;const LabNumericalEvidence *e=&ev->evidence;const size_t n=st->count;
 c->levels=(unsigned)n;c->has_value=true;c->value=st->levels[n-1].value;c->within=c->value>=c->limit;
 char text[200];*bounded=false;c->lower_bound=false;   /* why_text holds 200 bytes: every sentence below is shorter */
 if(n<3){why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_EVIDENCE_UNUSABLE,"fewer than three correlated refinement levels");c->confidence=LAB_CONFIDENCE_INDICATIVE;margins(c,r);describe_confidence(c,st,e,"fewer than three levels");return;}
 bool clean=true,censored=true,balance_ok=true,stability_ok=true,solved=true;unsigned ductility=0,limit_points=0;
 for(size_t i=0;i<n;i++){
  const LabVerificationLevel *l=st->levels+i;const bool is_clean=collapse_clean(l);clean&=is_clean;censored&=!is_clean;
  ductility+=l->collapse_event==LAB_COLLAPSE_DUCTILITY;limit_points+=l->collapse_event==LAB_COLLAPSE_LIMIT_POINT;
  if(l->collapse_balance>COLLAPSE_BALANCE)balance_ok=false;
  if(l->collapse_flags&LAB_COLLAPSE_STABILITY_UNKNOWN)stability_ok=false;
  solved&=l->converged||l->collapse_event!=LAB_COLLAPSE_NO_EVENT;   /* a path that ended by a requested criterion, or by an event it located, is a solved level */
  if(!(l->value>0))solved=false;
 }
 if(!clean&&!censored){why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_EVIDENCE_UNUSABLE,"the refinement levels disagree on what ends the path (a limit point or the plastic strain limit at some, none or an unclassified loss of stability at others)");c->confidence=LAB_CONFIDENCE_INDICATIVE;margins(c,r);describe_confidence(c,st,e,"the levels disagree on the event");return;}
 if(clean&&ductility&&limit_points){why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_EVIDENCE_UNUSABLE,"the refinement levels disagree on what ends the path: a limit point at some, the plastic strain limit at others");c->confidence=LAB_CONFIDENCE_INDICATIVE;margins(c,r);describe_confidence(c,st,e,"the levels disagree on the event");return;}
 if(!solved){why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_SOLVE_NOT_CONVERGED,"a level did not produce a usable path");c->confidence=LAB_CONFIDENCE_NOT_ASSESSED;margins(c,r);describe_confidence(c,st,e,"a level did not produce a path");return;}
 if(!balance_ok||!stability_ok){
  snprintf(text,sizeof text,"%s%s%s",!balance_ok?"the work balance of a level is above 1 %":"",!balance_ok&&!stability_ok?"; ":"",!stability_ok?"stability before the event is unknown at a level":"");
  why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_STATUS_NOT_ACCEPTED,text);c->confidence=LAB_CONFIDENCE_INDICATIVE;margins(c,r);describe_confidence(c,st,e,text);return;
 }
 /* plastic strain that localizes under refinement */
 bool localizing=false;
 if(n>=3){
  const double k1=st->levels[n-3].collapse_kappa,k2=st->levels[n-2].collapse_kappa,k3=st->levels[n-1].collapse_kappa,allowed=st->levels[n-1].collapse_limit;
  localizing=allowed>0&&k2>0&&k1>0&&k3>1.5*k2&&k2>1.5*k1&&k3*(k3/k2)>=allowed;
 }
 if(clean){
  LabEvidenceBound b=lab_evidence_bound(st,e,false,false);
  if(!b.ok){why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_EVIDENCE_UNUSABLE,b.reason);c->confidence=LAB_CONFIDENCE_INDICATIVE;margins(c,r);describe_confidence(c,st,e,b.reason);return;}
  c->has_band=true;c->band=b.band;c->optimistic=b.optimistic;c->conservative=b.conservative;*bounded=true;
  LabVerdictWhy w;c->verdict=decide(true,b.optimistic,b.conservative,c->limit,false,&w);c->why=w;
  if(c->verdict==LAB_VERDICT_MEETS&&localizing){c->verdict=LAB_VERDICT_UNDETERMINED;c->why=LAB_WHY_EVIDENCE_UNUSABLE;snprintf(c->why_text,sizeof c->why_text,"the plastic strain grows more than 1.5 times per refinement and would reach its allowable at the next level: it localizes");}
  else if(c->verdict==LAB_VERDICT_MEETS){int d=apart1(b.conservative,c->limit);snprintf(c->why_text,sizeof c->why_text,"the conservative end %.*g of the collapse load factor meets the limit %.*g",d,b.conservative,d,c->limit);}
  else if(c->verdict==LAB_VERDICT_FAILS){int d=apart1(b.optimistic,c->limit);snprintf(c->why_text,sizeof c->why_text,"even the optimistic end %.*g of the collapse load factor is below the limit %.*g",d,b.optimistic,d,c->limit);}
  else{int d=apart2(b.conservative,b.optimistic,c->limit);snprintf(c->why_text,sizeof c->why_text,"the collapse load factor band [%.*g, %.*g] crosses the limit %.*g",d,b.conservative,d,b.optimistic,d,c->limit);}
  c->confidence=LAB_CONFIDENCE_CONVERGED;margins(c,r);
  const bool good=balance_ok&&stability_ok&&!has_flag(e,LAB_VERIFY_MODEL_WARNING)&&c->verdict!=LAB_VERDICT_UNDETERMINED;
  if(good&&lab_evidence_verified(st,e))c->confidence=LAB_CONFIDENCE_VERIFIED;
  char failed[120]="";if(!good||!lab_evidence_verified(st,e))snprintf(failed,sizeof failed,"%s",has_flag(e,LAB_VERIFY_MODEL_WARNING)?"the model carries a warning":!e->criterion_met?"the convergence criterion of the study is not met":"a validity check is not passed");
  describe_confidence(c,st,e,failed);
  return;
 }
 /* censored: only a proof of how far the model stayed stable */
 c->lower_bound=true;double worst=INFINITY;size_t worst_level=0;bool bifurcation=false;
 for(size_t i=0;i<n;i++){const LabVerificationLevel *l=st->levels+i;double bound=l->value;if(bound<worst){worst=bound;worst_level=i;}bifurcation|=l->collapse_event==LAB_COLLAPSE_BIFURCATION||l->collapse_event==LAB_COLLAPSE_UNCLASSIFIED;}
 c->value=st->levels[n-1].value;c->within=c->value>=c->limit;
 if(worst>=c->limit*(1+COLLAPSE_MARGIN)&&!localizing){
  c->verdict=LAB_VERDICT_MEETS;c->why=LAB_WHY_NONE;
  int d=apart1(worst,c->limit*(1+COLLAPSE_MARGIN));snprintf(c->why_text,sizeof c->why_text,"stable and within the allowable strain up to load factor %.*g at all %zu levels, beyond the limit %.*g by more than %.0f %%: a lower bound, no band",d,worst,n,d,c->limit,100*COLLAPSE_MARGIN);
  c->confidence=LAB_CONFIDENCE_CONVERGED;
 }else{
  c->verdict=LAB_VERDICT_UNDETERMINED;c->why=bifurcation?LAB_WHY_STATUS_NOT_ACCEPTED:LAB_WHY_EVIDENCE_UNUSABLE;
  if(localizing)snprintf(c->why_text,sizeof c->why_text,"the plastic strain grows more than 1.5 times per refinement and would reach its allowable at the next level: it localizes");
  else if(bifurcation)snprintf(c->why_text,sizeof c->why_text,"the perfect-geometry path loses stability at load factor %.*g (level %zu), below the limit with its %.0f %% margin; imperfections are needed",apart1(worst,c->limit*(1+COLLAPSE_MARGIN)),worst,worst_level+1,100*COLLAPSE_MARGIN);
  else{int d=apart1(worst,c->limit*(1+COLLAPSE_MARGIN));snprintf(c->why_text,sizeof c->why_text,"level %zu stayed stable only up to load factor %.*g, below the limit %.*g with its %.0f %% margin; no limit point was found",worst_level+1,d,worst,d,c->limit,100*COLLAPSE_MARGIN);}
  c->confidence=LAB_CONFIDENCE_INDICATIVE;
 }
 margins(c,r);describe_confidence(c,st,e,c->verdict==LAB_VERDICT_MEETS?"":c->why_text);
 if(c->verdict==LAB_VERDICT_MEETS){snprintf(c->confidence_text,sizeof c->confidence_text,"CONVERGED, not VERIFIED: %zu refinement levels each stayed stable up to a load factor beyond the limit; a lower bound for the model, not a bound on the discretization error",n);}
}

/* Ignore the display name and structure padding. Everything affecting the
   refinement sequence or the measured quantity must still match. */
static bool same_verification(const LabVerificationDefinition *a,const LabVerificationDefinition *b){
 return a&&b&&a->id==b->id&&a->target==b->target&&a->source==b->source&&
    a->version==b->version&&a->domain==b->domain&&a->kind==b->kind&&a->levels==b->levels&&
    a->metric==b->metric&&a->axis==b->axis&&a->statistic==b->statistic&&
    a->initial==b->initial&&a->ratio==b->ratio&&a->duration==b->duration&&
    a->absolute_tolerance==b->absolute_tolerance&&a->relative_tolerance==b->relative_tolerance&&
    a->percentile==b->percentile&&a->x0==b->x0&&a->y0==b->y0&&a->z0==b->z0&&
    a->x1==b->x1&&a->y1==b->y1&&a->z1==b->z1;
}

static void evaluate_case(const LabProject *project,const LabRequirement *r,unsigned index,const LabRequirementSource *src,bool have,Judge *judge,LabRequirementCheck *c){
 bool upper=r->sense==LAB_REQ_AT_MOST;
 c->study=r->study[index];c->evidence=r->evidence[index];c->verdict=LAB_VERDICT_NOT_EVALUATED;c->confidence=LAB_CONFIDENCE_NOT_ASSESSED;
 LabResult limit=lab_requirement_limit(project,r,&c->limit);c->limit_ok=!limit.code;
 bool bounded=false;unsigned mismatch=0;
 do{
  if(!c->limit_ok){why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_SOURCE_MISSING,limit.message);confidence_text(c,"NOT_ASSESSED: the limit cannot be resolved");break;}
  char reason[200];
  if(!lab_requirement_study_fits(project,r,c->study,reason,sizeof reason)){why(c,LAB_VERDICT_NOT_EVALUATED,lab_structural_study(project,c->study)||lab_thermal_fem_study(project,c->study)?LAB_WHY_EVIDENCE_INCOMPATIBLE:LAB_WHY_SOURCE_MISSING,reason);confidence_text(c,"NOT_ASSESSED: the study no longer produces this quantity");break;}
  LabResult check=lab_requirement_check_evidence(project,r,index);
  if(check.code){why(c,LAB_VERDICT_NOT_EVALUATED,check.code==LAB_REFERENCE_MISSING?LAB_WHY_SOURCE_MISSING:LAB_WHY_EVIDENCE_INCOMPATIBLE,check.message);confidence_text(c,"NOT_ASSESSED: the linked verification study cannot be used");break;}
  if(r->quantity==LAB_REQ_STRESS&&r->qualifier==LAB_REQ_STRESS_LINEARIZED){why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_SOURCE_UNAVAILABLE,"a linearized stress needs the local zone pipeline (structural.submodel.scl); the core has no source for it and does not substitute another stress");confidence_text(c,"NOT_ASSESSED: no source");break;}
  if(!have||(!src->result&&!src->evidence&&!src->thermal)){why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_NO_RESULT,"nothing has been solved for this case yet");confidence_text(c,"NOT_ASSESSED: no result");break;}
  /* the result must belong to the definition being judged */
  const LabVerificationResult *ev=src->evidence;
  if(ev&&(ev->id!=c->evidence||ev->study.target!=c->study)){why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_EVIDENCE_INCOMPATIBLE,"the evidence supplied is not the linked verification study");confidence_text(c,"NOT_ASSESSED: wrong evidence");break;}
  if(r->quantity!=LAB_REQ_MASS&&!result_is_current(judge,src,c)){c->stale=true;why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_STALE,"the result was computed on other inputs than the ones judged (geometry, material, supports, loads, idealization or the settings of this study changed); solve again");confidence_text(c,"NOT_ASSESSED: stale result");break;}
  const LabStructuralStudy *member=lab_structural_study(project,c->study);
  mismatch=member&&member->idealization==LAB_IDEAL_BEAM?
      lab_beam_section_warning(project,lab_dependency_cad(lab_dependency_book_judged(judge)),c->study):0;
  if(mismatch){
   why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_EVIDENCE_INCOMPATIBLE,lab_fem_warning(mismatch));
   confidence_text(c,"NOT_ASSESSED: unverified beam idealization");break;
  }
  /* the model hash leaves the verification studies out (they do not change a solve), so the evidence compares its own study record: edited since the run, the levels it holds answer another question */
  if(ev){const LabVerificationDefinition *then=ev->definition?lab_verification_study(lab_project(ev->definition),c->evidence):NULL,*now=lab_verification_study(project,c->evidence);
   if(!same_verification(then,now)){c->stale=true;why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_STALE,"the verification study was edited after this evidence was computed; run it again");confidence_text(c,"NOT_ASSESSED: stale evidence");break;}}
  bool magnitude=r->quantity==LAB_REQ_DISPLACEMENT||(r->quantity==LAB_REQ_STRESS&&r->qualifier==LAB_REQ_STRESS_NOMINAL);
  if(r->quantity==LAB_REQ_COLLAPSE_FACTOR&&ev&&ev->study.count>=1){collapse_judge(r,ev,c,&bounded);break;}
  if(ev&&ev->study.count>=1){
   const LabVerificationStudy *st=&ev->study;const LabNumericalEvidence *e=&ev->evidence;
   c->levels=(unsigned)st->count;c->has_value=true;c->value=magnitude?fabs(st->levels[st->count-1].value):st->levels[st->count-1].value;
   c->within=meets(c->value,c->limit,upper);
   for(size_t i=0;i<st->count;i++){   /* sign: a quantity that crosses zero between levels, or a factor that is not positive, has no magnitude to bound */
    double v=st->levels[i].value,w=st->levels[st->count-1].value;
    if((r->quantity==LAB_REQ_BUCKLING_FACTOR||r->quantity==LAB_REQ_FREQUENCY||r->quantity==LAB_REQ_TEMPERATURE_MAX)?!(v>0):(v*w<0)){
     why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_SIGN_CHANGE,r->quantity==LAB_REQ_BUCKLING_FACTOR?"a level has a non-positive buckling factor (reversed load)":"the quantity changes sign between refinement levels");
     c->confidence=LAB_CONFIDENCE_INDICATIVE;describe_confidence(c,st,e,"the sign is not stable across the levels");margins(c,r);goto finish;
    }
   }
   LabGateKind kind=r->quantity==LAB_REQ_STRESS?LAB_GATE_STRESS:requirement_metric_is_eigen(r)?LAB_GATE_MODE:LAB_GATE_NUMERIC;
   LabEvidenceGate g=lab_evidence_gate(st,e,kind,c->limit,upper,magnitude);
   if(e->trend==LAB_TREND_DIVERGING&&!g.has_band&&st->count>=3&&kind!=LAB_GATE_STRESS){
    /* A ladder whose changes grow is not converging yet: say by how much, and the usual cause when the study is a solid of linear tetrahedra. The L bracket of the
       demo (8 mm thick, 2 kN at the end of its arm) reads 0.43, 0.46, 1.10 mm with T4 at 20, 10, 5 mm (one, one, two elements through the thickness) and 7.10, 7.19,
       7.26 mm with T10: no singularity (a face load on a face), the T4 elements lock in bending (docs/NUMERICAL_VERIFICATION.md, "A ladder whose changes grow"). */
    LabFormatKind fk=lab_requirement_format_kind(r->quantity);LabFormatted d1,d2;
    lab_format_value(fk,e->absolute_change[st->count-2],-1,&d1);lab_format_value(fk,e->absolute_change[st->count-1],-1,&d2);
    const LabStructuralStudy *solid=lab_structural_study(project,c->study);bool t4=solid&&solid->idealization==0&&solid->element_order!=2;
    snprintf(g.reason,sizeof g.reason,"refinement sequence diverges: its changes grow (%.16s, then %.16s)%s",d1.text,d2.text,
             t4?"; linear T4 tetrahedra are far too stiff in bending until several span the thickness: use T10 or finer levels":", the levels are not converging yet");
   }
   bool all_solved=true;for(size_t i=0;i<st->count;i++)all_solved=all_solved&&st->levels[i].converged&&st->levels[i].residual<=st->levels[i].solver_tolerance;
   c->verdict=g.verdict;c->why=g.why;snprintf(c->why_text,sizeof c->why_text,"%s",g.reason);
   if(g.has_band){c->has_band=true;c->band=g.band;c->optimistic=g.optimistic;c->conservative=g.conservative;}
   margins(c,r);
   bounded=g.has_band&&g.accepted;
   if(!g.has_band){
    /* no bound: the value is known, its error is not */
    c->confidence=all_solved?LAB_CONFIDENCE_INDICATIVE:LAB_CONFIDENCE_NOT_ASSESSED;
    if(!all_solved){c->why=LAB_WHY_SOLVE_NOT_CONVERGED;}
    describe_confidence(c,st,e,g.reason);
   }else if(!g.accepted){
    /* a band exists but belongs to a quantity whose identity (a stress that is a singularity, a mode that is not tracked) is not established: it can still prove a violation, never a pass */
    c->confidence=all_solved?LAB_CONFIDENCE_INDICATIVE:LAB_CONFIDENCE_NOT_ASSESSED;describe_confidence(c,st,e,g.reason);
   }else{
    c->confidence=LAB_CONFIDENCE_CONVERGED;
    bool balance_ok=!has_flag(e,LAB_VERIFY_BALANCE_UNMEASURED)&&!has_flag(e,LAB_VERIFY_MODEL_WARNING);
    char failed[200]="";
    if(lab_evidence_verified(st,e)&&balance_ok&&!g.hotspot_bounded)c->confidence=LAB_CONFIDENCE_VERIFIED;
    else{
     size_t n=0;
     if(g.hotspot_bounded)n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sthe stress is HOTSPOT_SENSITIVE and bounded by its geometric tail only",n?"; ":"");
     if(!e->criterion_met)n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sthe convergence criterion of the study is not met",n?"; ":"");
     if(has_flag(e,LAB_VERIFY_MODEL_WARNING))n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sthe model carries a warning",n?"; ":"");
     if(has_flag(e,LAB_VERIFY_BALANCE_UNMEASURED))n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sthe balance was not measured",n?"; ":"");
     if(has_flag(e,LAB_VERIFY_BALANCE_FAILED))n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sa balance check failed",n?"; ":"");
     if(has_flag(e,LAB_VERIFY_UNSTABLE_EQUILIBRIUM|LAB_VERIFY_PATH_INCOMPLETE|LAB_VERIFY_PARTIAL_PATH))n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sthe load path is incomplete or unstable",n?"; ":"");
     if(e->confidence<LAB_NUM_GOOD)n+=(size_t)snprintf(failed+n,sizeof failed-n,"%sthe numerical confidence is %s, below GOOD",n?"; ":"",lab_numerical_confidence_name(e->confidence));
    }
    describe_confidence(c,st,e,failed);
   }
  }else if(r->quantity==LAB_REQ_MASS){
   why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_NO_RESULT,"mass is evaluated from the definition");   /* not reached: mass is handled before the loop */
  }else{
   double v;LabVerdictWhy reason_code;
   if(!single_value(r,src,&v,&reason_code,reason,sizeof reason)){
    why(c,LAB_VERDICT_NOT_EVALUATED,reason_code,reason);confidence_text(c,"NOT_ASSESSED: no value");break;
   }
   c->has_value=true;c->value=v;c->levels=1;c->within=meets(v,c->limit,upper);
   const LabStructuralStudy *single=lab_structural_study(project,c->study);
   if(r->quantity==LAB_REQ_FREQUENCY&&single&&!single->idealization)
    why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_NO_EVIDENCE,"frequency only. Solid modes cannot be tracked across refinements");
   else why(c,LAB_VERDICT_UNDETERMINED,LAB_WHY_NO_EVIDENCE,"one solve: the numerical (discretization) error is unknown, so the value is neither a pass nor a failure; link and run a refinement study");
   c->confidence=LAB_CONFIDENCE_INDICATIVE;describe_confidence(c,NULL,NULL,NULL);margins(c,r);
  }
 }while(0);
finish:
 lab_requirement_scope(project,r,c->study,bounded,c->lower_bound,&c->scope);
 lab_idealization_note_section(&c->scope.idealization,mismatch);
 title(c,r);
}

static void mass_case(const LabProject *project,const LabRequirement *r,LabRequirementCheck *c){
 bool upper=r->sense==LAB_REQ_AT_MOST;c->verdict=LAB_VERDICT_NOT_EVALUATED;c->confidence=LAB_CONFIDENCE_NOT_ASSESSED;
 LabResult limit=lab_requirement_limit(project,r,&c->limit);c->limit_ok=!limit.code;
 LabCadCache *cache=lab_cad_cache_create();LabDefinitionMass mass;
 LabResult m=cache?lab_definition_mass(project,cache,r->target,&mass):lab_result(LAB_OOM,0,"CAD cache allocation failed");
 lab_cad_cache_destroy(cache);
 if(m.code){why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_SOURCE_MISSING,m.message);confidence_text(c,"NOT_ASSESSED: the mass cannot be computed from the definition");}
 else if(!c->limit_ok){why(c,LAB_VERDICT_NOT_EVALUATED,LAB_WHY_SOURCE_MISSING,limit.message);confidence_text(c,"NOT_ASSESSED: the limit cannot be resolved");}
 else{
  /* exact by construction: the volume of an extruded or revolved profile is analytic and the density is declared, so the band is the numerical tolerance of the kernel, with no study */
  c->has_value=true;c->value=mass.mass;c->has_band=true;c->band=mass.tolerance;c->optimistic=upper?c->value-c->band:c->value+c->band;c->conservative=upper?c->value+c->band:c->value-c->band;c->levels=0;
  c->within=meets(c->value,c->limit,upper);
  LabVerdictWhy w;c->verdict=decide(true,c->optimistic,c->conservative,c->limit,upper,&w);c->why=w;
  snprintf(c->why_text,sizeof c->why_text,"%s",c->verdict==LAB_VERDICT_MEETS?"the conservative end meets the limit":c->verdict==LAB_VERDICT_FAILS?"even the optimistic end violates the limit":"the band of the kernel tolerance crosses the limit");
  c->confidence=LAB_CONFIDENCE_VERIFIED;confidence_text(c,"VERIFIED: the mass is computed from the definition (analytic volume of the evaluated solids times the declared density), exact to the kernel tolerance; no solve is involved");
  margins(c,r);
 }
 lab_requirement_scope(project,r,0,true,false,&c->scope);title(c,r);
}

static LabResult evaluate_with(Judge *judge,const LabRequirement *r,const LabProject *project,LabRequirementLookup lookup,void *user,LabRequirementOutcome *out){
 memset(out,0,sizeof *out);out->requirement=r->id;out->verdict=LAB_VERDICT_NOT_EVALUATED;out->confidence=LAB_CONFIDENCE_VERIFIED;
 if(r->quantity==LAB_REQ_MASS){out->count=1;mass_case(project,r,out->cases);}
 else for(unsigned i=0;i<r->count&&i<LAB_REQUIREMENT_CASES;i++){
  LabRequirementSource src={0};bool have=lookup&&lookup(user,r->study[i],r->evidence[i],&src);
  evaluate_case(project,r,i,&src,have,judge,out->cases+i);out->count++;
 }
 unsigned failing=0,meeting=0,none=0;bool first=true;
 for(unsigned i=0;i<out->count;i++){
  const LabRequirementCheck *c=out->cases+i;
  failing+=c->verdict==LAB_VERDICT_FAILS;meeting+=c->verdict==LAB_VERDICT_MEETS;none+=c->verdict==LAB_VERDICT_NOT_EVALUATED;
  if(c->confidence<out->confidence)out->confidence=c->confidence;
  if(c->margin_ok){
   out->margin_ok=true;out->margin_difference=c->margin_difference;
   if(first||c->margin_low<out->margin_low)out->margin_low=c->margin_low;
   first=false;
  }
 }
 if(!out->count){out->verdict=LAB_VERDICT_NOT_EVALUATED;out->confidence=LAB_CONFIDENCE_NOT_ASSESSED;}
 else out->verdict=failing?LAB_VERDICT_FAILS:meeting==out->count?LAB_VERDICT_MEETS:none==out->count?LAB_VERDICT_NOT_EVALUATED:LAB_VERDICT_UNDETERMINED;
 /* the case that decides: the failing one with the least margin, otherwise the first that is not met */
 unsigned governing=0;double worst=INFINITY;bool picked=false;
 for(unsigned i=0;i<out->count;i++){
  const LabRequirementCheck *c=out->cases+i;
  bool candidate=out->verdict==LAB_VERDICT_FAILS?c->verdict==LAB_VERDICT_FAILS:out->verdict==LAB_VERDICT_MEETS?true:c->verdict!=LAB_VERDICT_MEETS;
  double s=c->margin_ok?(c->margin_difference?1+c->margin_low/(c->limit>0?c->limit:1):c->margin_low):INFINITY;
  if(candidate&&(!picked||s<worst)){worst=s;governing=i;picked=true;}
 }
 out->governing=governing;
 if(out->count){
  const LabRequirementCheck *g=out->cases+governing;
  if(out->count==1||out->verdict==LAB_VERDICT_NOT_EVALUATED)snprintf(out->title,sizeof out->title,"%s",g->title);
  else{
   snprintf(out->title,sizeof out->title,"%.440s - %u of %u listed cases",g->title,out->verdict==LAB_VERDICT_MEETS?out->count:out->verdict==LAB_VERDICT_FAILS?failing:out->count-meeting,out->count);
  }
 }
 return lab_result(LAB_OK,r->id,"requirement evaluated");
}
LabResult lab_requirement_evaluate(const LabProject *project,const LabRequirement *r,LabRequirementLookup lookup,void *user,LabRequirementOutcome *out){
 if(!project||!r||!out)return lab_result(LAB_INVALID,0,"invalid evaluation request");
 Judge *judge=lab_dependency_book_create(project);if(!judge)return lab_result(LAB_OOM,r->id,"dependency context");
 LabResult result=evaluate_with(judge,r,project,lookup,user,out);lab_dependency_book_destroy(judge);return result;
}

LabResult lab_requirements_evaluate_all(const LabProject *project,LabRequirementLookup lookup,void *user,LabRequirementOutcome *outcomes,size_t capacity,LabAttention *attention){
 if(!project||!outcomes||!attention||capacity<project->requirements_count)return lab_result(LAB_INVALID,0,"invalid evaluation request");
 memset(attention,0,sizeof *attention);
 Judge *judge=lab_dependency_book_create(project);if(!judge)return lab_result(LAB_OOM,0,"dependency context");
 size_t n=project->requirements_count;double sev[LAB_REQUIREMENT_LIMIT];size_t fail[LAB_REQUIREMENT_LIMIT],und[LAB_REQUIREMENT_LIMIT];size_t nf=0,nu=0;
 for(size_t i=0;i<n;i++){
  const LabRequirement *r=project->requirements+i;LabResult e=evaluate_with(judge,r,project,lookup,user,outcomes+i);if(e.code){lab_dependency_book_destroy(judge);return e;}
  const LabRequirementOutcome *o=outcomes+i;
  double limit=o->count?o->cases[o->governing].limit:0;
  sev[i]=o->margin_ok?(o->margin_difference?1+o->margin_low/(limit>0?limit:1):o->margin_low):INFINITY;
  switch(o->verdict){case LAB_VERDICT_FAILS:attention->failing++;fail[nf++]=i;break;case LAB_VERDICT_UNDETERMINED:attention->undetermined++;und[nu++]=i;break;case LAB_VERDICT_MEETS:attention->meeting++;break;default:attention->not_evaluated++;}
 }
 /* worst first: the smaller the (low) margin the worse; ties keep the order of the project */
 for(size_t a=1;a<nf;a++){size_t v=fail[a],b=a;while(b&&sev[fail[b-1]]>sev[v]){fail[b]=fail[b-1];b--;}fail[b]=v;}
 for(size_t a=1;a<nu;a++){size_t v=und[a],b=a;while(b&&sev[und[b-1]]>sev[v]){und[b]=und[b-1];b--;}und[b]=v;}
 for(size_t i=0;i<nf;i++)attention->order[attention->attention++]=fail[i];
 for(size_t i=0;i<nu;i++)attention->order[attention->attention++]=und[i];
 lab_dependency_book_destroy(judge);
 return lab_result(LAB_OK,0,"requirements evaluated");
}
