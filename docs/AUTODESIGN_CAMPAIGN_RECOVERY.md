# AutoDesign campaign recovery: interruption, resume, resources

A full campaign takes hours. It is interrupted by the user (`Ctrl-C`, `kill`), by a power cut or by `kill -9`. Phase 21 makes that a non-event: **rerun the same command in the same
`--out` directory and the campaign continues; nothing that completed is paid for twice, nothing is committed twice, every identity is the same.**

    python3 tools/autodesign/autodesign.py run --profile bounded --budget 3600 --out tmp/campaign     # first run
    ^C   (or kill -9)
    python3 tools/autodesign/autodesign.py run --profile bounded --budget 3600 --out tmp/campaign     # resumes

Implementation: `tools/autodesign/store.py` (persistence), `campaign.py` (stages, manifest), `autodesign.py` (signals). Tests: `tests/test_autodesign_campaign.py` (offline),
`tests/test_autodesign_driver.py` (the real driver on the real API, interrupted and resumed), `tests/test_autodesign_pool.py` (worker crash, recycling, slots).

## What is persisted, and where

| State | File | Granularity | Written |
| --- | --- | --- | --- |
| stage results | `ladder.json`, `calibration.json`, `search-<family>[-robust].json`, `verify-<family>[-robust].json`, `trap.json`, `audit.json`, `robust.json`, `commit.json` | one file per stage and family | at the end of the stage (atomically) |
| candidate archive | `archive.json` | one record per **stable candidate id**, with the evidence class, the level, the reason, the stage history; the certified and exploratory fronts | after every search round, every batch of certifications, at close |
| finite-element evaluations | `ledger.jsonl` | one line per evaluation (design, level, mode, metrics) | appended per evaluation; successful records are replayed as a cache |
| evidence studies | `studies/<key>.json` | **one per verification study** (displacement, stress, band, peak, energy, modal, buckling vertical/lateral) | when the study finishes |
| certification records | `certs/<id>-<limits>-<mode>-<code>.json` | one per candidate and limit set; only definitive outcomes (GLOBAL_PASS, INFEASIBLE, UNVERIFIED) | when the chain finishes |
| manifest | `campaign.json` | seed, settings, code fingerprint, **every invocation** (pid, times, status: `completed`, `interrupted`, `failed`, `killed`), every stage (status, seconds) | at every stage boundary |
| event journal | `journal.jsonl` | append-only, flushed per line: stage start/end, certification start/end/reuse, cost skips, selective T10 | continuously |
| search position | none needed | NSGA-II is a deterministic function of `(seed, family, tag)`; an interrupted search regenerates the same designs and replays their evaluations from the ledger | – |
| scheduling queue | derived | the pending queue of a verification round is the ordered list of F3-feasible promoted designs minus the candidates with a certification record | – |

**Atomic writes.** Every JSON file is written to a temporary file in the same directory, `fsync`ed and `os.replace`d (`store.atomic_json`). A reader sees the previous file or the new one,
never a prefix. A file that does not parse (written by something that was not atomic, damaged by hand) is renamed `*.corrupt` and read as missing: the stage recomputes, the evidence is kept.
A final journal line cut by a kill is ignored on read.

## What a restart does

1. **Directory ownership.** `campaign.json` records the pid of each invocation. A second campaign on a directory whose last invocation is a *live* process refuses to start
   (`campaign directory ... is in use by process N`) and touches nothing. An invocation recorded as `running` whose process is dead was killed: it is marked `killed`, and the
   `labctl serve` hosts it left behind (found by their command line under the directory) are killed. `autodesign.py report` is read-only: it never claims the directory.
2. **Stages** whose result file exists are skipped. The others run again from their own beginning, but:
3. **Evaluations** are served from the ledger (a search replays in seconds: 544 evaluations are cache hits), **studies** from `studies/` and **certifications** from `certs/`.
   An interruption therefore costs at most the studies that were *running*. The study cache key contains the code fingerprint of the `labctl` binary, the backend, the design
   (as the CAD expression text), the metric, the load case, the refinement ladder and the region: a rebuilt solver is a different experiment and the cache does not answer for it.
