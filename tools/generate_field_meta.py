#!/usr/bin/env python3
"""Generate src/text/field_meta.inc: the readable-model metadata of every catalog field (docs/READABLE_MODEL.md).

One entry per (record, field) of the AgentRecord catalog (src/agent/record_catalog.inc and the generated family includes), in catalog order:
the unit kind of a double, the enum labels of an unsigned, the target record type(s) of a reference, and the depth level (line, detail, hidden).
The catalog descriptions are read, never written: the frozen API schema digest is unchanged. The SI meaning in a description gives the unit of most
generated fields (RULES); the hand-written core records say only "SI; see model card", so their units, labels and targets are written below
(CORE and LABELS), read from the code that uses each field. test_readable fails when a catalog field has no entry.
Normal builds use the committed file; --check verifies it is what this script writes.
"""
import os,re,sys
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT=os.path.join(ROOT,'src/text/field_meta.inc')

def catalog():
    def expand(text):
        return re.sub(r'#include "([^"]+)"',lambda m:expand(open(os.path.join(ROOT,'src/agent',m.group(1))).read()),text)
    src=expand(open(os.path.join(ROOT,'src/agent/record_catalog.inc')).read())
    arrays={}
    for m in re.finditer(r'static const AgentField (fields_\w+)\[\]=\{(.*?)\n\};',src,re.S):
        fl=[]
        for f in re.finditer(r'\{"(\w+)",(AF_\w+),offsetof\((\w+),([\w\[\]\.]+)\),(\w+),[^"]*?"((?:[^"\\]|\\.)*)"\}|RF\((\w+),(\w+),(AF_\w+),(\w+),"((?:[^"\\]|\\.)*)"\)',m.group(2)):
            fl.append((f.group(1),f.group(2),f.group(5),f.group(6)) if f.group(1) else (f.group(8),f.group(9),f.group(10),f.group(11)))
        arrays[m.group(1)]=fl
    recs=re.findall(r'\{"([\w\.]+)","[^"]*",LAB_\w+,LAB_\w+,[^,]*(?:\([^)]*\))?,sizeof\((\w+)\),(fields_\w+),',src)
    return [(name,arrays[arr]) for name,_,arr in recs]

# ---- units of doubles: a rule on the SI meaning of a generated description, first match wins; CORE and VARIES override ----
RULES=[(r'^X component SI|^Y component SI|^Z component SI','LENGTH'),   # structural.bc prescribed displacement (load x/y/z are in VARIES)
 (r'W/\(m2 K\)','FILM'),(r'W/\(m K\)','CONDUCTIVITY'),(r'J/\(kg K\)','SPECIFIC_HEAT'),(r'W/m2','HEAT_FLUX'),(r'W/m3','VOLUMETRIC_POWER'),
 (r'\bW/K\b|solid-fluid hA','THERMAL_CONDUCTANCE'),(r'\bJ/K\b','HEAT_CAPACITY'),(r'J/kg','SPECIFIC_ENERGY'),(r'\bW\b','POWER'),
 (r'1/K','PER_KELVIN'),(r'Pa s2/m6','PUMP_CURVE'),(r'Pa/m','PENALTY'),(r'Pa s\b','VISCOSITY'),(r'\bNm\b','MOMENT'),
 (r'kg/m3','DENSITY'),(r'm2/s2','TURBULENT_ENERGY'),(r'm/s2','ACCELERATION'),(r'm/s','VELOCITY'),(r'\bm3\b','VOLUME'),(r'\bm2\b','AREA'),
 (r'1/s','PER_SECOND'),(r'\bPa\b','PRESSURE'),(r'\bK\b|kelvin','TEMPERATURE'),(r'\brad\b','ANGLE'),(r'\bm\b','LENGTH'),(r'\bs\b','TIME'),
 (r'dimensionless|fraction|factor|ratio|relative|residual|tolerance|Prandtl|coefficient K|cp/cv|CFL|y\+|norm|percentile|count|strain|arc length|load factor|relaxation|1\.\.1000','NONE')]
