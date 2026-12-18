/* Generated record-to-command dispatch; parsing never edits live state. */
if(!strcmp(kind,"material")&&p.thermal_materials_count==1){c.kind=LAB_SET_THERMAL_MATERIAL;c.thermal_material=p.thermal_materials[0];c.id=c.thermal_material.id;found=true;}
if(!strcmp(kind,"phase")&&p.thermal_phases_count==1){c.kind=LAB_SET_THERMAL_PHASE;c.thermal_phase=p.thermal_phases[0];c.id=c.thermal_phase.id;found=true;}
if(!strcmp(kind,"node")&&p.thermal_nodes_count==1){c.kind=LAB_SET_THERMAL_NODE;c.thermal_node=p.thermal_nodes[0];c.id=c.thermal_node.id;found=true;}
if(!strcmp(kind,"connection")&&p.thermal_connections_count==1){c.kind=LAB_SET_THERMAL_CONNECTION;c.thermal_connection=p.thermal_connections[0];c.id=c.thermal_connection.id;found=true;}
if(!strcmp(kind,"boundary")&&p.thermal_boundaries_count==1){c.kind=LAB_SET_THERMAL_BOUNDARY;c.thermal_boundary=p.thermal_boundaries[0];c.id=c.thermal_boundary.id;found=true;}
if(!strcmp(kind,"coupling")&&p.thermal_couplings_count==1){c.kind=LAB_SET_THERMAL_COUPLING;c.thermal_coupling=p.thermal_couplings[0];c.id=c.thermal_coupling.id;found=true;}
if(!strcmp(kind,"settings")&&p.thermal_settings_count==1){c.kind=LAB_CONFIGURE_THERMAL;c.thermal_settings=p.thermal_settings[0];c.id=c.thermal_settings.id;found=true;}
