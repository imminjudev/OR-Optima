from __future__ import annotations

import argparse
import fcntl
import math
import os
import platform
import sys
import tempfile

from pathlib import Path

import numpy as np
import pandas as pd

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

from run_benchmark import (
    execute_job,
    load_rows,
    export_results,
)

from analyze_results import (
    META,
    STRATA,
    complete_cells,
    numeric,
    validate_rows,
    read_stream,
    write_csv,
    line_plot,
    improvement,
)


ALGORITHMS = ["sa", "ga", "ga-ls"]

BUDGETS = {
    "pilot": [20, 50, 100],
    "full": [20, 50, 100, 200]
}

TIME_LIMITS_MS = [
    10,
    50,
    100,
    500,
    1000
]

QUALITY = [
    "unassigned_emergency",
    "unassigned",
    "objective"
]

METRICS = QUALITY + [
    "optimization_ms",
    "solver_wall_ms",
    "candidate_evaluations"
]


# ========================================
# 1. 확장성 실험 계획
# ========================================

def make_plan(manifest, design):

    profile = manifest["profile"]

    seeds = design["profiles"][profile]["solverSeeds"]

    configs = [
        ("priority", 1, 42)
    ] + [
        (a, budget, seed)

        for a in ALGORITHMS

        for budget in BUDGETS[profile]

        for seed in seeds
    ]

    jobs = [
        {
            **case,

            "job_id":
                f"{case['case_id']}__{a}__B{budget}__S{seed}",

            "algorithm": a,
            "solver_seed": seed,
            "budget": budget,

            "time_limit_s": None,
            "workers": None,
        }

        for case in manifest["cases"]

        for a, budget, seed in configs
    ]

    require(
        jobs
        and len({j["job_id"] for j in jobs}) == len(jobs),
        "Duplicate jobs"
    )

    return jobs, set(configs)


# ========================================
# 2. 하드웨어 및 실행 환경 기록
# ========================================

def cpu_model():

    try:

        for line in Path("/proc/cpuinfo").read_text().splitlines():

            if line.startswith("model name"):

                return line.split(":", 1)[1].strip()

    except OSError:

        pass

    return platform.processor()


def environment():

    return {
        "platform": platform.platform(),

        "machine": platform.machine(),

        "cpuModel": cpu_model(),

        "logicalCpuCount": os.cpu_count(),

        "availableCpuCount":
            len(os.sched_getaffinity(0)),

        "python": sys.version,

        "numpy": np.__version__,

        "pandas": pd.__version__,
    }


# ========================================
# 3. 수렴 그래프 체크포인트
# ========================================

def trace_points(result, checkpoints):

    trace = result["trace"]

    require(
        trace,
        "Missing convergence trace"
    )

    previous_eval = 0

    previous_obj = math.inf

    for p in trace:

        ev = p["evaluation"]

        obj = p["bestObjective"]

        require(
            type(ev) is int

            and previous_eval < ev
                <= result["candidateEvaluations"]

            and type(obj) in (int, float)

            and math.isfinite(obj)

            and 0 <= obj <= previous_obj + 1e-6,

            "Invalid convergence trace"
        )

        previous_eval = ev

        previous_obj = obj

    require(
        previous_eval == result["candidateEvaluations"]

        and math.isclose(
            previous_obj,
            result["objective"],
            rel_tol=1e-12,
            abs_tol=1e-6
        ),

        "Trace/final objective mismatch"
    )

    points = []

    for ev in checkpoints:

        require(
            ev <= result["candidateEvaluations"],

            "Checkpoint exceeds final evaluations"
        )

        available = [
            p for p in trace

            if p["evaluation"] <= ev
        ]

        if available:

            p = available[-1]

            points.append((
                ev,

                p["evaluation"],

                p["bestObjective"]
            ))

    return points


# ========================================
# 4. 실행시간 및 해 품질 통계
# ========================================

