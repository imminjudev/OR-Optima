from __future__ import annotations

import argparse
import fcntl
import json
import math
import os
import signal
import subprocess
import sys

from datetime import datetime, timezone
from pathlib import Path

from generate_datasets import (
    HERE,
    ROOT,
    file_hash,
    read_json,
    require,
    verify_run,
    write_json,
)

from run_scalability import BUDGETS


STAGES = (
    "datasets",
    "benchmark",
    "robustness",
    "dynamic",
    "scalability",
    "analysis",
    "scalability-analysis",
)


def now():
    return datetime.now(timezone.utc).isoformat()


def plan_counts(design, profile, cpp_only=False):

    p = design["profiles"][profile]

    b, r, d = (
        design[k]
        for k in (
            "benchmark",
            "robustness",
            "dynamic",
        )
    )

    scales = [
        s for s in design["scales"]
        if s["name"] in p["scales"]
    ]

    cases = (
        len(scales)
        * len(p["datasetSeeds"])
        * len(p["emergencyPercentages"])
    )

    seeds = len(p["solverSeeds"])

    exact = 0 if cpp_only else (
        sum(
            s["surgeries"] <= b["exactMaxSurgeries"]
            for s in scales
        )
        * len(
            set(p["datasetSeeds"])
            & set(b["exactDatasetSeeds"])
        )
        * len(p["emergencyPercentages"])
    )

    robust_groups = (
        cases
        * seeds
        * len(r["cvLevels"])
    )

    dynamic_groups = cases * seeds

    counts = {
        "datasets": cases,

        "benchmark": cases * (4 + 3 * seeds) + exact,

        "exactRuns": exact,

        "robustnessGroups": robust_groups,

        "robustness": robust_groups * (
            1 + len(r["trainingScenarioSeeds"])
        ),

        "robustnessPairs": robust_groups * len(
            r["trainingScenarioSeeds"]
        ),

        "dynamicGroups": dynamic_groups,

        "dynamic": dynamic_groups * (
            1 + len(d["delayMinutes"])
        ) * len(d["stabilityWeights"]),

        "scalability": cases * (
            1 + 3 * seeds * len(BUDGETS[profile])
        ),
    }

    counts["plannedOptimizationRuns"] = sum(
        counts[k]
        for k in (
            "benchmark",
            "robustness",
            "dynamic",
            "scalability",
        )
    )

    counts["additionalBaselineRuns"] = dynamic_groups

    counts["evaluationSimulations"] = counts[
        "robustness"
    ]

    counts["monteCarloTrials"] = (
        counts["robustness"]
        * r["evaluationTrials"]
    )

    return counts


def layout(root, profile, cpp_only):

    suffix = profile + (
        "-cpp" if cpp_only else ""
    )

    return {
        "datasets": root / profile,

        "benchmark": (
            root / "benchmarks" / suffix
        ),

        "robustness": (
            root / "robustness" / profile
        ),

        "dynamic": (
            root / "dynamic" / profile
        ),

        "scalability": (
            root / "scalability" / profile
        ),

        "analysis": (
            root / "analysis" / suffix
        ),

        "scalability-analysis": (
            root / "scalability"
            / profile / "analysis"
        ),

        "state": root / "pipeline" / suffix,
    }


def commands(paths, profile, build, cpp_only, timeout):

    def script(name, *args):
        return [
            sys.executable,
            "-u",
            str(HERE / name),
            *map(str, args),
        ]

    common = [
        "--profile", profile,
        "--datasets", paths["datasets"],
        "--build-dir", build,
        "--job-timeout", timeout,
    ]

    return {
        "datasets": script(
            "generate_datasets.py",
            "generate",
            "--profile", profile,
            "--generator", build / "oroptima_generate",
            "--output", paths["datasets"],
        ),

        "benchmark": script(
            "run_benchmark.py",
            *common,
            "--output", paths["benchmark"],
            *(["--cpp-only"] if cpp_only else []),
        ),

        "robustness": script(
            "run_robustness.py",
            *common,
            "--output", paths["robustness"],
        ),

        "dynamic": script(
            "run_dynamic.py",
            *common,
            "--output", paths["dynamic"],
        ),

        "scalability": script(
            "run_scalability.py",
            *common,
            "--output", paths["scalability"],
        ),

        "analysis": script(
            "analyze_results.py",
            "--profile", profile,
            "--datasets", paths["datasets"],
            "--benchmark-dir", paths["benchmark"],
            "--robustness-dir", paths["robustness"],
            "--dynamic-dir", paths["dynamic"],
            "--output", paths["analysis"],
        ),

        "scalability-analysis": script(
            "run_scalability.py",
            *common,
            "--analyze",
            "--output", paths["scalability"],
            "--robustness-dir", paths["robustness"],
        ),
    }


