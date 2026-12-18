/* Explicit version-1 wire fields. Offsets are internal access only; never serialized. */
static const AgentField fields_entity[]={
 {"id",AF_ID,offsetof(LabEntity,id),1,sizeof(((LabEntity*)0)->id),"Stable uint64 decimal string"},
 {"parent",AF_ID,offsetof(LabEntity,parent),1,sizeof(((LabEntity*)0)->parent),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabEntity,type),1,sizeof(((LabEntity*)0)->type),"Versioned definition field"},
 {"name",AF_STRING,offsetof(LabEntity,name),1,sizeof(((LabEntity*)0)->name),"Versioned definition field"},
};
static const void *at_entity(const LabProject *p,size_t i){return lab_entity_at(p,i);}
static const AgentField fields_parameter[]={
 {"id",AF_ID,offsetof(LabParameter,id),1,sizeof(((LabParameter*)0)->id),"Stable uint64 decimal string"},
 {"part",AF_ID,offsetof(LabParameter,part),1,sizeof(((LabParameter*)0)->part),"Stable uint64 decimal string"},
 {"kind",AF_UINT,offsetof(LabParameter,kind),1,sizeof(((LabParameter*)0)->kind),"Versioned definition field"},
 {"name",AF_STRING,offsetof(LabParameter,name),1,sizeof(((LabParameter*)0)->name),"Versioned definition field"},
 {"expression",AF_STRING,offsetof(LabParameter,expression),1,sizeof(((LabParameter*)0)->expression),"Versioned definition field"},
};
static const void *at_parameter(const LabProject *p,size_t i){return lab_parameter_at(p,i);}
static const AgentField fields_feature[]={
 {"id",AF_ID,offsetof(LabFeature,id),1,sizeof(((LabFeature*)0)->id),"Stable uint64 decimal string"},
 {"part",AF_ID,offsetof(LabFeature,part),1,sizeof(((LabFeature*)0)->part),"Stable uint64 decimal string"},
 {"input",AF_ID,offsetof(LabFeature,input),1,sizeof(((LabFeature*)0)->input),"Stable uint64 decimal string"},
 {"reference",AF_ID,offsetof(LabFeature,reference),1,sizeof(((LabFeature*)0)->reference),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabFeature,type),1,sizeof(((LabFeature*)0)->type),"Versioned definition field"},
 {"version",AF_UINT,offsetof(LabFeature,version),1,sizeof(((LabFeature*)0)->version),"Versioned definition field"},
 {"plane",AF_UINT,offsetof(LabFeature,plane),1,sizeof(((LabFeature*)0)->plane),"Versioned definition field"},
 {"axis",AF_UINT,offsetof(LabFeature,axis),1,sizeof(((LabFeature*)0)->axis),"Versioned definition field"},
 {"symmetric",AF_BOOL,offsetof(LabFeature,symmetric),1,sizeof(((LabFeature*)0)->symmetric),"Versioned definition field"},
 {"name",AF_STRING,offsetof(LabFeature,name),1,sizeof(((LabFeature*)0)->name),"Versioned definition field"},
 {"expression",AF_STRING,offsetof(LabFeature,expression),4,sizeof(((LabFeature*)0)->expression[0]),"Versioned definition field"},
};
static const void *at_feature(const LabProject *p,size_t i){return lab_feature_at(p,i);}
static const AgentField fields_element[]={
 {"id",AF_ID,offsetof(LabSketchElement,id),1,sizeof(((LabSketchElement*)0)->id),"Stable uint64 decimal string"},
 {"sketch",AF_ID,offsetof(LabSketchElement,sketch),1,sizeof(((LabSketchElement*)0)->sketch),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabSketchElement,type),1,sizeof(((LabSketchElement*)0)->type),"Versioned definition field"},
 {"construction",AF_BOOL,offsetof(LabSketchElement,construction),1,sizeof(((LabSketchElement*)0)->construction),"Versioned definition field"},
 {"fixed_mask",AF_UINT,offsetof(LabSketchElement,fixed_mask),1,sizeof(((LabSketchElement*)0)->fixed_mask),"Versioned definition field"},
 {"expression",AF_STRING,offsetof(LabSketchElement,expression),6,sizeof(((LabSketchElement*)0)->expression[0]),"Versioned definition field"},
 {"point_count",AF_UINT,offsetof(LabSketchElement,point_count),1,sizeof(((LabSketchElement*)0)->point_count),"Versioned definition field"},
 {"points",AF_ID,offsetof(LabSketchElement,points),32,sizeof(((LabSketchElement*)0)->points[0]),"Stable uint64 decimal string"},
};
static const void *at_element(const LabProject *p,size_t i){return lab_element_at(p,i);}
static const AgentField fields_constraint[]={
 {"id",AF_ID,offsetof(LabSketchConstraint,id),1,sizeof(((LabSketchConstraint*)0)->id),"Stable uint64 decimal string"},
 {"sketch",AF_ID,offsetof(LabSketchConstraint,sketch),1,sizeof(((LabSketchConstraint*)0)->sketch),"Stable uint64 decimal string"},
 {"a",AF_ID,offsetof(LabSketchConstraint,a),1,sizeof(((LabSketchConstraint*)0)->a),"Stable uint64 decimal string"},
 {"b",AF_ID,offsetof(LabSketchConstraint,b),1,sizeof(((LabSketchConstraint*)0)->b),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabSketchConstraint,type),1,sizeof(((LabSketchConstraint*)0)->type),"Versioned definition field"},
 {"a_point",AF_UINT,offsetof(LabSketchConstraint,a_point),1,sizeof(((LabSketchConstraint*)0)->a_point),"Versioned definition field"},
 {"b_point",AF_UINT,offsetof(LabSketchConstraint,b_point),1,sizeof(((LabSketchConstraint*)0)->b_point),"Versioned definition field"},
 {"expression",AF_STRING,offsetof(LabSketchConstraint,expression),1,sizeof(((LabSketchConstraint*)0)->expression),"Versioned definition field"},
};
static const void *at_constraint(const LabProject *p,size_t i){return lab_constraint_at(p,i);}
static const AgentField fields_material[]={
 {"id",AF_ID,offsetof(LabMaterial,id),1,sizeof(((LabMaterial*)0)->id),"Stable uint64 decimal string"},
 {"name",AF_STRING,offsetof(LabMaterial,name),1,sizeof(((LabMaterial*)0)->name),"Versioned definition field"},
 {"version",AF_UINT,offsetof(LabMaterial,version),1,sizeof(((LabMaterial*)0)->version),"Versioned definition field"},
 {"density",AF_DOUBLE,offsetof(LabMaterial,density),1,sizeof(((LabMaterial*)0)->density),"SI; see model card and API enum tables"},
 {"color",AF_DOUBLE,offsetof(LabMaterial,color),3,sizeof(((LabMaterial*)0)->color[0]),"SI; see model card and API enum tables"},
};
static const void *at_material(const LabProject *p,size_t i){return lab_material_at(p,i);}
static const AgentField fields_material_pair[]={
 {"id",AF_ID,offsetof(LabMaterialPair,id),1,sizeof(((LabMaterialPair*)0)->id),"Stable uint64 decimal string"},
 {"a",AF_ID,offsetof(LabMaterialPair,a),1,sizeof(((LabMaterialPair*)0)->a),"Stable uint64 decimal string"},
 {"b",AF_ID,offsetof(LabMaterialPair,b),1,sizeof(((LabMaterialPair*)0)->b),"Stable uint64 decimal string"},
 {"static_friction",AF_DOUBLE,offsetof(LabMaterialPair,static_friction),1,sizeof(((LabMaterialPair*)0)->static_friction),"SI; see model card and API enum tables"},
 {"dynamic_friction",AF_DOUBLE,offsetof(LabMaterialPair,dynamic_friction),1,sizeof(((LabMaterialPair*)0)->dynamic_friction),"SI; see model card and API enum tables"},
 {"restitution",AF_DOUBLE,offsetof(LabMaterialPair,restitution),1,sizeof(((LabMaterialPair*)0)->restitution),"SI; see model card and API enum tables"},
};
static const void *at_material_pair(const LabProject *p,size_t i){return lab_material_pair_at(p,i);}
static const AgentField fields_material_link[]={
 {"id",AF_ID,offsetof(LabMaterialLink,id),1,sizeof(((LabMaterialLink*)0)->id),"Stable uint64 decimal string"},
 {"entity",AF_ID,offsetof(LabMaterialLink,entity),1,sizeof(((LabMaterialLink*)0)->entity),"Stable uint64 decimal string"},
 {"material",AF_ID,offsetof(LabMaterialLink,material),1,sizeof(((LabMaterialLink*)0)->material),"Stable uint64 decimal string"},
};
static const void *at_material_link(const LabProject *p,size_t i){return lab_material_link_at(p,i);}
static const AgentField fields_body[]={
 {"id",AF_ID,offsetof(LabRigidBodyDefinition,id),1,sizeof(((LabRigidBodyDefinition*)0)->id),"Stable uint64 decimal string"},
 {"entity",AF_ID,offsetof(LabRigidBodyDefinition,entity),1,sizeof(((LabRigidBodyDefinition*)0)->entity),"Stable uint64 decimal string"},
 {"version",AF_UINT,offsetof(LabRigidBodyDefinition,version),1,sizeof(((LabRigidBodyDefinition*)0)->version),"Versioned definition field"},
 {"motion",AF_UINT,offsetof(LabRigidBodyDefinition,motion),1,sizeof(((LabRigidBodyDefinition*)0)->motion),"Versioned definition field"},
 {"mass_policy",AF_UINT,offsetof(LabRigidBodyDefinition,mass_policy),1,sizeof(((LabRigidBodyDefinition*)0)->mass_policy),"Versioned definition field"},
 {"mass",AF_DOUBLE,offsetof(LabRigidBodyDefinition,mass),1,sizeof(((LabRigidBodyDefinition*)0)->mass),"SI; see model card and API enum tables"},
 {"center",AF_DOUBLE,offsetof(LabRigidBodyDefinition,center),3,sizeof(((LabRigidBodyDefinition*)0)->center[0]),"SI; see model card and API enum tables"},
 {"inertia",AF_DOUBLE,offsetof(LabRigidBodyDefinition,inertia),6,sizeof(((LabRigidBodyDefinition*)0)->inertia[0]),"SI; see model card and API enum tables"},
 {"velocity",AF_DOUBLE,offsetof(LabRigidBodyDefinition,velocity),3,sizeof(((LabRigidBodyDefinition*)0)->velocity[0]),"SI; see model card and API enum tables"},
 {"angular_velocity",AF_DOUBLE,offsetof(LabRigidBodyDefinition,angular_velocity),3,sizeof(((LabRigidBodyDefinition*)0)->angular_velocity[0]),"SI; see model card and API enum tables"},
 {"linear_damping",AF_DOUBLE,offsetof(LabRigidBodyDefinition,linear_damping),1,sizeof(((LabRigidBodyDefinition*)0)->linear_damping),"SI; see model card and API enum tables"},
 {"angular_damping",AF_DOUBLE,offsetof(LabRigidBodyDefinition,angular_damping),1,sizeof(((LabRigidBodyDefinition*)0)->angular_damping),"SI; see model card and API enum tables"},
};
static const void *at_body(const LabProject *p,size_t i){return lab_body_at(p,i);}
static const AgentField fields_collider[]={
 {"id",AF_ID,offsetof(LabColliderDefinition,id),1,sizeof(((LabColliderDefinition*)0)->id),"Stable uint64 decimal string"},
 {"body",AF_ID,offsetof(LabColliderDefinition,body),1,sizeof(((LabColliderDefinition*)0)->body),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabColliderDefinition,type),1,sizeof(((LabColliderDefinition*)0)->type),"Versioned definition field"},
 {"automatic",AF_UINT,offsetof(LabColliderDefinition,automatic),1,sizeof(((LabColliderDefinition*)0)->automatic),"Versioned definition field"},
 {"center",AF_DOUBLE,offsetof(LabColliderDefinition,center),3,sizeof(((LabColliderDefinition*)0)->center[0]),"SI; see model card and API enum tables"},
 {"size",AF_DOUBLE,offsetof(LabColliderDefinition,size),3,sizeof(((LabColliderDefinition*)0)->size[0]),"SI; see model card and API enum tables"},
};
static const void *at_collider(const LabProject *p,size_t i){return lab_collider_at(p,i);}
static const AgentField fields_joint[]={
 {"id",AF_ID,offsetof(LabJointDefinition,id),1,sizeof(((LabJointDefinition*)0)->id),"Stable uint64 decimal string"},
 {"a",AF_ID,offsetof(LabJointDefinition,a),1,sizeof(((LabJointDefinition*)0)->a),"Stable uint64 decimal string"},
 {"b",AF_ID,offsetof(LabJointDefinition,b),1,sizeof(((LabJointDefinition*)0)->b),"Stable uint64 decimal string"},
 {"reference_a",AF_ID,offsetof(LabJointDefinition,reference_a),1,sizeof(((LabJointDefinition*)0)->reference_a),"Stable uint64 decimal string"},
 {"reference_b",AF_ID,offsetof(LabJointDefinition,reference_b),1,sizeof(((LabJointDefinition*)0)->reference_b),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabJointDefinition,type),1,sizeof(((LabJointDefinition*)0)->type),"Versioned definition field"},
 {"limited",AF_UINT,offsetof(LabJointDefinition,limited),1,sizeof(((LabJointDefinition*)0)->limited),"Versioned definition field"},
 {"anchor_a",AF_DOUBLE,offsetof(LabJointDefinition,anchor_a),3,sizeof(((LabJointDefinition*)0)->anchor_a[0]),"SI; see model card and API enum tables"},
 {"anchor_b",AF_DOUBLE,offsetof(LabJointDefinition,anchor_b),3,sizeof(((LabJointDefinition*)0)->anchor_b[0]),"SI; see model card and API enum tables"},
 {"axis",AF_DOUBLE,offsetof(LabJointDefinition,axis),3,sizeof(((LabJointDefinition*)0)->axis[0]),"SI; see model card and API enum tables"},
 {"lower",AF_DOUBLE,offsetof(LabJointDefinition,lower),1,sizeof(((LabJointDefinition*)0)->lower),"SI; see model card and API enum tables"},
 {"upper",AF_DOUBLE,offsetof(LabJointDefinition,upper),1,sizeof(((LabJointDefinition*)0)->upper),"SI; see model card and API enum tables"},
 {"distance",AF_DOUBLE,offsetof(LabJointDefinition,distance),1,sizeof(((LabJointDefinition*)0)->distance),"SI; see model card and API enum tables"},
 {"damping",AF_DOUBLE,offsetof(LabJointDefinition,damping),1,sizeof(((LabJointDefinition*)0)->damping),"SI; see model card and API enum tables"},
};
static const void *at_joint(const LabProject *p,size_t i){return lab_joint_at(p,i);}
static const AgentField fields_actuator[]={
 {"id",AF_ID,offsetof(LabActuatorDefinition,id),1,sizeof(((LabActuatorDefinition*)0)->id),"Stable uint64 decimal string"},
 {"joint",AF_ID,offsetof(LabActuatorDefinition,joint),1,sizeof(((LabActuatorDefinition*)0)->joint),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabActuatorDefinition,type),1,sizeof(((LabActuatorDefinition*)0)->type),"Versioned definition field"},
 {"target",AF_DOUBLE,offsetof(LabActuatorDefinition,target),1,sizeof(((LabActuatorDefinition*)0)->target),"SI; see model card and API enum tables"},
 {"maximum",AF_DOUBLE,offsetof(LabActuatorDefinition,maximum),1,sizeof(((LabActuatorDefinition*)0)->maximum),"SI; see model card and API enum tables"},
 {"gain",AF_DOUBLE,offsetof(LabActuatorDefinition,gain),1,sizeof(((LabActuatorDefinition*)0)->gain),"SI; see model card and API enum tables"},
};
static const void *at_actuator(const LabProject *p,size_t i){return lab_actuator_at(p,i);}
static const AgentField fields_settings[]={
 {"id",AF_ID,offsetof(LabSimulationSettings,id),1,sizeof(((LabSimulationSettings*)0)->id),"Stable uint64 decimal string"},
 {"version",AF_UINT,offsetof(LabSimulationSettings,version),1,sizeof(((LabSimulationSettings*)0)->version),"Versioned definition field"},
 {"iterations",AF_UINT,offsetof(LabSimulationSettings,iterations),1,sizeof(((LabSimulationSettings*)0)->iterations),"Versioned definition field"},
 {"dt",AF_DOUBLE,offsetof(LabSimulationSettings,dt),1,sizeof(((LabSimulationSettings*)0)->dt),"SI; see model card and API enum tables"},
 {"gravity",AF_DOUBLE,offsetof(LabSimulationSettings,gravity),3,sizeof(((LabSimulationSettings*)0)->gravity[0]),"SI; see model card and API enum tables"},
 {"slop",AF_DOUBLE,offsetof(LabSimulationSettings,slop),1,sizeof(((LabSimulationSettings*)0)->slop),"SI; see model card and API enum tables"},
 {"bias",AF_DOUBLE,offsetof(LabSimulationSettings,bias),1,sizeof(((LabSimulationSettings*)0)->bias),"SI; see model card and API enum tables"},
 {"restitution_threshold",AF_DOUBLE,offsetof(LabSimulationSettings,restitution_threshold),1,sizeof(((LabSimulationSettings*)0)->restitution_threshold),"SI; see model card and API enum tables"},
 {"integration",AF_UINT,offsetof(LabSimulationSettings,integration),1,sizeof(((LabSimulationSettings*)0)->integration),"0 semi-implicit; 1 smooth midpoint only without colliders/joints"},
 {"substeps",AF_UINT,offsetof(LabSimulationSettings,substeps),1,sizeof(((LabSimulationSettings*)0)->substeps),"Deterministic substeps 0/1 to 128"},
 {"maximum_rotation",AF_DOUBLE,offsetof(LabSimulationSettings,maximum_rotation),1,sizeof(((LabSimulationSettings*)0)->maximum_rotation),"Maximum estimated radians per substep; 0 disabled"},
};
static const void *at_settings(const LabProject *p,size_t i){return lab_settings_at(p,i);}
static const AgentField fields_net[]={
 {"id",AF_ID,offsetof(LabElectricalNet,id),1,sizeof(((LabElectricalNet*)0)->id),"Stable uint64 decimal string"},
 {"name",AF_STRING,offsetof(LabElectricalNet,name),1,sizeof(((LabElectricalNet*)0)->name),"Versioned definition field"},
 {"ground",AF_UINT,offsetof(LabElectricalNet,ground),1,sizeof(((LabElectricalNet*)0)->ground),"Versioned definition field"},
};
static const void *at_net(const LabProject *p,size_t i){return lab_enet_at(p,i);}
static const AgentField fields_device[]={
 {"id",AF_ID,offsetof(LabElectricalDevice,id),1,sizeof(((LabElectricalDevice*)0)->id),"Stable uint64 decimal string"},
 {"entity",AF_ID,offsetof(LabElectricalDevice,entity),1,sizeof(((LabElectricalDevice*)0)->entity),"Stable uint64 decimal string"},
 {"joint",AF_ID,offsetof(LabElectricalDevice,joint),1,sizeof(((LabElectricalDevice*)0)->joint),"Stable uint64 decimal string"},
 {"control",AF_ID,offsetof(LabElectricalDevice,control),1,sizeof(((LabElectricalDevice*)0)->control),"References: pin signal; explicit control bridge"},
 {"type",AF_UINT,offsetof(LabElectricalDevice,type),1,sizeof(((LabElectricalDevice*)0)->type),"Versioned definition field"},
 {"version",AF_UINT,offsetof(LabElectricalDevice,version),1,sizeof(((LabElectricalDevice*)0)->version),"Versioned definition field"},
 {"waveform",AF_UINT,offsetof(LabElectricalDevice,waveform),1,sizeof(((LabElectricalDevice*)0)->waveform),"Versioned definition field"},
 {"name",AF_STRING,offsetof(LabElectricalDevice,name),1,sizeof(((LabElectricalDevice*)0)->name),"Versioned definition field"},
 {"parameter",AF_DOUBLE,offsetof(LabElectricalDevice,parameter),12,sizeof(((LabElectricalDevice*)0)->parameter[0]),"SI; see model card and API enum tables"},
 {"wave",AF_DOUBLE,offsetof(LabElectricalDevice,wave),6,sizeof(((LabElectricalDevice*)0)->wave[0]),"SI; see model card and API enum tables"},
};
static const void *at_device(const LabProject *p,size_t i){return lab_device_at(p,i);}
static const AgentField fields_terminal[]={
 {"id",AF_ID,offsetof(LabElectricalTerminal,id),1,sizeof(((LabElectricalTerminal*)0)->id),"Stable uint64 decimal string"},
 {"device",AF_ID,offsetof(LabElectricalTerminal,device),1,sizeof(((LabElectricalTerminal*)0)->device),"Stable uint64 decimal string"},
 {"net",AF_ID,offsetof(LabElectricalTerminal,net),1,sizeof(((LabElectricalTerminal*)0)->net),"Stable uint64 decimal string"},
 {"ordinal",AF_UINT,offsetof(LabElectricalTerminal,ordinal),1,sizeof(((LabElectricalTerminal*)0)->ordinal),"Versioned definition field"},
};
static const void *at_terminal(const LabProject *p,size_t i){return lab_terminal_at(p,i);}
static const AgentField fields_symbol[]={
 {"id",AF_ID,offsetof(LabSchematicSymbol,id),1,sizeof(((LabSchematicSymbol*)0)->id),"Stable uint64 decimal string"},
 {"device",AF_ID,offsetof(LabSchematicSymbol,device),1,sizeof(((LabSchematicSymbol*)0)->device),"Stable uint64 decimal string"},
 {"x",AF_DOUBLE,offsetof(LabSchematicSymbol,x),1,sizeof(((LabSchematicSymbol*)0)->x),"SI; see model card and API enum tables"},
 {"y",AF_DOUBLE,offsetof(LabSchematicSymbol,y),1,sizeof(((LabSchematicSymbol*)0)->y),"SI; see model card and API enum tables"},
 {"rotation",AF_UINT,offsetof(LabSchematicSymbol,rotation),1,sizeof(((LabSchematicSymbol*)0)->rotation),"Versioned definition field"},
};
static const void *at_symbol(const LabProject *p,size_t i){return lab_symbol_at(p,i);}
static const AgentField fields_wire[]={
 {"id",AF_ID,offsetof(LabSchematicWire,id),1,sizeof(((LabSchematicWire*)0)->id),"Stable uint64 decimal string"},
 {"from",AF_ID,offsetof(LabSchematicWire,from),1,sizeof(((LabSchematicWire*)0)->from),"Stable uint64 decimal string"},
 {"to",AF_ID,offsetof(LabSchematicWire,to),1,sizeof(((LabSchematicWire*)0)->to),"Stable uint64 decimal string"},
 {"bend_x",AF_DOUBLE,offsetof(LabSchematicWire,bend_x),1,sizeof(((LabSchematicWire*)0)->bend_x),"SI; see model card and API enum tables"},
 {"bend_y",AF_DOUBLE,offsetof(LabSchematicWire,bend_y),1,sizeof(((LabSchematicWire*)0)->bend_y),"SI; see model card and API enum tables"},
};
static const void *at_wire(const LabProject *p,size_t i){return lab_wire_at(p,i);}
static const AgentField fields_controller[]={
 {"id",AF_ID,offsetof(LabControllerDefinition,id),1,sizeof(((LabControllerDefinition*)0)->id),"Stable uint64 decimal string"},
 {"entity",AF_ID,offsetof(LabControllerDefinition,entity),1,sizeof(((LabControllerDefinition*)0)->entity),"Stable uint64 decimal string"},
 {"version",AF_UINT,offsetof(LabControllerDefinition,version),1,sizeof(((LabControllerDefinition*)0)->version),"Versioned definition field"},
 {"name",AF_STRING,offsetof(LabControllerDefinition,name),1,sizeof(((LabControllerDefinition*)0)->name),"Versioned definition field"},
 {"period",AF_DOUBLE,offsetof(LabControllerDefinition,period),1,sizeof(((LabControllerDefinition*)0)->period),"SI; see model card and API enum tables"},
 {"source",AF_STRING,offsetof(LabControllerDefinition,source),1,sizeof(((LabControllerDefinition*)0)->source),"Versioned definition field"},
};
static const void *at_controller(const LabProject *p,size_t i){return lab_controller_at(p,i);}
static const AgentField fields_pin[]={
 {"id",AF_ID,offsetof(LabControllerPin,id),1,sizeof(((LabControllerPin*)0)->id),"Stable uint64 decimal string"},
 {"controller",AF_ID,offsetof(LabControllerPin,controller),1,sizeof(((LabControllerPin*)0)->controller),"Stable uint64 decimal string"},
 {"source",AF_ID,offsetof(LabControllerPin,source),1,sizeof(((LabControllerPin*)0)->source),"References: net sensor signal; ADC uses net or sensor, GPIO uses signal"},
 {"index",AF_UINT,offsetof(LabControllerPin,index),1,sizeof(((LabControllerPin*)0)->index),"Versioned definition field"},
 {"type",AF_UINT,offsetof(LabControllerPin,type),1,sizeof(((LabControllerPin*)0)->type),"Versioned definition field"},
 {"low",AF_DOUBLE,offsetof(LabControllerPin,low),1,sizeof(((LabControllerPin*)0)->low),"SI; see model card and API enum tables"},
 {"high",AF_DOUBLE,offsetof(LabControllerPin,high),1,sizeof(((LabControllerPin*)0)->high),"SI; see model card and API enum tables"},
 {"frequency",AF_DOUBLE,offsetof(LabControllerPin,frequency),1,sizeof(((LabControllerPin*)0)->frequency),"SI; see model card and API enum tables"},
 {"bits",AF_UINT,offsetof(LabControllerPin,bits),1,sizeof(((LabControllerPin*)0)->bits),"Versioned definition field"},
};
static const void *at_pin(const LabProject *p,size_t i){return lab_pin_at(p,i);}
static const AgentField fields_signal[]={
 {"id",AF_ID,offsetof(LabDigitalSignal,id),1,sizeof(((LabDigitalSignal*)0)->id),"Stable uint64 decimal string"},
 {"name",AF_STRING,offsetof(LabDigitalSignal,name),1,sizeof(((LabDigitalSignal*)0)->name),"Versioned definition field"},
 {"initial",AF_UINT,offsetof(LabDigitalSignal,initial),1,sizeof(((LabDigitalSignal*)0)->initial),"Versioned definition field"},
};
static const void *at_signal(const LabProject *p,size_t i){return lab_signal_at(p,i);}
static const AgentField fields_logic[]={
 {"id",AF_ID,offsetof(LabLogicDevice,id),1,sizeof(((LabLogicDevice*)0)->id),"Stable uint64 decimal string"},
 {"input_a",AF_ID,offsetof(LabLogicDevice,input_a),1,sizeof(((LabLogicDevice*)0)->input_a),"Stable uint64 decimal string"},
 {"input_b",AF_ID,offsetof(LabLogicDevice,input_b),1,sizeof(((LabLogicDevice*)0)->input_b),"Stable uint64 decimal string"},
 {"output",AF_ID,offsetof(LabLogicDevice,output),1,sizeof(((LabLogicDevice*)0)->output),"Stable uint64 decimal string"},
 {"type",AF_UINT,offsetof(LabLogicDevice,type),1,sizeof(((LabLogicDevice*)0)->type),"Versioned definition field"},
 {"delay",AF_DOUBLE,offsetof(LabLogicDevice,delay),1,sizeof(((LabLogicDevice*)0)->delay),"SI; see model card and API enum tables"},
 {"threshold",AF_DOUBLE,offsetof(LabLogicDevice,threshold),1,sizeof(((LabLogicDevice*)0)->threshold),"SI; see model card and API enum tables"},
};
static const void *at_logic(const LabProject *p,size_t i){return lab_logic_at(p,i);}
static const AgentField fields_sensor[]={
 {"id",AF_ID,offsetof(LabSensorDefinition,id),1,sizeof(((LabSensorDefinition*)0)->id),"Stable uint64 decimal string"},
 {"entity",AF_ID,offsetof(LabSensorDefinition,entity),1,sizeof(((LabSensorDefinition*)0)->entity),"Stable uint64 decimal string"},
 {"joint",AF_ID,offsetof(LabSensorDefinition,joint),1,sizeof(((LabSensorDefinition*)0)->joint),"Stable uint64 decimal string"},
 {"name",AF_STRING,offsetof(LabSensorDefinition,name),1,sizeof(((LabSensorDefinition*)0)->name),"Versioned definition field"},
 {"type",AF_UINT,offsetof(LabSensorDefinition,type),1,sizeof(((LabSensorDefinition*)0)->type),"Versioned definition field"},
 {"resolution",AF_UINT,offsetof(LabSensorDefinition,resolution),1,sizeof(((LabSensorDefinition*)0)->resolution),"Versioned definition field"},
 {"scale",AF_DOUBLE,offsetof(LabSensorDefinition,scale),1,sizeof(((LabSensorDefinition*)0)->scale),"SI; see model card and API enum tables"},
 {"offset",AF_DOUBLE,offsetof(LabSensorDefinition,offset),1,sizeof(((LabSensorDefinition*)0)->offset),"SI; see model card and API enum tables"},
};
static const void *at_sensor(const LabProject *p,size_t i){return lab_sensor_at(p,i);}
static const AgentField fields_electrical_settings[]={
 {"id",AF_ID,offsetof(LabElectricalSettings,id),1,sizeof(((LabElectricalSettings*)0)->id),"Stable uint64 decimal string"},
 {"version",AF_UINT,offsetof(LabElectricalSettings,version),1,sizeof(((LabElectricalSettings*)0)->version),"Versioned definition field"},
 {"controller_version",AF_UINT,offsetof(LabElectricalSettings,controller_version),1,sizeof(((LabElectricalSettings*)0)->controller_version),"Versioned definition field"},
 {"coupling_version",AF_UINT,offsetof(LabElectricalSettings,coupling_version),1,sizeof(((LabElectricalSettings*)0)->coupling_version),"Versioned definition field"},
 {"method",AF_UINT,offsetof(LabElectricalSettings,method),1,sizeof(((LabElectricalSettings*)0)->method),"Versioned definition field"},
 {"newton_limit",AF_UINT,offsetof(LabElectricalSettings,newton_limit),1,sizeof(((LabElectricalSettings*)0)->newton_limit),"Versioned definition field"},
 {"dt_min",AF_DOUBLE,offsetof(LabElectricalSettings,dt_min),1,sizeof(((LabElectricalSettings*)0)->dt_min),"SI; see model card and API enum tables"},
 {"dt_max",AF_DOUBLE,offsetof(LabElectricalSettings,dt_max),1,sizeof(((LabElectricalSettings*)0)->dt_max),"SI; see model card and API enum tables"},
 {"relative_tolerance",AF_DOUBLE,offsetof(LabElectricalSettings,relative_tolerance),1,sizeof(((LabElectricalSettings*)0)->relative_tolerance),"SI; see model card and API enum tables"},
 {"voltage_tolerance",AF_DOUBLE,offsetof(LabElectricalSettings,voltage_tolerance),1,sizeof(((LabElectricalSettings*)0)->voltage_tolerance),"SI; see model card and API enum tables"},
 {"current_tolerance",AF_DOUBLE,offsetof(LabElectricalSettings,current_tolerance),1,sizeof(((LabElectricalSettings*)0)->current_tolerance),"SI; see model card and API enum tables"},
 {"coupling_interval",AF_DOUBLE,offsetof(LabElectricalSettings,coupling_interval),1,sizeof(((LabElectricalSettings*)0)->coupling_interval),"SI; see model card and API enum tables"},
};
static const void *at_electrical_settings(const LabProject *p,size_t i){return lab_esettings_at(p,i);}
#include "thermal_fields.inc"
#include "structural_fields.inc"
#include "fluid_fields.inc"
#include "thermal_fem_fields.inc"
#include "verification_fields.inc"
#include "requirement_fields.inc"
static const AgentRecord records[]={
 {"entity","Inspect or edit entity definition in SI",LAB_CREATE,LAB_CREATE,0,sizeof(LabEntity),fields_entity,sizeof fields_entity/sizeof *fields_entity,lab_entity_count,at_entity},
 {"parameter","Inspect or edit parameter definition in SI",LAB_SET_PARAMETER,LAB_SET_PARAMETER,offsetof(LabCommand,parameter),sizeof(LabParameter),fields_parameter,sizeof fields_parameter/sizeof *fields_parameter,lab_parameter_count,at_parameter},
 {"feature","Inspect or edit feature definition in SI",LAB_CREATE_FEATURE,LAB_EDIT_FEATURE,offsetof(LabCommand,feature),sizeof(LabFeature),fields_feature,sizeof fields_feature/sizeof *fields_feature,lab_feature_count,at_feature},
 {"element","Inspect or edit element definition in SI",LAB_ADD_ELEMENT,LAB_EDIT_ELEMENT,offsetof(LabCommand,element),sizeof(LabSketchElement),fields_element,sizeof fields_element/sizeof *fields_element,lab_element_count,at_element},
 {"constraint","Inspect or edit constraint definition in SI",LAB_ADD_CONSTRAINT,LAB_EDIT_CONSTRAINT,offsetof(LabCommand,constraint),sizeof(LabSketchConstraint),fields_constraint,sizeof fields_constraint/sizeof *fields_constraint,lab_constraint_count,at_constraint},
 {"material","Inspect or edit material definition in SI",LAB_SET_MATERIAL,LAB_SET_MATERIAL,offsetof(LabCommand,material),sizeof(LabMaterial),fields_material,sizeof fields_material/sizeof *fields_material,lab_material_count,at_material},
 {"material_pair","Inspect or edit material_pair definition in SI",LAB_SET_MATERIAL_PAIR,LAB_SET_MATERIAL_PAIR,offsetof(LabCommand,pair),sizeof(LabMaterialPair),fields_material_pair,sizeof fields_material_pair/sizeof *fields_material_pair,lab_material_pair_count,at_material_pair},
 {"material_link","Inspect or edit material_link definition in SI",LAB_ASSIGN_MATERIAL,LAB_ASSIGN_MATERIAL,offsetof(LabCommand,material_link),sizeof(LabMaterialLink),fields_material_link,sizeof fields_material_link/sizeof *fields_material_link,lab_material_link_count,at_material_link},
 {"body","Inspect or edit body definition in SI",LAB_SET_RIGID_BODY,LAB_SET_RIGID_BODY,offsetof(LabCommand,body),sizeof(LabRigidBodyDefinition),fields_body,sizeof fields_body/sizeof *fields_body,lab_body_count,at_body},
 {"collider","Inspect or edit collider definition in SI",LAB_SET_COLLIDER,LAB_SET_COLLIDER,offsetof(LabCommand,collider),sizeof(LabColliderDefinition),fields_collider,sizeof fields_collider/sizeof *fields_collider,lab_collider_count,at_collider},
 {"joint","Inspect or edit joint definition in SI",LAB_SET_JOINT,LAB_SET_JOINT,offsetof(LabCommand,joint),sizeof(LabJointDefinition),fields_joint,sizeof fields_joint/sizeof *fields_joint,lab_joint_count,at_joint},
 {"actuator","Inspect or edit actuator definition in SI",LAB_SET_ACTUATOR,LAB_SET_ACTUATOR,offsetof(LabCommand,actuator),sizeof(LabActuatorDefinition),fields_actuator,sizeof fields_actuator/sizeof *fields_actuator,lab_actuator_count,at_actuator},
 {"settings","Inspect or edit settings definition in SI",LAB_CONFIGURE_SIMULATION,LAB_CONFIGURE_SIMULATION,offsetof(LabCommand,simulation),sizeof(LabSimulationSettings),fields_settings,sizeof fields_settings/sizeof *fields_settings,lab_settings_count,at_settings},
 {"net","Inspect or edit net definition in SI",LAB_SET_ENET,LAB_SET_ENET,offsetof(LabCommand,enet),sizeof(LabElectricalNet),fields_net,sizeof fields_net/sizeof *fields_net,lab_enet_count,at_net},
 {"device","Inspect or edit device definition in SI",LAB_SET_DEVICE,LAB_SET_DEVICE,offsetof(LabCommand,device),sizeof(LabElectricalDevice),fields_device,sizeof fields_device/sizeof *fields_device,lab_device_count,at_device},
 {"terminal","Inspect or edit terminal definition in SI",LAB_SET_TERMINAL,LAB_SET_TERMINAL,offsetof(LabCommand,terminal),sizeof(LabElectricalTerminal),fields_terminal,sizeof fields_terminal/sizeof *fields_terminal,lab_terminal_count,at_terminal},
 {"symbol","Inspect or edit symbol definition in SI",LAB_SET_SYMBOL,LAB_SET_SYMBOL,offsetof(LabCommand,symbol),sizeof(LabSchematicSymbol),fields_symbol,sizeof fields_symbol/sizeof *fields_symbol,lab_symbol_count,at_symbol},
 {"wire","Inspect or edit wire definition in SI",LAB_SET_WIRE,LAB_SET_WIRE,offsetof(LabCommand,wire),sizeof(LabSchematicWire),fields_wire,sizeof fields_wire/sizeof *fields_wire,lab_wire_count,at_wire},
 {"controller","Inspect or edit controller definition in SI",LAB_SET_CONTROLLER,LAB_SET_CONTROLLER,offsetof(LabCommand,controller),sizeof(LabControllerDefinition),fields_controller,sizeof fields_controller/sizeof *fields_controller,lab_controller_count,at_controller},
 {"pin","Inspect or edit pin definition in SI",LAB_SET_PIN,LAB_SET_PIN,offsetof(LabCommand,pin),sizeof(LabControllerPin),fields_pin,sizeof fields_pin/sizeof *fields_pin,lab_pin_count,at_pin},
 {"signal","Inspect or edit signal definition in SI",LAB_SET_SIGNAL,LAB_SET_SIGNAL,offsetof(LabCommand,signal),sizeof(LabDigitalSignal),fields_signal,sizeof fields_signal/sizeof *fields_signal,lab_signal_count,at_signal},
 {"logic","Inspect or edit logic definition in SI",LAB_SET_LOGIC,LAB_SET_LOGIC,offsetof(LabCommand,logic),sizeof(LabLogicDevice),fields_logic,sizeof fields_logic/sizeof *fields_logic,lab_logic_count,at_logic},
 {"sensor","Inspect or edit sensor definition in SI",LAB_SET_SENSOR,LAB_SET_SENSOR,offsetof(LabCommand,sensor),sizeof(LabSensorDefinition),fields_sensor,sizeof fields_sensor/sizeof *fields_sensor,lab_sensor_count,at_sensor},
 {"electrical_settings","Inspect or edit electrical_settings definition in SI",LAB_CONFIGURE_ELECTRICAL,LAB_CONFIGURE_ELECTRICAL,offsetof(LabCommand,electrical),sizeof(LabElectricalSettings),fields_electrical_settings,sizeof fields_electrical_settings/sizeof *fields_electrical_settings,lab_esettings_count,at_electrical_settings},
#include "thermal_records.inc"
#include "structural_records.inc"
#include "fluid_records.inc"
#include "thermal_fem_records.inc"
#include "verification_records.inc"
#include "requirement_records.inc"
};
