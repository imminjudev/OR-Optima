from __future__ import annotations

import argparse
import csv
import fcntl
import importlib.metadata
import json
import math
import platform
import subprocess
import sys
import tempfile

from collections import Counter
from pathlib import Path
from time import perf_counter

from generate_datasets import (
    HERE,
    ROOT,
    file_hash,
    git_info,
    read_json,
    require,
    verify_run,
    write_json,
)


RULES = {"fifo", "spt", "priority", "greedy"}

SEARCH = {"sa", "ga", "ga-ls"}

FIXED_SEED = 42


METRICS = {
    "assigned": "assignedSurgeries",
    "unassigned": "unassignedSurgeries",
    "unassigned_emergency": "unassignedEmergency",
    "completion_pct": "completionPercent",
    "utilization_pct": "utilizationPercent",
    "idle_min": "idleMinutes",
    "overtime_resource_min": "totalOvertimeMinutes",
    "elective_wait_min": "electiveWaitingMinutes",
    "emergency_wait_min": "emergencyWaitingMinutes",
}


RESULT_FIELDS = [
    "run_status",
    "solver_status",
    "verified",
    "proven_optimal",
    "objective",
    "best_bound",
    "candidate_evaluations",
    "elapsed_ms",
    "model_build_ms",
    "optimization_ms",
    "solver_wall_ms",
    "verify_wall_ms",
    *METRICS,
    "result_sha256",
    "error",
]


REFERENCE_FIELDS = [
    "cp_sat_status",
    "cp_sat_objective",
    "cp_sat_best_bound",
    "reference_conflict",
    "optimality_gap_pct",
    "lower_bound_gap_pct",
]


# ========================================
# 1. 실험 계획 생성
# ========================================

def build_plan(manifest, design, cpp_only=False):

    profile = design["profiles"][manifest["profile"]]

    benchmark = design["benchmark"]

    algorithms = benchmark["algorithms"]

    require(
        set(algorithms) == RULES | SEARCH | {"cp-sat"}
        and len(algorithms) == 8,
        "Invalid algorithm list"
    )

    seeds = profile["solverSeeds"]

    require(
        seeds and len(seeds) == len(set(seeds)),
        "Invalid solver seeds"
    )

    jobs = []

    for algorithm in algorithms:

        if cpp_only and algorithm == "cp-sat":
            continue

        for case in manifest["cases"]:

            exact = algorithm == "cp-sat"

            if exact and (
                case["surgeries"]
                > benchmark["exactMaxSurgeries"]

                or case["dataset_seed"]
                not in benchmark["exactDatasetSeeds"]
            ):
                continue

            for seed in seeds if algorithm in SEARCH else [FIXED_SEED]:

                jobs.append({
                    **case,

                    "job_id":
                        f"{case['case_id']}__{algorithm}__{seed}",

                    "algorithm": algorithm,

                    "solver_seed": seed,

                    "budget":
                        None if exact else profile["candidateBudget"],

                    "time_limit_s":
                        profile["exactTimeLimitSeconds"] if exact else None,

                    "workers":
                        benchmark["exactWorkers"] if exact else None,
                })

    require(
        jobs
        and len({j["job_id"] for j in jobs}) == len(jobs),
        "Empty or duplicate jobs"
    )

    return jobs


# ========================================
# 2. 외부 솔버 실행
# ========================================

def run_process(command, timeout, stage, name):

    started = perf_counter()

    with (
        (stage / f"{name}.stdout").open(
            "w", encoding="utf-8"
        ) as out,

        (stage / f"{name}.stderr").open(
            "w", encoding="utf-8"
        ) as err
    ):

        process = subprocess.run(
            command,
            stdout=out,
            stderr=err,
            text=True,
            timeout=timeout
        )

    elapsed = (
        perf_counter() - started
    ) * 1000

    return process.returncode, elapsed


