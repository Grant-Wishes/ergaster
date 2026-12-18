/* Generated record-to-command dispatch; parsing never edits live state. */
if(!strcmp(kind,"medium")&&p.fluid_mediums_count==1){c.kind=LAB_SET_FLUID_MEDIUM;c.fluid_medium=p.fluid_mediums[0];c.id=c.fluid_medium.id;found=true;}
if(!strcmp(kind,"node")&&p.fluid_nodes_count==1){c.kind=LAB_SET_FLUID_NODE;c.fluid_node=p.fluid_nodes[0];c.id=c.fluid_node.id;found=true;}
if(!strcmp(kind,"component")&&p.fluid_components_count==1){c.kind=LAB_SET_FLUID_COMPONENT;c.fluid_component=p.fluid_components[0];c.id=c.fluid_component.id;found=true;}
if(!strcmp(kind,"study")&&p.fluid_studys_count==1){c.kind=LAB_SET_FLUID_STUDY;c.fluid_study=p.fluid_studys[0];c.id=c.fluid_study.id;found=true;}
if(!strcmp(kind,"bc")&&p.fluid_bcs_count==1){c.kind=LAB_SET_FLUID_BC;c.fluid_bc=p.fluid_bcs[0];c.id=c.fluid_bc.id;found=true;}
if(!strcmp(kind,"interface")&&p.fluid_interfaces_count==1){c.kind=LAB_SET_FLUID_INTERFACE;c.fluid_interface=p.fluid_interfaces[0];c.id=c.fluid_interface.id;found=true;}
