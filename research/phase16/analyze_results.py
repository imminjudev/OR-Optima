from __future__ import annotations

import argparse
import itertools
import math
import platform
import sys
import tempfile

from pathlib import Path

import matplotlib

matplotlib.use("Agg")

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
import scipy

from scipy.stats import binomtest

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


META = [
    "case_id",
    "dataset_seed",
    "scale",
    "surgeries",
    "emergency_target_percent"
]

STRATA = [
    "scale",
    "surgeries",
    "emergency_target_percent"
]

RULES = ["fifo", "spt", "priority", "greedy"]

SEARCH = ["sa", "ga", "ga-ls"]

HEURISTICS = RULES + SEARCH


# Benchmark metrics

BM = [
    "objective",
    "unassigned",
    "unassigned_emergency",
    "completion_pct",
    "utilization_pct",
    "overtime_resource_min",
    "elective_wait_min",
    "emergency_wait_min",
    "optimization_ms",
    "candidate_evaluations",
]


# Robustness metrics

RM = [
    "validationMeanObjective",
    "validationP95Objective",
    "validationCVaR",
    "validationMeanOvertimeMinutes",
    "validationAnyCancellationProbability",
    "validationMeanCompletionPercent",
]


# Dynamic scheduling metrics

DM = [
    "operational_objective",
    "stability_cost",
    "disrupted_surgeries",
    "unassigned",
    "unassigned_emergency",
    "start_shift_minutes",
    "overtime_minutes",
    "emergency_waiting_minutes",
    "engine_ms",
    "stability_percent",
    "new_emergency_assigned",
    "new_emergency_wait_minutes",
]


# ========================================
# 1. CSV 저장
# ========================================

def write_csv(path, frame):

    frame.to_csv(
        path,
        index=False,
        encoding="utf-8",
        float_format="%.10g"
    )


# ========================================
# 2. 실험 결과 로드
# ========================================

def read_stream(
    directory,
    filename,
    manifest_path,
    profile,
    count_key,
    pending_key,
    allow_partial
):

    config_path = directory / "config.json"

    summary_path = directory / "summary.json"

    csv_path = directory / filename

    config = read_json(config_path)["config"]

    summary = read_json(summary_path)

    digest = config.get(
        "datasetManifestSha256",
        config.get("manifestSha256")
    )

    require(
        config["profile"] == profile

        and digest == file_hash(manifest_path),

        f"Input profile/manifest mismatch: {directory}"
    )

    require(
        allow_partial or summary[pending_key] == 0,

        f"Unfinished experiment: {directory}; "
        "resume or use --allow-partial"
    )

    frame = pd.read_csv(csv_path)

    require(
        len(frame) == summary[count_key],

        f"CSV/summary count mismatch: {directory}"
    )

    return (
        frame,
        config,
        summary,

        [
            csv_path,
            config_path,
            summary_path
        ]
    )


# ========================================
# 3. 입력 데이터 검증
# ========================================

def validate_rows(frame, cases, keys, expected):

    require(
        not frame.empty,
        "No experiment rows"
    )

    require(
        not frame.duplicated(keys).any(),
        "Duplicate experiment keys"
    )

    actual = set(
        frame[keys].itertuples(
            index=False,
            name=None
        )
    )

    require(
        actual <= expected,
        "Unexpected experiment key"
    )

    index = cases.set_index("case_id")

    for col in META[1:] + ["sha256"]:

        require(
            frame[col].eq(
                frame["case_id"].map(index[col])
            ).all(),

            f"Dataset metadata mismatch: {col}"
        )


def numeric(frame, columns, optional=()):

    frame = frame.copy()

    for col in columns:

        frame[col] = pd.to_numeric(
            frame[col],
            errors="raise"
        )

        values = frame[col].to_numpy(
            dtype=float,
            na_value=np.nan
        )

        require(
            not np.isinf(values).any()

            and (
                col in optional

                or not np.isnan(values).any()
            ),

            f"Invalid numeric column: {col}"
        )

    return frame


