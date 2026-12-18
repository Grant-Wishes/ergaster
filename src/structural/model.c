#include "lab/idealization.h"
#include "internal.h"
#include "lab/reduced_structural.h"
#include "nonlinear_internal.h"
#include <math.h>
#include <string.h>
#define ACCESS(n,table,t,k) \
 size_t lab_##n##_count(const LabProject *p){return p?p->table##_count:0;} \
 const t *lab_##n##_at(const LabProject *p,size_t i){return p&&i<p->table##_count?p->table+i:NULL;} \
 const t *lab_##n(const LabProject *p,LabId id){const LabIndexEntry *v=lab_index(p,id);return v&&v->kind==k?p->table+v->index:NULL;}
ACCESS(structural_boundary,structural_boundaries,LabStructuralBoundary,LAB_ID_SBOUNDARY)
ACCESS(structural_submodel,structural_submodels,LabStructuralSubmodel,LAB_ID_SSUBMODEL)
ACCESS(structural_section,structural_sections,LabStructuralSection,LAB_ID_SSECTION)
ACCESS(structural_idealization,structural_idealizations,LabStructuralIdealization,LAB_ID_SIDEALIZATION)
ACCESS(structural_material,structural_materials,LabStructuralMaterial,LAB_ID_SMATERIAL)
ACCESS(structural_study,structural_studies,LabStructuralStudy,LAB_ID_SSTUDY)
ACCESS(structural_region,structural_regions,LabStructuralRegion,LAB_ID_SREGION)
ACCESS(structural_bc,structural_bcs,LabStructuralBC,LAB_ID_SBC)
ACCESS(structural_load,structural_loads,LabStructuralLoad,LAB_ID_SLOAD)
ACCESS(structural_plastic,structural_plastics,LabStructuralPlastic,LAB_ID_SPLASTIC)
ACCESS(structural_property,structural_properties,LabStructuralProperty,LAB_ID_SPROPERTY)
ACCESS(structural_nonlinear,structural_nonlinears,LabStructuralNonlinear,LAB_ID_SNONLINEAR)
ACCESS(structural_dynamic,structural_dynamics,LabStructuralDynamic,LAB_ID_SDYNAMIC)
ACCESS(structural_path,structural_paths,LabStructuralPath,LAB_ID_SPATH)
ACCESS(structural_contact,structural_contacts,LabStructuralContact,LAB_ID_SCONTACT)
#undef ACCESS