# whole-record or field overrides of the rules (generated families whose wording the rules read wrongly or not at all)
FIELD_UNIT={'structural.material.young':'MODULUS','structural.plastic.yield':'STRESS','structural.plastic.hardening':'MODULUS','structural.load.pressure':'STRESS',
 'structural.region.temperature':'TEMPERATURE','structural.property.temperature':'TEMPERATURE','fluid.bc.u':'SI','fluid.study.gas_constant':'SPECIFIC_HEAT',
 'fluid.study.turbulence_tolerance':'PER_SECOND','fluid.study.yplus_limit':'NONE','structural.nonlinear.arc_max_displacement':'LENGTH',
 'structural.dynamic.stiffness_damping':'TIME','verification.study.initial':'SI','verification.study.absolute_tolerance':'SI','verification.study.duration':'TIME',
 'structural.contact.nx':'NONE','structural.contact.ny':'NONE','structural.contact.nz':'NONE','structural.contact.offset':'LENGTH',
 'thermal.material.emissivity':'NONE','thermal.boundary.coefficient':'VARIES','structural.load.x':'VARIES','structural.load.y':'VARIES','structural.load.z':'VARIES',
 'structural.property.value':'VARIES','requirement.limit':'VARIES','requirement.safety_factor':'NONE','fluid.component.loss':'NONE','fluid.component.opening':'NONE',
 'structural.path.load':'NONE','structural.path.displacement':'NONE','structural.path.thermal':'NONE','structural.submodel.begin':'NONE','structural.submodel.end':'NONE',
 'thermal.settings.relaxation':'NONE','structural.study.thin_growth':'NONE','structural.study.thin_min':'NONE','structural.study.thin_max':'NONE',
 'structural.study.thin_flat_axial':'NONE','structural.study.thin_flat_plane':'NONE'}
# the hand-written core records: "SI; see model card and API enum tables" says nothing, so each double is read from the code that uses it
CORE={'material.density':'DENSITY','material.color':'NONE','material_pair.static_friction':'NONE','material_pair.dynamic_friction':'NONE','material_pair.restitution':'NONE',
 'body.mass':'MASS','body.center':'LENGTH','body.inertia':'INERTIA','body.velocity':'VELOCITY','body.angular_velocity':'ANGULAR_VELOCITY',
 'body.linear_damping':'PER_SECOND','body.angular_damping':'PER_SECOND','collider.center':'LENGTH','collider.size':'LENGTH',
 'joint.anchor_a':'LENGTH','joint.anchor_b':'LENGTH','joint.axis':'NONE','joint.lower':'VARIES','joint.upper':'VARIES','joint.distance':'LENGTH','joint.damping':'SI',
 'actuator.target':'SI','actuator.maximum':'SI','actuator.gain':'SI',   # effort or speed in the units of the joint and the actuator type
 'settings.dt':'TIME','settings.gravity':'ACCELERATION','settings.slop':'LENGTH','settings.bias':'NONE','settings.restitution_threshold':'VELOCITY','settings.maximum_rotation':'ANGLE',
 'device.parameter':'VARIES','device.wave':'SI','symbol.x':'NONE','symbol.y':'NONE','wire.bend_x':'NONE','wire.bend_y':'NONE','controller.period':'TIME',
 'pin.low':'VOLTAGE','pin.high':'VOLTAGE','pin.frequency':'FREQUENCY','logic.delay':'TIME','logic.threshold':'VOLTAGE','sensor.scale':'SI','sensor.offset':'SI',
 'electrical_settings.dt_min':'TIME','electrical_settings.dt_max':'TIME','electrical_settings.relative_tolerance':'NONE','electrical_settings.voltage_tolerance':'VOLTAGE',
 'electrical_settings.current_tolerance':'CURRENT','electrical_settings.coupling_interval':'TIME'}

