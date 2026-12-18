#!/usr/bin/env python3
"""Generate explicit v1 fluid wire fields; no ABI/struct serialization.
Normal offline builds use committed C. --check verifies reproducibility.
"""
from record_codegen import generate
# (name, C type, table, command field, command, [(field, wire kind, SI meaning)])
records=[('study', 'LabThermalFemStudy', 'thermal_fem_studys', 'thermal_fem_study', 'LAB_SET_THERMAL_FEM_STUDY', [('id', 'id', 'stable ID'), ('mesh_study', 'id', 'structural study ID'), ('version', 'uint', 'thermal FEM model version 1'), ('type', 'uint', '0 steady, 1 transient Backward Euler'), ('steps', 'uint', 'transient steps 1..10000'), ('iterations', 'uint', 'PCG cap'), ('initial_temperature', 'double', 'initial K'), ('dt', 'double', 'step s'), ('tolerance', 'double', 'linear relative residual'), ('source', 'double', 'uniform volumetric heat source W/m3'), ('name', 'string', 'study name')]), ('bc', 'LabThermalFemBC', 'thermal_fem_bcs', 'thermal_fem_bc', 'LAB_SET_THERMAL_FEM_BC', [('id', 'id', 'stable ID'), ('study', 'id', 'thermal_fem study'), ('region', 'id', 'structural region'), ('generator', 'id', 'generating feature reference'), ('element', 'id', 'sketch element reference'), ('selector', 'uint', '0 semantic, 1 world plane, 2 whole boundary'), ('role', 'uint', '0 start, 1 end, 2 side'), ('side', 'uint', 'sketch side'), ('axis', 'uint', '0 X, 1 Y, 2 Z'), ('type', 'uint', '0 fixed temperature, 1 inward flux, 2 convection'), ('coordinate', 'double', 'plane m'), ('tolerance', 'double', 'selection tolerance m'), ('temperature', 'double', 'fixed/ambient K'), ('flux', 'double', 'inward W/m2'), ('coefficient', 'double', 'h W/(m2 K)')])]

generate('thermal_fem',records,'src/thermal/fem_persistence.c','src/thermal/fem_console_records.inc')
