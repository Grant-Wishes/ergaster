/* Generated record-to-command dispatch; parsing never edits live state. */
if(!strcmp(kind,"material")&&p.structural_materials_count==1){c.kind=LAB_SET_STRUCTURAL_MATERIAL;c.structural_material=p.structural_materials[0];c.id=c.structural_material.id;found=true;}
if(!strcmp(kind,"study")&&p.structural_studies_count==1){c.kind=LAB_SET_STRUCTURAL_STUDY;c.structural_study=p.structural_studies[0];c.id=c.structural_study.id;found=true;}
if(!strcmp(kind,"region")&&p.structural_regions_count==1){c.kind=LAB_SET_STRUCTURAL_REGION;c.structural_region=p.structural_regions[0];c.id=c.structural_region.id;found=true;}
if(!strcmp(kind,"bc")&&p.structural_bcs_count==1){c.kind=LAB_SET_STRUCTURAL_BC;c.structural_bc=p.structural_bcs[0];c.id=c.structural_bc.id;found=true;}
if(!strcmp(kind,"load")&&p.structural_loads_count==1){c.kind=LAB_SET_STRUCTURAL_LOAD;c.structural_load=p.structural_loads[0];c.id=c.structural_load.id;found=true;}
if(!strcmp(kind,"plastic")&&p.structural_plastics_count==1){c.kind=LAB_SET_STRUCTURAL_PLASTIC;c.structural_plastic=p.structural_plastics[0];c.id=c.structural_plastic.id;found=true;}
if(!strcmp(kind,"property")&&p.structural_properties_count==1){c.kind=LAB_SET_STRUCTURAL_PROPERTY;c.structural_property=p.structural_properties[0];c.id=c.structural_property.id;found=true;}
if(!strcmp(kind,"nonlinear")&&p.structural_nonlinears_count==1){c.kind=LAB_SET_STRUCTURAL_NONLINEAR;c.structural_nonlinear=p.structural_nonlinears[0];c.id=c.structural_nonlinear.id;found=true;}
if(!strcmp(kind,"dynamic")&&p.structural_dynamics_count==1){c.kind=LAB_SET_STRUCTURAL_DYNAMIC;c.structural_dynamic=p.structural_dynamics[0];c.id=c.structural_dynamic.id;found=true;}
if(!strcmp(kind,"path")&&p.structural_paths_count==1){c.kind=LAB_SET_STRUCTURAL_PATH;c.structural_path=p.structural_paths[0];c.id=c.structural_path.id;found=true;}
if(!strcmp(kind,"contact")&&p.structural_contacts_count==1){c.kind=LAB_SET_STRUCTURAL_CONTACT;c.structural_contact=p.structural_contacts[0];c.id=c.structural_contact.id;found=true;}
if(!strcmp(kind,"section")&&p.structural_sections_count==1){c.kind=LAB_SET_STRUCTURAL_SECTION;c.structural_section=p.structural_sections[0];c.id=c.structural_section.id;found=true;}
if(!strcmp(kind,"idealization")&&p.structural_idealizations_count==1){c.kind=LAB_SET_STRUCTURAL_IDEALIZATION;c.structural_idealization=p.structural_idealizations[0];c.id=c.structural_idealization.id;found=true;}
if(!strcmp(kind,"boundary")&&p.structural_boundaries_count==1){c.kind=LAB_SET_STRUCTURAL_BOUNDARY;c.structural_boundary=p.structural_boundaries[0];c.id=c.structural_boundary.id;found=true;}
if(!strcmp(kind,"submodel")&&p.structural_submodels_count==1){c.kind=LAB_SET_STRUCTURAL_SUBMODEL;c.structural_submodel=p.structural_submodels[0];c.id=c.structural_submodel.id;found=true;}