# ---- enum labels of unsigned fields: "value label|..." ("flags a|b|c" for a bit set) ----
XYZ='0 X|1 Y|2 Z';ROLE='0 start|1 end|2 side';NOYES='0 no|1 yes'
LABELS={'entity.type':'0 generic|1 part|2 assembly','parameter.kind':'0 dimensionless|1 length|2 angle',
 'feature.type':'0 sketch|1 extrude|2 revolve|3 linear pattern|4 radial pattern|5 mirror|6 plane|7 union|8 cut|9 intersect','feature.plane':'0 XY|1 XZ|2 YZ','feature.axis':XYZ,
 'element.type':'0 point|1 line|2 rectangle|3 circle|4 arc|5 polygon',
 'constraint.type':'0 coincident|1 horizontal|2 vertical|3 distance|4 radius|5 diameter|6 angle|7 parallel|8 perpendicular|9 equal|10 concentric|11 fillet|12 chamfer',
 'body.motion':'0 static|1 dynamic|2 kinematic','body.mass_policy':'0 auto|1 manual','collider.type':'0 plane|1 sphere|2 box|3 capsule|4 cylinder','collider.automatic':NOYES,
 'joint.type':'0 fixed|1 revolute|2 prismatic|3 distance|4 spherical','joint.limited':NOYES,'actuator.type':'0 torque|1 force|2 velocity|3 servo',
 'settings.integration':'0 semi-implicit|1 smooth midpoint','net.ground':NOYES,
 'device.type':'0 resistor|1 capacitor|2 inductor|3 voltage|4 current|5 switch|6 diode|7 battery|8 motor|9 bridge|10 dac','device.waveform':'0 dc|1 step|2 pulse|3 sine',
 'pin.type':'0 gpio input|1 gpio output|2 adc|3 pwm|4 dac','signal.initial':'0 low|1 high|2 unknown|3 high impedance','logic.type':'0 not|1 and|2 or|3 delay|4 comparator',
 'sensor.type':'0 angle|1 speed','electrical_settings.method':'0 backward euler|1 trapezoidal|2 bdf2',
 'thermal.node.policy':'0 manual|1 from part mass','thermal.connection.type':'0 conductance|1 ideal contact|2 insulated',
 'thermal.boundary.type':'0 heat source|1 fixed temperature|2 convection|3 radiation','thermal.settings.coupling_mode':'0 loose|1 strong','thermal.settings.aitken':'0 fixed relaxation|1 aitken',
 'structural.study.type':'0 linear static|1 modal|2 nonlinear static|3 linear buckling|4 transient dynamics','structural.study.element_order':'0 default|1 T4|2 T10',
 'structural.study.preconditioner':'0 jacobi|1 IC(0)|2 nodal block jacobi|3 robust IC|4 auto','structural.study.idealization':'0 solid|1 beam|2 shell',
 'structural.study.idealization_rule':'0 not recorded|1 by a person|2 slender member|3 compact member|4 linear buckling',
 'structural.bc.selector':'0 surface|1 plane|2 region|3 point|4 box','structural.bc.role':ROLE,'structural.bc.axis':XYZ,'structural.bc.mask':'flags x|y|z|rx|ry|rz',
 'structural.load.selector':'0 surface|1 plane|2 region|3 point|4 box','structural.load.role':ROLE,'structural.load.axis':XYZ,
 'structural.load.type':'0 force|1 traction|2 pressure|3 gravity|4 moment|5 line load|6 resultant force',
 'structural.property.property':'0 young|1 yield|2 expansion|3 poisson','structural.property.range':'0 reject|1 clamp',
 'structural.nonlinear.geometric':'0 small strain|1 total lagrangian','structural.nonlinear.line_search':'0 off|1 backtracking','structural.nonlinear.solver':'0 auto|1 direct|2 iterative',
 'structural.nonlinear.stability_policy':'0 stop at critical|1 continue flagged','structural.nonlinear.control':'0 path|1 arc length','structural.nonlinear.arc_allow_negative':'0 stop|1 continue',
 'structural.nonlinear.arc_branch_switch':'0 no|1 plus mode|2 minus mode|3 both','structural.dynamic.function':'0 step|1 ramp|2 half-sine pulse|3 rectangular pulse|4 harmonic',
 'structural.contact.selector':'0 surface|1 plane|2 region','structural.contact.role':ROLE,'structural.contact.axis':XYZ,'structural.section.family':'0 rectangle|1 box|2 I|3 channel',
 'structural.boundary.kind':'0 distributed resultant|1 remote|2 bearing|3 fixed|4 point pin|5 axis roller|6 rigid reference','structural.boundary.surface':'0 edge or facet|1 shell surface',
 'structural.submodel.cut_policy':'0 full displacement|1 tangential cut|2 support-end axial',
 'fluid.node.type':'0 junction|1 reservoir|2 vented tank','fluid.component.type':'0 pipe|1 minor loss|2 valve|3 pump','fluid.study.advection':'0 first order|1 minmod',
 'fluid.study.flow_model':'0 laminar|1 SST|2 ideal gas','fluid.bc.face':'0 left|1 right|2 bottom|3 top','fluid.bc.type':'0 wall|1 velocity inlet|2 pressure outlet|3 slip|4 periodic',
 'fluid.bc.thermal':'0 insulated|1 fixed temperature|2 heat flux|3 solid exchange','fluid.interface.mode':'0 traction|1 heat flux','fluid.interface.role':ROLE,
 'fluid.interface.pressure':NOYES,'fluid.interface.shear':NOYES,'thermal_fem.study.type':'0 steady|1 transient','thermal_fem.bc.selector':'0 surface|1 plane|2 whole boundary',
 'thermal_fem.bc.role':ROLE,'thermal_fem.bc.axis':XYZ,'thermal_fem.bc.type':'0 fixed temperature|1 heat flux|2 convection',
 'verification.study.domain':'0 structural|1 thermal FEM|2 CFD|3 simulation','verification.study.kind':'0 mesh|1 time|2 tolerance|3 coupling|4 load step',
 'verification.study.statistic':'0 maximum|1 weighted mean|2 percentile|3 support extrapolation',
 'requirement.quantity':'0 stress|1 displacement|2 buckling factor|3 natural frequency|4 maximum temperature|5 mass|6 collapse factor','requirement.sense':'0 at most|1 at least',
 'requirement.limit_source':'0 stated|1 yield over safety factor','requirement.limit_property':'1 initial yield','requirement.axis':XYZ,'requirement.region':'0 no|1 box'}

