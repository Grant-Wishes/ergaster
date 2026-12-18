# Remaining architectural debt

## Before advanced physical fidelity

1. Several numerical/UI files still compress long functions onto single lines.
   Expand locally when changing mathematics or ownership; avoid a repository-wide
   formatting rewrite. Agent dispatch remains the largest lexical function.
2. Domain-specific solves still own substantial setup/error handling. Further
   extraction should follow real reuse and failure tests, especially thermal FEM
   and CFD coupling; do not introduce a universal solver framework.

## Before public release

1. Result publication can leave incomplete unpublished directories after I/O
   failure. They are rejected, but a bounded cleanup/recovery policy is needed.
2. `core.h` includes typed domain definitions for the Command union. Separating the
   command contract from lightweight read views could reduce rebuild coupling.
3. Validation executables share some ignored output paths. The supported matrix
   runs modes sequentially; isolated per-test temporary roots would enable safe
   broad parallel execution.

## Acceptable tradeoffs

- Project snapshots provide simple atomic undo/drafts at bounded memory cost.
- Dense small MNA and sparse large MNA coexist; 2D/3D CFD retain distinct layouts.
- CUDA execution is optional; symbolic FEM assembly and small/branch-heavy domains
  remain CPU. More generic abstractions are not justified by current workloads.
- Pre-release formats are forward-only. Historical readers are intentionally absent.
