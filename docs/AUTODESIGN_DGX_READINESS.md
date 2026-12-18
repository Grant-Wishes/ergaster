# AutoDesign on DGX: Phase 17

AutoDesign defaults to `--compute auto`; `cpu` and `cuda` remain explicit overrides. T10 levels request Ergaster's AUTO structural policy. The harness no longer parses IC(0) error text or implements its own factor fallback. Per-candidate metrics retain actual backend and solver evidence for both load cases. Cache keys include solver generation and requested backend; old successful ledger entries cannot silently satisfy a new run.

A numerical failure is `SOLVER_FAILED`, `TIMEOUT`, or `MODEL_INVALID`, not a fabricated constraint violation. Successful evaluations remain `UNVERIFIED` until engineering constraints/evidence are assessed. The optimizer archives failed evaluations but excludes them from selection and Pareto certification; it stops if fewer than two numerically valid starting candidates exist. It does not invent objectives to train on solver failures. Geometry failures retain their own explicit model-validity outcome.

A configurable hard per-solve safety limit defaults to 180 seconds. PCG's own progress/stagnation checks act inside this limit. The synchronous API does not stream progress to the Python client; the timeout is not presented as a progress-aware predictor. The solver owns bounded preconditioner retries. Host/session-budget rollover is separate from numerical recovery.

GPU slots are shared across campaign workers and verification threads. Measurements on B/C with the CPU-factor/CUDA-Krylov hybrid gave two candidates in 11.91 s at one slot and 6.87 s at two; four candidates took 13.42 s at two slots and 8.53 s at four. Four is the measured GB10 default, not a universal optimum. Override `--gpu-concurrency 1|2|4` for other workloads/devices. CPU-forced work and confirmed small CPU T4 probes can proceed independently. Each worker owns its own project, API session and numerical workspace.

T4 remains a low-trust diagnostic for bending. It cannot certify these designs. T10 is mandatory for promotion/evidence. Thin-section designs report a cautious span/minimum-known-wall warning above 100; this is a modeling-cost warning, not proof of physical invalidity. No beam or shell elements are implemented.

Reproduce the fixed workloads:

```sh
python3 tools/bench_structural_solver.py --backend auto
python3 tools/bench_structural_solver.py --cases B --level F2 --modal
```

Run only the bounded readiness smoke:

```sh
python3 tools/autodesign/mini_campaign.py --exe build/cuda/labctl --budget 2700
```

The Phase 17 smoke evaluated 12 distinct box candidates, promoted three including the difficult B/C fixtures, and applied one modal plus displacement-refinement gate. The script has since become the family-aware bounded acceptance (Phase 20: 48 designs, box screened by the beam, I and channel by the calibrated Shell F2, finalists certified through the evidence chain of their family policy; see [AutoDesign fidelity](AUTODESIGN_FIDELITY.md)). It never runs the complete campaign, robust Monte Carlo, or certifies unresolved peak stresses. The final Phase 17 report records measured outcomes and the remaining Beam/Shell decision.

## Measured readiness

The final bounded smoke replay completed in 17.335 s: 12 unique designs, three fine promotions,
one modal finalist and a three-level displacement study, zero solver failures.
C (139.104 g) solved both load directions and had a 462.94 Hz first mode, but its
last displacement refinement change exceeded 2%. **No verified winner** was
claimed. The same fixed set was run once during integration (16.495 s) and
replayed after AUTO calibration, without adding designs or starting a full search.
Failed modal or mesh gates cannot be replaced by a successful surrogate
estimate; incomplete numerical reliability samples remain UNVERIFIED.

Repeated CPU pair medians are A .529 s, B 9.270 s and C 9.954 s.
CUDA pair medians after discovery are .359 / 5.034 / 5.743 s; first-use discovery
adds about .24 s. A therefore stays CPU in conservative AUTO despite being faster
on an initialized CUDA worker. AUTO B/C were 5.469/6.011 s including discovery.
Complete timing definitions and repetitions are in the
[Phase 17 report](PHASE17_STRUCTURAL_SOLVER_HARDENING_REPORT.md).
B F2 modal fell from 112.48 s to 3.463 s after CUDA discovery (3.707 s including it). These improvements justify
a full DGX experiment if explicitly requested, with strict gates and no promise
of a certified winner. Planning allowance: box nominal 10–25 minutes; open-section
families 20–60 minutes each (extrapolated, not measured); complete current workflow
roughly 1–3 hours, with up to four hours contingency for fine evidence/timeouts.

Beam/Shell decision B: the solver is robust on B/C, but thin-structure elements
remain the highest-value next major capability. Solid T10 refinement still costs
DOFs and does not supply buckling validity. No Beam/Shell development or full
campaign starts automatically.

## Phase 20 update

I-beam and channel are now screened by the calibrated Shell F2 (the Beam is advisory for open sections) and certified through the policy chain; the Box chain is unchanged.
The bounded acceptance (48 candidates, 44.4 minutes, 7 verified, 0 solver failures, 0 false rejections in 26 audited F2 rejections) gives: Box READY, I-beam READY, Channel READY
with a per-solve allowance of at least 900 s (`--solve-timeout 900`; wide thin channels have long lateral-buckling ladders and otherwise end `TIMEOUT`, which is `UNVERIFIED`, never
infeasible). Overall **PARTIAL**: the open-section path of the full driver's search, verify, robust and commit stages is unit-tested and smoke-tested but has not run end to end, and its
dominance rule skips the open families next to the box. Estimated full workflow (extrapolated, not measured): about 1.5–2.5 hours for the box alone, 3–4.5 hours with all three
families verified, up to 6 hours with timeouts. See [the Phase 20 report](PHASE20_OPEN_SECTION_CERTIFICATION_REPORT.md).

## Phase 21 update

The driver was hardened and every stage ran in one integrated bounded campaign (96 search evaluations, 3 families, `kill -9` in the verification stage and resume, a replay); the dominance
rule that would have skipped the open families was replaced by a certified-leader cost skip, the F2 bands were validated out of sample, the time budget is decided per study. The readiness decision, the
measured costs and the runtime estimate of the full campaign are in [the Phase 21 report](PHASE21_AUTODESIGN_CAMPAIGN_HARDENING_REPORT.md).
