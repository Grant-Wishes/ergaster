#include "lab/idealization.h"
#include "lab/reduced_structural.h"
#include "lab/format.h"
#include "internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Phase 24D-D. See include/lab/idealization.h. */
const char *lab_idealization_kind_name(unsigned kind){static const char *n[]={"solid","beam","shell"};return kind<LAB_IDEAL_KINDS?n[kind]:"unknown";}
const char *lab_idealization_rule_name(unsigned rule){static const char *n[]={"none","user","slender","compact","buckling"};return rule<LAB_IDEAL_RULES?n[rule]:"unknown";}
static LabResult res(LabCode code,LabId id,const char *message){return lab_result(code,id,message);}
static void length_text(double metres,char out[48]){LabFormatted f;lab_format_value(LAB_FQ_LENGTH,metres,-1,&f);snprintf(out,48,"%s",f.text);}
static void ratio_text(double ratio,char out[24]){snprintf(out,24,"%.3g",ratio);}

/* the longest dimension of the bounding box of the Part and the largest of the other two */
static bool measure_part(const LabProject *p,LabCadCache *cad,LabId part,double *length,double *cross){
 if(!cad||!part||lab_cad_update(cad,p).code==LAB_OOM)return false;
 LabMeasurements m;if(lab_cad_measure(cad,part,&m).code||!m.bodies)return false;
 double d[3]={m.maximum.x-m.minimum.x,m.maximum.y-m.minimum.y,m.maximum.z-m.minimum.z};
 unsigned axis=0;for(unsigned i=1;i<3;i++)if(d[i]>d[axis])axis=i;
 *length=d[axis];*cross=fmax(d[(axis+1)%3],d[(axis+2)%3]);return *length>0&&*cross>0;
}
static double param_or(const LabProject *p,LabId parameter,double literal){if(parameter){LabQuantity q;if(!lab_parameter_value(p,parameter,&q).code)return q.value;}return literal;}

LabResult lab_idealization_advice(const LabProject *p,LabCadCache *cad,LabId part,unsigned study_type,LabIdealizationAdvice *out){
 if(!p||!out)return res(LAB_INVALID,0,"invalid idealization request");
 memset(out,0,sizeof *out);out->suggested=LAB_IDEAL_SOLID;out->rule=LAB_IDEAL_RULE_NONE;
 out->measured=measure_part(p,cad,part,&out->length,&out->cross);
 if(out->measured)out->ratio=out->length/out->cross;
 char l[48],c[48],r[24];
 if(out->measured){length_text(out->length,l);length_text(out->cross,c);ratio_text(out->ratio,r);}
 if(study_type==3){out->suggested=LAB_IDEAL_BEAM;out->rule=LAB_IDEAL_RULE_BUCKLING;
  const char *base="Beam: a linear buckling question of a prismatic member is a beam (Euler) problem.";
  if(!out->measured)snprintf(out->text,sizeof out->text,"%s",base);
  else if(out->ratio<LAB_IDEAL_SLENDER_RATIO)snprintf(out->text,sizeof out->text,"%s This member is stocky (%s times longer than its cross-section, below %g): a beam will not show local buckling of its walls.",base,r,LAB_IDEAL_SLENDER_RATIO);
  else snprintf(out->text,sizeof out->text,"%s This member is %s times longer than its cross-section (length %s, cross-section %s).",base,r,l,c);
  return res(LAB_OK,part,"idealization advice");
 }
 if(!out->measured){snprintf(out->text,sizeof out->text,"Solid: the part has no length to measure, so no rule applies.");return res(LAB_OK,part,"idealization advice");}
 if(out->ratio>LAB_IDEAL_SLENDER_RATIO){out->suggested=LAB_IDEAL_BEAM;out->rule=LAB_IDEAL_RULE_SLENDER;
  snprintf(out->text,sizeof out->text,"Beam: the member is %s times longer than its cross-section (length %s, cross-section %s); above %g a solid mesh fine enough for the thinnest dimension is not what a first answer needs and often does not converge.",r,l,c,LAB_IDEAL_SLENDER_RATIO);
 }else{out->suggested=LAB_IDEAL_SOLID;out->rule=LAB_IDEAL_RULE_COMPACT;
  snprintf(out->text,sizeof out->text,"Solid: the member is %s times longer than its cross-section (length %s, cross-section %s), not above %g.",r,l,c,LAB_IDEAL_SLENDER_RATIO);
 }
 return res(LAB_OK,part,"idealization advice");
}

