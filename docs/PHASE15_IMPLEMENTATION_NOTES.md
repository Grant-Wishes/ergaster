# Phase 15 implementation notes

Work starts from main a1e70ea6369e04a0879406ecb025d1907325066f, clean.
The inspected baseline supports LAB 10 projects and Engineering API v2 only.
The runtime GPU is NVIDIA GB10, driver 580.178.04. No toolkit installation,
Mac transfer, protected-directory modification or external solver is planned.

Architecture, debt, Phase13/14 reports, CFD/3D/network/coupling, verification,
compute/CUDA and model-card contracts were reviewed. Remaining compact functions
will be expanded only where their equations or ownership change. No general
cleanup is required before adding advanced fluids.

Implementation sequence:

1. SST-2003m constitutive closure, transported k/omega, wall distance and wall
   diagnostics; integrate variable turbulent stress and heat transport through
   narrow CPU predictor/scalar hooks. Preserve the existing laminar arithmetic.
2. Independent conservative ideal-gas finite-volume runtime with limited
   reconstruction and acoustic-wave timestep control, sharing study/grid/result
   contracts rather than the incompressible projection equations.
3. Conservative wall heat/traction extraction, semantic thermal/FEM transfer,
   interface evidence. Reverse spatial exchange requires a separate validated mapping and is not implemented in this phase.
4. Current-format/UI/API/verification integration, quantitative canonical
   validation, failure tests, profiling and measured CUDA decisions.
5. Full current CPU/CUDA regression and final report. No completion claim before
   the required gates and acceptance evidence exist.

SST equation reference: Menter, Kuntz and Langtry (2003), with the corrected
production term and variant naming documented by the Turbulence Modeling Resource:
https://tmbwg.github.io/turbmodels/sst.html . Compressible SST will be rejected
unless separately implemented and validated. Numerical convergence and model
validity remain distinct.