# ========================================
# 4. 반복 실험 완전성 검증
# ========================================

def complete_cells(
    frame,
    keys,
    repeated,
    expected
):

    selected = []

    for _, group in frame.groupby(
        keys,
        dropna=False,
        sort=False
    ):

        actual = set(
            group[repeated].itertuples(
                index=False,
                name=None
            )
        )

        if (
            len(group) == len(expected)

            and actual == expected
        ):

            selected.append(group)

    return (
        pd.concat(
            selected,
            ignore_index=True
        )

        if selected

        else frame.iloc[:0].copy()
    )


# ========================================
# 5. 기술통계 계산
# ========================================

def aggregate(frame, keys, metrics):

    columns = keys + ["n_cases"] + [
        f"{m}_{stat}"

        for m in metrics

        for stat in (
            "mean",
            "std",
            "count"
        )
    ]

    if frame.empty:

        return pd.DataFrame(
            columns=columns
        )

    group = frame.groupby(
        keys,
        dropna=False,
        sort=True
    )

    stats = group[metrics].agg([
        "mean",
        "std",
        "count"
    ])

    stats.columns = [
        f"{m}_{s}"
        for m, s in stats.columns
    ]

    stats.insert(
        0,
        "n_cases",
        group.size()
    )

    return stats.reset_index()


def improvement(baseline, alternative):

    # 양수이면 대안 알고리즘의 비용이 낮다.
    return (
        100 * (baseline - alternative)

        / baseline.where(baseline > 0)
    )


def gap(value, reference):

    if reference == 0:

        return (
            0.0
            if value == 0
            else np.nan
        )

    return (
        100 * max(0.0, value - reference)

        / reference
    )


# ========================================
# 6. 정적 알고리즘 벤치마크 분석
# ========================================