# ---- reference targets of ID fields ("a|b" polymorphic, "*" any record; "a+b": a written bare, b with its type: the element of a face is a sketch
#      element or, for the face a fillet or chamfer makes, its constraint) ----
TARGETS={'entity.parent':'entity','parameter.part':'entity','feature.part':'entity','feature.input':'feature','feature.reference':'feature','element.sketch':'feature',
 'element.points':'element','constraint.sketch':'feature','constraint.a':'element','constraint.b':'element','material_pair.a':'material','material_pair.b':'material',
 'material_link.entity':'entity','material_link.material':'material','body.entity':'entity','collider.body':'body','joint.a':'body','joint.b':'body',
 'joint.reference_a':'feature','joint.reference_b':'feature','actuator.joint':'joint','device.entity':'entity','device.joint':'joint','device.control':'pin|signal',
 'terminal.device':'device','terminal.net':'net','symbol.device':'device','wire.from':'terminal','wire.to':'terminal','controller.entity':'entity',
 'pin.controller':'controller','pin.source':'net|sensor|signal','logic.input_a':'signal|net','logic.input_b':'signal','logic.output':'signal',
 'sensor.entity':'entity','sensor.joint':'joint','thermal.material.material':'material','thermal.phase.material':'material','thermal.node.entity':'entity',
 'thermal.connection.a':'thermal.node','thermal.connection.b':'thermal.node','thermal.boundary.node':'thermal.node','thermal.coupling.node':'thermal.node',
 'thermal.coupling.device':'device','structural.material.material':'material','structural.region.study':'structural.study','structural.region.part':'entity',
 'structural.region.material':'structural.material','structural.region.thermal_node':'thermal.node','structural.plastic.material':'structural.material',
 'structural.property.material':'structural.material','structural.nonlinear.study':'structural.study','structural.dynamic.study':'structural.study',
 'structural.path.study':'structural.study','structural.section.width_parameter':'parameter','structural.section.height_parameter':'parameter',
 'structural.section.web_parameter':'parameter','structural.section.flange_parameter':'parameter','structural.idealization.region':'structural.region',
 'structural.idealization.section':'structural.section','structural.idealization.length_parameter':'parameter','structural.boundary.source':'structural.load|structural.bc',
 'structural.submodel.study':'structural.study','structural.submodel.global_study':'structural.study','structural.submodel.region':'structural.region',
 'structural.submodel.global_region':'structural.region','fluid.node.medium':'fluid.medium','fluid.node.thermal_node':'thermal.node','fluid.component.a':'fluid.node',
 'fluid.component.b':'fluid.node','fluid.study.medium':'fluid.medium','fluid.study.obstacle':'entity','fluid.bc.study':'fluid.study','fluid.bc.thermal_node':'thermal.node',
 'fluid.interface.study':'fluid.study','fluid.interface.target':'structural.study|thermal_fem.study','fluid.interface.region':'structural.region',
 'thermal_fem.study.mesh_study':'structural.study','thermal_fem.bc.study':'thermal_fem.study','thermal_fem.bc.region':'structural.region',
 'verification.study.target':'structural.study|thermal_fem.study|fluid.study','verification.study.source':'*','requirement.limit_material':'structural.material',
 'requirement.target':'entity|structural.region','requirement.study':'structural.study|thermal_fem.study','requirement.evidence':'verification.study','variant.parameter':'parameter'}