def summarize_runs(rows, repeated):

    frame = pd.DataFrame(rows)

    ok = numeric(
        frame[frame["run_status"].eq("OK")],

        METRICS
    )

    require(
        ok["verified"].astype(str).str.lower().eq("true").all(),

        "Unverified run"
    )

    balanced = complete_cells(
        ok,

        ["case_id"],

        [
            "algorithm",
            "budget",
            "solver_seed"
        ],

        repeated
    )

    require(
        not balanced.empty,

        "No complete cases for all algorithms and budgets"
    )

    keys = META + [
        "algorithm",
        "budget"
    ]

    # 반복 시드별 결과를 데이터셋 단위로 평균
    case = balanced.groupby(
        keys,

        as_index=False
    )[METRICS].mean()

    priority = case[
        case["algorithm"].eq("priority")
    ].set_index("case_id")["objective"]

    case["priority_objective"] = (
        case["case_id"].map(priority)
    )

    case["improvement_pct"] = improvement(
        case["priority_objective"],

        case["objective"]
    )

    summary = case.groupby(
        STRATA + [
            "algorithm",
            "budget"
        ],

        as_index=False
    ).agg(
        n_cases=("case_id", "nunique"),

        mean_emergency_unassigned=(
            "unassigned_emergency",
            "mean"
        ),

        mean_unassigned=(
            "unassigned",
            "mean"
        ),

        mean_objective=(
            "objective",
            "mean"
        ),

        mean_improvement_pct=(
            "improvement_pct",
            "mean"
        ),

        mean_optimization_ms=(
            "optimization_ms",
            "mean"
        ),

        mean_wall_ms=(
            "solver_wall_ms",
            "mean"
        ),

        mean_evaluations=(
            "candidate_evaluations",
            "mean"
        ),
    )

    runtime = balanced.groupby(
        STRATA + [
            "algorithm",
            "budget"
        ]
    )["solver_wall_ms"]

    runtime = runtime.agg(
        median_wall_ms="median",

        p95_wall_ms=lambda s: s.quantile(0.95),

        n_runs="size",
    ).reset_index()

    summary = summary.merge(
        runtime,

        on=STRATA + [
            "algorithm",
            "budget"
        ],

        validate="one_to_one"
    )

    return balanced, case, summary


# ========================================
# 5. Pareto 및 알고리즘 추천
# ========================================

RANK = [
    "mean_emergency_unassigned",
    "mean_unassigned",
    "mean_objective",
    "p95_wall_ms"
]


def pareto_and_recommend(summary, limits):

    marked = []

    recommendations = []

    for key, group in summary.groupby(
        STRATA,
        sort=True
    ):

        meta = dict(zip(STRATA, key))

        records = group.to_dict("records")

        # Pareto 비지배 해 검사
        for item in records:

            v = np.array([
                item[k] for k in RANK
            ])

            dominated = any(
                np.all(w <= v)

                and np.any(w < v)

                for w in (
                    np.array([
                        other[k] for k in RANK
                    ])

                    for other in records
                )
            )

            marked.append({
                **item,

                "pareto": not dominated
            })

        # 시간 예산별 추천
        for limit in limits:

            eligible = group[
                group["p95_wall_ms"].le(limit)
            ]

            if eligible.empty:

                recommendations.append({
                    **meta,

                    "time_limit_ms": limit,

                    "status": "NO_MATCH"
                })

            else:

                best = eligible.sort_values(
                    RANK + [
                        "algorithm",
                        "budget"
                    ]
                ).iloc[0].to_dict()

                recommendations.append({
                    **best,

                    "time_limit_ms": limit,

                    "status": "EMPIRICAL_MATCH"
                })

    return (
        pd.DataFrame(marked),

        pd.DataFrame(recommendations)
    )


# ========================================
# 6. 수렴 성능 분석
# ========================================

def convergence(
    balanced,
    case,
    jobs_dir,
    budgets
):

    max_budget = max(budgets)

    priority = case[
        case["algorithm"].eq("priority")
    ].set_index("case_id")["objective"]

    rows = []

    for item in balanced[
        balanced["budget"].eq(max_budget)
    ].to_dict("records"):

        result = read_json(
            jobs_dir

            / item["job_id"]

            / "result.json"
        )

        require(
            result["candidateEvaluations"] == max_budget,

            "Incomplete max-budget run"
        )

        ref = priority[item["case_id"]]

        for ev, recorded_at, obj in trace_points(
            result,

            budgets
        ):

            rows.append({
                **{
                    k: item[k]
                    for k in META
                },

                "algorithm": item["algorithm"],

                "solver_seed": item["solver_seed"],

                "evaluation": ev,

                "recorded_at": recorded_at,

                "best_objective": obj,

                "improvement_pct":
                    100 * (ref - obj) / ref

                    if ref > 0

                    else np.nan,
            })

    raw = pd.DataFrame(rows)

    require(
        not raw.empty,

        "No convergence checkpoints"
    )

    return raw.groupby(
        META + [
            "algorithm",
            "evaluation"
        ],

        as_index=False
    )[[
        "recorded_at",
        "best_objective",
        "improvement_pct"
    ]].mean()