def run_child(command):

    print(
        "[COMMAND]",
        subprocess.list2cmdline(command),
        flush=True,
    )

    process = subprocess.Popen(
        command,
        cwd=ROOT,
        start_new_session=True,
    )

    def send(sig):
        try:
            os.killpg(process.pid, sig)
        except ProcessLookupError:
            pass

    try:
        rc = process.wait()

    except KeyboardInterrupt:

        print(
            "\n[STOP] Requesting graceful child shutdown...",
            flush=True,
        )

        send(signal.SIGINT)

        try:
            process.wait(timeout=120)

        except (
            subprocess.TimeoutExpired,
            KeyboardInterrupt,
        ):
            send(signal.SIGKILL)
            process.wait()

        raise

    if rc in (130, -signal.SIGINT):
        raise KeyboardInterrupt

    require(
        rc == 0,
        f"Child process failed: exit={rc}",
    )


def verify_summary(stage, summary, plan):

    counts = summary["statusCounts"]

    require(
        all(
            type(v) is int and v >= 0
            for v in counts.values()
        ),
        "Invalid status counts",
    )

    require(
        counts.get("ERROR", 0) == 0,
        f"{stage}: execution errors exist",
    )

    if stage in ("benchmark", "scalability"):

        n = plan[stage]

        allowed = (
            {"OK", "NO_SOLUTION"}
            if stage == "benchmark"
            else {"OK"}
        )

        require(
            set(counts) <= allowed
            and sum(counts.values()) == n
            and summary["planned"] == summary["finished"] == n
            and summary["pending"] == 0,
            f"{stage}: incomplete result",
        )

        require(
            not summary["referenceConflictCases"],
            "Exact-model reference conflict",
        )

        if stage == "benchmark":

            require(
                counts.get("NO_SOLUTION", 0)
                <= plan["exactRuns"],
                "Unexpected number of no-solution results",
            )

    elif stage == "robustness":

        n = plan["robustnessGroups"]

        require(
            summary["plannedGroups"]
            == summary["finishedGroups"] == n

            and summary["pendingGroups"] == 0

            and counts.get("OK", 0) == n

            and sum(counts.values()) == n

            and summary["algorithmRuns"]
            == plan["robustness"]

            and summary["pairedComparisons"]
            == plan["robustnessPairs"],

            "Incomplete robustness experiment",
        )

    elif stage == "dynamic":

        g = plan["dynamicGroups"]
        n = plan["dynamic"]

        require(
            summary["plannedGroups"]
            == summary["finishedGroups"] == g

            and summary["pendingGroups"] == 0

            and summary["plannedRuns"]
            == summary["recordedRuns"] == n

            and set(counts) <= {"OK", "SKIPPED"}

            and sum(counts.values()) == n,

            "Incomplete dynamic experiment",
        )

    else:
        raise ValueError(
            f"Unknown experiment: {stage}"
        )


def verify_hashes(hashes, base=None, required=()):

    require(
        isinstance(hashes, dict) and hashes,
        "Missing hash manifest",
    )

    require(
        set(map(str, required)) <= set(hashes),
        "Missing required file hash",
    )

    for name, digest in hashes.items():

        if base is None:

            path = Path(name)

            require(
                path.is_absolute(),
                "Expected absolute input path",
            )

        else:

            path = (base / name).resolve()

            require(
                path.is_relative_to(base.resolve()),
                "Output path outside directory",
            )

        require(
            path.is_file()
            and file_hash(path) == digest,

            f"Hash mismatch: {path}",
        )


def verify_analysis(stage, paths, profile):

    directory = paths[stage]

    if stage == "analysis":

        m = read_json(
            directory / "analysis_manifest.json"
        )

        require(
            m["profile"] == profile
            and m["allowPartial"] is False,

            "Invalid analysis profile",
        )

        require(
            m["exactConflicts"] == 0,
            "Exact-model reference conflict",
        )

        required = [
            paths["datasets"] / "manifest.json",

            paths["benchmark"] / "benchmark.csv",

            paths["robustness"] / "robustness_pairs.csv",

            paths["dynamic"] / "dynamic_runs.csv",
        ]

        verify_hashes(
            m["inputs"],
            required=[
                p.resolve()
                for p in required
            ],
        )

        verify_hashes(
            m["outputHashes"],
            directory,
            required=[
                "coverage.csv",
                "benchmark_summary.csv",
                "optimality_summary.csv",
                "robustness_by_cv.csv",
                "dynamic_by_scenario.csv",
                "paired_sign_tests.csv",
            ],
        )

    else:

        m = read_json(
            directory / "manifest.json"
        )

        require(
            m["profile"] == profile,
            "Invalid scalability analysis profile",
        )

        require(
            m["sweepConfigSha256"]
            == file_hash(
                paths["scalability"] / "config.json"
            )

            and m["sweepCsvSha256"]
            == file_hash(
                paths["scalability"] / "benchmark.csv"
            ),

            "Scalability analysis input changed",
        )

        verify_hashes(
            m["robustnessInputs"],
            required=[
                (
                    paths["robustness"]
                    / "robustness_runs.csv"
                ).resolve()
            ],
        )

        verify_hashes(
            m["outputHashes"],
            directory,
            required=[
                "scalability_summary.csv",
                "convergence_summary.csv",
                "recommendations.csv",
                "robustness_overhead_summary.csv",
            ],
        )

    return {
        "output": str(directory),
        "verified": True,
    }