for family in ('structural.bc','structural.load','structural.contact','thermal_fem.bc','fluid.interface'):
    TARGETS.setdefault(family+'.study','structural.study');TARGETS.setdefault(family+'.region','structural.region')
    TARGETS[family+'.generator']='feature';TARGETS[family+'.element']='element+constraint'

# ---- depth: hidden (id, versions), line (the essentials), detail (the rest) ----
LINE_ENUMS={'type','kind','family','quantity','domain','policy','motion','selector','mode','function','property','flow_model','control'}
LINE={'parameter.expression','feature.expression','element.expression','constraint.expression','material.density','body.mass','joint.axis','device.parameter',
 'structural.material.young','structural.material.poisson','structural.study.size','structural.study.modes','structural.region.temperature','structural.bc.mask',
 'structural.load.x','structural.load.y','structural.load.z','structural.load.pressure','structural.plastic.yield','structural.section.width','structural.section.height',
 'thermal.node.capacity','thermal.boundary.power','thermal.boundary.temperature','thermal.connection.conductance','fluid.medium.density','fluid.medium.viscosity',
 'fluid.study.nx','fluid.study.ny','fluid.bc.u','fluid.bc.pressure','fluid.component.length','fluid.component.diameter','requirement.limit','requirement.sense',
 'requirement.study','variant.parameter','variant.expression','thermal_fem.bc.temperature','verification.study.target'}

def meta(record,field,kind,description):
    key=record+'.'+field;unit='NONE';labels=None;targets=None
    if kind=='AF_DOUBLE':
        unit=CORE.get(key) or FIELD_UNIT.get(key)
        if not unit:
            for pattern,u in RULES:
                if re.search(pattern,description):unit=u;break
            else:raise SystemExit(f'no unit rule for {key}: {description!r}')
    if kind=='AF_UINT':labels=LABELS.get(key)
    if kind=='AF_ID' and field!='id':
        targets=TARGETS.get(key)
        if not targets:raise SystemExit(f'no reference target for {key}: {description!r}')
    if field=='id' or (kind=='AF_UINT' and (field=='version' or field.endswith('_version'))):depth='HIDDEN'
    elif field=='name' or key in LINE or (labels and field in LINE_ENUMS):depth='LINE'
    elif kind=='AF_ID' and field in ('part','sketch','study','material','node','device','controller','joint','body','entity','region','medium','source','target','a','b','from','to','mesh_study'):depth='LINE'
    else:depth='DETAIL'
    q=lambda s:'NULL' if s is None else '"'+s+'"'
    return f' {{"{record}","{field}",LAB_RU_{unit},LAB_DEPTH_{depth},{q(labels)},{q(targets)}}},'

def main():
    lines=['/* Generated by tools/generate_field_meta.py from the record catalog; see docs/READABLE_MODEL.md. One entry per catalog field, in catalog order:',
           '   {record, field, unit kind of a double, depth, enum labels "value label|...", reference targets "type|type" or "*"}. */']
    known=set()
    for record,fields in catalog():
        for field,kind,count,description in fields:
            known.add(record+'.'+field);lines.append(meta(record,field,kind,description))
    for table in (CORE,FIELD_UNIT,LABELS,TARGETS,LINE):
        for key in table:
            if key not in known:raise SystemExit(f'{key} is not a catalog field')
    text='\n'.join(lines)+'\n'
    if '--check' in sys.argv:
        if open(OUT).read()!=text:raise SystemExit(f'{OUT} differs from tools/generate_field_meta.py output')
        print(f'{OUT}: up to date');return
    os.makedirs(os.path.dirname(OUT),exist_ok=True);open(OUT,'w').write(text);print(f'{OUT}: {len(lines)-2} fields')
main()