# ========================================
# 7. Robust SA 계산 오버헤드 분석
# ========================================

def robustness_overhead(
    directory,
    source,
    manifest,
    design
):

    profile = manifest["profile"]

    p = design["profiles"][profile]

    r = design["robustness"]

    frame, config, summary, paths = read_stream(
        directory,

        "robustness_runs.csv",

        source / "manifest.json",

        profile,

        "algorithmRuns",

        "pendingGroups",

        False
    )

    cases = pd.DataFrame(
        manifest["cases"]
    )

    # CV 20% 조건에서 일반 SA와 Robust SA 비교
    frame = frame[
        frame["cv"].eq(0.2)
    ].copy()

    require(
        not frame.empty,

        "Missing CV=0.20 robustness runs"
    )

    # 일반 SA에는 학습 시드가 없다.
    frame["trainingSeed"] = (
        frame["trainingSeed"].fillna(-1).astype(int)
    )

    repeated = {
        ("sa", -1)
    } | {
        ("robust-sa", s)

        for s in r["trainingScenarioSeeds"]
    }

    expected = {
        (c, seed, a, t)

        for c in cases["case_id"]

        for seed in p["solverSeeds"]

        for a, t in repeated
    }

    validate_rows(
        frame,

        cases,

        [
            "case_id",
            "solver_seed",
            "algorithm",
            "trainingSeed"
        ],

        expected
    )

    frame = numeric(
        frame,

        [
            "solveElapsedMs",
            "candidateEvaluations",
            "scenarioEvaluations"
        ]
    )

    require(
        (frame["solveElapsedMs"] > 0).all(),

        "Nonpositive measured solve time"
    )

    require(
        frame["budget"].eq(p["candidateBudget"]).all()

        and frame["training_scenarios"].eq(
            r["trainingScenarioCount"]
        ).all(),

        "Robustness configuration mismatch"
    )

    rows = []

    for _, g in frame.groupby([
        "case_id",
        "solver_seed"
    ]):

        if set(
            g[[
                "algorithm",
                "trainingSeed"
            ]].itertuples(
                index=False,
                name=None
            )
        ) != repeated:

            continue

        sa = g[
            g["algorithm"].eq("sa")
        ].iloc[0]

        robust = g[
            g["algorithm"].eq("robust-sa")
        ]

        require(
            robust["candidateEvaluations"].eq(
                sa["candidateEvaluations"]
            ).all()

            and robust["scenarioEvaluations"].eq(
                robust["candidateEvaluations"]
                * r["trainingScenarioCount"]
            ).all(),

            "Scenario budget mismatch"
        )

        rsa_ms = robust["solveElapsedMs"].mean()

        rows.append({
            **{
                k: sa[k]
                for k in META
            },

            "solver_seed": sa["solver_seed"],

            "sa_ms": sa["solveElapsedMs"],

            "robust_ms": rsa_ms,

            "overhead_ratio":
                rsa_ms / sa["solveElapsedMs"],

            "scenario_evaluations":
                robust["scenarioEvaluations"].mean(),
        })

    paired = pd.DataFrame(rows)

    require(
        not paired.empty,

        "No paired robustness timing"
    )

    paired = complete_cells(
        paired,

        ["case_id"],

        ["solver_seed"],

        {
            (s,)

            for s in p["solverSeeds"]
        }
    )

    require(
        not paired.empty,

        "No complete robustness timing cases"
    )

    cols = [
        "sa_ms",
        "robust_ms",
        "overhead_ratio",
        "scenario_evaluations"
    ]

    result = paired.groupby(
        META,

        as_index=False
    )[cols].mean()

    return result, paths


# ========================================
# 8. 논문용 그래프 생성
# ========================================

