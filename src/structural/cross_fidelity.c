#include "lab/cross_fidelity.h"
#include "lab/structural_metrics.h"
#include "lab/mode_tracking.h"
#include "reduced_internal.h"
#include "internal.h"
#include "compensated.h"
#include <math.h>
#include <string.h>
typedef struct {bool valid;double area,cy,cz,iyy,izz,length,thickness,size,minimum;unsigned family;} Section;
const char *lab_fidelity_class_name(LabFidelityClass v){
 static const char *n[]={"AGREEMENT","DISCRETIZATION_DIFFERENCE","EXPECTED_MODEL_DIFFERENCE","IDEALIZATION_MISMATCH","UNEXPLAINED","NOT_APPLICABLE","EXPECTED_OPEN_SECTION_BEAM_LIMITATION"};return (unsigned)v<7?n[v]:"INVALID";
}
static const LabStructuralRegion *first_region(const LabProject *p,LabId study){for(size_t i=0;i<lab_structural_region_count(p);i++){const LabStructuralRegion *r=lab_structural_region_at(p,i);if(r->study==study)return r;}return NULL;}
/* The comparison assumes a prismatic member along global x; anything else is not claimed. */
static bool along_x(const LabVec3 f){return fabs(fabs(f.x)-1)<1e-9;}
static Section beam_section(const LabStructuralResult *r){
 Section s={0};if(!r->reduced||!r->definition)return s;const LabProject *p=lab_project(r->definition);const LabStructuralRegion *region=first_region(p,r->study);if(!region)return s;
 const LabStructuralIdealization *d=lab_region_idealization(p,region->id);LabSectionProperties props;double dims[4],length;LabVec3 f[3];
 if(!d||lab_structural_section_evaluate(p,d->section,&props,dims).code||lab_idealization_length(p,d,&length).code||lab_element_frame((LabVec3){d->ax,d->ay,d->az},(LabVec3){d->yx,d->yy,d->yz},f).code||!along_x(f[0]))return s;
 const LabVec3 *nodes=r->reduced->mesh.nodes;LabVec3 c={0};for(size_t i=0;i<r->reduced->mesh.node_count;i++)c=lab_add(c,lab_mul(nodes[i],1.0/r->reduced->mesh.node_count));
 s=(Section){.valid=true,.area=props.area,.cy=c.y,.cz=c.z,.iyy=props.iy*f[2].z*f[2].z+props.iz*f[1].z*f[1].z,.izz=props.iy*f[2].y*f[2].y+props.iz*f[1].y*f[1].y,.length=length,.thickness=fmax(dims[2],dims[3]),.size=fmax(dims[0],dims[1]),.minimum=fmin(dims[0],dims[1]),.family=lab_structural_section(p,d->section)->family};
 if(s.family==0)s.thickness=dims[1];
 return s;
}
/* Thin-wall integral over the actual shell mesh: exact segment second moment plus the thickness term. */
static Section shell_section(const LabStructuralResult *r){
 Section s={0};if(!r->reduced||r->reduced->mesh.representation!=2||!r->definition)return s;const LabReducedMesh *m=&r->reduced->mesh;
 double xmin=INFINITY,xmax=-INFINITY,area=0,sy=0,sz=0,yy=0,zz=0,tmax=0,ymin=INFINITY,ymax=-INFINITY,zmin=INFINITY,zmax=-INFINITY;
 for(size_t i=0;i<m->node_count;i++){xmin=fmin(xmin,m->nodes[i].x);xmax=fmax(xmax,m->nodes[i].x);ymin=fmin(ymin,m->nodes[i].y);ymax=fmax(ymax,m->nodes[i].y);zmin=fmin(zmin,m->nodes[i].z);zmax=fmax(zmax,m->nodes[i].z);}
 double L=xmax-xmin;if(!(L>0))return s;
 for(size_t i=0;i<m->element_count;i++){
  const LabReducedElement *e=m->elements+i;LabVec3 n0=lab_reduced_point(m,e,0),n1=lab_reduced_point(m,e,1),n3=lab_reduced_point(m,e,3);
  if(!along_x(e->frame[0]))return s;
  double a=sqrt(lab_dot(lab_sub(n1,n0),lab_sub(n1,n0))),b=sqrt(lab_dot(lab_sub(n3,n0),lab_sub(n3,n0))),t=e->thickness,w=a/L;tmax=fmax(tmax,t);
  area+=w*t*b;sy+=w*t*b*.5*(n0.y+n3.y);sz+=w*t*b*.5*(n0.z+n3.z);
  yy+=w*(t*b*(n0.y*n0.y+n0.y*n3.y+n3.y*n3.y)/3+t*t*t*b*e->frame[2].y*e->frame[2].y/12);
  zz+=w*(t*b*(n0.z*n0.z+n0.z*n3.z+n3.z*n3.z)/3+t*t*t*b*e->frame[2].z*e->frame[2].z/12);
 }
 s.valid=true;s.area=area;s.cy=sy/area;s.cz=sz/area;s.iyy=zz-area*s.cz*s.cz;s.izz=yy-area*s.cy*s.cy;s.length=L;s.thickness=tmax;s.size=fmax(ymax-ymin,zmax-zmin);s.minimum=fmin(ymax-ymin,zmax-zmin);return s;
}
/* Exact for the straight-edged tetrahedra: integral of z^2 over a tet = V/20 (sum z^2 + (sum z)^2). */
static Section solid_section(const LabStructuralResult *r){
 Section s={0};if(r->reduced||!r->mesh.element_count)return s;const LabFemMesh *m=&r->mesh;
 double xmin=INFINITY,xmax=-INFINITY,ymin=INFINITY,ymax=-INFINITY,zmin=INFINITY,zmax=-INFINITY;
 for(size_t i=0;i<m->node_count;i++){xmin=fmin(xmin,m->nodes[i].x);xmax=fmax(xmax,m->nodes[i].x);ymin=fmin(ymin,m->nodes[i].y);ymax=fmax(ymax,m->nodes[i].y);zmin=fmin(zmin,m->nodes[i].z);zmax=fmax(zmax,m->nodes[i].z);}
 double L=xmax-xmin,volume=0,sy=0,sz=0,yy=0,zz=0;if(!(L>0))return s;
 for(size_t i=0;i<m->element_count;i++){
  const LabFemTet *t=m->elements+i;double y[4],z[4],sumy=0,sumz=0,qy=0,qz=0;
  for(unsigned a=0;a<4;a++){y[a]=m->nodes[t->node[a]].y;z[a]=m->nodes[t->node[a]].z;sumy+=y[a];sumz+=z[a];qy+=y[a]*y[a];qz+=z[a]*z[a];}
  volume+=t->volume;sy+=t->volume*sumy/4;sz+=t->volume*sumz/4;yy+=t->volume/20*(qy+sumy*sumy);zz+=t->volume/20*(qz+sumz*sumz);
 }
 double area=volume/L;s.valid=true;s.area=area;s.cy=sy/volume;s.cz=sz/volume;s.iyy=(zz/L)-area*s.cz*s.cz;s.izz=(yy/L)-area*s.cy*s.cy;s.length=L;s.size=fmax(ymax-ymin,zmax-zmin);return s;
}
/* The declared section: the exact sharp-corner record (what Beam and T10 represent) and the thin-wall idealization evaluated ANALYTICALLY on the
   wall midlines (what the shell mesh must reproduce). Their difference is a known, deterministic idealization difference (junction overlap,
   lever arm to the flange midline), so it is an allowance computed from the geometry, not a percentage chosen to make a comparison pass. */
