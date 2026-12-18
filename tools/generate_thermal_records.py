#!/usr/bin/env python3
"""Generate explicit v1 thermal wire fields; no ABI/struct serialization.
Normal offline builds use committed C. --check verifies reproducibility.
"""
from record_codegen import generate
# (name, C type, table, command field, command, [(field, wire kind, SI meaning)])
records=[
 ('material','LabThermalMaterial','thermal_materials','thermal_material','LAB_SET_THERMAL_MATERIAL', [('id','id','stable ID'),('material','id','base material ID'),('version','uint','thermal material version 1'),('specific_heat','double','J/(kg K)'),('conductivity','double','W/(m K); metadata, explicit network conductance used'),('emissivity','double','dimensionless metadata; radiation deferred'),('minimum_temperature','double','K validity lower bound'),('maximum_temperature','double','K validity upper bound'),('provenance','string','source or generic/example status')]),
 ('node','LabThermalNode','thermal_nodes','thermal_node','LAB_SET_THERMAL_NODE',[('id','id','stable ID'),('entity','id','scene entity, or 0 for unattached lump'),('version','uint','model version 1'),('policy','uint','0 manual capacity, 1 derive full Part mass times specific heat'),('name','string','human name'),('capacity','double','J/K manual; 0 allowed for derived'),('initial_temperature','double','K'),('maximum_temperature','double','K warning threshold')]),
 ('connection','LabThermalConnection','thermal_connections','thermal_connection','LAB_SET_THERMAL_CONNECTION',[('id','id','stable ID'),('a','id','thermal node ID'),('b','id','thermal node ID'),('type','uint','0 conductance, 1 ideal equal-temperature contact, 2 insulated'),('conductance','double','W/K; use 1 / resistance_K_per_W')]),
 ('boundary','LabThermalBoundary','thermal_boundaries','thermal_boundary','LAB_SET_THERMAL_BOUNDARY',[('id','id','stable ID'),('node','id','thermal node ID'),('type','uint','0 heat source, 1 fixed temperature, 2 ambient convection, 3 ambient radiation'),('power','double','W entering node (heat source)'),('temperature','double','K fixed or ambient'),('coefficient','double','W/(m2 K) convection h; dimensionless emissivity for radiation'),('area','double','m2 exposed area')]),
 ('coupling','LabThermalCoupling','thermal_couplings','thermal_coupling','LAB_SET_THERMAL_COUPLING',[('id','id','stable ID'),('node','id','thermal heat recipient and feedback temperature'),('device','id','resistor/motor/battery ID; one thermal owner'),('version','uint','coupling version 1'),('alpha','double','1/K resistance coefficient; 0 disables feedback'),('reference_temperature','double','K for electrical reference resistance'),('minimum_temperature','double','K validity lower bound'),('maximum_temperature','double','K validity upper bound')]),
 ('settings','LabThermalSettings','thermal_settings','thermal_settings','LAB_CONFIGURE_THERMAL',[('id','id','stable ID'),('version','uint','model version 1'),('solver_version','uint','solver version 1'),('coupling_version','uint','coupling version 1'),('iterations','uint','PCG iteration limit'),('interval','double','s thermal cadence, independent of electrical substeps'),('tolerance','double','scaled algebraic residual tolerance')]),
]
for name,typ,table,field,cmd,fields in records:
 if name=='settings': fields.extend([('coupling_mode','uint','0 loose, 1 strongly iterated at mechanical macro dt'),('coupling_iterations','uint','maximum iterations 2..128'),('aitken','uint','0 fixed relaxation; 1 bounded vector Aitken'),('coupling_tolerance','double','relative exchanged temperature tolerance'),('relaxation','double','initial relaxation .01..1')])

# Phase 25B: solid-liquid phase change of a base material, for transient thermal FEM; a project that has one is written as LAB 21.
records.insert([r[0] for r in records].index('material')+1,('phase','LabThermalPhase','thermal_phases','thermal_phase','LAB_SET_THERMAL_PHASE',
 [('id','id','stable ID'),('material','id','base material ID (it needs a thermal material)'),('version','uint','model version 1'),
  ('solidus','double','solidus temperature K (liquid fraction 0)'),('liquidus','double','liquidus temperature K (liquid fraction 1), at least solidus + 0.01 K'),
  ('latent_heat','double','latent heat of fusion J/kg')]))

generate('thermal',records,'src/thermal/persistence.c','src/thermal/console_records.inc',
 summaries={'phase':'Inspect or edit the solid-liquid phase change of a material in SI (transient thermal FEM)'})
