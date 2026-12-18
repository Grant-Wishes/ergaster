/* Permanent bounded Box/I/Channel local acceptance. No peak is waived by a path. */
#define main phase23_original_main
#include "bench_phase23_submodel.c"
#undef main
static void vector3(LabVec3 v){printf("[%.17g,%.17g,%.17g]",v.x,v.y,v.z);}
static void details(const char *kind,unsigned family,unsigned role,double cut,double h,const LabStructuralResult *r){
 double x=role?.012:.048,lo[3]={x-.002,-.006,-.008},hi[3]={x+.002,.006,.008};LabStressRegion regional,all,junction;REQUIRE(!lab_structural_stress_region(r,3,1,95,lo,hi,&regional).code);double alo[3]={-1,-1,-1},ahi[3]={1,1,1};REQUIRE(!lab_structural_stress_region(r,3,0,95,alo,ahi,&all).code);
 double y=family==1?.004:family==2?.001:-.004;lo[1]=y-.00075;hi[1]=y+.00075;lo[2]=.00525;hi[2]=.00675;REQUIRE(!lab_structural_stress_region(r,3,1,95,lo,hi,&junction).code);
 LabId source=0;LabHotspotClass origin=lab_boundary_classify(r,0,all.raw_peak_position,&source);LabStressLinearization line;REQUIRE(!lab_structural_linearize(r,(LabVec3){x,.002,.006},(LabVec3){x,.002,.008},64,&line).code);
 printf("{\"kind\":\"details\",\"result_kind\":\"%s\",\"family\":%u,\"role\":%u,\"cut_m\":%.17g,\"h\":%.17g,\"raw_peak\":%.17g,\"raw_peak_position\":",kind,family,role,cut,h,all.raw_peak);vector3(all.raw_peak_position);
 printf(",\"hotspot_origin\":\"%s\",\"hotspot_source\":%llu,\"region_mean\":%.17g,\"region_max\":%.17g,\"junction_mean\":%.17g,\"junction_max\":%.17g,\"path_membrane\":%.17g,\"path_linearized\":%.17g,\"path_raw\":%.17g,\"recovered\":null,\"recovered_semantics\":\"T10 nodal stress recovery is not implemented; no smoothing substituted\"",lab_hotspot_name(origin),(unsigned long long)source,regional.mean,regional.maximum,junction.mean,junction.maximum,line.membrane_vm,line.linearized_vm,line.path_raw_peak);
 if(r->submodel){unsigned s=role?1:0;printf(",\"shell_force\":");vector3(r->submodel->global_interface[s].force);printf(",\"shell_moment\":");vector3(r->submodel->global_interface[s].moment);printf(",\"solid_force\":");vector3(r->submodel->local_interface[s].force);printf(",\"solid_moment\":");vector3(r->submodel->local_interface[s].moment);}
 printf("}\n");
}
static void evidence(unsigned family,unsigned role,unsigned cut,LabStructuralResult **series){
 double x=role?.012:.048,lo[3]={x,.002,.006},hi[3]={x,.002,.008};LabVerificationStudy v;LabNumericalEvidence e;LabResult st=lab_submodel_verify((const LabStructuralResult *const *)series,3,3,lo,hi,.03,&v,&e);if(st.code)fprintf(stderr,"path evidence: %s\n",st.message);REQUIRE(!st.code);
 printf("{\"kind\":\"evidence\",\"family\":%u,\"role\":%u,\"cut\":%u,\"metric\":\"path\",\"verified\":%s,\"confidence\":\"%s\",\"stress_status\":\"%s\",\"changes\":[%.17g,%.17g]}\n",family,role,cut,lab_evidence_verified(&v,&e)?"true":"false",lab_numerical_confidence_name(e.confidence),lab_stress_status_name(e.stress_status),e.relative_change[1],e.relative_change[2]);
 /* Same measured solver/provenance/balance, but classify the unmodified raw peak separately. */
 v.quantity=LAB_QUANTITY_STRESS_PEAK;snprintf(v.metric,sizeof v.metric,"raw local quadrature peak");
 for(unsigned k=0;k<3;k++){double a[3]={-1,-1,-1},b[3]={1,1,1};LabStressRegion q;REQUIRE(!lab_structural_stress_region(series[k],3,1,95,a,b,&q).code);v.levels[k].value=q.raw_peak;v.levels[k].region_mean=q.mean;v.levels[k].peak_x=q.raw_peak_position.x;v.levels[k].peak_y=q.raw_peak_position.y;v.levels[k].peak_z=q.raw_peak_position.z;v.levels[k].peak_origin=q.raw_peak_origin;}
 REQUIRE(!lab_verification_evaluate(&v,&e).code);printf("{\"kind\":\"evidence\",\"family\":%u,\"role\":%u,\"cut\":%u,\"metric\":\"raw_peak\",\"verified\":%s,\"confidence\":\"%s\",\"stress_status\":\"%s\",\"changes\":[%.17g,%.17g],\"increment_ratio\":%.17g}\n",family,role,cut,lab_evidence_verified(&v,&e)?"true":"false",lab_numerical_confidence_name(e.confidence),lab_stress_status_name(e.stress_status),e.relative_change[1],e.relative_change[2],e.stress_ratio);
}
int main(int argc,char **argv){
 setvbuf(stdout,NULL,_IONBF,0);unsigned family=argc>1?(unsigned)atoi(argv[1]):3;REQUIRE(family>=1&&family<=3);bool compact=false,thin=false;for(int a=2;a<argc;a++){compact=compact||!strcmp(argv[a],"compact");thin=thin||!strcmp(argv[a],"thin");}
 /* Phase 23F: "thin" runs the local levels on the graded thin-wall sweep mesh (layers across the 2 mm walls) instead of the uniform sweep sizes */
 const unsigned layers[3]={3,4,6};double meshes[3]={.004,.003,.002};if(compact){meshes[1]=.004;meshes[2]=.003;}
 ReducedFixture full=reduced_fixture(0,family,.06,.012,.016,.002,.002,.004);support(&full,full.study,full.region,7);load(&full,full.study,full.region,-10,.2);LabStructuralResult *reference=NULL;
 for(unsigned k=compact?1:0;k<3;k++){LabStructuralStudy s=*lab_structural_study(lab_project(full.editor),full.study);s.size=meshes[k];s.element_order=2;s.tolerance=1e-9;reduced_apply(full.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=full.study,.structural_study=s});double start=lab_monotonic_seconds();LabStructuralResult *r=solve(&full);REQUIRE(r);for(unsigned role=0;role<2;role++){metric("full",family,1,role,0,0,s.size,lab_monotonic_seconds()-start,r,NULL);details("full",family,role,0,s.size,r);}lab_structural_result_destroy(reference);reference=r;}
 for(unsigned role=0;role<2;role++){
  ReducedFixture f=reduced_fixture(2,family,.06,.012,.016,.002,.002,.003);support(&f,f.study,f.region,63);load(&f,f.study,f.region,-10,.2);LabStructuralResult *g=solve(&f);REQUIRE(g);
  double indicator;REQUIRE(!lab_shell_recovery_error(g,&indicator).code);printf("{\"kind\":\"global\",\"family\":%u,\"role\":%u,\"raw_peak\":%.17g,\"displacement\":%.17g,\"recovery_error\":%.17g}\n",family,role,g->diagnostics.maximum_stress,g->diagnostics.maximum_displacement,indicator);
  LabStructuralStudy settings=lab_structural_defaults();settings.element_order=2;settings.tolerance=1e-9;LabId local=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.structural_study=settings});LabId region=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_REGION,.structural_region={.study=local,.part=1,.material=f.material,.temperature=293.15}});if(role)support(&f,local,region,7);else load(&f,local,region,-10,.2);
  LabStructuralSubmodel def={.study=local,.region=region,.global_study=f.study,.global_region=f.region,.begin=role?0:.5,.end=role?.5:1,.mapping_tolerance=1e-8,.name="Phase 23C physical cut/path",.cut_policy=role?2:1};LabId sub=reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.structural_submodel=def});
  for(unsigned cut=0;cut<2;cut++){
   double span=cut?.042:.030;def.begin=role?0:1-span/.06;def.end=role?span/.06:1;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_SUBMODEL,.id=sub,.structural_submodel=def});LabStructuralResult *series[3]={0};
   for(unsigned k=compact?1:0;k<3;k++){settings.size=thin?.004:meshes[k];settings.thin_layers=thin?layers[k]:0;double h=thin?.002/layers[k]:meshes[k];reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_STUDY,.id=local,.structural_study=settings});double start=lab_monotonic_seconds();LabResult st=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,series+k);if(st.code)fprintf(stderr,"local: %s\n",st.message);REQUIRE(!st.code&&series[k]);metric("local",family,1,role,cut,1,h,lab_monotonic_seconds()-start,series[k],reference);details("local",family,role,span,h,series[k]);}
   if(!compact)evidence(family,role,cut,series);
   for(unsigned k=0;k<3;k++)lab_structural_result_destroy(series[k]);
  }
  /* A source load change must reject the old parent; never replay stale transfer. */
  const LabProject *p=lab_project(f.editor);LabStructuralLoad changed={0};for(size_t i=0;i<lab_structural_load_count(p);i++)if(lab_structural_load_at(p,i)->study==f.study){changed=*lab_structural_load_at(p,i);break;}REQUIRE(changed.id);changed.z*=1.01;reduced_apply(f.editor,(LabCommand){.kind=LAB_SET_STRUCTURAL_LOAD,.id=changed.id,.structural_load=changed});LabStructuralResult *stale=NULL;LabResult bad=lab_submodel_solve(lab_project(f.editor),f.cad,sub,g,test_compute_backend(),NULL,NULL,&stale);REQUIRE(bad.code&&!stale&&strstr(bad.message,"STALE"));printf("{\"kind\":\"stale\",\"family\":%u,\"role\":%u,\"rejected\":true}\n",family,role);
  lab_structural_result_destroy(g);reduced_free(&f);
 }
 lab_structural_result_destroy(reference);reduced_free(&full);return 0;
}