typedef struct {
 bool valid;LabSectionProperties props;double dims[4],length,young,poisson,density;LabVec3 f[3];unsigned family;
 Section exact,ideal;double scy,scz; /* global shear-centre position (open sections) */
} Declared;
static Declared declared(const LabStructuralResult *r){
 Declared d={0};if(!r||!r->definition)return d;
 const LabProject *p=lab_project(r->definition);const LabStructuralRegion *region=first_region(p,r->study);if(!region)return d;
 const LabStructuralIdealization *id=lab_region_idealization(p,region->id);const LabStructuralMaterial *mat=lab_structural_material(p,region->material);if(!id||!mat)return d;
 if(lab_structural_section_evaluate(p,id->section,&d.props,d.dims).code||lab_idealization_length(p,id,&d.length).code||lab_element_frame((LabVec3){id->ax,id->ay,id->az},(LabVec3){id->yx,id->yy,id->yz},d.f).code||!along_x(d.f[0]))return d;
 d.family=lab_structural_section(p,id->section)->family;d.young=mat->young;d.poisson=mat->poisson;d.density=lab_material(p,mat->material)->density;
 LabVec3 origin={id->ox,id->oy,id->oz};
 LabVec3 c=lab_add(origin,lab_add(lab_mul(d.f[1],d.props.cy),lab_mul(d.f[2],d.props.cz)));
 d.exact=(Section){.valid=true,.area=d.props.area,.cy=c.y,.cz=c.z,.iyy=d.props.iy*d.f[2].z*d.f[2].z+d.props.iz*d.f[1].z*d.f[1].z,.izz=d.props.iy*d.f[2].y*d.f[2].y+d.props.iz*d.f[1].y*d.f[1].y,.length=d.length,.thickness=d.family==0?d.dims[1]:fmax(d.dims[2],d.dims[3]),.size=fmax(d.dims[0],d.dims[1]),.minimum=fmin(d.dims[0],d.dims[1]),.family=d.family};
 LabVec3 sc=lab_add(c,lab_add(lab_mul(d.f[1],d.props.sc_y),lab_mul(d.f[2],d.props.sc_z)));d.scy=sc.y;d.scz=sc.z;
 LabReducedWall walls[5];unsigned nw=lab_reduced_walls(d.family,d.dims,walls);double area=0,sy=0,sz=0,yy=0,zz=0;
 for(unsigned i=0;i<nw;i++){
  LabReducedWall clear=walls[i];const LabReducedWall *w=&clear;
  if(lab_reduced_clear_web(d.family,clear.wall)){clear.az=lab_reduced_clear_web_z(d.dims,clear.az);clear.bz=lab_reduced_clear_web_z(d.dims,clear.bz);} /* the shell draws the physical clear web (14cad5a): the declared walls must be the walls the mesh represents */
  double dy=w->by-w->ay,dz=w->bz-w->az,l=hypot(dy,dz),a=w->t*l;if(!(l>0))return d;
  area+=a;sy+=a*(w->ay+w->by)/2;sz+=a*(w->az+w->bz)/2;
  yy+=w->t*l*(w->ay*w->ay+w->ay*w->by+w->by*w->by)/3+w->t*w->t*w->t*l*(dz/l)*(dz/l)/12; /* wall normal (-dz, dy)/l */
  zz+=w->t*l*(w->az*w->az+w->az*w->bz+w->bz*w->bz)/3+w->t*w->t*w->t*l*(dy/l)*(dy/l)/12;
 }
 double cy=sy/area,cz=sz/area,iy=zz-area*cz*cz,iz=yy-area*cy*cy;LabVec3 g=lab_add(origin,lab_add(lab_mul(d.f[1],cy),lab_mul(d.f[2],cz)));
 d.ideal=(Section){.valid=true,.area=area,.cy=g.y,.cz=g.z,.iyy=iy*d.f[2].z*d.f[2].z+iz*d.f[1].z*d.f[1].z,.izz=iy*d.f[2].y*d.f[2].y+iz*d.f[1].y*d.f[1].y,.length=d.length,.thickness=d.exact.thickness,.size=d.exact.size,.minimum=d.exact.minimum,.family=d.family};
 d.valid=true;return d;
}
static double torque_about(const LabStructuralResult *r,double y0,double z0){
 const unsigned c=lab_structural_components(r);const LabVec3 *n=lab_structural_nodes(r);LabSum s={0,0};
 for(size_t i=0;i<lab_structural_node_count(r);i++){lab_sum_add_product(&s,n[i].y-y0,r->force[c*i+2]);lab_sum_add_product(&s,-(n[i].z-z0),r->force[c*i+1]);}
 return lab_sum_value(&s);
}
typedef struct {double value;bool available;} Cell;
static double resultant(const LabStructuralResult *r,unsigned axis){unsigned c=lab_structural_components(r);LabSum sum={0,0};for(size_t i=0;i<lab_structural_node_count(r);i++)lab_sum_add(&sum,r->force[c*i+axis]);return lab_sum_value(&sum);}
static void put(LabFidelityRow *row,const char *name,const char *unit,const char *note){snprintf(row->name,sizeof row->name,"%s",name);snprintf(row->unit,sizeof row->unit,"%s",unit);snprintf(row->note,sizeof row->note,"%s",note);}
static const unsigned pair_a[3]={LAB_FID_SHELL,LAB_FID_SOLID,LAB_FID_SOLID},pair_b[3]={LAB_FID_BEAM,LAB_FID_SHELL,LAB_FID_BEAM};
/* Classification of one pair of one row; `precondition` rows use a roundoff-level agreement band. */
static void classify(LabFidelityRow *row,double scale,double agreement,bool preconditions_ok,bool precondition_row){
 for(unsigned pair=0;pair<3;pair++){
  unsigned a=pair_a[pair],b=pair_b[pair];row->classification[pair]=LAB_DIFF_NOT_APPLICABLE;row->difference[pair]=0;
  if(!row->available[a]||!row->available[b])continue;
  double difference=(row->value[a]-row->value[b])/fmax(scale>0?scale:fabs(row->value[b]),1e-300);row->difference[pair]=difference;double magnitude=fabs(difference);
  if(magnitude<=agreement)row->classification[pair]=LAB_DIFF_AGREEMENT;
  else if(magnitude<=row->allowance_discretization[pair])row->classification[pair]=LAB_DIFF_DISCRETIZATION;
  else if(magnitude<=row->allowance_discretization[pair]+row->allowance_model[pair])row->classification[pair]=LAB_DIFF_EXPECTED_MODEL;
  else row->classification[pair]=precondition_row||!preconditions_ok?LAB_DIFF_IDEALIZATION_MISMATCH:LAB_DIFF_UNEXPLAINED;
 }
}

