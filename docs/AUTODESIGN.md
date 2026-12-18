# AutoDesign: evidence-gated multi-fidelity design over the Engineering API

`tools/autodesign/` is an external agent client in the sense of
[EXTERNAL_AGENTS.md](EXTERNAL_AGENTS.md): standard-library Python that drives
`labctl serve --stdio` through the public JSON-RPC Engineering API v2 and nothing else. It
does not touch project files except through Command Core commits, links no solver and
needs no model, account or network.

It targets a lightweight aluminium cantilever boom (250 mm, 1000 N tip load) among three
section families (closed box, I-beam, C-channel), using an evidence-gated multi-fidelity
loop. **Read [current fidelity gates](AUTODESIGN_FIDELITY.md) and the Phase 18 report before a full campaign.** What a certificate claims (the states `INFEASIBLE`, `UNVERIFIED`, `GLOBAL_PASS_LOCAL_UNVERIFIED`, `COMPLETE_PASS`, the local stress gate, the declared idealizations) is defined in the [certification policy](AUTODESIGN_CERTIFICATION_POLICY.md); a campaign certifies the global chain only (`GLOBAL_PASS`), the local zones are a separate run (`certify(..., local="always")`).

```sh
python3 tools/autodesign/autodesign.py run --out build/autodesign/campaign   # whole campaign (hours; resumes if interrupted)
python3 tools/autodesign/autodesign.py run --profile bounded --budget 3600 --out tmp/campaign --exe build/cuda/labctl   # every stage, small numbers (about 45-60 minutes)
python3 tools/autodesign/autodesign.py run --stages ladder,calibrate --families box
python3 -c "import sys; sys.path.insert(0,'tools/autodesign'); import report; print(report.build('build/autodesign/campaign'))"
python3 tests/test_autodesign.py build/release/labctl                        # smoke test
python3 tests/test_autodesign_campaign.py                                    # campaign hardening (offline)
```

## Current pipeline

[Structural fidelity and certification](AUTODESIGN_FIDELITY.md) is authoritative for
current F1–F4 definitions: beam search, shell promotion/refinement and buckling, then
selected T10 verification. T4 remains a diagnostic and cannot certify thin bending.
The existing NSGA-II/calibration/promotion infrastructure is retained. Numerical failures
are not constraint violations; host/session lifetime is bounded. Current certification
requires independent shell stress, displacement, modal and buckling evidence before T10.

**Phase 21** hardened the driver for the first full campaign: candidates have a stable identity and an evidence class, the certified and the exploratory front are separate, a family is skipped
only by a recorded `COST_SKIP`, every study is cached and a campaign survives `kill -9`, the time of each study is decided by a budget policy, the F2 screening bands were validated out of sample and frozen,
the robustness stage states what its sample can support, and every stage ran in one integrated bounded campaign. Read
[the certification policy](AUTODESIGN_CERTIFICATION_POLICY.md), [the calibration](AUTODESIGN_CALIBRATION.md), [the recovery guide](AUTODESIGN_CAMPAIGN_RECOVERY.md) and
[the Phase 21 report](PHASE21_AUTODESIGN_CAMPAIGN_HARDENING_REPORT.md) before starting it.

The bounded Phase 18 acceptance exercises 24 unique designs across box/I/channel. It is
not a full optimization or evidence of a certified optimum. See the Phase 18 report for
measured outcomes and unresolved gates. Full campaign execution remains an explicit user
action; it is never triggered by tests.

## Why the design looks like this (API facts it respects)

* A host admits **8 sessions in its lifetime**, a session **8 experiments and 512 calls**
  (`session limit reached; restart host after exporting audits`). The farm
  (`farm.py`) therefore runs one host per worker on a private project copy (the writer lock
  admits one host per path), rotates sessions, exports audits and restarts the process when
  the allowance is used. Results are cached and appended to a JSONL ledger.
* A draft belongs to a session. All structural records (material, studies, regions,
  clamp, loads) are created once in a bootstrap session, committed and saved; worker
  sessions only edit CAD parameters and study settings.
* The profile mesher refines uniformly from an ear-clipped base triangulation and caps the
  profile at 400,000 triangles before a refinement level (30,000 until 3 Dec 2026), so very long, slender profiles with holes can fail with
  `FEM_MESH_FAILED`. The section is therefore the swept profile (compact), and the length is
  carried by sweep layers.
* Ergaster owns bounded IC/threshold-factor recovery. AutoDesign defaults to AUTO,
  records actual backend and policy, and does not parse IC error text. Numerical
  failures remain distinct from physical infeasibility and are excluded from
  optimizer selection. The hard per-solve timeout is configurable (180 s default).
* GPU-heavy solves share four slots on the measured GB10; override with
  `--gpu-concurrency`. Explicit `--compute cpu|cuda|auto` is available. A CUDA-enabled
  executable (`--exe build/cuda/labctl`) is required to use the device.
* `verification.study.run` withholds extrapolation when the realised refinement ratios are
  not regular. The agent then applies Celik's non-constant-ratio GCI itself and labels it as
  agent-computed.

## Historical Mac reference campaign (stopped early)

Exercised against the real lab and with results: the API client and farm, `ladder`,
`calibrate`, the box `search` (two rounds, multi-fidelity correction), a reconstruction of
`trap`, and one audited `commit`. **Implemented but never run to completion against the lab:**
`verify` (lab refinement studies + modal gate), `robust` (tolerance Monte Carlo and margin
re-optimisation) and the I-beam / C-channel searches. (Since Phase 21 every stage has run end to end in a bounded campaign; this paragraph is the historical state.)

What the data support: T10 tracks Timoshenko within ~1 % at h=15 mm while linear tetrahedra
under-predict the box deflection by 54 % and, on the interrupted T4 front, by up to 5.9x;
the cheap mesh (F1) under-predicts deflection by up to ~10 % against the refined one (F3, 90th percentile);
the modal/Rayleigh frequency ratio is 0.963-0.991 for box and I-beam (0.987-1.163 for the channel).
What they do **not** support: a certified optimum. The lightest designs found on the cheap mesh
(~139 g) are thin-walled boxes whose refined solves exceed the time limits, so the lightest
design re-solved on the refined mesh is 222 g (the baseline weighs 259 g). The first run lost
the thin designs to a 240 s solve timeout (a selection bias); that historical campaign was not re-run to completion. Current timeout and solver policy are described above.

## Limits

Linear small-strain elasticity and perfect-geometry linear eigenvalue buckling; no collapse/postbuckling;
synthetic handbook-typical material; raw von Mises at the clamp is singular and is an
indicator only; Rayleigh frequency is calibrated, not exact; GCI is a power-law estimate
under assumptions, not a physical certification.

## Phase 17 solver baseline (historical measurement)

The Phase 17 fixed B/C workloads now converge at the original 1e-8 tolerance,
including C lateral. The bounded 12-design smoke had zero solver failures but no
verified winner: the lightest promoted candidate narrowly missed the existing 2%
mesh gate. No full campaign has been executed. See
[AUTODESIGN_DGX_READINESS.md](AUTODESIGN_DGX_READINESS.md) for resource policy,
reproduction and measured limits. T4 remains an explicitly low-trust diagnostic;
beam cannot certify; current shell refinement/buckling and selected T10 gates are required. Numerical success does not imply model validity,
buckling safety, peak-stress convergence or an optimized engineering design.