def benchmark_analysis(
    raw,
    cases,
    profile,
    design,
    config
):

    seeds = profile["solverSeeds"]

    repeated = {
        (a, 42)
        for a in RULES
    } | {
        (a, s)

        for a in SEARCH

        for s in seeds
    }

    expected = {
        (c, a, s)

        for c in cases["case_id"]

        for a, s in repeated
    }

    if not config.get("cppOnly", False):

        b = design["benchmark"]

        expected |= {
            (r.case_id, "cp-sat", 42)

            for r in cases.itertuples()

            if r.surgeries <= b["exactMaxSurgeries"]

            and r.dataset_seed in b["exactDatasetSeeds"]
        }

    validate_rows(
        raw,
        cases,

        [
            "case_id",
            "algorithm",
            "solver_seed"
        ],

        expected
    )

    require(
        config["plannedJobs"] == len(expected),
        "Benchmark plan mismatch"
    )

    require(
        set(raw["run_status"]) <= {
            "OK",
            "ERROR",
            "NO_SOLUTION"
        },

        "Unexpected benchmark status"
    )

    ok = raw[
        raw["run_status"].eq("OK")
    ].copy()

    require(
        ok["verified"].astype(str).str.lower().eq("true").all(),

        "Unverified benchmark result"
    )

    heur = numeric(
        ok[ok["algorithm"].isin(HEURISTICS)],

        BM
    )

    balanced = complete_cells(
        heur,

        ["case_id"],

        [
            "algorithm",
            "solver_seed"
        ],

        repeated
    )

    require(
        not balanced.empty,

        "No complete heuristic cases"
    )

    # 시드별 반복을 데이터셋 단위로 평균
    case = balanced.groupby(
        META + ["algorithm"],
        as_index=False
    )[BM].mean()

    priority = case[
        case["algorithm"].eq("priority")
    ].set_index("case_id")["objective"]

    case["priority_objective"] = (
        case["case_id"].map(priority)
    )

    case["delta_vs_priority"] = (
        case["objective"]
        - case["priority_objective"]
    )

    case["improvement_pct"] = improvement(
        case["priority_objective"],

        case["objective"]
    )

    case["objective_pct_of_priority"] = (
        100 - case["improvement_pct"]
    )

    # ========================================
    # CP-SAT 정확해법 결과 처리
    # ========================================

    exact = raw[
        raw["algorithm"].eq("cp-sat")
    ].copy()

    exact_rows = []

    gap_rows = []

    for r in exact.to_dict("records"):

        valid = r["run_status"] == "OK"

        ref = {
            k: r[k]
            for k in META
        }

        ref.update(
            run_status=r["run_status"],

            solver_status=r["solver_status"],

            objective=r["objective"],

            best_bound=r["best_bound"],

            proven_optimal=(
                str(r["proven_optimal"]).lower()
                == "true"
            ),

            reference_conflict=False
        )

        if valid:

            obj = float(r["objective"])

            bound = float(r["best_bound"])

            require(
                math.isfinite(obj)

                and math.isfinite(bound)

                and 0 <= bound <= obj + 1e-6,

                "Invalid exact bound"
            )

            require(
                r["solver_status"] in {
                    "FEASIBLE",
                    "OPTIMAL"
                }

                and ref["proven_optimal"] == (
                    r["solver_status"] == "OPTIMAL"
                )

                and (
                    not ref["proven_optimal"]

                    or abs(obj - bound) <= 1e-6
                ),

                "Invalid exact status or proven optimum"
            )

            eligible = heur[
                heur["case_id"].eq(r["case_id"])
            ]

            conflict = bool(
                (
                    eligible["objective"] + 1e-6
                    < bound
                ).any()
            )

            ref["reference_conflict"] = conflict

            if not conflict:

                for h in case[
                    case["case_id"].eq(r["case_id"])
                ].to_dict("records"):

                    gap_rows.append({
                        **{
                            k: h[k]
                            for k in META
                        },

                        "algorithm": h["algorithm"],

                        "objective": h["objective"],

                        "cp_sat_objective": obj,

                        "best_bound": bound,

                        "proven_optimal":
                            ref["proven_optimal"],

                        "lower_bound_gap_pct":
                            gap(
                                h["objective"],
                                bound
                            ),

                        "optimality_gap_pct":
                            gap(
                                h["objective"],
                                obj
                            )

                            if ref["proven_optimal"]

                            else np.nan,
                    })

        elif r["solver_status"] == "INFEASIBLE":

            ref["reference_conflict"] = bool(
                heur["case_id"].eq(r["case_id"]).any()
            )

        exact_rows.append(ref)

    exact_table = pd.DataFrame(
        exact_rows,

        columns=META + [
            "run_status",
            "solver_status",
            "objective",
            "best_bound",
            "proven_optimal",
            "reference_conflict",
        ]
    )

    gaps = pd.DataFrame(
        gap_rows,

        columns=META + [
            "algorithm",
            "objective",
            "cp_sat_objective",
            "best_bound",
            "proven_optimal",
            "lower_bound_gap_pct",
            "optimality_gap_pct",
        ]
    )

    coverage = {
        "stream": "benchmark",

        "planned": len(expected),

        "recorded": len(raw),

        "successful": len(ok),

        "included_cases": case["case_id"].nunique()
    }

    return (
        case,
        exact_table,
        gaps,
        coverage
    )


# ========================================
# 7. 강건성 비교 분석
# ========================================