def number(value):

    require(
        type(value) in (int, float)
        and math.isfinite(value)
        and value >= 0,
        f"Invalid numeric result: {value}"
    )

    return value


# ========================================
# 3. 솔버 결과 정규화
# ========================================

def normalize(job, raw, verified=None):

    exact = job["algorithm"] == "cp-sat"

    require(
        raw["schemaVersion"] == 1

        and raw["problemId"] == job["case_id"]

        and raw["algorithm"] == (
            "CP-SAT" if exact else job["algorithm"]
        )

        and raw["seed"] == job["solver_seed"],

        "Result identity mismatch"
    )

    status = raw["status"]

    row = {
        "run_status": "NO_SOLUTION",
        "solver_status": status,
        "verified": False,
        "proven_optimal": False,
        "elapsed_ms": number(raw["elapsedMs"]),
    }

    # ========================================
    # CP-SAT
    # ========================================

    if exact:

        require(
            raw["workers"] == job["workers"]

            and raw["timeLimitSeconds"]
                == job["time_limit_s"],

            "CP-SAT configuration mismatch"
        )

        row["model_build_ms"] = number(
            raw["modelBuildMs"]
        )

        row["optimization_ms"] = number(
            raw["totalOptimizationMs"]
        )

        if status in {"UNKNOWN", "INFEASIBLE"}:

            require(
                raw["objective"] is None
                and raw["schedule"] is None
                and raw["provenOptimal"] is False,

                "Unexpected solution"
            )

            return row

        require(
            status in {"FEASIBLE", "OPTIMAL"}
            and verified is not None,

            "CP-SAT result not verified"
        )

        require(
            verified["verified"] is True

            and verified["problem_id"] == job["case_id"]

            and verified["status"] == status

            and verified["proven_optimal"]
                == (status == "OPTIMAL")

            and raw["provenOptimal"]
                == (status == "OPTIMAL"),

            "CP-SAT verification mismatch"
        )

        require(
            abs(
                number(raw["objective"])
                - number(verified["objective"])
            ) <= 1e-6

            and abs(
                number(raw["bestBound"])
                - number(verified["best_bound"])
            ) <= 1e-6,

            "CP-SAT objective or bound mismatch"
        )

        row["best_bound"] = number(
            verified["best_bound"]
        )

        require(
            row["best_bound"] <= raw["objective"] + 1e-6,

            "Invalid lower bound"
        )

        if status == "OPTIMAL":

            require(
                abs(
                    row["best_bound"] - raw["objective"]
                ) <= 1e-6,

                "Optimal bound does not match objective"
            )

        metrics = {
            key: number(verified[key])
            for key in METRICS
        }

    # ========================================
    # C++ Solver
    # ========================================

    else:

        require(
            status == "FEASIBLE"

            and raw["verified"] is True

            and raw["budget"] == job["budget"],

            "Invalid C++ result"
        )

        row["candidate_evaluations"] = number(
            raw["candidateEvaluations"]
        )

        require(
            1 <= row["candidate_evaluations"]
                <= job["budget"],

            "Candidate budget exceeded"
        )

        row["optimization_ms"] = row["elapsed_ms"]

        metrics = {
            key: number(raw["metrics"][name])
            for key, name in METRICS.items()
        }

    # ========================================
    # 공통 지표 검증
    # ========================================

    require(
        metrics["assigned"] == raw["assigned"]

        and metrics["unassigned"] == raw["unassigned"]

        and metrics["assigned"] + metrics["unassigned"]
            == job["surgeries"]

        and metrics["unassigned_emergency"] <= min(
            metrics["unassigned"],
            job["emergency_count"]
        )

        and len(raw["schedule"]["entries"])
            == metrics["assigned"],

        "Surgery count mismatch"
    )

    return {
        **row,
        **metrics,

        "run_status": "OK",
        "verified": True,

        "proven_optimal":
            exact and status == "OPTIMAL",

        "objective": number(raw["objective"]),
    }


