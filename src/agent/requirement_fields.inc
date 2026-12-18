/* Phase 24B. Hand-written (not generated: the records carry arrays). Offsets are internal access only. */
#define RF(type,field,kind,count,description) {#field,kind,offsetof(type,field),count,sizeof(((type*)0)->field)/((count)>1?(count):1),description}
static const AgentField fields_requirement[]={
 RF(LabRequirement,id,AF_ID,1,"stable ID"),
 RF(LabRequirement,version,AF_UINT,1,"requirement definition version 1"),
 RF(LabRequirement,quantity,AF_UINT,1,"0 stress, 1 displacement, 2 buckling factor, 3 natural frequency, 4 maximum temperature, 5 mass, 6 collapse load factor of an elastoplastic shell path (sense at least, a stated limit, evidence = a mesh ladder of metric 12)"),
 RF(LabRequirement,qualifier,AF_UINT,1,"stress: 0 nominal normal stress, 1 linearized (no source in the core yet), 2 von Mises peak; displacement: 0 maximum modulus, 1 X, 2 Y, 3 Z mean over the region; otherwise 0"),
 RF(LabRequirement,sense,AF_UINT,1,"0 value <= limit, 1 value >= limit (a stress is always <=)"),
 RF(LabRequirement,limit_source,AF_UINT,1,"0 the stated limit, 1 yield stress of limit_material divided by safety_factor (stress only)"),
 RF(LabRequirement,limit,AF_DOUBLE,1,"limit in SI: Pa, m, 1, Hz, K, kg (ignored with limit_source 1)"),
 RF(LabRequirement,limit_material,AF_ID,1,"structural material whose structural.plastic yield gives the limit"),
 RF(LabRequirement,limit_property,AF_UINT,1,"1 initial yield stress"),
 RF(LabRequirement,safety_factor,AF_DOUBLE,1,"1..1000"),
 RF(LabRequirement,target,AF_ID,1,"Part or structural region the quantity belongs to (the Part of a mass requirement)"),
 RF(LabRequirement,axis,AF_UINT,1,"nominal stress: normal stress along global axis 0 X, 1 Y, 2 Z"),
 RF(LabRequirement,region,AF_UINT,1,"1: the quantity is read in the box x0..z1 (used only for a case without evidence)"),
 RF(LabRequirement,x0,AF_DOUBLE,1,"region box minimum X m"),RF(LabRequirement,y0,AF_DOUBLE,1,"region box minimum Y m"),RF(LabRequirement,z0,AF_DOUBLE,1,"region box minimum Z m"),
 RF(LabRequirement,x1,AF_DOUBLE,1,"region box maximum X m"),RF(LabRequirement,y1,AF_DOUBLE,1,"region box maximum Y m"),RF(LabRequirement,z1,AF_DOUBLE,1,"region box maximum Z m"),
 RF(LabRequirement,count,AF_UINT,1,"number of load cases / studies, 0..8 (0 only for a mass)"),
 RF(LabRequirement,study,AF_ID,LAB_REQUIREMENT_CASES,"studies that produce the quantity, one per load case"),
 RF(LabRequirement,evidence,AF_ID,LAB_REQUIREMENT_CASES,"verification study that carries the convergence evidence of the case (0: none; the case can then be judged INDICATIVE at best)"),
 RF(LabRequirement,unit,AF_STRING,1,"display unit of the limit: Pa kPa MPa GPa psi ksi | m mm cm um in ft | Hz kHz MHz rpm | K C | kg g mg t lb | empty for a factor"),
 RF(LabRequirement,name,AF_STRING,1,"requirement name"),
};
static const void *at_requirement(const LabProject *p,size_t i){return lab_requirement_at(p,i);}
static const AgentField fields_variant[]={
 RF(LabVariant,id,AF_ID,1,"stable ID"),
 RF(LabVariant,version,AF_UINT,1,"variant definition version 1"),
 RF(LabVariant,count,AF_UINT,1,"number of overridden parameters, 1..16"),
 RF(LabVariant,parameter,AF_ID,LAB_VARIANT_OVERRIDES,"IDs of the CAD parameters whose expression the variant replaces"),
 RF(LabVariant,expression,AF_STRING,LAB_VARIANT_OVERRIDES,"replacement expressions in the dimensional parser of PARAMETERS_AND_UNITS.md (\"1.6 mm\", \"w / 2\")"),
 RF(LabVariant,name,AF_STRING,1,"variant name, unique"),
 RF(LabVariant,note,AF_STRING,1,"free note"),
};
static const void *at_variant(const LabProject *p,size_t i){return lab_variant_at(p,i);}
#undef RF