def plot_results(
    case,
    conv,
    overhead,
    directory
):

    directory.mkdir()

    sweep = case[
        case["algorithm"].isin(ALGORITHMS)
    ].copy()

    sweep["configuration"] = (
        sweep["algorithm"]

        + "-B"

        + sweep["budget"].astype(str)
    )

    # 규모별 실행시간
    line_plot(
        sweep,

        "surgeries",

        "configuration",

        "optimization_ms",

        "Mean optimization time (ms)",

        directory,

        "runtime_by_size",

        "Surgeries"
    )

    # 후보 평가 예산별 품질
    for size, g in sweep.groupby("surgeries"):

        line_plot(
            g,

            "budget",

            "algorithm",

            "improvement_pct",

            "Improvement vs Priority (%)",

            directory,

            f"quality_S{size}",

            "Candidate budget"
        )

    # 수렴 성능 비교
    for size, g in conv.groupby("surgeries"):

        line_plot(
            g,

            "evaluation",

            "algorithm",

            "improvement_pct",

            "Recorded improvement vs Priority (%)",

            directory,

            f"convergence_S{size}",

            "Evaluation checkpoint"
        )

    # Robust SA 오버헤드
    long = overhead.melt(
        id_vars=["surgeries"],

        value_vars=[
            "sa_ms",
            "robust_ms"
        ],

        var_name="algorithm",

        value_name="ms"
    )

    line_plot(
        long,

        "surgeries",

        "algorithm",

        "ms",

        "Mean solver time (ms)",

        directory,

        "robustness_overhead",

        "Surgeries"
    )


# ========================================
# 9. 확장성 실험 결과 분석
# ========================================

def analyze(
    jobs,
    repeated,
    output,
    source,
    manifest,
    design,
    robust_dir
):

    profile = manifest["profile"]

    jobs_dir = output / "jobs"

    records = load_rows(
        jobs,

        jobs_dir
    )

    require(
        len(records) == len(jobs),

        "Sweep unfinished; run remaining jobs first"
    )

    destination = output / "analysis"

    require(
        not destination.exists(),

        "Analysis already exists"
    )

    balanced, case, summary = summarize_runs(
        records,

        repeated
    )

    marked, recommendations = pareto_and_recommend(
        summary,

        TIME_LIMITS_MS
    )

    conv = convergence(
        balanced,

        case,

        jobs_dir,

        BUDGETS[profile]
    )

    overhead, inputs = robustness_overhead(
        robust_dir,

        source,

        manifest,

        design
    )

    input_hashes = {
        str(p.resolve()): file_hash(p)

        for p in inputs
    }

    with tempfile.TemporaryDirectory(
        prefix=".analysis-",

        dir=output
    ) as tmp:

        stage = Path(tmp) / "analysis"

        stage.mkdir()

        tables = {
            "scalability_case": case,

            "scalability_summary": marked,

            "recommendations": recommendations,

            "convergence_case": conv,

            "convergence_summary":
                conv.groupby(
                    STRATA + [
                        "algorithm",
                        "evaluation"
                    ],

                    as_index=False
                )[[
                    "recorded_at",
                    "best_objective",
                    "improvement_pct"
                ]].mean(),

            "robustness_overhead_case": overhead,

            "robustness_overhead_summary":
                overhead.groupby(
                    STRATA,

                    as_index=False
                )[[
                    "sa_ms",
                    "robust_ms",
                    "overhead_ratio",
                    "scenario_evaluations"
                ]].mean(),
        }

        for name, frame in tables.items():

            write_csv(
                stage / f"{name}.csv",

                frame
            )

        plot_results(
            case,

            conv,

            overhead,

            stage / "figures"
        )

        require(
            all(
                file_hash(Path(p)) == h

                for p, h in input_hashes.items()
            ),

            "Input changed"
        )

        write_json(
            stage / "manifest.json",

            {
                "profile": profile,

                "sweepConfigSha256": file_hash(
                    output / "config.json"
                ),

                "sweepCsvSha256": file_hash(
                    output / "benchmark.csv"
                ),

                "robustnessInputs": input_hashes,

                "includedCases": int(
                    case["case_id"].nunique()
                ),

                "plannedCases": manifest["caseCount"],

                "robustnessIncludedCases": int(
                    overhead["case_id"].nunique()
                ),

                "timeLimitsMs": TIME_LIMITS_MS,

                "outputHashes": {
                    str(p.relative_to(stage)): file_hash(p)

                    for p in stage.rglob("*")

                    if p.is_file()
                },
            }
        )

        stage.rename(destination)

    print(
        f"[SUCCESS] Analysis saved: {destination}"
    )


