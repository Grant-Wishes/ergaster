# Cross-platform golden arm

`arm.lab/manifest` is a real Linux-written current v9 project derived from the normal
`examples/controlled-arm.labscript`, with the arm named `Bras μ — 工程`. It owns
parametric profiles/extrusions, material assignments, automatic rigid-body mass,
colliders, a revolute joint/limits, battery, switched driver, DC motor, encoder,
functional PI controller and electrical/coupling settings. No external asset or
host path is authoritative. No model credentials or AI provider is required.

`expected.json` specifies the experiment setup and recorded Linux ARM64 scalar
statistics. 200 mechanics steps (0.1 s), stride 10, 21 samples, 130 channels.
Select channels by stable source ID and semantic kind, not array position.
Compare each min/max/final/peak/RMS with relative tolerance **0.002** and absolute
**1e-5** in the channel's SI unit. `math.isclose` uses the larger bound, not their
sum. This is an initial compiler/OS regression envelope for a short switched
system, not engineering accuracy certification. Review any failure; never
regenerate the baseline on Mac merely to obtain a pass. Longer contact-driven
trajectories are not expected to be bit-identical across compilers.

`python3 tests/test_portable_golden.py [labctl]` copies into ignored build state,
checks deterministic manifest save, exercises public API discovery/inspection/
draft/edit/experiment/commit, stores a run, and independently decodes the LE
binary64 series using Python `struct`. Scalar values must be finite and sampled
time exact within 1e-12 s. The golden project itself stays read-only.

To deliberately refresh on the reference Linux host after a reviewed model
change, run the script with `--record`, inspect differences and update model/API
versions as required. This phase does not change numerical model versions.
The five fixed API requests and 126-tool schema digest from Phase 5 remain in
`tests/fixtures/agent`; this fixture adds the stateful engineering workflow.
