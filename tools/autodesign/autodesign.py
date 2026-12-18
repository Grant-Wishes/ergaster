#!/usr/bin/env python3
"""AutoDesign: evidence-gated multi-fidelity design campaign over the Ergaster Engineering API.

    python3 tools/autodesign/autodesign.py run --out build/autodesign/campaign                   # the full campaign (hours)
    python3 tools/autodesign/autodesign.py run --profile bounded --budget 3600 --out tmp/c       # the Phase 21 integration profile: every stage, small numbers
    python3 tools/autodesign/autodesign.py run --out tmp/c                                       # rerun the same command after an interruption: it resumes
    python3 tools/autodesign/autodesign.py run --stages ladder,calibrate --families box
    python3 tools/autodesign/autodesign.py report --out tmp/c                                    # summary.json and the HTML report of a campaign directory

Everything is driven through `labctl serve` hosts (JSON-RPC, sessions, drafts); no project file is touched except through Command Core commits.
SIGINT / SIGTERM stop the campaign cleanly (hosts killed, state flushed); SIGKILL is survived too: completed studies are cached, stale hosts are reaped on restart.
"""
import argparse
import json
import signal
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import problem as P                       # noqa: E402
from campaign import Campaign, Settings   # noqa: E402
from store import atomic_json             # noqa: E402

ALL_STAGES = ["ladder", "calibrate", "search", "verify", "audit", "trap", "robust", "commit"]
OPTIONAL_STAGES = ["fixtures"]       # the Phase 20 regression candidates through the campaign certification path: run explicitly, e.g. --stages fixtures


def parse_k(text):
    return dict(item.split("=") for item in text.split(",")) if text else {}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    run = sub.add_parser("run", help="run campaign stages (resumes an interrupted campaign in the same --out)")
    run.add_argument("--out", default="build/autodesign/campaign")
    run.add_argument("--exe", default="build/release/labctl")
    run.add_argument("--compute", choices=("auto", "cpu", "cuda"), default="auto")
    run.add_argument("--gpu-concurrency", type=int, choices=(1, 2, 4), default=None, help="concurrent device-heavy solves (default 4; 2 in the bounded profile)")
    run.add_argument("--solve-timeout", type=float, default=180, help="hard per-solve safety timeout of the evaluation farm; evidence studies follow budget.py")
    run.add_argument("--workers", type=int, default=8)
    run.add_argument("--profile", choices=("full", "bounded"), default="full")
    run.add_argument("--budget", type=float, default=None, help="campaign wall-clock budget in seconds: studies are not started that cannot finish inside it")
    run.add_argument("--stages", default=",".join(ALL_STAGES))
    run.add_argument("--families", default=",".join(P.FAMILIES))
    run.add_argument("--pop", type=int, default=None)
    run.add_argument("--gens", type=int, default=None)
    run.add_argument("--promote", type=int, default=None, help="front designs re-solved on the refined mesh")
    run.add_argument("--refine-pop", type=int, default=None)
    run.add_argument("--refine-gens", type=int, default=None)
    run.add_argument("--verify-k", default=None, help="candidates certified per round and family, e.g. box=1,ibeam=2,channel=2")
    run.add_argument("--dominance", choices=("certified", "off"), default=None)
    run.add_argument("--family-floor", type=int, default=None, help="verification rounds every family gets before a cost skip may apply")
    run.add_argument("--budget-scale", type=float, default=None, help="scales every tier of budget.py (tests, slow hosts)")
    run.add_argument("--bands", default=None, help="F2 calibration evidence file")
    run.add_argument("--seed", type=int, default=20261015)
    rep = sub.add_parser("report", help="write summary.json and the HTML report of a campaign directory")
    rep.add_argument("--out", required=True)
    rep.add_argument("--exe", default="build/release/labctl")
    args = ap.parse_args()

    if args.cmd == "report":
        import report
        campaign = Campaign(args.out, args.exe, workers=1, readonly=True)
        try:
            atomic_json(Path(args.out) / "summary.json", campaign.summarize())
            report.build(args.out)
        finally:
            campaign.close("report")
        return

    settings = Settings.bounded() if args.profile == "bounded" else Settings()
    for name, value in (("pop", args.pop), ("gens", args.gens), ("promote", args.promote), ("refine_pop", args.refine_pop), ("refine_gens", args.refine_gens),
                        ("dominance", args.dominance), ("family_floor", args.family_floor), ("budget_scale", args.budget_scale), ("bands", args.bands)):
        if value is not None:
            setattr(settings, name, value)
    if args.verify_k:
        settings.verify_k = {**settings.verify_k, **{k: int(v) for k, v in parse_k(args.verify_k).items()}}
    gpu = args.gpu_concurrency or (2 if args.profile == "bounded" else 4)
    campaign = Campaign(args.out, args.exe, workers=args.workers, seed=args.seed, compute=args.compute, gpu_concurrency=gpu, solve_timeout=args.solve_timeout,
                        settings=settings, wall_budget_s=args.budget, log=lambda s: print(s, flush=True))

    def stop(signum, frame):
        campaign.interrupted = True
        campaign.log(f"signal {signum}: stopping (state is flushed; rerun the same command to resume)")
        raise KeyboardInterrupt

    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    families = args.families.split(",")
    stages = args.stages.split(",")
    status = None
    try:
        if "ladder" in stages:
            with campaign.stage("ladder"):
                campaign.stage_ladder()
        if "calibrate" in stages:
            with campaign.stage("calibrate"):
                campaign.stage_calibrate()
        if "search" in stages:
            for key in families:
                campaign.stage_search(key)
        for name in ("verify", "audit", "trap", "robust", "commit", "fixtures"):
            if name in stages:
                getattr(campaign, f"stage_{name}")(families)
        summary = campaign.summarize()
        atomic_json(Path(args.out) / "summary.json", summary)
        try:
            import report
            report.build(args.out)
        except Exception as err:       # the report is a view; its failure never invalidates the campaign
            campaign.log(f"report not written: {err!r}")
    except KeyboardInterrupt:
        status = "interrupted"
        campaign.interrupted = True
        print("interrupted", flush=True)
        campaign.close(status)
        sys.exit(130)
    except BaseException:
        status = "failed"
        raise
    finally:
        if status != "interrupted":
            campaign.close(status)


if __name__ == "__main__":
    main()
