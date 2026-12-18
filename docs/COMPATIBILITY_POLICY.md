# Compatibility policy

Ergaster is pre-release and forward-only. Phase 13 intentionally reset the
compatibility baseline: pre-Phase13 internal project files and historical result
archives are unsupported. There is no migration chain or compatibility adapter.
Git history preserves earlier implementations, not a runtime obligation to load
their files. Compatibility guarantees begin only at a future explicitly declared
release milestone.

## Ergaster v0.1 naming

The app and macOS bundle are named Ergaster. The executable remains `lab`, the CLI
is `labctl`, and projects and scripts still use `.lab` and `.labscript`. Keeping the
`lab_` functions, `Lab` types, source filenames and `include/lab/` avoids breaking
existing integrations. The bundle and state identifier (`LAB_PRODUCT_ID`) stays
`org.laboratory.development` so existing settings and projects remain discoverable.
The default socket filename `laboratory.sock` and the notes file signature also
stay unchanged. Existing MCP client aliases can still be used.

## Current contracts

- Project manifest: `LAB 20`, with complete current records (Phase 25A: `shell_layers` of the nonlinear study; the times of the task journal). Nonlinear result payload `LABNL005`; numerical evidence `LABVER09`.
- Engineering API: version 2 only. Discover names and schemas from `tools.list`.
- Experiment metadata: `LAB_EXPERIMENT 6`; time-series payload `LABTS001`.
- Structural and CFD fields: `LABFEM03` / `LABCFD03`, with current project
  snapshots and mandatory `LABCMP01` execution provenance.
- Spatial thermal fields and numerical evidence retain their current explicit
  encodings. Their project snapshots must use the current project format.

Unsupported projects/results return `PROJECT_FORMAT_UNSUPPORTED` /
`RESULT_FORMAT_UNSUPPORTED`; malformed current payloads remain errors. Old cache
identities invalidate and regenerate; caches are never migrated. Tool aliases
removed in API v2 return `NOT_FOUND`, and API v1 returns `UNSUPPORTED_VERSION`.

A stable file format number and a solver/model version mean different things.
Model versions continue to identify numerical semantics; the compatibility reset
does not change physics, loosen tolerances, or certify numerical accuracy.

Phase 18 supports project format 12 only. Earlier development formats are obsolete.
Engineering API remains v2; current nonlinear result payloads have no legacy reader.

Advanced CFD definitions record flow model, SST initialization/floors/Pr_t, ideal-gas EOS/CFL and semantic fluid interfaces. CFD result 3 includes k/omega/eddy viscosity/distance or conserved gas fields and model diagnostics. Structural publication format 7 and thermal LABHTF03 require a current checksummed `LABXFR01` transfer-provenance sidecar, including an explicit empty record when no fluid source exists. There are no migration readers.