def robustness_analysis(
    raw,
    cases,
    profile,
    design
):

    r = design["robustness"]

    repeated = set(
        itertools.product(
            profile["solverSeeds"],

            r["cvLevels"],

            r["trainingScenarioSeeds"]
        )
    )

    expected = {
        (c, *rep)

        for c in cases["case_id"]

        for rep in repeated
    }

    validate_rows(
        raw,

        cases,

        [
            "case_id",
            "solver_seed",
            "cv",
            "training_seed"
        ],

        expected
    )

    columns = [
        f"{a}_{m}"

        for a in ("sa", "robust")

        for m in RM
    ]

    raw = numeric(
        raw,
        columns
    )

    balanced = complete_cells(
        raw,

        ["case_id"],

        [
            "solver_seed",
            "cv",
            "training_seed"
        ],

        repeated
    )

    require(
        not balanced.empty,

        "No complete robustness cases"
    )

    case = balanced.groupby(
        META + ["cv"],

        as_index=False
    )[columns].mean()

    for m in RM:

        case[f"delta_{m}"] = (
            case[f"robust_{m}"]
            - case[f"sa_{m}"]
        )

    for short, m in zip(
        ("mean", "p95", "cvar"),

        RM[:3]
    ):

        case[f"improvement_{short}_pct"] = improvement(
            case[f"sa_{m}"],

            case[f"robust_{m}"]
        )

    return case, {
        "stream": "robustness_pairs",

        "planned": len(expected),

        "recorded": len(raw),

        "successful": len(raw),

        "included_cases": case["case_id"].nunique()
    }


# ========================================
# 8. 동적 재스케줄링 분석
# ========================================

def dynamic_analysis(
    raw,
    cases,
    profile,
    design
):

    d = design["dynamic"]

    scenarios = [
        "emergency",

        *[
            f"delay_{m}"

            for m in d["delayMinutes"]
        ]
    ]

    repeated = set(
        itertools.product(
            profile["solverSeeds"],

            d["stabilityWeights"]
        )
    )

    expected = {
        (c, s, seed, w)

        for c in cases["case_id"]

        for s in scenarios

        for seed, w in repeated
    }

    validate_rows(
        raw,

        cases,

        [
            "case_id",
            "scenario",
            "solver_seed",
            "weight"
        ],

        expected
    )

    require(
        set(raw["status"]) <= {
            "OK",
            "ERROR",
            "SKIPPED"
        },

        "Unexpected dynamic status"
    )

    ok = numeric(
        raw[raw["status"].eq("OK")],

        DM,

        optional=[
            "stability_percent",
            "new_emergency_assigned",
            "new_emergency_wait_minutes"
        ]
    )

    balanced = complete_cells(
        ok,

        [
            "case_id",
            "scenario"
        ],

        [
            "solver_seed",
            "weight"
        ],

        repeated
    )

    require(
        not balanced.empty,

        "No complete dynamic case/scenario cells"
    )

    case = balanced.groupby(
        META + [
            "scenario",
            "weight"
        ],

        as_index=False
    )[DM].mean()

    ref = case[
        case["weight"].eq(0)
    ].set_index([
        "case_id",
        "scenario"
    ])

    for m in (
        "operational_objective",
        "stability_cost",
        "disrupted_surgeries",
        "unassigned",
        "unassigned_emergency"
    ):

        case[f"delta_{m}"] = [
            value - ref.loc[(cid, scenario), m]

            for cid, scenario, value in zip(
                case["case_id"],

                case["scenario"],

                case[m]
            )
        ]

    return case, {
        "stream": "dynamic",

        "planned": len(expected),

        "recorded": len(raw),

        "successful": len(ok),

        "included_cases": case["case_id"].nunique()
    }


# ========================================
# 9. 대응 표본 부호 검정
# ========================================

def sign_tests(
    frame,
    family,
    conditions,
    metric
):

    rows = []

    for key, group in frame.groupby(
        conditions,
        sort=True
    ):

        # 동일 조건 내 데이터셋 시드 단위로 집계
        blocks = group.groupby(
            "dataset_seed"
        )[metric].mean().dropna()

        if blocks.empty:
            continue

        values = blocks.to_numpy()

        wins = int(
            (values < -1e-9).sum()
        )

        losses = int(
            (values > 1e-9).sum()
        )

        n = wins + losses

        rows.append({
            "family": family,

            **dict(zip(conditions, key)),

            "metric": metric,

            "n_blocks": len(values),

            "wins": wins,

            "ties": len(values) - n,

            "losses": losses,

            "mean_delta": float(
                np.mean(values)
            ),

            "median_delta": float(
                np.median(values)
            ),

            "std_delta":
                float(np.std(values, ddof=1))

                if len(values) > 1

                else np.nan,

            "p_raw":
                binomtest(
                    wins,
                    n,
                    0.5
                ).pvalue

                if n else 1.0,
        })

    return rows