unsigned lab_beam_section_warning(const LabProject *p,const LabCadCache *cad,LabId study){
 const LabStructuralStudy *s=lab_structural_study(p,study);
 if(!s||s->idealization!=LAB_IDEAL_BEAM)return 0;
 for(size_t i=0;i<lab_structural_idealization_count(p);i++){
  const LabStructuralIdealization *a=lab_structural_idealization_at(p,i);
  const LabStructuralRegion *r=lab_structural_region(p,a->region);
  const LabStructuralSection *sec=lab_structural_section(p,a->section);
  if(!r||r->study!=study||!sec)continue;
  unsigned warning=sec->family?LAB_FEM_SECTION_MISMATCH:LAB_FEM_RECTANGLE_ASSUMED;
  LabMeasurements m={0};LabResult measured=lab_cad_measure(cad,r->part,&m);
  if(measured.code==LAB_NOT_FOUND&&!m.bodies)continue; /* independent member with no solid */
  if(measured.code||m.bodies!=1||!(m.volume>0))return warning;
  double box=(m.maximum.x-m.minimum.x)*(m.maximum.y-m.minimum.y)*(m.maximum.z-m.minimum.z);
  if(!sec->family&&(!(box>0)||fabs(m.volume-box)>1e-8*box))return warning;
  LabSectionProperties props;LabQuantity length={.value=a->length};
  if(a->length_parameter&&lab_parameter_value(p,a->length_parameter,&length).code)return warning;
  if(lab_structural_section_evaluate(p,a->section,&props,NULL).code||
     fabs(props.area*length.value-m.volume)>1e-8*m.volume)return warning;
 }
 return 0;
}

void lab_idealization_note_section(LabIdealizationReport *out,unsigned warning){
 if(!warning)return;
 size_t n=strlen(out->warning);out->in_range=false;
 snprintf(out->warning+n,sizeof out->warning-n,"%s%s",n?" ":"",lab_fem_warning(warning));
}