# ========================================
# 4. 개별 실험 실행 및 저장
# ========================================

def execute_job(
    job,
    source,
    jobs_dir,
    build,
    exact_dir,
    timeout
):

    final = jobs_dir / job["job_id"]

    problem = source / job["dataset_path"]

    exact = job["algorithm"] == "cp-sat"

    row = {**job}

    with tempfile.TemporaryDirectory(
        prefix=".work-",
        dir=jobs_dir
    ) as temp:

        stage = Path(temp) / "job"

        stage.mkdir()

        result = stage / "result.json"

        try:

            if exact:

                command = [
                    sys.executable,
                    str(exact_dir / "solve_main.py"),

                    str(problem),
                    str(result),

                    "--time-limit",
                    str(job["time_limit_s"]),

                    "--workers",
                    str(job["workers"]),

                    "--seed",
                    str(job["solver_seed"]),
                ]

            else:

                command = [
                    str(build / "oroptima_solve"),

                    str(problem),
                    job["algorithm"],
                    str(result),
                    str(job["budget"]),
                    str(job["solver_seed"]),
                ]

            write_json(
                stage / "command.json",
                command
            )

            code, row["solver_wall_ms"] = run_process(
                command,
                timeout,
                stage,
                "solver"
            )

            require(
                code in ({0, 2} if exact else {0}),

                f"Solver exit code {code}"
            )

            raw = read_json(result)

            verification = None

            if exact:

                require(
                    (
                        code == 0

                        and raw["status"] in {
                            "FEASIBLE",
                            "OPTIMAL"
                        }
                    )

                    or (
                        code == 2

                        and raw["status"] in {
                            "UNKNOWN",
                            "INFEASIBLE"
                        }
                    ),

                    "CP-SAT exit code/status mismatch"
                )

                if code == 0:

                    check = [
                        str(build / "oroptima_verify_exact"),
                        str(problem),
                        str(result),
                    ]

                    code, row["verify_wall_ms"] = run_process(
                        check,
                        timeout,
                        stage,
                        "verify"
                    )

                    require(
                        code == 0,

                        f"Exact verifier exit code {code}"
                    )

                    verification = read_json(
                        stage / "verify.stdout"
                    )

            row.update(
                normalize(
                    job,
                    raw,
                    verification
                )
            )

        except (
            OSError,
            ValueError,
            KeyError,
            TypeError,
            subprocess.SubprocessError
        ) as error:

            row.update(
                run_status="ERROR",
                verified=False,
                error=str(error)
            )

        if result.is_file():

            row["result_sha256"] = file_hash(result)

        write_json(
            stage / "row.json",
            row
        )

        # 완료된 실험만 최종 디렉토리로 이동한다.
        stage.rename(final)

    return row


# ========================================
# 5. Gap 계산
# ========================================

def percent_gap(objective, reference):

    if reference == 0:

        return 0.0 if objective == 0 else None

    return max(
        0.0,

        (objective - reference)
        / reference * 100
    )


def attach_references(rows):

    exact_by_case = {
        row["case_id"]: row

        for row in rows

        if row["algorithm"] == "cp-sat"
    }

    conflicts = set()

    # CP-SAT의 하한보다 더 좋은 검증된 해가
    # 존재하는지 검사한다.

    for row in rows:

        ref = exact_by_case.get(
            row["case_id"]
        )

        if row["run_status"] != "OK" or not ref:
            continue

        if (
            ref.get("solver_status") == "INFEASIBLE"

            or (
                ref["run_status"] == "OK"

                and row["objective"] + 1e-6
                    < ref["best_bound"]
            )
        ):

            conflicts.add(row["case_id"])

    for row in rows:

        ref = exact_by_case.get(
            row["case_id"]
        )

        if not ref:
            continue

        row["cp_sat_status"] = ref.get(
            "solver_status",
            ref["run_status"]
        )

        row["reference_conflict"] = (
            row["case_id"] in conflicts
        )

        if ref["run_status"] != "OK":
            continue

        row["cp_sat_objective"] = ref["objective"]

        row["cp_sat_best_bound"] = ref["best_bound"]

        if (
            row["run_status"] != "OK"

            or row["reference_conflict"]
        ):
            continue

        # FEASIBLE 상태에서도 계산할 수 있는
        # 하한 기준 상대 gap
        row["lower_bound_gap_pct"] = percent_gap(
            row["objective"],
            ref["best_bound"]
        )

        # 최적해가 증명된 경우에만 최적성 gap 계산
        if ref["proven_optimal"]:

            row["optimality_gap_pct"] = percent_gap(
                row["objective"],
                ref["objective"]
            )

    return conflicts