4. **Censored evidence is not repeated for the same budget.** A study that ended `TIMEOUT` is stored with the budget it was censored at. The same or a smaller budget returns the stored
   `TIMEOUT` (running it again would only repeat the censoring); a larger budget (e.g. after `--budget-scale`) runs it again. A solver failure is **not** cached: it may be
   transient, and a failure is never replayed as evidence.
5. **No duplicate commit.** `commit.json` exists after a commit; the final project is `final/<candidate-id>-<label>.lab` (a deterministic name), recreated from the baseline if the commit
   itself was interrupted. The baseline project is never opened for writing (see the digest check in `AUTODESIGN_CERTIFICATION_POLICY.md`).
6. **Stable identities.** `candidate_id = <family>-<sha1 of the design as CAD text>[:8]`: the same design is the same candidate in a resumed run, a replay, a report and an audit.
   Working directories, evidence files and archive records are named by it, not by a loop index.

## Signals

`SIGINT` and `SIGTERM` set `interrupted`, raise `KeyboardInterrupt` in the main thread, kill the hosts of this process (an interrupted campaign must neither wait for nor leave running
solves), flush the archive and the manifest and exit with status 130. `SIGKILL` cannot be handled: the guarantees above (atomic files, per-study cache, orphan reaping at restart)
are what survive it.

## Resources

* **Host pool.** A `labctl` host admits 8 sessions of 8 experiments and one writer per project directory. The evaluation farm gives every worker its own project copy, restarts a
  worker transparently when its allowance is used up or its process dies, and retries the task. `tests/test_autodesign_pool.py` runs 60 shell evaluations on 3 workers (19 sessions,
  6 host starts), kills one `labctl` with `SIGKILL` while the batch runs (all 60 results still arrive, no failure), cuts a buckling ladder by its cooperative deadline (`TIMEOUT`, host
  survives, next study runs), and checks after `close()` that no `labctl serve` of the directory is alive.
* **GPU slots.** `sched.SlotTracker` is the device-slot semaphore with measurements: maximum slots held at once (never above the limit), wait time, hold time, utilisation.
  The campaign summary reports them.
* **Private project copies.** Every host that can run while another certification of the same family is active works on its own copy (`certification.private_project`): the
  evidence studies, the T10 comparison, the region report and the beam advisory. The Phase 19/20 writer-lock collisions on the base project cannot recur.
* **Deadline.** `--budget SECONDS` is a wall-clock budget for the evidence studies: a study that cannot finish inside what remains is not started
  (`CAMPAIGN_TIME_BUDGET`), and one that is running is cut by its cooperative deadline. Both end `TIMEOUT` (censored), never infeasible.

## Verified by

| Property | Test |
| --- | --- |
| a write that dies leaves the previous file; a corrupt file is quarantined | `test_atomic_write_leaves_the_old_file_when_the_write_dies` |
| completed studies reused, censored ones only for a not larger budget, failures never | `test_study_cache_reuses_completed_studies_and_respects_the_budget_of_censored_ones`, `test_certify_reuses_completed_studies_and_never_repeats_a_censored_one` |
| a journal line cut by a kill | `test_journal_survives_a_line_cut_by_a_kill` |
| directory ownership, killed owner recognised, read-only report | `test_a_campaign_directory_has_one_owner_and_a_killed_owner_is_recognised` |
| the finished campaign restarts for free: no study, no evaluation, no second commit, same records | `tests/test_autodesign_driver.py` |
| interruption in the middle of the evidence chain, resume: the studies that finished are not repeated | `tests/test_autodesign_driver.py` |
| worker crash, session recycling, cancellation, slot limit, no process left | `tests/test_autodesign_pool.py` |
| the bounded campaign interrupted by `kill -9` in the verification stage and resumed | `docs/PHASE21_AUTODESIGN_CAMPAIGN_HARDENING_REPORT.md` |