def run_stage(stage, paths, cmd, profile, plan):

    target = paths[stage]

    if stage == "datasets":

        if not target.exists():
            run_child(cmd)

        count = verify_run(target)

        require(
            read_json(target / "manifest.json")["profile"]
            == profile

            and count == plan["datasets"],

            "Dataset profile or count mismatch",
        )

        return {
            "datasets": count,

            "manifestSha256": file_hash(
                target / "manifest.json"
            ),
        }

    if stage in ("analysis", "scalability-analysis"):

        if not target.exists():
            run_child(cmd)

        return verify_analysis(
            stage,
            paths,
            profile,
        )

    # Existing experiment runners validate their
    # configuration and resume completed jobs.

    run_child(cmd)

    summary = read_json(
        target / "summary.json"
    )

    verify_summary(
        stage,
        summary,
        plan,
    )

    return summary


def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima complete Phase 16 pipeline"
    )

    parser.add_argument(
        "--profile",
        choices=["pilot", "full"],
        default="full",
    )

    parser.add_argument(
        "--root",
        type=Path,
        default=ROOT / "data/results/phase16",
    )

    parser.add_argument(
        "--build-dir",
        type=Path,
        default=ROOT / "engine/build-release",
    )

    parser.add_argument(
        "--through",
        choices=STAGES,
        default=STAGES[-1],
    )

    parser.add_argument(
        "--job-timeout",
        type=float,
        default=900,
    )

    parser.add_argument(
        "--cpp-only",
        action="store_true",
    )

    parser.add_argument(
        "--plan",
        action="store_true",
    )

    args = parser.parse_args()

    try:

        require(
            math.isfinite(args.job_timeout)
            and args.job_timeout > 0,

            "Invalid timeout",
        )

        paths = layout(
            args.root.resolve(),
            args.profile,
            args.cpp_only,
        )

        source = paths["datasets"]

        design_path = (
            source / "design_snapshot.json"
            if source.exists()
            else HERE / "design.json"
        )

        design = read_json(design_path)

        plan = plan_counts(
            design,
            args.profile,
            args.cpp_only,
        )

        stages = STAGES[
            :STAGES.index(args.through) + 1
        ]

        print(
            json.dumps(
                {
                    "profile": args.profile,
                    "cppOnly": args.cpp_only,
                    "through": args.through,
                    "plan": plan,
                },
                indent=2,
            ),
            flush=True,
        )

        if args.plan:
            return 0

        cmd = commands(
            paths,
            args.profile,
            args.build_dir.resolve(),
            args.cpp_only,
            args.job_timeout,
        )

        state_dir = paths["state"]

        state_dir.mkdir(
            parents=True,
            exist_ok=True,
        )

        lock_path = (
            state_dir.parent
            / f".{args.profile}.lock"
        )

        with lock_path.open("a") as lock:

            fcntl.flock(
                lock,
                fcntl.LOCK_EX | fcntl.LOCK_NB,
            )

            state = {
                "profile": args.profile,
                "cppOnly": args.cpp_only,
                "plan": plan,
                "requestedThrough": args.through,
                "startedAt": now(),

                "stages": {
                    s: {"status": "PENDING"}
                    for s in STAGES
                },
            }

            state_path = (
                state_dir / "state.json"
            )

            def save():

                temp_path = state_path.with_suffix(
                    ".tmp"
                )

                write_json(
                    temp_path,
                    state,
                )

                temp_path.replace(state_path)

            save()

            for i, stage in enumerate(
                stages,
                start=1,
            ):

                print(
                    f"\n[STAGE {i}/{len(stages)}] {stage}",
                    flush=True,
                )

                entry = {
                    "status": "RUNNING",
                    "startedAt": now(),
                }

                state["stages"][stage] = entry

                save()

                try:

                    result = run_stage(
                        stage,
                        paths,
                        cmd[stage],
                        args.profile,
                        plan,
                    )

                    entry.update(
                        status="COMPLETED",
                        result=result,
                    )

                except KeyboardInterrupt:

                    entry.update(
                        status="INTERRUPTED",
                        finishedAt=now(),
                    )

                    save()

                    print(
                        "[INTERRUPTED] "
                        "Resume with the same command. "
                        f"State: {state_path}"
                    )

                    return 130

                except (
                    OSError,
                    ValueError,
                    KeyError,
                    TypeError,
                    RuntimeError,
                    subprocess.SubprocessError,
                ) as error:

                    entry.update(
                        status="FAILED",
                        error=str(error),
                        finishedAt=now(),
                    )

                    save()

                    print(
                        f"[FAIL] {stage}: {error}",
                        file=sys.stderr,
                    )

                    return 1

                entry["finishedAt"] = now()

                save()

            print(
                "[SUCCESS] "
                f"Completed through {args.through}: "
                f"{state_path}"
            )

            return 0

    except KeyboardInterrupt:
        return 130

    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        RuntimeError,
    ) as error:

        print(
            f"[FAIL] {error}",
            file=sys.stderr,
        )

        return 1


if __name__ == "__main__":
    raise SystemExit(main())