# ========================================
# 6. 기존 실험 결과 복원
# ========================================

def load_rows(jobs, jobs_dir):

    rows = []

    for job in jobs:

        folder = jobs_dir / job["job_id"]

        if not folder.exists():
            continue

        row = read_json(
            folder / "row.json"
        )

        require(
            all(
                row.get(key) == value

                for key, value in job.items()
            ),

            "Saved job mismatch"
        )

        if row.get("result_sha256"):

            require(
                file_hash(
                    folder / "result.json"
                ) == row["result_sha256"],

                f"Result hash mismatch: {job['job_id']}"
            )

        rows.append(row)

    return rows


# ========================================
# 7. CSV 및 요약 결과 생성
# ========================================

def export_results(jobs, jobs_dir, output):

    rows = load_rows(
        jobs,
        jobs_dir
    )

    conflicts = attach_references(rows)

    target = output / "benchmark.csv"

    temp = target.with_suffix(".tmp")

    with temp.open(
        "w",
        newline="",
        encoding="utf-8"
    ) as f:

        writer = csv.DictWriter(
            f,

            fieldnames=[
                *jobs[0],
                *RESULT_FIELDS,
                *REFERENCE_FIELDS
            ]
        )

        writer.writeheader()

        writer.writerows(rows)

    temp.replace(target)

    counts = Counter(
        row["run_status"]
        for row in rows
    )

    summary = {
        "planned": len(jobs),
        "finished": len(rows),
        "pending": len(jobs) - len(rows),

        "statusCounts": dict(counts),

        "referenceConflictCases": sorted(conflicts),
    }

    write_json(
        output / "summary.tmp",
        summary
    )

    (output / "summary.tmp").replace(
        output / "summary.json"
    )

    print(
        json.dumps(
            summary,
            indent=2
        )
    )

    return summary


# ========================================
# 8. Main
# ========================================