# ========================================
# 10. Holm 다중비교 보정
# ========================================

def holm(rows):

    for family in {
        r["family"] for r in rows
    }:

        selected = sorted(
            [
                r for r in rows

                if r["family"] == family
            ],

            key=lambda r: r["p_raw"]
        )

        previous = 0.0

        for i, row in enumerate(selected):

            previous = min(
                1.0,

                max(
                    previous,

                    row["p_raw"] * (len(selected) - i)
                )
            )

            row["p_holm"] = previous

    return rows


# ========================================
# 11. 그래프 저장
# ========================================

def save_figure(fig, directory, name):

    fig.tight_layout()

    fig.savefig(
        directory / f"{name}.png",

        dpi=300,

        bbox_inches="tight"
    )

    fig.savefig(
        directory / f"{name}.pdf",

        bbox_inches="tight"
    )

    plt.close(fig)


def line_plot(
    frame,
    x,
    series,
    value,
    ylabel,
    directory,
    name,
    xlabel=None
):

    fig, ax = plt.subplots(
        figsize=(7.2, 4.3)
    )

    levels = sorted(
        frame[x].unique()
    )

    positions = {
        v: i
        for i, v in enumerate(levels)
    }

    for label, group in frame.groupby(
        series,
        sort=True
    ):

        means = group.groupby(
            x
        )[value].mean().reindex(levels)

        if means.notna().any():

            xs = (
                [positions[v] for v in levels]

                if x == "weight"

                else levels
            )

            ax.plot(
                xs,

                means.values,

                marker="o",

                linewidth=1.6,

                label=str(label)
            )

    if x == "weight":

        ax.set_xticks(
            range(len(levels)),

            [str(w) for w in levels]
        )

    ax.set_xlabel(
        xlabel or x
    )

    ax.set_ylabel(ylabel)

    ax.grid(alpha=0.25)

    if ax.lines:

        ax.legend(fontsize=8)

    save_figure(
        fig,
        directory,
        name
    )


# ========================================
# 12. 논문용 그래프 생성
# ========================================

def figures(
    b,
    r,
    d,
    gaps,
    directory
):

    directory.mkdir()

    if b["objective_pct_of_priority"].notna().any():

        line_plot(
            b,

            "surgeries",

            "algorithm",

            "objective_pct_of_priority",

            "Objective (% of Priority)",

            directory,

            "benchmark_objective",

            "Number of surgeries"
        )

    line_plot(
        b,

        "surgeries",

        "algorithm",

        "utilization_pct",

        "Room utilization (%)",

        directory,

        "benchmark_utilization",

        "Number of surgeries"
    )

    # 강건성 개선율
    long = r.melt(
        id_vars=["cv"],

        value_vars=[
            "improvement_mean_pct",
            "improvement_p95_pct",
            "improvement_cvar_pct"
        ],

        var_name="metric",

        value_name="improvement"
    )

    long["metric"] = long["metric"].map({
        "improvement_mean_pct": "Mean",

        "improvement_p95_pct": "P95",

        "improvement_cvar_pct": "CVaR"
    })

    line_plot(
        long,

        "cv",

        "metric",

        "improvement",

        "Robust SA improvement (%)",

        directory,

        "robustness_improvement",

        "Duration CV"
    )

    # 일정 변경 및 탈락 수술
    line_plot(
        d,

        "weight",

        "scenario",

        "disrupted_surgeries",

        "Disrupted surgeries",

        directory,

        "dynamic_disruption",

        "Stability weight"
    )

    # 안정성 및 운영 비용 비교
    fig, axes = plt.subplots(
        1,
        2,
        figsize=(10, 4.2)
    )

    weights = sorted(
        d["weight"].unique()
    )

    for ax, metric, ylabel in zip(
        axes,

        (
            "stability_cost",

            "operational_objective"
        ),

        (
            "Stability cost",

            "Operational objective"
        )
    ):

        for scenario, group in d.groupby("scenario"):

            means = group.groupby(
                "weight"
            )[metric].mean().reindex(weights)

            ax.plot(
                range(len(weights)),

                means,

                marker="o",

                label=scenario
            )

        ax.set_xticks(
            range(len(weights)),

            [str(w) for w in weights]
        )

        ax.set(
            xlabel="Stability weight",

            ylabel=ylabel
        )

        ax.grid(alpha=0.25)

    axes[0].legend(fontsize=8)

    save_figure(
        fig,

        directory,

        "dynamic_tradeoff"
    )

    # 배정에 성공한 신규 응급 수술의 대기시간
    e = d[
        d["scenario"].eq("emergency")
    ]

    if e["new_emergency_wait_minutes"].notna().any():

        line_plot(
            e,

            "weight",

            "scenario",

            "new_emergency_wait_minutes",

            "Waiting for assigned new emergency (min)",

            directory,

            "emergency_wait",

            "Stability weight"
        )

    # 최적해가 증명된 경우에만 생성
    if gaps["optimality_gap_pct"].notna().any():

        line_plot(
            gaps,

            "surgeries",

            "algorithm",

            "optimality_gap_pct",

            "Proven optimality gap (%)",

            directory,

            "optimality_gap",

            "Number of surgeries"
        )

    if gaps["lower_bound_gap_pct"].notna().any():

        line_plot(
            gaps,

            "surgeries",

            "algorithm",

            "lower_bound_gap_pct",

            "Lower-bound gap (%)",

            directory,

            "lower_bound_gap",

            "Number of surgeries"
        )


