/* Generated record-to-command dispatch; parsing never edits live state. */
if(!strcmp(kind,"study")&&p.thermal_fem_studys_count==1){c.kind=LAB_SET_THERMAL_FEM_STUDY;c.thermal_fem_study=p.thermal_fem_studys[0];c.id=c.thermal_fem_study.id;found=true;}
if(!strcmp(kind,"bc")&&p.thermal_fem_bcs_count==1){c.kind=LAB_SET_THERMAL_FEM_BC;c.thermal_fem_bc=p.thermal_fem_bcs[0];c.id=c.thermal_fem_bc.id;found=true;}