def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima Phase 16 benchmark"
    )

    parser.add_argument(
        "--profile",
        choices=["pilot", "full"],
        required=True
    )

    parser.add_argument(
        "--datasets",
        type=Path
    )

    parser.add_argument(
        "--output",
        type=Path
    )

    parser.add_argument(
        "--build-dir",
        type=Path,

        default=ROOT / "engine/build-release"
    )

    parser.add_argument(
        "--cpp-only",
        action="store_true"
    )

    parser.add_argument(
        "--limit",
        type=int,

        help="Maximum new jobs this invocation"
    )

    parser.add_argument(
        "--job-timeout",
        type=float,
        default=900
    )

    args = parser.parse_args()

    try:

        require(
            args.limit is None or args.limit > 0,

            "Limit must be positive"
        )

        require(
            math.isfinite(args.job_timeout)
            and args.job_timeout > 0,

            "Invalid timeout"
        )

        source = (
            args.datasets

            or ROOT / "data/results/phase16" / args.profile
        ).resolve()

        suffix = args.profile + (
            "-cpp" if args.cpp_only else ""
        )

        output = (
            args.output

            or ROOT / "data/results/phase16/benchmarks" / suffix
        ).resolve()

        require(
            output != source

            and source not in output.parents

            and output not in source.parents,

            "Output must be separate from datasets"
        )

        build = args.build_dir.resolve()

        exact_dir = HERE.parent / "exact_solver"

        # 데이터셋 무결성 검사
        verify_run(source)

        manifest = read_json(
            source / "manifest.json"
        )

        require(
            manifest["profile"] == args.profile,

            "Dataset profile mismatch"
        )

        design = read_json(
            source / "design_snapshot.json"
        )

        jobs = build_plan(
            manifest,
            design,
            args.cpp_only
        )

        # ========================================
        # 재현성 확보
        # ========================================

        files = [
            build / "oroptima_solve",
            Path(__file__),
            HERE / "generate_datasets.py"
        ]

        ortools_version = None

        if not args.cpp_only:

            import ortools

            ortools_version = importlib.metadata.version(
                "ortools"
            )

            files += [
                build / "oroptima_verify_exact",
                exact_dir / "solve_main.py",
                exact_dir / "cp_sat_solver.py"
            ]

        config = {
            "schemaVersion": 1,

            "profile": args.profile,

            "cppOnly": args.cpp_only,

            "datasetManifestSha256": file_hash(
                source / "manifest.json"
            ),

            "files": {
                str(path.resolve()): file_hash(path)

                for path in files
            },

            "python": sys.version,

            "ortools": ortools_version,

            "platform": platform.platform(),

            "jobTimeout": args.job_timeout,

            "plannedJobs": len(jobs),
        }

        output.mkdir(
            parents=True,
            exist_ok=True
        )

        # 여러 프로세스가 동일한 결과 경로를
        # 동시에 수정하지 못하도록 잠근다.
        with (output / ".lock").open("a") as lock:

            fcntl.flock(
                lock,

                fcntl.LOCK_EX | fcntl.LOCK_NB
            )

            config_path = output / "config.json"

            jobs_dir = output / "jobs"

            if config_path.exists():

                require(
                    read_json(config_path)["config"] == config,

                    "Run configuration changed; "
                    "use a new output directory"
                )

            else:

                require(
                    not jobs_dir.exists(),

                    "Jobs exist without configuration"
                )

                write_json(
                    output / "config.tmp",

                    {
                        "config": config,
                        "git": git_info()
                    }
                )

                (output / "config.tmp").replace(
                    config_path
                )

            jobs_dir.mkdir(exist_ok=True)

            saved = {
                row["job_id"]

                for row in load_rows(
                    jobs,
                    jobs_dir
                )
            }

            pending = [
                job

                for job in jobs

                if job["job_id"] not in saved
            ]

            print(
                f"[PLAN] {len(jobs)} jobs; "
                f"{len(saved)} finished; "
                f"{len(pending)} pending"
            )

            interrupted = False

            try:

                for i, job in enumerate(
                    pending[:args.limit],

                    start=len(saved) + 1
                ):

                    print(
                        f"[{i}/{len(jobs)}] "
                        f"{job['job_id']}",

                        flush=True
                    )

                    row = execute_job(
                        job,
                        source,
                        jobs_dir,
                        build,
                        exact_dir,
                        args.job_timeout
                    )

                    print(
                        f"  {row['run_status']} "
                        f"objective={row.get('objective')}",

                        flush=True
                    )

            except KeyboardInterrupt:

                interrupted = True

            finally:

                summary = export_results(
                    jobs,
                    jobs_dir,
                    output
                )

            if interrupted:
                return 130

            return int(
                bool(
                    summary["statusCounts"].get("ERROR")

                    or summary["referenceConflictCases"]
                )
            )

    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        ImportError,
        importlib.metadata.PackageNotFoundError
    ) as error:

        print(
            f"[FAIL] {error}",

            file=sys.stderr
        )

        return 1


if __name__ == "__main__":

    raise SystemExit(main())