# ========================================
# 13. Main
# ========================================

def main():

    p = argparse.ArgumentParser(
        description="Phase 16-E statistical analysis"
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
        "--benchmark-dir",
        type=Path
    )

    p.add_argument(
        "--robustness-dir",
        type=Path
    )

    p.add_argument(
        "--dynamic-dir",
        type=Path
    )

    p.add_argument(
        "--output",
        type=Path
    )

    p.add_argument(
        "--allow-partial",

        action="store_true"
    )

    args = p.parse_args()

    try:

        root = ROOT / "data/results/phase16"

        source = (
            args.datasets

            or root / args.profile
        ).resolve()

        output = (
            args.output

            or root / "analysis" / args.profile
        ).resolve()

        require(
            not output.exists(),

            "Output already exists; "
            "choose a new directory"
        )

        verify_run(source)

        manifest_path = source / "manifest.json"

        manifest = read_json(manifest_path)

        require(
            manifest["profile"] == args.profile,

            "Dataset profile mismatch"
        )

        design = read_json(
            source / "design_snapshot.json"
        )

        profile = design["profiles"][args.profile]

        cases = pd.DataFrame(
            manifest["cases"]
        )

        inputs = [
            manifest_path,

            source / "design_snapshot.json",

            Path(__file__),

            HERE / "generate_datasets.py"
        ]

        hashes = {}

        tables = []

        configs = []

        for directory, filename, count, pending in (
            (
                args.benchmark_dir
                or root / "benchmarks" / args.profile,

                "benchmark.csv",

                "finished",

                "pending"
            ),

            (
                args.robustness_dir
                or root / "robustness" / args.profile,

                "robustness_pairs.csv",

                "pairedComparisons",

                "pendingGroups"
            ),

            (
                args.dynamic_dir
                or root / "dynamic" / args.profile,

                "dynamic_runs.csv",

                "recordedRuns",

                "pendingGroups"
            ),
        ):

            frame, config, summary, paths = read_stream(
                directory.resolve(),

                filename,

                manifest_path,

                args.profile,

                count,

                pending,

                args.allow_partial
            )

            tables.append(frame)

            configs.append(config)

            inputs.extend(paths)

        hashes = {
            str(path.resolve()): file_hash(path)

            for path in inputs
        }

        b, exact, gaps, cb = benchmark_analysis(
            tables[0],

            cases,

            profile,

            design,

            configs[0]
        )

        r, cr = robustness_analysis(
            tables[1],

            cases,

            profile,

            design
        )

        d, cd = dynamic_analysis(
            tables[2],

            cases,

            profile,

            design
        )

        # ========================================
        # 대응 표본 통계 검정
        # ========================================

        tests = sign_tests(
            b[b["algorithm"].isin(SEARCH)],

            "benchmark",

            STRATA + ["algorithm"],

            "delta_vs_priority"
        )

        tests += sign_tests(
            r,

            "robustness",

            STRATA + ["cv"],

            "delta_validationMeanObjective"
        )

        tests += sign_tests(
            d[d["weight"].ne(0)],

            "dynamic",

            STRATA + [
                "scenario",
                "weight"
            ],

            "delta_disrupted_surgeries"
        )

        metrics_r = [
            f"{a}_{m}"

            for a in ("sa", "robust", "delta")

            for m in RM
        ]

        metrics_r += [
            "improvement_mean_pct",

            "improvement_p95_pct",

            "improvement_cvar_pct"
        ]

        output.parent.mkdir(
            parents=True,

            exist_ok=True
        )

        with tempfile.TemporaryDirectory(
            prefix=".analysis-",

            dir=output.parent
        ) as tmp:

            stage = Path(tmp) / "analysis"

            stage.mkdir()

            for name, frame in {
                "benchmark_case": b,

                "benchmark_summary": aggregate(
                    b,

                    STRATA + ["algorithm"],

                    BM + ["improvement_pct"]
                ),

                "exact_status": exact,

                "optimality_case": gaps,

                "optimality_summary": aggregate(
                    gaps,

                    STRATA + ["algorithm"],

                    [
                        "optimality_gap_pct",

                        "lower_bound_gap_pct"
                    ]
                ),

                "robustness_case": r,

                "robustness_summary": aggregate(
                    r,

                    STRATA + ["cv"],

                    metrics_r
                ),

                "robustness_by_cv": aggregate(
                    r,

                    ["cv"],

                    metrics_r
                ),

                "dynamic_case": d,

                "dynamic_summary": aggregate(
                    d,

                    STRATA + [
                        "scenario",
                        "weight"
                    ],

                    DM
                ),

                "dynamic_by_scenario": aggregate(
                    d,

                    [
                        "scenario",
                        "weight"
                    ],

                    DM
                ),

                "paired_sign_tests": pd.DataFrame(
                    holm(tests)
                ),

                "coverage": pd.DataFrame([
                    cb,
                    cr,
                    cd
                ]),

            }.items():

                write_csv(
                    stage / f"{name}.csv",

                    frame
                )

            figures(
                b,

                r,

                d,

                gaps,

                stage / "figures"
            )

            require(
                all(
                    file_hash(Path(path)) == digest

                    for path, digest in hashes.items()
                ),

                "Inputs changed during analysis"
            )

            write_json(
                stage / "analysis_manifest.json",

                {
                    "profile": args.profile,

                    "allowPartial": args.allow_partial,

                    "inputs": hashes,

                    "python": sys.version,

                    "platform": platform.platform(),

                    "packages": {
                        "numpy": np.__version__,

                        "pandas": pd.__version__,

                        "scipy": scipy.__version__,

                        "matplotlib": matplotlib.__version__
                    },

                    "git": git_info(),

                    "coverage": [
                        cb,
                        cr,
                        cd
                    ],

                    "exactConflicts": int(
                        exact["reference_conflict"].sum()
                    ),

                    "outputHashes": {
                        str(p.relative_to(stage)): file_hash(p)

                        for p in stage.rglob("*")

                        if p.is_file()
                    },
                }
            )

            require(
                not output.exists(),

                "Output already exists"
            )

            stage.rename(output)

        print(
            pd.DataFrame([
                cb,
                cr,
                cd
            ]).to_string(index=False)
        )

        print(
            f"[SUCCESS] Analysis saved: {output}"
        )

        return 0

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