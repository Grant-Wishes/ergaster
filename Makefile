export TMPDIR := $(CURDIR)/tmp
export LAB_STATE_DIR ?= $(CURDIR)/.local
export LAB_RESOURCE_DIR ?= $(CURDIR)
HOST_OS := $(shell uname -s)
CC ?= cc
ifeq ($(HOST_OS),Darwin)
CFLAGS_PLATFORM = -arch arm64 -mmacosx-version-min=12.0
CPPFLAGS += -D_DARWIN_C_SOURCE
endif
# Floating-point contraction is part of the numerical contract. gcc in ISO mode (-std=c17) never fuses a*b+c; Apple clang does by default (-ffp-contract=on) and fuses on arm64,
# which changes results in the last bit. Observed in the Mac cycle 23: with the default the Mac printed a different LDLT profile (3314 against 3324) for the same strip tangent and a
# different iteration count in several solves; with -ffp-contract=off the output of test_ldlt is identical to the DGX. CUDA already builds with --fmad=false. One rule everywhere.
CFLAGS_PLATFORM += -ffp-contract=off
# Phase 24B-E: solves run in worker threads (src/numerics/job.c). -pthread on every host: it is a compile and a link flag for gcc and clang alike.
CFLAGS_PLATFORM += -pthread
ifeq ($(CUDA),1)
ifeq ($(HOST_OS),Darwin)
$(error CUDA=1 is not available on macOS (Apple Silicon: Metal draws the interface, the scientific solvers run on the CPU). The five CUDA-only tests are skipped and counted by `make test`)
endif
BUILD ?= build/cuda
CUDA_HOME ?= /usr/local/cuda
NVCC ?= $(CUDA_HOME)/bin/nvcc
CUDA_ARCH ?= native
NVCCFLAGS ?= -std=c++17 -O2 -g --fmad=false
CPPFLAGS += -DLAB_HAS_CUDA
LDLIBS += -L$(CUDA_HOME)/lib64 -Wl,-rpath,$(CUDA_HOME)/lib64 -lcudart -lstdc++
CUDA_OBJ = $(BUILD)/src/compute/cuda.o
else
BUILD ?= build/release
endif
CPPFLAGS += -Iinclude -Isrc/core -D_POSIX_C_SOURCE=200809L
# Warnings stay on but do not stop a user's build: which ones appear depends on the compiler version. debug, sanitize and tools/validate.py keep -Werror.
CFLAGS ?= -std=c17 -O2 -g -Wall -Wextra -Wpedantic
override CFLAGS += $(CFLAGS_PLATFORM)
LDLIBS += -lm -pthread
CORE = src/structural/nonlinear_shell.c src/structural/junction.c src/structural/linearize.c src/structural/scl.c src/structural/submodel_storage.c src/structural/boundary.c src/structural/submodel.c src/structural/cross_fidelity.c src/structural/metrics.c src/structural/shell_recovery.c src/structural/mode_tracking.c src/structural/reduced_solve.c src/structural/supports.c src/structural/reduced_mesh.c src/structural/shell.c src/structural/section.c src/structural/beam.c src/numerics/spd_storage.c src/structural/workspace.c src/structural/modal.c src/numerics/pcg.c src/numerics/spd_factor.c src/numerics/block_jacobi.c src/fluid/transfer_storage.c src/fluid/transfer.c src/fluid/compressible.c src/fluid/rans.c src/fluid/sst.c src/numerics/minres.c src/numerics/ldlt.c src/numerics/cholesky.c src/core/material_library.c src/agent/material_library.c src/structural/dynamics.c src/structural/nonlinear_storage.c src/structural/nonlinear_solve.c src/structural/nonlinear_arc.c src/structural/nonlinear_model.c src/structural/nonlinear_element.c src/structural/material.c src/compute/provenance.c src/agent/compute.c src/fluid/cfd_compute.c src/compute/cartesian_stub.c src/numerics/compute_solve.c src/compute/compute.c src/numerics/verification_compare.c src/numerics/evidence_storage.c src/agent/verification.c src/numerics/verification_model.c src/numerics/verification_persistence.c src/numerics/verification_run.c src/thermal/strong.c src/fluid/cfd3.c src/agent/thermal_fem.c src/thermal/fem_solve.c src/thermal/fem_model.c src/thermal/fem_persistence.c src/numerics/general.c src/structural/refine.c src/structural/quadratic.c src/numerics/verification.c src/agent/fluid.c src/fluid/storage.c src/fluid/cfd.c src/fluid/grid.c src/fluid/network.c src/numerics/sparse.c src/fluid/model.c src/fluid/persistence.c src/fluid/console.c src/structural/convergence.c src/agent/structural.c src/structural/storage.c src/structural/console.c src/structural/element.c src/structural/sparse.c src/structural/solve.c src/structural/profile.c src/structural/mesh.c src/structural/model.c src/structural/persistence.c src/thermal/coupling.c src/thermal/model.c src/thermal/solver.c src/thermal/persistence.c src/thermal/console.c src/core/utf8.c src/platform/common.c src/platform/posix.c src/core/ownership.c src/agent/provider.c src/agent/server.c src/agent/cli.c src/agent/json.c src/agent/records.c src/agent/api.c src/agent/diff.c src/electrical/model_card.c src/electrical/spice.c src/controller/console.c src/electrical/coupling.c src/controller/mixed.c src/controller/compiler.c src/controller/vm.c src/electrical/console.c src/electrical/linear.c src/electrical/device.c src/electrical/circuit.c src/electrical/model.c src/electrical/persistence.c src/mechanics/broadphase.c src/mechanics/console.c src/mechanics/experiment.c src/mechanics/math.c src/mechanics/collision.c src/mechanics/instance.c src/mechanics/solver.c src/mechanics/mass.c src/mechanics/model.c src/mechanics/persistence.c src/core/project.c src/core/command.c src/core/text.c src/core/persistence.c src/core/console.c src/geometry/geometry.c src/cad/parameters.c src/core/index.c src/cad/model.c src/cad/persistence.c src/cad/solver.c src/cad/profile.c src/cad/boolean.c src/cad/evaluate.c src/cad/tessellate.c src/cad/stl.c src/cad/console.c
CORE += src/structural/shell_plastic.c src/structural/collapse.c src/structural/idealization.c src/agent/assumptions.c src/structural/budget.c src/structural/thin_wall.c src/structural/plane.c src/agent/session_state.c
# Phase UI-4: the readable model (docs/READABLE_MODEL.md), the project as text for people: exact quantities, the generic layer, the phrasing layer, face names.
CORE += src/text/quantity.c src/text/readable.c src/text/phrase.c src/text/faces.c src/text/comments.c
CORE += src/numerics/stop.c src/core/format.c src/cad/measure.c src/numerics/requirement_model.c src/numerics/requirement_persistence.c src/numerics/variant_model.c src/numerics/requirement_scope.c src/numerics/requirement_verdict.c src/agent/requirement.c src/numerics/job.c src/agent/jobs.c src/agent/results.c src/agent/resources.c src/numerics/dependency.c src/numerics/result_store.c src/numerics/task_search.c src/numerics/task_model.c src/numerics/task_state.c src/numerics/task_journal.c src/numerics/task_persistence.c src/numerics/task_context.c src/numerics/task_engine.c src/numerics/task_summary.c src/numerics/task_proposal.c src/agent/task.c
CORE_OBJ = $(CORE:%.c=$(BUILD)/%.o) $(CUDA_OBJ)
FAULT_OBJ = $(CORE:%.c=$(BUILD)/fault/%.o) $(CUDA_OBJ)
$(BUILD)/fault/%.o: %.c tests/fault_redirect.h
	@mkdir -p $(@D) $(TMPDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -include tests/fault_redirect.h -MMD -MP -c $< -o $@
-include $(FAULT_OBJ:.o=.d)
.DEFAULT_GOAL := all
.PHONY: all test debug sanitize clean
all: $(BUILD)/liblab.a $(BUILD)/test_core $(BUILD)/labctl $(BUILD)/lab
$(BUILD)/%.o: %.c
	@mkdir -p $(@D) $(TMPDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
$(BUILD)/labctl: $(CORE_OBJ) $(BUILD)/src/app/labctl.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
test: $(BUILD)/test_cad_model $(BUILD)/test_parameters $(BUILD)/test_core $(BUILD)/test_geometry_ui $(BUILD)/test_failures
	$(BUILD)/test_cad_model
	$(BUILD)/test_parameters
	$(BUILD)/test_core
	$(BUILD)/test_geometry_ui
	$(BUILD)/test_failures
debug:
	$(MAKE) BUILD=build/debug CFLAGS='-std=c17 -O0 -g3 -Wall -Wextra -Wpedantic -Werror' all test
sanitize:
	$(MAKE) BUILD=build/sanitize CC=cc CFLAGS='-std=c17 -O1 -g -Wall -Wextra -Wpedantic -Werror -fno-omit-frame-pointer -fsanitize=address,undefined' test
clean:
	rm -rf build
# Phase 24A, B5 / Phase 24B, 0.1. The definition of "done" has two levels (docs/DEVELOPMENT.md):
#   make verify-fast  during the work and for every Mac -> DGX synchronization (target <= 30 min on the DGX): -Werror build, the complete `make test` (with the CUDA tests where the host has CUDA), the
#                     native acceptance, the workflows of tools/validate.py that take seconds (all the agent and API-schema ones) in release mode, the generated-source checks.
#   make verify       once, at the end of a phase, on a clean tree (target <= 2 h on the DGX): the COMPLETE matrix (release, debug and sanitize: the C suites, all 33 workflows, native acceptance in both
#                     themes, generated-source and portability checks) cut into lanes that run in parallel, each in a private copy of the commit (tools/verify.py). Nothing is removed from the matrix;
#                     the lanes are checked against the steps `tools/validate.py --dry-run` lists.
#   make verify-sequential  the same matrix one step after the other (what `make verify` was in Phase 24A: `make test` and then tools/validate.py, about 5 h on the DGX), for a small host.
# A green `make test` alone is not "done": the schema digest and two workflows had been red for a phase without anyone noticing.
.PHONY: verify verify-fast verify-sequential
# Phase UI-2, 0.1. A long run on the Mac drives real windows: while it lives, neither the display nor the system may sleep (the display link would stop and a step waiting for a frame would time out). `caffeinate -w`
# ends with the make that started it. The Python scripts do the same themselves (tools/keep_awake.py).
ifeq ($(HOST_OS),Darwin)
KEEP_AWAKE = command -v caffeinate >/dev/null 2>&1 && caffeinate -dimsu -w $$PPID </dev/null >/dev/null 2>&1 & true
else
KEEP_AWAKE = :
endif
verify:
	@$(KEEP_AWAKE)
	python3 tools/verify.py
verify-sequential:
	@$(KEEP_AWAKE)
	@start=$$(date +%s); \
	$(MAKE) test && python3 tools/validate.py --keep-going && \
	echo "VERIFY PASS (sequential): make test and the complete tools/validate.py matrix, $$(( $$(date +%s)-start )) s"
# The C suites of the fast level: the CUDA build (build/cuda: the same `make test` with the CUDA tests) where nvcc exists, the CPU suite elsewhere (the Mac), saying so.
ifneq ($(HOST_OS),Darwin)
ifneq ($(wildcard $(or $(CUDA_HOME),/usr/local/cuda)/bin/nvcc),)
FAST_C_TESTS = $(MAKE) CUDA=1 test test-cuda
endif
endif
FAST_C_TESTS ?= $(MAKE) test
verify-fast:
	@$(KEEP_AWAKE)
	@start=$$(date +%s); \
	$(FAST_C_TESTS) && python3 tools/validate.py --fast --no-c-tests --keep-going && \
	echo "VERIFY-FAST PASS: the C suites and the fast steps of tools/validate.py, $$(( $$(date +%s)-start )) s"
-include $(CORE_OBJ:.o=.d) $(BUILD)/tests/test_core.d
# Test objects also track their headers: a struct layout change must rebuild them (Phase 19 hit a stale test binary).
-include $(wildcard $(BUILD)/tests/*.d)

APP = src/app/nonlinear_curves.c src/app/nonlinear_curves_view.c src/app/reduced_structural_view.c src/app/engineering_fields.c src/app/numerical_editor.c src/app/fluid_acceptance.c src/app/fluid_editor.c src/app/study_acceptance.c src/app/structural_editor.c src/app/thermal_acceptance.c src/app/thermal_editor.c src/app/presentation.c src/app/shell.c src/app/specimen.c src/app/shell_acceptance.c src/app/model.c src/app/studies.c src/app/results.c src/app/questions.c src/app/study.c src/app/result.c src/app/result_view.c src/app/ui_driver.c src/app/agent_host.c src/app/assistant.c src/app/assistant_tasks.c src/app/assistant_compose.c src/app/assistant_agents.c src/app/assistant_settings.c src/app/assistant_acceptance.c src/app/agent_acceptance.c src/app/electrical_acceptance.c src/app/circuit.c src/app/code.c src/app/mechanics_editor.c src/app/mechanics_acceptance.c src/render/edges.c src/render/font.c src/ui/design.c src/ui/icons.c src/ui/layout.c src/ui/kit.c src/ui/annotate.c src/render/render.c src/ui/ui.c src/app/editor.c src/app/cad_editor.c src/app/cad_acceptance.c src/app/acceptance.c
# Phase UI-4 step 3: the text pane (document model and widget) and the two-pane screen (docs/READABLE_MODEL.md).
APP += src/ui/textdoc.c src/ui/textpane.c src/app/readable_shell.c src/app/readable_scene.c src/app/readable_library.c src/app/readable_acceptance.c src/app/readable_review.c src/app/readable_notes.c src/app/readable_sketch.c src/app/sketch_tools.c
NATIVE = $(APP) src/platform/native.c
ifeq ($(HOST_OS),Darwin)
NATIVE_OBJC = src/platform/macos.m src/platform/sokol_macos.m
NATIVE_OBJ = $(NATIVE:%.c=$(BUILD)/%.o) $(NATIVE_OBJC:%.m=$(BUILD)/%.o)
PLATFORM_CPPFLAGS = -isystem third_party/sokol
PLATFORM_LIBS = -framework Cocoa -framework QuartzCore -framework Metal -framework MetalKit -framework IOKit -framework AudioToolbox
else
NATIVE += src/platform/linux.c src/platform/sokol_impl.c
NATIVE_OBJ = $(NATIVE:%.c=$(BUILD)/%.o)
SYSROOT ?= .local/sysroot/usr
PLATFORM_CPPFLAGS = -isystem third_party/sokol -isystem $(SYSROOT)/include
PLATFORM_LIBS = -l:libX11.so.6 -l:libXi.so.6 -l:libXcursor.so.1 -l:libGL.so.1 -ldl -lpthread
endif
$(BUILD)/src/platform/%.o: CPPFLAGS += $(PLATFORM_CPPFLAGS)
$(BUILD)/src/platform/sokol_impl.o $(BUILD)/src/platform/sokol_macos.o: override CFLAGS := $(filter-out -Werror -Wpedantic,$(CFLAGS)) -Wno-unused-function
$(BUILD)/%.o: %.m
	@mkdir -p $(@D) $(TMPDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -fobjc-arc -MMD -MP -c $< -o $@
$(BUILD)/lab: $(CORE_OBJ) $(NATIVE_OBJ)
	$(CC) $(CFLAGS) $^ $(LDLIBS) $(PLATFORM_LIBS) -o $@
-include $(NATIVE_OBJ:.o=.d) $(BUILD)/src/app/labctl.d

APP_OBJ = $(APP:%.c=$(BUILD)/%.o)
.PHONY: acceptance
acceptance: $(BUILD)/lab
	@$(KEEP_AWAKE)
	python3 tools/run_acceptance.py $(BUILD)/lab

$(BUILD)/liblab.a: $(CORE_OBJ)
	$(AR) rcs $@ $^

$(BUILD)/test_parameters: $(BUILD)/src/cad/parameters.o $(BUILD)/tests/test_parameters.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@


test: test-sketch
.PHONY: test-sketch
test-sketch: $(BUILD)/test_sketch
	$(BUILD)/test_sketch

test: test-cad-geometry
.PHONY: test-cad-geometry
test-cad-geometry: $(BUILD)/test_cad_geometry
	$(BUILD)/test_cad_geometry

.PHONY: benchmark
benchmark: $(BUILD)/bench_cad
	$(BUILD)/bench_cad

test: test-cad-failures
.PHONY: test-cad-failures
test-cad-failures: $(BUILD)/test_cad_failures
	$(BUILD)/test_cad_failures

test: test-cad-parts
.PHONY: test-cad-parts
test-cad-parts: $(BUILD)/test_cad_parts
	$(BUILD)/test_cad_parts

test: test-constraints
.PHONY: test-constraints
test-constraints: $(BUILD)/test_constraints
	$(BUILD)/test_constraints

test: test-profiles
.PHONY: test-profiles
test-profiles: $(BUILD)/test_profiles
	$(BUILD)/test_profiles

# v0.1 corners and Booleans (docs/GEOMETRY.md): fillets and chamfers, the 2D Boolean of profiles, one-sweep solid Booleans and their refusals, and
# what consumes them (FEM sweep mesh, CFD classification, STL, supports that survive a cut, a short Kirsch plate).
test: test-cad-boolean
.PHONY: test-cad-boolean
test-cad-boolean: $(BUILD)/test_cad_boolean
	$(BUILD)/test_cad_boolean

.PHONY: test-materials
test: test-materials
test-materials: $(BUILD)/test_materials
	$(BUILD)/test_materials

.PHONY: test-mechanics
test: test-mechanics
test-mechanics: $(BUILD)/test_mechanics
	$(BUILD)/test_mechanics

.PHONY: test-experiments
test: test-experiments
test-experiments: $(BUILD)/test_experiments
	$(BUILD)/test_experiments

.PHONY: benchmark-mechanics
benchmark-mechanics: $(BUILD)/bench_mechanics
	$(BUILD)/bench_mechanics

.PHONY: test-mechanics-failures
test: test-mechanics-failures
test-mechanics-failures: $(BUILD)/test_mechanics_failures
	$(BUILD)/test_mechanics_failures

.PHONY: test-mechanics-assemblies
test: test-mechanics-assemblies
test-mechanics-assemblies: $(BUILD)/test_mechanics_assemblies
	$(BUILD)/test_mechanics_assemblies

.PHONY: test-broadphase
test: test-broadphase
test-broadphase: $(BUILD)/test_broadphase
	$(BUILD)/test_broadphase

.PHONY: test-contact-stability
test: test-contact-stability
test-contact-stability: $(BUILD)/test_contact_stability
	$(BUILD)/test_contact_stability

.PHONY: test-electrical
test: test-electrical
test-electrical: $(BUILD)/test_electrical
	$(BUILD)/test_electrical

.PHONY: test-controller
test: test-controller
test-controller: $(BUILD)/test_controller
	$(BUILD)/test_controller

.PHONY: test-motor
test: test-motor
test-motor: $(BUILD)/test_motor
	$(BUILD)/test_motor

.PHONY: test-multiphysics
test: test-multiphysics
test-multiphysics: $(BUILD)/test_multiphysics
	$(BUILD)/test_multiphysics

.PHONY: benchmark-electrical
benchmark-electrical: $(BUILD)/bench_electrical
	$(BUILD)/bench_electrical

.PHONY: test-electrical-failures
test: test-electrical-failures
test-electrical-failures: $(BUILD)/test_electrical_failures
	$(BUILD)/test_electrical_failures

.PHONY: test-agent
test: test-agent
test-agent: $(BUILD)/test_agent

test-agent: $(BUILD)/test_agent_runtime $(BUILD)/test_agent_sessions
	$(BUILD)/test_agent
	$(BUILD)/test_agent_runtime
	$(BUILD)/test_agent_sessions

.PHONY: test-agent-failures
test: test-agent-failures
test-agent-failures: $(BUILD)/test_agent_failures
	$(BUILD)/test_agent_failures

.PHONY: benchmark-agent
benchmark-agent: $(BUILD)/bench_agent
	$(BUILD)/bench_agent

.PHONY: test-platform
test: test-platform
test-platform: $(BUILD)/test_platform

.PHONY: shaders check-portability app
shaders:
	python3 tools/generate_shaders.py
check-portability:
	python3 tools/check_portability.py
	python3 tools/generate_shaders.py --check
	python3 tools/generate_icons.py --check
app: all
	python3 tools/package_macos.py $(BUILD)

$(BUILD)/test_platform_mock: src/platform/common.c tests/test_platform_mock.c include/lab/platform.h
	@mkdir -p $(@D) $(TMPDIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DLAB_PLATFORM_MACOS_TEST src/platform/common.c tests/test_platform_mock.c $(LDLIBS) -o $@
test-platform: $(BUILD)/test_platform_mock
	$(BUILD)/test_platform
	$(BUILD)/test_platform_mock
.PHONY: test-portable-golden
test-portable-golden: $(BUILD)/labctl
	python3 tests/test_portable_golden.py $(BUILD)/labctl

$(BUILD)/src/render/font.o: CPPFLAGS += -isystem third_party/stb

test: test-layout test-annotate test-ui-layout test-ui-hosted
.PHONY: test-layout test-annotate test-ui-layout test-ui-hosted
# hosted (old) surfaces may not get worse: counts of cut, outside and under-status text against tests/fixtures/ui_hosted_baseline.txt; the projects come from the example scripts
test-ui-hosted: $(BUILD)/test_ui_hosted $(BUILD)/labctl
	for p in controlled-arm thermal-motor cfd-channel structural-bracket; do rm -rf build/$$p.lab; $(BUILD)/labctl --script examples/$$p.labscript >/dev/null; done
	$(BUILD)/test_ui_hosted
# the hard gate of UI-1: every migrated surface at five sizes, three appearances and two scales, on a copy of the demo project (nothing under examples/ is touched)
test-ui-layout: $(BUILD)/test_ui_layout $(BUILD)/labctl
	rm -rf $(BUILD)/ui_layout_demo.lab && cp -R examples/nonlinear-arc-length-demo.lab $(BUILD)/ui_layout_demo.lab
	# its own copy of the arm (the hosted test makes build/controlled-arm.lab at the same time under make -jN: two writers of one project)
	rm -rf $(BUILD)/ui_layout_arm.lab && sed 's#build/controlled-arm.lab#$(BUILD)/ui_layout_arm.lab#' examples/controlled-arm.labscript > $(BUILD)/ui_layout_arm.labscript && $(BUILD)/labctl --script $(BUILD)/ui_layout_arm.labscript >/dev/null
	$(BUILD)/test_ui_layout $(BUILD)/ui_layout_demo.lab $(BUILD)/ui_layout_arm.lab
test-layout: $(BUILD)/test_layout
	$(BUILD)/test_layout
test-annotate: $(BUILD)/test_annotate
	$(BUILD)/test_annotate

test: test-keep-awake
.PHONY: test-keep-awake test-acceptance-isolation
test-keep-awake:
	python3 tests/test_keep_awake.py
# Opt-in: it takes the focus away from the application window repeatedly while the thermal acceptance runs (the reproduction of the flaky failure corrected in UI-2, 0.2).
test-acceptance-isolation: $(BUILD)/lab
	python3 tests/test_acceptance_isolation.py
test: test-hub test-ui-rules test-ui-background test-ui-assistant
.PHONY: test-hub test-ui-rules test-ui-background test-ui-assistant
# UI-2: the window does not block during a long solve (the real ladder of the demo), edits follow the contract, cancel is fast.
test-ui-background: $(BUILD)/test_ui_background
	rm -rf $(BUILD)/ui_background_demo.lab && cp -R examples/nonlinear-arc-length-demo.lab $(BUILD)/ui_background_demo.lab
	$(BUILD)/test_ui_background $(BUILD)/ui_background_demo.lab
# UI-3: the Assistant chapter on real solves (the strip of tests/fixtures/task and the persisted tasks of the demo): sentence, run, proposal, compare, accept, undo, cancel, unsaved journal, agents, settings.
test-ui-assistant: $(BUILD)/test_ui_assistant
	rm -rf $(BUILD)/ui_assistant_demo.lab && cp -R examples/nonlinear-arc-length-demo.lab $(BUILD)/ui_assistant_demo.lab
	$(BUILD)/test_ui_assistant $(BUILD)/ui_assistant_demo.lab
# UI-2: the rules of honesty R1-R6 on what the application really draws and on its sources.
test-ui-rules: $(BUILD)/test_ui_rules $(BUILD)/labctl
	rm -rf $(BUILD)/ui_rules_demo.lab && cp -R examples/nonlinear-arc-length-demo.lab $(BUILD)/ui_rules_demo.lab
	$(BUILD)/test_ui_rules $(BUILD)/ui_rules_demo.lab
# UI-2: the results archive, the solves in the background and the questions, on real small solves.
test-hub: $(BUILD)/test_hub
	$(BUILD)/test_hub
test: test-design
.PHONY: test-design
test-design: $(BUILD)/test_design
	$(BUILD)/test_design
# the icon set (assets/icons -> src/ui/icons.generated.h) and its rasteriser: the table is current, shapes with holes, bounds, crisp edges at 16 points, the quad on the pixel grid
test: test-icons
.PHONY: test-icons
test-icons: $(BUILD)/test_icons
	python3 tools/generate_icons.py --check
	$(BUILD)/test_icons

.PHONY: test-thermal
test: test-thermal
test-thermal: $(BUILD)/test_thermal

test-thermal: $(BUILD)/test_thermal_coupling
	$(BUILD)/test_thermal
	$(BUILD)/test_thermal_coupling

test: test-thermal-failures
.PHONY: test-thermal-failures
test-thermal-failures: $(BUILD)/test_thermal_failures
	$(BUILD)/test_thermal_failures

.PHONY: bench-thermal
bench-thermal: $(BUILD)/bench_thermal
	$(BUILD)/bench_thermal

.PHONY: test-structural
test: test-structural
test-structural: $(BUILD)/test_structural
	$(BUILD)/test_structural
.PHONY: test-structural-failures
test: test-structural-failures
test-structural-failures: $(BUILD)/test_structural_failures
	$(BUILD)/test_structural_failures
.PHONY: bench-structural
bench-structural: $(BUILD)/bench_structural
	$(BUILD)/bench_structural

.PHONY: test-fluid-network
test: test-fluid-network
test-fluid-network: $(BUILD)/test_fluid_network
	$(BUILD)/test_fluid_network
.PHONY: test-cfd
test: test-cfd
test-cfd: $(BUILD)/test_cfd
	$(BUILD)/test_cfd
.PHONY: test-cfd-validation
test: test-cfd-validation
test-cfd-validation: $(BUILD)/test_cfd_validation
	$(BUILD)/test_cfd_validation
.PHONY: bench-fluids
bench-fluids: $(BUILD)/bench_fluids
	$(BUILD)/bench_fluids
.PHONY: test-fluid-failures
test: test-fluid-failures
test-fluid-failures: $(BUILD)/test_fluid_failures
	$(BUILD)/test_fluid_failures
.PHONY: test-fluid-coupling
test: test-fluid-coupling
test-fluid-coupling: $(BUILD)/test_fluid_coupling
	$(BUILD)/test_fluid_coupling

.PHONY: test-verification
test: test-verification
test-verification: $(BUILD)/test_verification
	$(BUILD)/test_verification

.PHONY: test-t10
test: test-t10
test-t10: $(BUILD)/test_t10
	$(BUILD)/test_t10

.PHONY: test-general
test: test-general
test-general: $(BUILD)/test_general
	$(BUILD)/test_general

.PHONY: test-sparse-circuit
test: test-sparse-circuit
test-sparse-circuit: $(BUILD)/test_sparse_circuit
	$(BUILD)/test_sparse_circuit

.PHONY: test-thermal-fem
test: test-thermal-fem
test-thermal-fem: $(BUILD)/test_thermal_fem
	$(BUILD)/test_thermal_fem

.PHONY: test-mechanics-accuracy
test: test-mechanics-accuracy
test-mechanics-accuracy: $(BUILD)/test_mechanics_accuracy
	$(BUILD)/test_mechanics_accuracy

.PHONY: test-cfd3
test: test-cfd3
test-cfd3: $(BUILD)/test_cfd3
	$(BUILD)/test_cfd3

.PHONY: test-transport-accuracy
test: test-transport-accuracy
test-transport-accuracy: $(BUILD)/test_transport_accuracy
	$(BUILD)/test_transport_accuracy

.PHONY: test-strong-coupling
test: test-strong-coupling
test-strong-coupling: $(BUILD)/test_strong_coupling
	$(BUILD)/test_strong_coupling

.PHONY: test-verification-run
test: test-verification-run
test-verification-run: $(BUILD)/test_verification_run
	$(BUILD)/test_verification_run

.PHONY: test-numerical-failures
test: test-numerical-failures
test-numerical-failures: $(BUILD)/test_numerical_failures
	$(BUILD)/test_numerical_failures


$(BUILD)/src/compute/cuda.o: src/compute/cuda.cu src/compute/internal.h include/lab/compute.h src/compute/cartesian.h src/compute/cartesian.cuh src/fluid/cartesian.h
	@mkdir -p $(@D) $(TMPDIR)
	$(NVCC) $(CPPFLAGS) $(NVCCFLAGS) -arch=$(CUDA_ARCH) -c $< -o $@
.PHONY: test-compute tests cuda
test-compute: $(BUILD)/test_compute
	$(BUILD)/test_compute
test: test-compute
tests: test
cuda:
	$(MAKE) CUDA=1 all test-compute
# A CPU build does not run the CUDA-only tests, and says so: five tests, counted here so that a green `make test` never hides them (macOS cannot run them at all).
# Their CUDA targets: test-cuda (test_compute --require-cuda, test_compute_domains), test_cuda_launch, test_sst_cuda, tools/validate_cuda.py.
.PHONY: test-cuda-skipped
ifneq ($(CUDA),1)
test: test-cuda-skipped
endif
test-cuda-skipped:
	@echo "SKIP CUDA: 5 CUDA-only tests not run on this build (CUDA=0): test_compute --require-cuda, test_compute_domains (CUDA), test_cuda_launch, test_sst_cuda, tools/validate_cuda.py"
.PHONY: test-cuda
test-cuda: $(BUILD)/test_compute $(BUILD)/test_compute_domains
	$(BUILD)/test_compute --require-cuda
	$(BUILD)/test_compute_domains
.PHONY: test-compute-failures
test-compute-failures: $(BUILD)/test_compute_failures
	$(BUILD)/test_compute_failures
test: test-compute-failures


$(BUILD)/tests/test_cuda_launch.o: tests/test_cuda_launch.cu src/compute/cuda.cu src/compute/cartesian.cuh src/compute/internal.h include/lab/compute.h
	@mkdir -p $(@D)
	$(NVCC) $(CPPFLAGS) $(NVCCFLAGS) -arch=$(CUDA_ARCH) -c $< -o $@
$(BUILD)/test_cuda_launch: $(filter-out $(BUILD)/src/compute/cuda.o,$(CORE_OBJ)) $(BUILD)/tests/test_cuda_launch.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@


.PHONY: test-compute-coupling
test-compute-coupling: $(BUILD)/test_compute_domains
	$(BUILD)/test_compute_domains --cpu
test: test-compute-coupling

# Current test/benchmark executables grouped by ownership dependencies.
CORE_TESTS = test_cholesky test_material_library test_structural_dynamics test_thermal_phase test_arc_length test_stress_classification test_thin_wall test_plane_nodal test_scl test_scl_validation test_ldlt bench_ldlt test_nonlinear_stability test_elastica test_nonlinear_shell_solve test_nonlinear_shell bench_phase23c_local test_shell_offsets bench_phase23a_junction test_submodel_transfer test_submodel_closure bench_phase23_submodel bench_phase22 test_boundary_submodel test_open_section test_shell_verification test_mode_tracking test_reduced_compute test_reduced_structural test_reduced_elements test_spd test_fluid_transfer test_compressible test_sst test_radiation test_nonlinear test_plasticity test_formats test_core test_cad_model test_sketch test_cad_geometry test_cad_parts test_constraints test_profiles test_materials test_mechanics test_experiments test_mechanics_assemblies test_broadphase test_contact_stability test_electrical test_controller test_motor test_multiphysics test_agent test_agent_runtime test_agent_sessions test_thermal test_thermal_coupling test_structural test_fluid_network test_cfd test_cfd_validation test_fluid_coupling test_verification test_t10 test_general test_sparse_circuit test_thermal_fem test_mechanics_accuracy test_cfd3 test_transport_accuracy test_strong_coupling test_verification_run test_compute test_compute_domains test_format test_requirement test_variant test_job test_task_search test_task_state test_task test_task_gate test_dependency test_results test_idealization test_shell_plastic test_demo_hashes test_nonlinear_shell_plastic test_collapse test_readable test_cad_boolean
.PHONY: test-spd
test: test-spd
test-spd: $(BUILD)/test_spd
	$(BUILD)/test_spd
FAULT_TESTS = test_reduced_failures test_nonlinear_failures test_nonlinear_shell_failures test_failures test_cad_failures test_mechanics_failures test_electrical_failures test_agent_failures test_thermal_failures test_structural_failures test_fluid_failures test_numerical_failures test_compute_failures
APP_TESTS = test_measure test_geometry_ui test_platform test_design test_layout test_annotate test_ui_layout test_ui_hosted test_hub test_ui_rules test_ui_background test_ui_assistant test_textdoc test_icons
# the chart data of the nonlinear path lives in src/app but needs no UI: the test links the core and that one object
$(BUILD)/test_nonlinear_curves: $(CORE_OBJ) $(BUILD)/src/app/nonlinear_curves.o $(BUILD)/tests/test_nonlinear_curves.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
.PHONY: test-nonlinear-curves
test: test-nonlinear-curves
test-nonlinear-curves: $(BUILD)/test_nonlinear_curves
	$(BUILD)/test_nonlinear_curves
BENCHMARKS = bench_cad bench_mechanics bench_electrical bench_agent bench_thermal bench_structural bench_fluids bench_numerics bench_compute
$(addprefix $(BUILD)/,$(CORE_TESTS)): $(BUILD)/%: $(CORE_OBJ) $(BUILD)/tests/%.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
$(BUILD)/test_compensated: $(BUILD)/tests/test_compensated.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
$(BUILD)/test_job_canary: $(BUILD)/tests/test_job_canary.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
# Phase 24B-D2: measuring on the evaluated geometry (links the render camera, like the geometry/UI test).
.PHONY: test-measure
test: test-measure
test-measure: $(BUILD)/test_measure
	$(BUILD)/test_measure
# Phase 24B-D: the display library (digits per kind of quantity and per evidence band), used by the interface and the Engineering API.
# (test_format is in CORE_TESTS above)
.PHONY: tsan
# Phase 24B-E hard gate: the new thread code under ThreadSanitizer (gcc under `setarch -R` on aarch64 Linux, clang on macOS); tools/tsan.py probes the environment, demands that a deliberate race is reported, then runs the tests.
tsan:
	python3 tools/tsan.py
.PHONY: test-job
test: test-job
test-job: $(BUILD)/test_job
	python3 tests/test_thread_audit.py
	$(BUILD)/test_job
.PHONY: test-task-gate
test: test-task-gate
test-task-gate: $(BUILD)/test_task_gate
	$(BUILD)/test_task_gate
.PHONY: test-task
test: test-task
test-task: $(BUILD)/test_task
	$(BUILD)/test_task
.PHONY: test-task-state
test: test-task-state
test-task-state: $(BUILD)/test_task_state
	$(BUILD)/test_task_state
.PHONY: test-task-search
test: test-task-search
test-task-search: $(BUILD)/test_task_search
	$(BUILD)/test_task_search
.PHONY: test-variant
test: test-variant
test-variant: $(BUILD)/test_variant
	$(BUILD)/test_variant
.PHONY: test-requirement
test: test-requirement
test-requirement: $(BUILD)/test_requirement
	$(BUILD)/test_requirement
# Phase UI-4: the readable model round trip (records -> text -> records) on every example and demo project, the exact quantities and the diff-apply.
.PHONY: test-readable
test: test-readable
test-readable: $(BUILD)/test_readable
	$(BUILD)/test_readable
# Phase UI-4 step 3: the document model of the text pane (editing, selection, undo, very long text) and the pane's geometry.
.PHONY: test-textdoc
test: test-textdoc
test-textdoc: $(BUILD)/test_textdoc
	$(BUILD)/test_textdoc
.PHONY: test-format
test: test-format
test-format: $(BUILD)/test_format
	$(BUILD)/test_format
.PHONY: test-ldlt
test: test-ldlt
test-ldlt: $(BUILD)/test_ldlt
	$(BUILD)/test_ldlt
.PHONY: test-thermal-phase
test: test-thermal-phase
test-thermal-phase: $(BUILD)/test_thermal_phase
	$(BUILD)/test_thermal_phase
.PHONY: test-structural-dynamics
test: test-structural-dynamics
test-structural-dynamics: $(BUILD)/test_structural_dynamics
	$(BUILD)/test_structural_dynamics
.PHONY: test-material-library
test: test-material-library
test-material-library: $(BUILD)/test_material_library
	$(BUILD)/test_material_library
.PHONY: test-cholesky
test: test-cholesky
test-cholesky: $(BUILD)/test_cholesky
	$(BUILD)/test_cholesky
.PHONY: test-scl-validation
# Several minutes of CPU (T10 solves down to 0.25 mm): a validation run with its own target, not part of `make test`.
test-scl-validation: $(BUILD)/test_scl_validation
	$(BUILD)/test_scl_validation
.PHONY: test-stress-classification
test: test-stress-classification
test-stress-classification: $(BUILD)/test_stress_classification
	$(BUILD)/test_stress_classification
.PHONY: test-thin-wall
test: test-thin-wall
test-thin-wall: $(BUILD)/test_thin_wall
	$(BUILD)/test_thin_wall
.PHONY: test-plane-nodal
test: test-plane-nodal
test-plane-nodal: $(BUILD)/test_plane_nodal
	$(BUILD)/test_plane_nodal
.PHONY: test-scl
test: test-scl
test-scl: $(BUILD)/test_scl
	$(BUILD)/test_scl
.PHONY: test-compensated
test: test-compensated
test-compensated: $(BUILD)/test_compensated
	$(BUILD)/test_compensated
# Tests that compare against the test-only long-double oracle (never linked into liblab).
$(BUILD)/test_nonlinear_shell_accuracy $(BUILD)/bench_nonlinear_shell_element: $(BUILD)/%: $(CORE_OBJ) $(BUILD)/tests/%.o $(BUILD)/tests/oracle_nonlinear_shell.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
$(addprefix $(BUILD)/,$(BENCHMARKS)): $(BUILD)/%: $(CORE_OBJ) $(BUILD)/tests/%.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
$(addprefix $(BUILD)/,$(FAULT_TESTS)): $(BUILD)/%: $(FAULT_OBJ) $(BUILD)/tests/fault_real.o $(BUILD)/tests/%.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
$(addprefix $(BUILD)/,$(APP_TESTS)): $(BUILD)/%: $(CORE_OBJ) $(APP_OBJ) $(BUILD)/tests/%.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
-include $(wildcard $(BUILD)/tests/*.d)

.PHONY: test-formats
test: test-formats
test-formats: $(BUILD)/test_formats
	$(BUILD)/test_formats

.PHONY: test-plasticity
test: test-plasticity
test-plasticity: $(BUILD)/test_plasticity
	$(BUILD)/test_plasticity
.PHONY: test-nonlinear-shell-plastic
test: test-nonlinear-shell-plastic
test-nonlinear-shell-plastic: $(BUILD)/test_nonlinear_shell_plastic
	$(BUILD)/test_nonlinear_shell_plastic element
	$(BUILD)/test_nonlinear_shell_plastic b2
	$(BUILD)/test_nonlinear_shell_plastic b4
# Phase 25A, B3: the shell against the T10 solid with the J2 of Phase 22 (a solid of 3000 elements, about 5 minutes): a long lane, run by hand, not part of `make test`
.PHONY: test-shell-solid
test-shell-solid: $(BUILD)/test_nonlinear_shell_plastic
	$(BUILD)/test_nonlinear_shell_plastic b3
.PHONY: test-collapse
test: test-collapse
test-collapse: $(BUILD)/test_collapse
	$(BUILD)/test_collapse
.PHONY: test-demo-hashes
test: test-demo-hashes
test-demo-hashes: $(BUILD)/test_demo_hashes
	$(BUILD)/test_demo_hashes
	$(BUILD)/test_demo_hashes examples/nonlinear-arc-length-demo-25a.lab
.PHONY: test-shell-plastic
test: test-shell-plastic
test-shell-plastic: $(BUILD)/test_shell_plastic
	$(BUILD)/test_shell_plastic

.PHONY: test-nonlinear
test: test-nonlinear
test-nonlinear: $(BUILD)/test_nonlinear
	$(BUILD)/test_nonlinear

.PHONY: test-radiation
test: test-radiation
test-radiation: $(BUILD)/test_radiation
	$(BUILD)/test_radiation

.PHONY: test-nonlinear-failures
test: test-nonlinear-failures
test-nonlinear-failures: $(BUILD)/test_nonlinear_failures
	$(BUILD)/test_nonlinear_failures

.PHONY: test-sst
test: test-sst
test-sst: $(BUILD)/test_sst
	$(BUILD)/test_sst

.PHONY: test-compressible
test: test-compressible
test-compressible: $(BUILD)/test_compressible
	$(BUILD)/test_compressible

.PHONY: test-fluid-transfer
test: test-fluid-transfer
test-fluid-transfer: $(BUILD)/test_fluid_transfer
	$(BUILD)/test_fluid_transfer

$(BUILD)/bench_advanced_fluid: $(CORE_OBJ) $(BUILD)/tests/bench_advanced_fluid.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/tests/test_fluid_transfer_fault.o: tests/test_fluid_transfer.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DLAB_FAULT_TEST -MMD -MP -c $< -o $@
$(BUILD)/test_fluid_transfer_fault: $(FAULT_OBJ) $(BUILD)/tests/fault_real.o $(BUILD)/tests/test_fluid_transfer_fault.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
.PHONY: test-fluid-transfer-fault
test: test-fluid-transfer-fault
test-fluid-transfer-fault: $(BUILD)/test_fluid_transfer_fault
	$(BUILD)/test_fluid_transfer_fault

$(BUILD)/test_sst_cuda: $(CORE_OBJ) $(BUILD)/tests/test_sst_cuda.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@

.PHONY: test-reduced-elements
test: test-reduced-elements
test-reduced-elements: $(BUILD)/test_reduced_elements
	$(BUILD)/test_reduced_elements

.PHONY: test-reduced-structural
test-reduced-structural: $(BUILD)/test_reduced_structural
	$(BUILD)/test_reduced_structural
test: test-reduced-structural

.PHONY: test-shell-verification
test-shell-verification: $(BUILD)/test_shell_verification
	$(BUILD)/test_shell_verification
test: test-shell-verification

.PHONY: test-mode-tracking
test-mode-tracking: $(BUILD)/test_mode_tracking
	$(BUILD)/test_mode_tracking
test: test-mode-tracking

.PHONY: test-open-section
test-open-section: $(BUILD)/test_open_section
	$(BUILD)/test_open_section
test: test-open-section

.PHONY: test-reduced-failures
test-reduced-failures: $(BUILD)/test_reduced_failures
	$(BUILD)/test_reduced_failures
test: test-reduced-failures

.PHONY: test-reduced-compute
test-reduced-compute: $(BUILD)/test_reduced_compute
	$(BUILD)/test_reduced_compute
test: test-reduced-compute

.PHONY: test-boundary-submodel
test: test-boundary-submodel
test-boundary-submodel: $(BUILD)/test_boundary_submodel
	$(BUILD)/test_boundary_submodel

.PHONY: test-submodel-closure
test: test-submodel-closure
test-submodel-closure: $(BUILD)/test_submodel_closure
	$(BUILD)/test_submodel_closure

.PHONY: test-submodel-transfer
test: test-submodel-transfer
test-submodel-transfer: $(BUILD)/test_submodel_transfer
	$(BUILD)/test_submodel_transfer

.PHONY: test-shell-offsets
test-shell-offsets: $(BUILD)/test_shell_offsets
	$(BUILD)/test_shell_offsets
test: test-shell-offsets

.PHONY: test-local-certification
test-local-certification: $(BUILD)/bench_phase23c_local $(BUILD)/test_submodel_closure $(BUILD)/test_submodel_transfer $(BUILD)/test_shell_offsets
	python3 tests/run_phase23c.py $(BUILD) tmp/phase23c-acceptance

# test_nonlinear_shell_failures is one of the FAULT_TESTS above: allocation failures are injected by compile-time redirection of the project objects, which works with
# every linker (Apple's ld has no --wrap).
# Observes the refinement of the production LDLT solves. The production driver calls lab_ldlt_solve_refined from two files; only those two are compiled with the call
# redirected to the spy defined by the test (never linked into liblab, and no linker --wrap).
SPY_SOURCES = src/structural/nonlinear_arc.c src/structural/nonlinear_solve.c
SPY_OBJ = $(SPY_SOURCES:%.c=$(BUILD)/spy/%.o)
$(SPY_OBJ): $(BUILD)/spy/%.o: %.c
	@mkdir -p $(@D) $(TMPDIR)
	$(CC) $(CPPFLAGS) -Dlab_ldlt_solve_refined=spy_lab_ldlt_solve_refined $(CFLAGS) -MMD -MP -c $< -o $@
-include $(SPY_OBJ:.o=.d)
$(BUILD)/test_ldlt_production: $(filter-out $(SPY_SOURCES:%.c=$(BUILD)/%.o),$(CORE_OBJ)) $(SPY_OBJ) $(BUILD)/tests/test_ldlt_production.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
.PHONY: test-nonlinear-shell
test: test-nonlinear-shell
test-nonlinear-shell: $(BUILD)/labctl $(BUILD)/test_arc_length $(BUILD)/test_ldlt_production $(BUILD)/test_nonlinear_stability $(BUILD)/test_elastica $(BUILD)/test_nonlinear_shell $(BUILD)/test_nonlinear_shell_accuracy $(BUILD)/test_nonlinear_shell_solve $(BUILD)/test_nonlinear_shell_failures
	$(BUILD)/test_nonlinear_shell
	$(BUILD)/test_nonlinear_shell_accuracy
	$(BUILD)/test_nonlinear_shell_solve benchmark
	$(BUILD)/test_nonlinear_shell_solve plate
	$(BUILD)/test_nonlinear_shell_solve limit
	$(BUILD)/test_nonlinear_shell_solve determinism
	$(BUILD)/test_ldlt_production
	$(BUILD)/test_nonlinear_stability
	$(BUILD)/test_elastica
	$(BUILD)/test_nonlinear_shell_failures
	python3 tests/test_nonlinear_shell_agent.py $(BUILD)/labctl
	python3 tests/test_nonlinear_stability_agent.py $(BUILD)/labctl
	$(BUILD)/test_arc_length c1
	$(BUILD)/test_arc_length c2
	$(BUILD)/test_arc_length c4
	$(BUILD)/test_arc_length storage
	$(BUILD)/test_arc_length refusals
	python3 tests/test_arc_length_agent.py $(BUILD)/labctl
	python3 tests/test_arc_length_demo.py $(BUILD)/labctl
	python3 tests/test_demo_25a.py $(BUILD)/labctl
	python3 tests/test_agent_scenario.py $(BUILD)/labctl

# Phase 24A: the frozen API schema digest and the session lifecycle. The digest was not refreshed after Phase 23H because test_agent_schema.py only ran in tools/validate.py; it is now
# part of `make test`, so a schema change without `python3 tests/test_agent_schema.py $(BUILD)/labctl --freeze` (reviewed, with the change) fails here, not weeks later.
.PHONY: test-agent-contract
test: test-agent-contract
$(BUILD)/test_agent_idle: $(BUILD)/tests/test_agent_idle.o $(BUILD)/liblab.a
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
-include $(BUILD)/tests/test_agent_idle.d $(BUILD)/tests/agent_peers.d
$(BUILD)/agent_peers: $(BUILD)/tests/agent_peers.o $(BUILD)/liblab.a
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
ifdef LAB_TEST_SOCKETPAIR
test-agent-contract: $(BUILD)/agent_peers
endif
test-agent-contract: $(BUILD)/labctl $(BUILD)/test_agent_idle
	$(BUILD)/test_agent_idle
	python3 tests/test_agent_schema.py $(BUILD)/labctl
	python3 tests/test_agent_sessions.py $(BUILD)/labctl
	python3 tests/test_release_guards.py $(BUILD)/labctl

# Phase 23H: the arc-length driver on synthetic systems with closed-form solutions. The test provides the lab_nl_* hooks itself,
# so it links the driver, the LDLT and the sparse kernels only (never nonlinear_solve.o, which defines the same hooks).
.PHONY: test-arc-toy
test: test-arc-toy
test-arc-toy: $(BUILD)/test_arc_toy
	$(BUILD)/test_arc_toy
$(BUILD)/test_arc_toy: $(BUILD)/tests/test_arc_toy.o $(BUILD)/src/structural/nonlinear_arc.o $(BUILD)/src/numerics/ldlt.o $(BUILD)/src/numerics/sparse.o $(BUILD)/src/numerics/spd_factor.o $(BUILD)/src/numerics/stop.o $(BUILD)/src/platform/common.o $(BUILD)/src/platform/posix.o
	$(CC) $(CFLAGS) $^ $(LDLIBS) -o $@
# Phase 24D-B hard gate: a result depends on the inputs that influence it (include/lab/dependency.h)
.PHONY: test-dependency
test: test-dependency
test-dependency: $(BUILD)/test_dependency
	$(BUILD)/test_dependency
# Phase 24D-A: the results of a project belong to the project (include/lab/result_store.h)
.PHONY: test-results
test: test-results
test-results: $(BUILD)/test_results
	$(BUILD)/test_results
# Phase 24D-D: the idealization of a study is visible and overridable (include/lab/idealization.h)
.PHONY: test-idealization
test: test-idealization
test-idealization: $(BUILD)/test_idealization
	$(BUILD)/test_idealization