LabStructuralDynamic lab_structural_dynamic_for(const LabProject *p,LabId study){
 for(size_t i=0;i<p->structural_dynamics_count;i++)if(p->structural_dynamics[i].study==study)return p->structural_dynamics[i];
 return (LabStructuralDynamic){.study=study,.version=1,.steps=1000,.function=0,.dt=1e-4};
}
LabResult lab_structural_mutate(LabProject *p,const LabCommand *c){
    LabId id=c->id;
    if(c->kind==LAB_DELETE_STRUCTURAL){
#define DEL(table) for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){memmove(p->table+i,p->table+i+1,(p->table##_count-i-1)*sizeof *p->table);p->table##_count--;return lab_result(LAB_OK,id,"structural record deleted");}
        DEL(structural_boundaries) DEL(structural_submodels) DEL(structural_sections) DEL(structural_idealizations) DEL(structural_materials) DEL(structural_studies) DEL(structural_dynamics) DEL(structural_regions) DEL(structural_bcs) DEL(structural_loads) DEL(structural_plastics) DEL(structural_properties) DEL(structural_nonlinears) DEL(structural_paths) DEL(structural_contacts)
#undef DEL
        return lab_result(LAB_NOT_FOUND,id,"structural record not found");
    }
    if(!id&&p->next_id==UINT64_MAX)return lab_result(LAB_CONFLICT,0,"ID space exhausted");
#define SET(kind,table,field,type) case kind:{type v=c->field;if(id){for(size_t i=0;i<p->table##_count;i++)if(p->table[i].id==id){v.id=id;p->table[i]=v;return lab_result(LAB_OK,id,"structural record edited");}return lab_result(LAB_NOT_FOUND,id,"structural record missing");}v.id=p->next_id++;LabResult r=lab_append_##table(p,&v);r.id=v.id;return r;}
    switch(c->kind){
        SET(LAB_SET_STRUCTURAL_BOUNDARY,structural_boundaries,structural_boundary,LabStructuralBoundary)
        SET(LAB_SET_STRUCTURAL_SUBMODEL,structural_submodels,structural_submodel,LabStructuralSubmodel)
        SET(LAB_SET_STRUCTURAL_SECTION,structural_sections,structural_section,LabStructuralSection)
        SET(LAB_SET_STRUCTURAL_IDEALIZATION,structural_idealizations,structural_idealization,LabStructuralIdealization)
        SET(LAB_SET_STRUCTURAL_MATERIAL,structural_materials,structural_material,LabStructuralMaterial)
        case LAB_SET_STRUCTURAL_STUDY:{
            LabStructuralStudy v=c->structural_study;
            if(id){
                for(size_t i=0;i<p->structural_studies_count;i++){
                    if(p->structural_studies[i].id!=id)continue;
                    const LabStructuralStudy *old=p->structural_studies+i;
                    /* a change of the idealization that does not state its rule is the person's own choice (Phase 24D-D) */
                    if(v.idealization!=old->idealization&&v.idealization_rule==old->idealization_rule)v.idealization_rule=LAB_IDEAL_RULE_USER;
                    v.id=id;p->structural_studies[i]=v;return lab_result(LAB_OK,id,"structural record edited");
                }
                return lab_result(LAB_NOT_FOUND,id,"structural record missing");
            }
            v.id=p->next_id++;LabResult r=lab_append_structural_studies(p,&v);r.id=v.id;return r;}
        SET(LAB_SET_STRUCTURAL_REGION,structural_regions,structural_region,LabStructuralRegion)
        SET(LAB_SET_STRUCTURAL_BC,structural_bcs,structural_bc,LabStructuralBC)
        SET(LAB_SET_STRUCTURAL_LOAD,structural_loads,structural_load,LabStructuralLoad)
        SET(LAB_SET_STRUCTURAL_PLASTIC,structural_plastics,structural_plastic,LabStructuralPlastic)
        SET(LAB_SET_STRUCTURAL_PROPERTY,structural_properties,structural_property,LabStructuralProperty)
        SET(LAB_SET_STRUCTURAL_NONLINEAR,structural_nonlinears,structural_nonlinear,LabStructuralNonlinear)
        SET(LAB_SET_STRUCTURAL_DYNAMIC,structural_dynamics,structural_dynamic,LabStructuralDynamic)
        SET(LAB_SET_STRUCTURAL_PATH,structural_paths,structural_path,LabStructuralPath)
        SET(LAB_SET_STRUCTURAL_CONTACT,structural_contacts,structural_contact,LabStructuralContact)
        default:return lab_result(LAB_INVALID,id,"unknown structural command");
    }
#undef SET
}
LabStructuralStudy lab_structural_defaults(void){return (LabStructuralStudy){.version=1,.iterations=20000,.modes=3,.preconditioner=LAB_SPD_AUTO,.size=.01,.minimum_size=1e-7,.tolerance=1e-9,.name="Structural study"};}
static bool finite_range(double x,double lo,double hi){return isfinite(x)&&x>=lo&&x<=hi;}
LabResult lab_structural_validate(const LabProject *p){
#define REQUIRE(x,id,msg) do{if(!(x))return lab_result(strstr(msg,"FEM_INVALID_MATERIAL")?LAB_FEM_INVALID_MATERIAL:strstr(msg,"FEM_REFERENCE_MISSING")?LAB_REFERENCE_MISSING:LAB_INVALID,id,msg);}while(0)
    REQUIRE(p->structural_studies_count<=128,0,"structural study limit 128");
    for(size_t i=0;i<p->structural_sections_count;i++){
        LabSectionProperties properties;double dimensions[4];const LabStructuralSection *v=p->structural_sections+i;
        REQUIRE(lab_name_valid(v->name),v->id,"invalid section name");
        LabResult status=lab_structural_section_evaluate(p,v->id,&properties,dimensions);if(status.code)return status;
    }
    for(size_t i=0;i<p->structural_idealizations_count;i++){
        const LabStructuralIdealization *v=p->structural_idealizations+i;
        REQUIRE(lab_structural_region(p,v->region)&&lab_structural_section(p,v->section),v->id,"idealization region/section required");
        REQUIRE(!v->length_parameter||lab_parameter(p,v->length_parameter),v->id,"idealization length parameter missing");
        REQUIRE(finite_range(v->length,1e-9,1e4)&&finite_range(v->ox,-1e9,1e9)&&finite_range(v->oy,-1e9,1e9)&&finite_range(v->oz,-1e9,1e9),v->id,"invalid idealization origin/length");
        LabVec3 axis=lab_vec(v->ax,v->ay,v->az),y=lab_vec(v->yx,v->yy,v->yz);double aa=lab_dot(axis,axis),yy=lab_dot(y,y),xy=lab_dot(axis,y);
        REQUIRE(isfinite(aa)&&isfinite(yy)&&aa>1e-20&&yy>1e-20&&aa*yy-xy*xy>1e-12*aa*yy,v->id,"invalid/parallel idealization frame");
        for(size_t j=0;j<i;j++)REQUIRE(p->structural_idealizations[j].region!=v->region,v->id,"duplicate idealization for region");
    }
    for(size_t i=0;i<p->structural_materials_count;i++){
        const LabStructuralMaterial *v=p->structural_materials+i;
        REQUIRE(v->version==1&&lab_material(p,v->material)&&lab_name_valid(v->provenance),v->id,"FEM_INVALID_MATERIAL: base material/version/provenance required");
        REQUIRE(finite_range(v->reference_temperature,.001,1e6),v->id,"FEM_INVALID_MATERIAL: reference_temperature must be between 0.001 and 1000000 K");
        REQUIRE(finite_range(v->young,1,1e15)&&finite_range(v->poisson,-.999,.4999)&&finite_range(v->expansion,-.01,.01),v->id,"FEM_INVALID_MATERIAL: E>0, -1<nu<0.5 and finite SI values required");
    }
    for(size_t i=0;i<p->structural_studies_count;i++){
        const LabStructuralStudy *v=p->structural_studies+i;
        REQUIRE(v->version==1&&v->type<=4&&v->idealization<=2&&v->idealization_rule<5&&!(v->type==2&&v->idealization==1)&&!(v->type==3&&!v->idealization)&&v->iterations>0&&v->iterations<=100000&&v->modes>0&&v->modes<=12&&v->refinement<=6&&v->element_order<=2&&v->preconditioner<=4&&lab_name_valid(v->name),v->id,"invalid structural settings/version (0 static, 1 modal, 2 nonlinear solid/shell, 3 beam/shell buckling; idealization 0 solid 1 beam 2 shell)");
        REQUIRE(finite_range(v->local_x,-1e9,1e9)&&finite_range(v->local_y,-1e9,1e9)&&finite_range(v->local_z,-1e9,1e9)&&finite_range(v->local_radius,0,1e9)&&finite_range(v->local_size,0,1e4)&&(!v->local_radius||v->local_size>=v->minimum_size),v->id,"invalid local refinement sphere/size");
        REQUIRE(!v->idealization||(!v->local_radius&&!v->local_size),v->id,"beam/shell use uniform element size; solid local refinement is unsupported");
        REQUIRE(!v->thin_layers||(v->thin_layers>=2&&v->thin_layers<=32&&!v->idealization&&!v->local_radius),v->id,"thin-wall mesh: 2..32 layers on a solid study without a local refinement sphere");
        REQUIRE(finite_range(v->thin_growth,0,1.5)&&(!v->thin_growth||v->thin_growth>=1.05)&&finite_range(v->thin_min,0,4)&&(!v->thin_min||v->thin_min>=.25)&&finite_range(v->thin_max,0,32)&&(!v->thin_max||v->thin_max>=2)&&finite_range(v->thin_flat_axial,0,32)&&finite_range(v->thin_flat_plane,0,16),v->id,"invalid thin-wall mesh controls (growth 1.05..1.5, min 0.25..4, max 2..32 layer thicknesses)");
        REQUIRE(finite_range(v->minimum_size,1e-9,1e4)&&finite_range(v->size,v->minimum_size,1e4)&&finite_range(v->tolerance,1e-12,1e-3),v->id,"invalid FEM size or residual tolerance");
    }
    for(size_t i=0;i<p->structural_regions_count;i++){
        const LabStructuralRegion *v=p->structural_regions+i;
        REQUIRE(lab_structural_study(p,v->study)&&lab_entity(p,v->part)&&lab_structural_material(p,v->material)&&(!v->thermal_node||lab_thermal_node(p,v->thermal_node))&&finite_range(v->temperature,.001,1e6),v->id,"FEM_REFERENCE_MISSING: region study/Part/material/thermal node");
        for(size_t j=0;j<i;j++)REQUIRE(p->structural_regions[j].study!=v->study||p->structural_regions[j].part!=v->part,v->id,"duplicate Part in structural study");
    }
#define SELECT(v) do{const LabStructuralRegion *r=lab_structural_region(p,(v)->region);REQUIRE(r&&r->study==(v)->study,(v)->id,"FEM_REFERENCE_MISSING: selection region");REQUIRE(finite_range((v)->px,-1e9,1e9)&&finite_range((v)->py,-1e9,1e9)&&finite_range((v)->pz,-1e9,1e9),(v)->id,"invalid construction point");REQUIRE(finite_range((v)->hx,0,1e3)&&finite_range((v)->hy,0,1e3)&&finite_range((v)->hz,0,1e3)&&((v)->selector!=4||((v)->hx>0&&(v)->hy>0&&(v)->hz>0)),(v)->id,"selector 4 requires positive finite box half extents");REQUIRE((v)->selector<=4&&(v)->role<=2&&(v)->axis<=2&&finite_range((v)->coordinate,-1e9,1e9)&&finite_range((v)->tolerance,1e-12,1e3),(v)->id,"invalid structural selection");if((v)->selector==0&&!lab_structural_study(p,(v)->study)->idealization){const LabFeature *f=lab_feature(p,(v)->generator);REQUIRE(f&&f->part==r->part,(v)->id,"FEM_REFERENCE_MISSING: generating feature");if((v)->element)REQUIRE(lab_cad_face_element(p,(v)->element),(v)->id,"FEM_REFERENCE_MISSING: sketch element");}REQUIRE(finite_range((v)->x,-1e15,1e15)&&finite_range((v)->y,-1e15,1e15)&&finite_range((v)->z,-1e15,1e15),(v)->id,"nonfinite structural vector");}while(0)
    for(size_t i=0;i<p->structural_bcs_count;i++){const LabStructuralBC *v=p->structural_bcs+i;SELECT(v);REQUIRE(v->mask>0&&v->mask<=(lab_structural_study(p,v->study)->idealization?63u:7u)&&finite_range(v->rx,-1e6,1e6)&&finite_range(v->ry,-1e6,1e6)&&finite_range(v->rz,-1e6,1e6),v->id,"BC mask: translations 1/2/4, beam/shell rotations 8/16/32");}
    for(size_t i=0;i<p->structural_loads_count;i++){const LabStructuralLoad *v=p->structural_loads+i;SELECT(v);REQUIRE((lab_structural_study(p,v->study)->idealization?v->type<=6u:(v->type<=3u||v->type==6u))&&finite_range(v->pressure,-1e15,1e15),v->id,"invalid structural load type/pressure");}
#undef SELECT
#undef REQUIRE
    for(size_t i=0;i<p->structural_boundaries_count;i++){
        const LabStructuralBoundary *v=p->structural_boundaries+i;
        const LabStructuralLoad *l=lab_structural_load(p,v->source);const LabStructuralBC *b=lab_structural_bc(p,v->source);
        if(v->kind>6||v->surface>1||!lab_name_valid(v->provenance)||!finite_range(v->zone,0,1e4)||
           !finite_range(v->ox,-1e9,1e9)||!finite_range(v->oy,-1e9,1e9)||!finite_range(v->oz,-1e9,1e9)||
           !finite_range(v->mx,-1e15,1e15)||!finite_range(v->my,-1e15,1e15)||!finite_range(v->mz,-1e15,1e15)||
           (v->kind<3?!l:!b))return lab_result(LAB_INVALID,v->id,"LOAD_TRANSFER_INVALID / SUPPORT_TRANSFER_INVALID: boundary source or settings");
        if(l&&(l->type!=0&&l->type!=6))return lab_result(LAB_INVALID,v->id,"engineering resultant requires source force type 0 or 6");
        if(l&&l->selector==3)return lab_result(LAB_INVALID,v->id,"remote/distributed load requires a region, not a coordinate point");
        if(b&&v->kind==4&&(!lab_structural_study(p,b->study)->idealization||b->selector!=3))return lab_result(LAB_INVALID,v->id,"pinned support requires a reduced-model coordinate point; use roller regions for solids");
        if(v->kind!=1&&(v->mx||v->my||v->mz))return lab_result(LAB_INVALID,v->id,"moment requires remote load semantics");
        for(size_t j=0;j<i;j++)if(p->structural_boundaries[j].source==v->source)return lab_result(LAB_CONFLICT,v->id,"one engineering boundary per source");
    }
    for(size_t i=0;i<p->structural_submodels_count;i++){
        const LabStructuralSubmodel *v=p->structural_submodels+i;
        const LabStructuralStudy *local=lab_structural_study(p,v->study),*global=lab_structural_study(p,v->global_study);
        const LabStructuralRegion *lr=lab_structural_region(p,v->region),*gr=lab_structural_region(p,v->global_region);
        if(!local||!global||local->idealization||local->type||local->element_order!=2||global->type||!global->idealization||
           !lr||!gr||lr->study!=v->study||gr->study!=v->global_study||lr->part!=gr->part||lr->material!=gr->material||lr->thermal_node||gr->thermal_node||lr->temperature!=gr->temperature||
           !finite_range(v->begin,0,1)||!finite_range(v->end,0,1)||v->begin>=v->end||(v->begin==0&&v->end==1)||
           !finite_range(v->mapping_tolerance,1e-12,1)||v->cut_policy>2||(v->cut_policy&&global->idealization!=2)||(v->cut_policy==2&&(v->begin!=0||v->end==1))||!lab_name_valid(v->name))return lab_result(LAB_INVALID,v->id,"SUBMODEL_MAPPING_FAILED: require a linear Beam/Shell parent and a matching partial-span T10 region");
        for(size_t j=0;j<i;j++)if(p->structural_submodels[j].study==v->study)return lab_result(LAB_CONFLICT,v->id,"one local region per submodel study");
    }
    for(size_t i=0;i<p->structural_dynamics_count;i++){const LabStructuralDynamic *v=p->structural_dynamics+i;const LabStructuralStudy *s=lab_structural_study(p,v->study);
        if(!(v->version==1&&s&&s->type==4&&v->steps>=1&&v->steps<=100000&&v->function<=4&&isfinite(v->dt)&&v->dt>0&&v->dt<=1e3&&isfinite(v->mass_damping)&&v->mass_damping>=0&&v->mass_damping<1e9
                &&isfinite(v->stiffness_damping)&&v->stiffness_damping>=0&&v->stiffness_damping<1e3&&isfinite(v->duration)&&v->duration>=0&&isfinite(v->period)&&v->period>=0
                &&(v->function==0||v->function==4||v->duration>0)&&(v->function!=4||v->period>0)))return lab_result(LAB_INVALID,v->id,"FEM_INVALID_DYNAMIC: version 1, a type-4 study, 1-100000 steps, dt > 0, damping >= 0, duration > 0 for ramp and pulses, period > 0 for harmonic");
        for(size_t j=0;j<i;j++)if(p->structural_dynamics[j].study==v->study)return lab_result(LAB_CONFLICT,v->id,"one dynamic record per study");}
    return lab_nonlinear_validate(p);
}