#define OPEN_TWIST_TOLERANCE 0.15   /* |observed - Vlasov twist displacement| / |Vlasov twist displacement|; max deviation 12 % over the 12 channel designs of docs/evidence/phase20-open-section-matrix.json */
#define OPEN_TORSION_TOLERANCE 0.15 /* shell torsion frequency against the uncoupled Vlasov frequency (doubly symmetric I section) */
/* Beam modes paired with shell modes by SHAPE: the beam mode expanded on the shell wall grid (rigid section, u + theta x r) against the shell mode, MAC >= 0.80.
   Eigenvalue index is not mode identity: the first beam mode of an I section is Saint-Venant torsion, the first shell mode is lateral bending.
   A beam mode without a shell partner is explained only if the closed-form Vlasov model predicts a shell mode of the right frequency (within
   OPEN_TORSION_TOLERANCE): torsion with warping for a doubly symmetric I, the coupled bending-torsion pair for a monosymmetric channel. */
static void pair_modes(const LabFidelityRequest *q,LabCrossFidelity *c,const Declared *dec,const LabOpenTorsion *tor,double shear_fraction,double inertia_difference){
 const LabStructuralResult *mb=q->modal[0],*ms=q->modal[1];c->pair_count=0;
 if(!mb||!ms||!mb->reduced||!ms->reduced||mb->reduced->mesh.representation!=1||ms->reduced->mesh.representation!=2||mb->reduced->buckling||ms->reduced->buckling||!mb->mode_count||!ms->mode_count||ms->mode_count>16)return;
 LabModeSet six={0},beam={0},shell={0};
 if(lab_mode_sample(mb,&six).code||lab_mode_sample_walls(mb,&beam).code||lab_mode_sample(ms,&shell).code||beam.samples!=shell.samples||beam.components!=shell.components){lab_mode_set_free(&six);lab_mode_set_free(&beam);lab_mode_set_free(&shell);return;}
 bool used[16]={0};unsigned torsion_index=0;const bool monosymmetric=dec&&dec->valid&&hypot(dec->props.sc_y,dec->props.sc_z)>1e-9*fmax(dec->exact.size,1e-30);
 const double highest=ms->frequencies[ms->mode_count-1];
 for(unsigned i=0;i<mb->mode_count&&i<LAB_FIDELITY_PAIRS;i++){
  LabModePair *p=c->pair+c->pair_count++;*p=(LabModePair){.beam=i,.beam_hz=mb->frequencies[i]};
  /* Share of the mode energy in the rotation about the member axis (component 3, scaled by the section radius). */
  const double *u=six.vectors+(size_t)i*six.components*six.samples;LabSum whole={0,0},twist={0,0};
  for(size_t k=0;k<six.samples;k++)for(unsigned a=0;a<six.components;a++){double e=six.weights[k]*u[six.components*k+a]*u[six.components*k+a];lab_sum_add(&whole,e);if(a==3)lab_sum_add(&twist,e);}
  p->torsion_fraction=lab_sum_value(&whole)>0?lab_sum_ratio(&twist,&whole):0;
  double best=-1;unsigned partner=0;for(unsigned j=0;j<ms->mode_count;j++){if(used[j])continue;double mac=lab_mode_mac(&beam,i,&shell,j);if(mac>best){best=mac;partner=j;}}
  p->mac=best<0?0:best;
  const bool torsion=p->torsion_fraction>=.5;if(torsion)torsion_index++;
  if(p->mac>=.80){p->paired=true;p->shell=partner;used[partner]=true;p->shell_hz=ms->frequencies[partner];}
  /* Closed-form shell frequency this beam mode should correspond to, when the beam cannot represent it. */
  double target=0;
  if(c->open_section&&tor){
   /* Doubly symmetric I: torsion with warping, root number = torsion order. Channel: the lowest torsion-dominated mode is the lower of the coupled
      pair, the bending mode near the Euler bending frequency is the upper one; higher torsion orders use the uncoupled Vlasov root (spectrum check only). */
   if(monosymmetric&&tor->coupled){
    if(torsion&&torsion_index==1)target=tor->coupled_hz[0];
    else if(torsion&&tor->warping_roots>=torsion_index)target=tor->warping_hz[torsion_index-1];
    else if(!torsion&&tor->bending_hz>0&&fabs(p->beam_hz-tor->bending_hz)/tor->bending_hz<=.25)target=tor->coupled_hz[1]; /* beam Timoshenko against Euler: shear and rotary inertia lower a stocky section by up to 17 % */
   }else if(!monosymmetric&&torsion&&torsion_index>0&&tor->warping_roots>=torsion_index)target=tor->warping_hz[torsion_index-1];
  }
  p->vlasov_hz=target;
  /* The shell computes only its lowest modes: a beam mode whose predicted (or own) frequency lies above them has no claim to a partner. */
  if(!p->paired&&(target>0?target:p->beam_hz)>highest*1.0001){p->classification=LAB_DIFF_NOT_APPLICABLE;continue;}
  p->classification=LAB_DIFF_UNEXPLAINED;
  if(p->paired){
   double d=(p->shell_hz-p->beam_hz)/p->beam_hz,m=fabs(d),discretization=.01,model=.5*shear_fraction+.5*inertia_difference;
   if(m<=.005)p->classification=LAB_DIFF_AGREEMENT;else if(m<=discretization)p->classification=LAB_DIFF_DISCRETIZATION;else if(m<=discretization+model)p->classification=LAB_DIFF_EXPECTED_MODEL;
   else if(target>0&&d>0&&fabs(p->shell_hz-target)/target<=OPEN_TORSION_TOLERANCE)p->classification=LAB_DIFF_EXPECTED_OPEN_SECTION;
   continue;
  }
  if(target>0){ /* no shape partner: look for the shell mode the Vlasov model predicts */
   double closest=INFINITY;unsigned pick=0;for(unsigned j=0;j<ms->mode_count;j++){double e=fabs(ms->frequencies[j]-target)/target;if(!used[j]&&e<closest){closest=e;pick=j;}}
   if(closest<=OPEN_TORSION_TOLERANCE){used[pick]=true;p->shell=pick;p->shell_hz=ms->frequencies[pick];p->classification=LAB_DIFF_EXPECTED_OPEN_SECTION;}
  }
 }
 lab_mode_set_free(&six);lab_mode_set_free(&beam);lab_mode_set_free(&shell);
}
LabResult lab_cross_fidelity(const LabFidelityRequest *q,LabCrossFidelity *out){
 if(!q||!out||q->axis>2||q->stress_axis>2)return lab_result(LAB_INVALID,0,"invalid cross-fidelity request");
 unsigned present=0;for(unsigned i=0;i<3;i++)present+=q->result[i]!=NULL;if(present<2)return lab_result(LAB_INVALID,0,"cross-fidelity comparison needs at least two results");
 const LabStructuralResult *r[3]={q->result[0],q->result[1],q->result[2]};
 if((r[0]&&(!r[0]->reduced||r[0]->reduced->mesh.representation!=1))||(r[1]&&(!r[1]->reduced||r[1]->reduced->mesh.representation!=2))||(r[2]&&r[2]->reduced))return lab_result(LAB_INVALID,0,"results must be beam, shell and solid in that order");
 for(unsigned i=0;i<3;i++)if(r[i]&&r[i]->nonlinear)return lab_result(LAB_INVALID,0,"cross-fidelity compares linear results");
 LabCrossFidelity c={0};Section section[3]={{0}};section[0]=r[0]?beam_section(r[0]):section[0];section[1]=r[1]?shell_section(r[1]):section[1];section[2]=r[2]?solid_section(r[2]):section[2];
 snprintf(c.scope,sizeof c.scope,"one design revision; prismatic member along global X; response compared at an explicit end-section region and an explicit free-field region; local load/support effects excluded by region");
 /* Reference section: the explicit idealization (beam or shell result) supplies thickness, family and size. */
 Section ref=section[0].valid?section[0]:section[1];double thickness=ref.thickness>0?ref.thickness:1,ell=fmax(ref.size,1e-30),narrow=fmax(ref.minimum,1e-30);
 double h_solid=r[2]?r[2]->mesh.maximum_edge:0;bool solid_unresolved=r[2]&&ref.valid&&thickness>0&&h_solid>2*thickness;
 double disc_disp[3]={0,.01,solid_unresolved?.06:.02},disc_stress[3]={0,.03,.08},disc_freq[3]={0,.01,.02};
 #define ROW() (&c.row[c.rows++])
 /* ---- equivalence preconditions ---- */
 LabFidelityRow *row=ROW();put(row,"mass","kg","shell midsurface walls overlap at I junctions by tw*tf; other families are exact");
 for(unsigned i=0;i<3;i++)if(r[i]){row->available[i]=true;row->value[i]=r[i]->diagnostics.mass;}
 const Declared dec=declared(r[0]?r[0]:r[1]?r[1]:r[2]);
 /* Shell walls overlap at I junctions (web and flange midsurfaces share tw*tf); the ratio of the declared walls to the exact section is the exact allowance. */
 double overlap=dec.valid?fabs(dec.ideal.area/dec.exact.area-1)+1e-9:0,overlap_solid=dec.valid?fabs(dec.exact.area/dec.ideal.area-1)+1e-9:0;
 for(unsigned pair=0;pair<3;pair++){row->allowance_discretization[pair]=pair_a[pair]==LAB_FID_SOLID?1e-6:1e-9;row->allowance_model[pair]=pair_a[pair]==LAB_FID_SHELL&&pair_b[pair]==LAB_FID_BEAM?overlap:pair_a[pair]==LAB_FID_SOLID&&pair_b[pair]==LAB_FID_SHELL?overlap_solid:0;}
 classify(row,0,1e-6,true,true);
 const char *names[4]={"centroid_y","centroid_z","second_moment_about_y","second_moment_about_z"};
 for(unsigned k=0;k<4;k++){
  row=ROW();put(row,names[k],k<2?"m":"m^4",k<2?"relative to the section size; thin-wall idealization neglects corner details":"integral of (z-cz)^2 dA (bends in Z) or (y-cy)^2 dA; thin-wall midsurface integral versus the exact section");
  for(unsigned i=0;i<3;i++)if(section[i].valid){row->available[i]=true;row->value[i]=k==0?section[i].cy:k==1?section[i].cz:k==2?section[i].iyy:section[i].izz;}
  double thin=2*(thickness/narrow)*(thickness/narrow); /* corner term, relative to the narrowest section dimension; only without a declared idealization */
  /* With the declared walls the allowance is exact: |ideal - exact| / reference. A mesh that differs from its own declared walls exceeds it. */
  double ideal_value=k==0?dec.ideal.cy:k==1?dec.ideal.cz:k==2?dec.ideal.iyy:dec.ideal.izz,exact_value=k==0?dec.exact.cy:k==1?dec.exact.cz:k==2?dec.exact.iyy:dec.exact.izz;
  double expected_shell=dec.valid?fabs(ideal_value-exact_value)/(k<2?ell:fabs(exact_value)):thin,expected_solid=dec.valid?fabs(ideal_value-exact_value)/(k<2?ell:fmax(fabs(ideal_value),1e-300)):thin;
  for(unsigned pair=0;pair<3;pair++){row->allowance_discretization[pair]=pair_a[pair]==LAB_FID_SOLID?1e-6:1e-9;row->allowance_model[pair]=pair==LAB_PAIR_SHELL_BEAM?expected_shell*(1+1e-3)+1e-6:pair==LAB_PAIR_SOLID_SHELL?expected_solid*(1+1e-3)+1e-6:0;}
  classify(row,k<2?ell:0,1e-6,true,true);
 }
 row=ROW();put(row,"applied_resultant","N","sum of nodal loads along the axis; equal resultants are required for equivalent loading");
 for(unsigned i=0;i<3;i++)if(r[i]){row->available[i]=true;row->value[i]=resultant(r[i],q->axis);}
 for(unsigned pair=0;pair<3;pair++){row->allowance_discretization[pair]=1e-8;row->allowance_model[pair]=0;}classify(row,0,1e-8,true,true);
 row=ROW();put(row,"support_reaction","N","sum of nodal reactions along the axis (global equilibrium)");
 for(unsigned i=0;i<3;i++)if(r[i]){double v;if(!lab_structural_reaction(r[i],q->axis,&v).code){row->available[i]=true;row->value[i]=v;}}
 for(unsigned pair=0;pair<3;pair++){row->allowance_discretization[pair]=1e-6;row->allowance_model[pair]=0;}classify(row,0,1e-6,true,true);
 bool ok=true;for(size_t k=0;k<c.rows;k++)for(unsigned pair=0;pair<3;pair++)if(c.row[k].classification[pair]==LAB_DIFF_IDEALIZATION_MISMATCH)ok=false;
 c.preconditions_satisfied=ok;
 /* Beam shear-model uncertainty: the 5/6 wall-area correction is +/-20 % of the shear compliance. */
 double shear_fraction=0;
 if(r[0]&&ref.valid){const LabProject *p=lab_project(r[0]->definition);const LabStructuralRegion *region=first_region(p,r[0]->study);const LabStructuralIdealization *d=region?lab_region_idealization(p,region->id):NULL;LabSectionProperties props;double dims[4];
  const LabStructuralMaterial *mat=region?lab_structural_material(p,region->material):NULL;
  if(d&&mat&&!lab_structural_section_evaluate(p,d->section,&props,dims).code){double force=fabs(resultant(r[0],q->axis)),G=mat->young/(2*(1+mat->poisson)),As=q->axis==1?props.ay:props.az,total=0;double v;uint64_t nodes;
   if(!lab_structural_region_displacement(r[0],q->axis,q->section_lo,q->section_hi,&v,&nodes).code)total=fabs(v);
   if(total>0&&As>0&&G>0)shear_fraction=force*ref.length/(G*As)/total;}}
 double inertia_difference[3]={0,0,0};
 { const LabFidelityRow *moment=&c.row[q->axis==1?4:3];for(unsigned pair=0;pair<3;pair++)inertia_difference[pair]=fabs(moment->difference[pair]); }
 /* ---- open sections: an analytic Vlasov reference that EXPLAINS a Beam difference and never corrects it ---- */
 LabOpenTorsion tor={0};
 c.open_section=dec.valid&&dec.props.warping_model&&!lab_open_section_torsion(&dec.props,dec.young,dec.poisson,dec.density,dec.length,&tor).code;
 const bool open_section=c.open_section;double torque[3]={0,0,0};const unsigned loaded=r[1]?LAB_FID_SHELL:LAB_FID_SOLID;
 double force=0;for(unsigned i=0;i<3&&force==0;i++)if(r[i])force=fabs(resultant(r[i],q->axis));
 if(open_section){
  for(unsigned i=0;i<3;i++)if(r[i])torque[i]=torque_about(r[i],dec.scy,dec.scz);
  c.shear_centre_offset=hypot(dec.props.sc_y,dec.props.sc_z);c.warping_length=tor.warping_length;c.length_over_warping=tor.length_over_warping;
  if(r[loaded]){
   c.torque_shell=torque[loaded];c.twist_rad=c.torque_shell*tor.twist_per_torque;
   c.twist_displacement=q->axis==2?c.twist_rad*(dec.exact.cy-dec.scy):q->axis==1?-c.twist_rad*(dec.exact.cz-dec.scz):0; /* rigid-section rotation about the shear centre moves the centroid */
  }
  row=ROW();put(row,"load_torque_about_shear_centre","N*m","torque of the applied nodal loads about the shear-centre axis: the Beam receives the resultant on its centroid axis, shell and solid as a traction on the loaded walls");
  for(unsigned i=0;i<3;i++)if(r[i]){row->available[i]=true;row->value[i]=torque[i];}
  /* A traction integrated over solid facets puts the load centroid within a facet quadrature (about 0.1 % of F*size in the channel reference) of the node-wise shell value. */
  for(unsigned pair=0;pair<3;pair++){row->allowance_discretization[pair]=pair_a[pair]==LAB_FID_SOLID?1e-2:1e-6;row->allowance_model[pair]=0;}
  classify(row,fmax(force*dec.exact.size,1e-30),1e-6,ok,false);
  for(unsigned pair=0;pair<3;pair++)if(pair!=LAB_PAIR_SOLID_SHELL&&row->classification[pair]==LAB_DIFF_UNEXPLAINED)row->classification[pair]=LAB_DIFF_EXPECTED_OPEN_SECTION;
 }
 /* ---- response quantities ---- */
 row=ROW();put(row,"end_section_displacement","m","mass-weighted mean displacement of the nodes in the explicit end-section region; excludes local load-introduction bowing");
 for(unsigned i=0;i<3;i++)if(r[i]){double v;uint64_t n;if(!lab_structural_region_displacement(r[i],q->axis,q->section_lo,q->section_hi,&v,&n).code){row->available[i]=true;row->value[i]=v;}}
 /* In-plane bending of a flat wall with the bilinear membrane (flange in lateral bending, web in vertical bending) over-stiffens by about 0.45/n^2 with
    n elements across the wall (fitted to the F2/F3 pairs of the 24-design open-section matrix, docs/evidence/phase20-open-section-matrix.json). */
 double lock=0;if(r[1]&&r[1]->reduced&&dec.valid){double n=fmax(1,(q->axis==1?dec.dims[0]:dec.dims[1])/fmax(r[1]->reduced->mesh.maximum_edge,1e-30));lock=.45/(n*n);}
 for(unsigned pair=0;pair<3;pair++){unsigned a=pair_a[pair],b=pair_b[pair];row->allowance_discretization[pair]=disc_disp[a]+disc_disp[b]+(a==LAB_FID_SHELL||b==LAB_FID_SHELL?lock:0);row->allowance_model[pair]=(b==LAB_FID_BEAM?.2*shear_fraction:0)+inertia_difference[pair];}
 classify(row,0,.005,ok,false);
 const LabFidelityRow *displacement=row;
 if(open_section&&c.twist_displacement!=0&&row->available[LAB_FID_BEAM])
  for(unsigned pair=0;pair<3;pair++){
   unsigned a=pair_a[pair],b=pair_b[pair];if(b!=LAB_FID_BEAM||!row->available[a]||row->classification[pair]!=LAB_DIFF_UNEXPLAINED)continue;
   double observed=row->value[a]-row->value[b],reference=fabs(row->value[b]),allowed=OPEN_TWIST_TOLERANCE*fabs(c.twist_displacement)+(row->allowance_discretization[pair]+row->allowance_model[pair]+.005)*reference;
   c.twist_explained_ratio=observed/c.twist_displacement;
   if(fabs(observed-c.twist_displacement)<=allowed){
    row->classification[pair]=LAB_DIFF_EXPECTED_OPEN_SECTION;
    snprintf(row->note+strlen(row->note),sizeof row->note-strlen(row->note),"; explained by the twist of a load that misses the shear centre: Vlasov torque %.4g N*m, tip twist %.4g rad, %+.4g m at the centroid (observed %+.4g m)",c.torque_shell,c.twist_rad,c.twist_displacement,observed);
   }
  }
 row=ROW();put(row,"strain_energy","J","global compliance measure; includes local load/support deformation");
 for(unsigned i=0;i<3;i++)if(r[i]){row->available[i]=true;row->value[i]=r[i]->diagnostics.strain_energy;}
 for(unsigned pair=0;pair<3;pair++){unsigned a=pair_a[pair],b=pair_b[pair];row->allowance_discretization[pair]=disc_disp[a]+disc_disp[b]+(a==LAB_FID_SHELL||b==LAB_FID_SHELL?lock:0);row->allowance_model[pair]=(b==LAB_FID_BEAM?.2*shear_fraction:0)+inertia_difference[pair];}
 classify(row,0,.005,ok,false);
 /* The work of a load that twists the section: the energy is larger than the beam's exactly when the displacement difference is the explained twist. */
 for(unsigned pair=0;pair<3;pair++){unsigned a=pair_a[pair],b=pair_b[pair];if(open_section&&displacement->classification[pair]==LAB_DIFF_EXPECTED_OPEN_SECTION&&row->classification[pair]==LAB_DIFF_UNEXPLAINED&&row->available[a]&&row->available[b]&&row->value[a]>row->value[b])row->classification[pair]=LAB_DIFF_EXPECTED_OPEN_SECTION;}
 row=ROW();put(row,"free_field_axial_stress","Pa","maximum axial normal stress (worst fibre) over the explicit region; the beam value is the section fibre estimate");
 double peak_x[3]={0,0,0};for(unsigned i=0;i<3;i++)if(r[i]){LabStressRegion s;if(!lab_structural_stress_region(r[i],q->stress_axis,0,0,q->stress_lo,q->stress_hi,&s).code){row->available[i]=true;row->value[i]=s.maximum;peak_x[i]=s.peak.x;}}
 /* The beam recovers the larger of its two element-end fibre stresses (the root-most end for a tip load) but reports the element centroid. */
 if(row->available[LAB_FID_BEAM]&&r[0]->reduced)peak_x[LAB_FID_BEAM]-=.5*r[0]->reduced->mesh.maximum_edge;
 /* Element-centroid sampling: where the stress varies across a wall that lies along the bending direction (the flange tips of an I or channel in lateral
    bending) the largest centroid value sits half an element inside the extreme fibre. The expected shortfall is (h/2)/y_extreme, from the actual mesh. */
 double sampling=0;
 if(dec.valid&&dec.props.warping_model&&r[1]&&r[1]->reduced&&q->stress_axis==0){
  double extent=q->axis==1?fmax(fabs(dec.props.ymax),fabs(dec.props.ymin)):0;if(extent>0)sampling=.5*r[1]->reduced->mesh.maximum_edge/extent;
  /* The membrane flange carries its stress at the midsurface: the shell sees M (z_max - tf/2)/I where the section record has M z_max/I. Closed form tf/H. */
  if(q->axis==2)sampling+=dec.dims[3]/dec.dims[1];
 }
 for(unsigned pair=0;pair<3;pair++){unsigned a=pair_a[pair],b=pair_b[pair];row->allowance_discretization[pair]=disc_stress[a]+disc_stress[b];/* The maxima of a linearly varying moment sit at different stations in different models (a node of the beam, an element centroid of the shell): the difference is the moment ratio between them. */
  double stations=(row->available[a]&&row->available[b]&&dec.valid)?fabs(peak_x[a]-peak_x[b])/fmax(dec.length-fmax(peak_x[a],peak_x[b]),1e-30):0;
  row->allowance_model[pair]=.02+inertia_difference[pair]+stations+(b==LAB_FID_BEAM&&a==LAB_FID_SHELL?sampling+lock:0);}
 classify(row,0,.005,ok,false);
 /* Restrained warping adds normal stress (the bimoment) wherever the load twists the section; the beam has no such term and none is estimated here. */
 if(open_section&&fabs(c.torque_shell)>1e-6*fmax(force*dec.exact.size,1e-30))
  for(unsigned pair=0;pair<3;pair++){unsigned a=pair_a[pair],b=pair_b[pair];if(b==LAB_FID_BEAM&&row->classification[pair]==LAB_DIFF_UNEXPLAINED&&row->available[a]&&row->available[b]&&row->value[a]>row->value[b]){row->classification[pair]=LAB_DIFF_EXPECTED_OPEN_SECTION;snprintf(row->note+strlen(row->note),sizeof row->note-strlen(row->note),"; warping normal stress (bimoment) of the twisted open section is not in the beam and is not estimated");}}
 if(solid_unresolved){row->available[LAB_FID_SOLID]=false;snprintf(row->note+strlen(row->note),sizeof row->note-strlen(row->note),"; T10 stress withheld: element edge %.3g m exceeds twice the wall thickness",h_solid);for(unsigned pair=1;pair<3;pair++)row->classification[pair]=LAB_DIFF_NOT_APPLICABLE;}
 bool modal=false,buckling=false;for(unsigned i=0;i<3;i++)if(r[i]&&r[i]->mode_count){if(r[i]->reduced&&r[i]->reduced->buckling)buckling=true;else modal=true;}
 if(q->modal[0]&&q->modal[1])pair_modes(q,&c,&dec,open_section?&tor:NULL,shear_fraction,inertia_difference[LAB_PAIR_SHELL_BEAM]);
 if(c.pair_count){
  row=ROW();put(row,"first_frequency","Hz","lowest mode of each model; beam and shell modes are paired by SHAPE (beam field on the shell wall grid, MAC >= 0.80), never by index");
  row->available[LAB_FID_BEAM]=row->available[LAB_FID_SHELL]=true;row->value[LAB_FID_BEAM]=q->modal[0]->frequencies[0];row->value[LAB_FID_SHELL]=q->modal[1]->frequencies[0];
  for(unsigned pair=0;pair<3;pair++){row->classification[pair]=LAB_DIFF_NOT_APPLICABLE;row->difference[pair]=0;}
  const LabModePair *lowest=c.pair;row->difference[LAB_PAIR_SHELL_BEAM]=(row->value[LAB_FID_SHELL]-row->value[LAB_FID_BEAM])/row->value[LAB_FID_BEAM];
  row->allowance_discretization[LAB_PAIR_SHELL_BEAM]=disc_freq[LAB_FID_SHELL];
  row->classification[LAB_PAIR_SHELL_BEAM]=lowest->paired&&lowest->shell==0?lowest->classification:lowest->classification==LAB_DIFF_EXPECTED_OPEN_SECTION?LAB_DIFF_EXPECTED_OPEN_SECTION:LAB_DIFF_UNEXPLAINED;
 }else if(modal){
  row=ROW();put(row,"first_frequency","Hz","lowest mode of each result by index; without a modal pairing an open section is not explained (its first beam mode is torsion without warping)");
  for(unsigned i=0;i<3;i++)if(r[i]&&r[i]->mode_count&&!(r[i]->reduced&&r[i]->reduced->buckling)){row->available[i]=true;row->value[i]=r[i]->frequencies[0];}
  for(unsigned pair=0;pair<3;pair++){unsigned a=pair_a[pair],b=pair_b[pair];row->allowance_discretization[pair]=disc_freq[a]+disc_freq[b];row->allowance_model[pair]=b==LAB_FID_BEAM?.5*shear_fraction+.5*inertia_difference[pair]:.5*inertia_difference[pair];}
  classify(row,0,.005,ok,false);
 }

 if(buckling){
  row=ROW();put(row,"critical_buckling_factor","1","a transversely loaded beam has no axial force: local wall buckling exists only for shell results");
  for(unsigned i=0;i<3;i++)if(r[i]&&r[i]->mode_count&&r[i]->reduced&&r[i]->reduced->buckling){row->available[i]=true;row->value[i]=r[i]->reduced->factors[0];}
  for(unsigned pair=0;pair<3;pair++){row->allowance_discretization[pair]=.05;row->allowance_model[pair]=0;}
  classify(row,0,.005,ok,false);
 }
 row=ROW();put(row,"solve_seconds","s","informational wall time of the solve");
 for(unsigned i=0;i<3;i++)if(r[i]){row->available[i]=true;row->value[i]=r[i]->diagnostics.solve_seconds;}
 for(unsigned pair=0;pair<3;pair++){row->classification[pair]=LAB_DIFF_NOT_APPLICABLE;row->difference[pair]=0;} /* wall time is reported, never compared */
 for(size_t k=0;k<c.rows;k++)for(unsigned pair=0;pair<3;pair++){if(c.row[k].classification[pair]==LAB_DIFF_IDEALIZATION_MISMATCH)c.mismatches++;if(c.row[k].classification[pair]==LAB_DIFF_UNEXPLAINED)c.unexplained++;}
 *out=c;return lab_result(LAB_OK,0,"cross-fidelity comparison: classified differences, not a single error percentage");
}