LabResult lab_idealization_report(const LabProject *p,LabCadCache *cad,LabId study,LabIdealizationReport *out){
 if(!p||!out)return res(LAB_INVALID,0,"invalid idealization request");
 memset(out,0,sizeof *out);out->in_range=true;
 const LabStructuralStudy *s=lab_structural_study(p,study);if(!s)return res(LAB_NOT_FOUND,study,"study not found");
 out->present=true;out->kind=s->idealization<LAB_IDEAL_KINDS?(LabIdealizationKind)s->idealization:LAB_IDEAL_SOLID;out->rule=s->idealization_rule<LAB_IDEAL_RULES?(LabIdealizationRule)s->idealization_rule:LAB_IDEAL_RULE_NONE;
 /* the member, from what the study states (a beam or a shell holds the length and the section) or, for a solid, from the geometry */
 double thin=0,smallest=0;LabId part=0;
 for(size_t i=0;i<lab_structural_region_count(p);i++){
  const LabStructuralRegion *r=lab_structural_region_at(p,i);if(r->study!=study)continue;
  if(!part)part=r->part;
  for(size_t k=0;k<lab_structural_idealization_count(p);k++){
   const LabStructuralIdealization *d=lab_structural_idealization_at(p,k);if(d->region!=r->id)continue;
   const LabStructuralSection *sec=lab_structural_section(p,d->section);if(!sec)continue;
   double length=param_or(p,d->length_parameter,d->length),width=param_or(p,sec->width_parameter,sec->width),height=param_or(p,sec->height_parameter,sec->height);
   double web=param_or(p,sec->web_parameter,sec->web),flange=param_or(p,sec->flange_parameter,sec->flange);
   if(length>0&&width>0&&height>0){out->measured=true;out->length=length;out->cross=fmax(width,height);out->ratio=length/out->cross;smallest=fmin(width,height);
    double wall=web>0&&flange>0?fmin(web,flange):fmax(web,flange);if(wall>0)thin=wall/smallest;}
   break;
  }
  if(out->measured)break;
 }
 if(!out->measured&&cad)out->measured=measure_part(p,cad,part,&out->length,&out->cross),out->ratio=out->measured?out->length/out->cross:0;
 char l[48]="",c[48]="",r[24]="";
 if(out->measured){length_text(out->length,l);length_text(out->cross,c);ratio_text(out->ratio,r);}
 char why[160]="";
 switch(out->rule){
  case LAB_IDEAL_RULE_SLENDER:snprintf(why,sizeof why,"chosen by the rule: the member is more than %g times longer than its cross-section",LAB_IDEAL_SLENDER_RATIO);break;
  case LAB_IDEAL_RULE_COMPACT:snprintf(why,sizeof why,"chosen by the rule: the member is not more than %g times longer than its cross-section",LAB_IDEAL_SLENDER_RATIO);break;
  case LAB_IDEAL_RULE_BUCKLING:snprintf(why,sizeof why,"chosen by the rule: a linear buckling question of a prismatic member is a beam problem");break;
  case LAB_IDEAL_RULE_USER:snprintf(why,sizeof why,"set explicitly, not by the rule");break;
  default:snprintf(why,sizeof why,"no rule recorded (chosen by whoever built the study)");break;
 }
 const char *kind=lab_idealization_kind_name(out->kind);
 if(out->measured)snprintf(out->text,sizeof out->text,"%c%s idealization, %s. The member is %s times longer than its cross-section (length %s, cross-section %s).",(char)(kind[0]-32),kind+1,why,r,l,c);
 else snprintf(out->text,sizeof out->text,"%c%s idealization, %s.",(char)(kind[0]-32),kind+1,why);
 /* the range where the choice is valid */
 if(out->kind==LAB_IDEAL_BEAM&&out->measured&&out->ratio<LAB_IDEAL_SLENDER_RATIO){
  out->in_range=false;
  snprintf(out->warning,sizeof out->warning,"Outside the range of the beam idealization: the member is only %s times longer than its cross-section (length %s, cross-section %s) and a beam is valid above %g. %sShear deformation and the local behaviour near supports and loads, which a beam cannot show, are not negligible: the result can differ from a solid or shell model by more than its discretization error.",r,l,c,LAB_IDEAL_SLENDER_RATIO,out->ratio<3?"The member is stocky, not a beam at all. ":"");
 }else if(out->kind==LAB_IDEAL_SHELL&&thin>LAB_IDEAL_THIN_RATIO){
  out->in_range=false;
  snprintf(out->warning,sizeof out->warning,"Outside the range of the shell idealization: the walls are %.3g%% of the smallest dimension of the section and a shell is valid up to %g%%. Through-thickness shear and the variation of the stress across the wall are not represented.",100*thin,100*LAB_IDEAL_THIN_RATIO);
 }else if(out->kind==LAB_IDEAL_SOLID&&out->measured&&out->ratio>LAB_IDEAL_SLENDER_RATIO){
  out->advisory=true;
  snprintf(out->warning,sizeof out->warning,"The member is %s times longer than its cross-section (length %s, cross-section %s): the rule would use a beam. A solid mesh fine enough for its thinnest dimension is very large and may not converge.",r,l,c);
 }
 if(cad&&out->kind==LAB_IDEAL_BEAM){
  LabResult update=lab_cad_update(cad,p);
  unsigned bit=lab_beam_section_warning(p,update.code==LAB_OOM?NULL:cad,study);
  lab_idealization_note_section(out,bit);
 }
 return res(LAB_OK,study,"idealization report");
}