const char *lab_fem_warning(unsigned bit){
 switch(bit){
 case 1:return "Near-incompressible T4 locking risk";
 case 2:return "Poor tetra quality; refine geometry/mesh";
 case 4:return "Concentrated load: peak stress may be singular";
 case 8:return "Large displacement: linear model validity risk";
 case LAB_FEM_RECTANGLE_ASSUMED:return "Full rectangular beam assumed. The actual profile is not verified. Do not rely on this result.";
 case LAB_FEM_SECTION_MISMATCH:return "Beam section or length inconsistent with the CAD volume. Check the profile before using this result.";
 case 16:return "Mesh convergence has not been established";
 case 32:return "Temperature outside material validity range";
 case 64:return "Unprestressed modes: static loads ignored";
 case 256:return "Equivalent plastic strain outside calibrated material range";
 case 1024:return "Contact penetration exceeds 1 percent of the minimum reference edge";
 case 2048:return "Contact penalty exceeds 10000 E/h: conditioning risk";
 case 4096:return "SOLID_THIN_WALL_UNRESOLVED: element edge exceeds 2.5 times the mean wall thickness (2V/S); bending, stress and modal response of the wall are not resolved - use beam/shell or refine";
 case 16384:return "INNER_SOLVE_PRECISION_FLOOR: an inner solve of the subspace iteration stopped at the attainable double-precision residual, above the study tolerance and below 1e-6; the modes passed the physical 1e-6 residual and orthogonality checks";
 case 8192:return "PARTIAL_SPECTRUM: only the leading eigenpairs converged to the physical residual within the iteration budget; fewer modes than requested are returned";
 case 512:return "Plastic-zone/contact peaks require separate mesh verification";
 case 128:return "Strain outside model screening limit; inspect the chosen formulation";
 default:return "Unknown structural warning";
 }
}