# ========================================
# 10. Main
# ========================================

def main():

    p = argparse.ArgumentParser(
        description="Phase 16-F scalability experiment"
    )

    p.add_argument(
        "--profile",

        choices=["pilot", "full"],

        required=True
    )

    p.add_argument(
        "--datasets",

        type=Path
    )

    p.add_argument(
        "--output",

        type=Path
    )

    p.add_argument(
        "--build-dir",

        type=Path,

        default=ROOT / "engine/build-release"
    )

    p.add_argument(
        "--robustness-dir",

        type=Path
    )

    p.add_argument(
        "--limit",

        type=int
    )

    p.add_argument(
        "--job-timeout",

        type=float,

        default=900
    )

    p.add_argument(
        "--analyze",

        action="store_true"
    )

    args = p.parse_args()

    try:

        require(
            args.limit is None or args.limit > 0,

            "Invalid limit"
        )

        require(
            math.isfinite(args.job_timeout)

            and args.job_timeout > 0,

            "Invalid timeout"
        )

        root = ROOT / "data/results/phase16"

        source = (
            args.datasets

            or root / args.profile
        ).resolve()

        output = (
            args.output

            or root / "scalability" / args.profile
        ).resolve()

        require(
            output != source

            and output not in source.parents

            and source not in output.parents,

            "Invalid output location"
        )

        build = args.build_dir.resolve()

        verify_run(source)

        manifest = read_json(
            source / "manifest.json"
        )

        require(
            manifest["profile"] == args.profile,

            "Profile mismatch"
        )

        design = read_json(
            source / "design_snapshot.json"
        )

        jobs, repeated = make_plan(
            manifest,

            design
        )

        files = [
            Path(__file__),

            HERE / "generate_datasets.py",

            HERE / "run_benchmark.py",

            HERE / "analyze_results.py",

            build / "oroptima_solve"
        ]

        config = {
            "schemaVersion": 1,

            "profile": args.profile,

            "manifestSha256": file_hash(
                source / "manifest.json"
            ),

            "files": {
                str(f.resolve()): file_hash(f)

                for f in files
            },

            "environment": environment(),

            "timeout": args.job_timeout,

            "budgets": BUDGETS[args.profile],

            "plannedJobs": len(jobs),
        }

        require(
            not args.analyze

            or (output / "config.json").is_file(),

            "Missing sweep"
        )

        output.mkdir(
            parents=True,

            exist_ok=True
        )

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

                    "Sweep configuration changed; "
                    "use a new output directory"
                )

            else:

                require(
                    not jobs_dir.exists(),

                    "Jobs exist without config"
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

            # 분석 모드
            if args.analyze:

                robust_dir = (
                    args.robustness_dir

                    or root / "robustness" / args.profile
                ).resolve()

                analyze(
                    jobs,

                    repeated,

                    output,

                    source,

                    manifest,

                    design,

                    robust_dir
                )

                return 0

            # 실험 실행 및 재개 모드
            done = {
                r["job_id"]

                for r in load_rows(
                    jobs,

                    jobs_dir
                )
            }

            pending = [
                j for j in jobs

                if j["job_id"] not in done
            ]

            print(
                f"[PLAN] {len(jobs)} jobs; "
                f"{len(done)} finished; "
                f"{len(pending)} pending"
            )

            interrupted = False

            try:

                for i, job in enumerate(
                    pending[:args.limit],

                    start=len(done) + 1
                ):

                    print(
                        f"[{i}/{len(jobs)}] {job['job_id']}",

                        flush=True
                    )

                    row = execute_job(
                        job,

                        source,

                        jobs_dir,

                        build,

                        HERE.parent / "exact_solver",

                        args.job_timeout
                    )

                    print(
                        " ",

                        row["run_status"],

                        row.get("objective"),

                        flush=True
                    )

            except KeyboardInterrupt:

                interrupted = True

            finally:

                result = export_results(
                    jobs,

                    jobs_dir,

                    output
                )

            return (
                130 if interrupted

                else int(
                    bool(
                        result["statusCounts"].get("ERROR")
                    )
                )
            )

    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        RuntimeError
    ) as error:

        print(
            f"[FAIL] {error}",

            file=sys.stderr
        )

        return 1


if __name__ == "__main__":

    raise SystemExit(main())