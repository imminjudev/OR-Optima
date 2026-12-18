from __future__ import annotations

import argparse
import csv
import fcntl
import math
import sys

from collections import Counter
from pathlib import Path

from run_all import (
    ROOT,
    STAGES,
    layout,
    plan_counts,
    verify_summary,
    verify_analysis,
    verify_run,
    read_json,
    require,
    file_hash,
)


# ========================================
# CSV Loading
# ========================================

def rows(path):

    with path.open(
        encoding="utf-8",
        newline="",
    ) as f:

        reader = csv.DictReader(f)

        require(
            bool(reader.fieldnames),
            f"Missing CSV header: {path}",
        )

        return list(reader)


# ========================================
# Markdown Formatting
# ========================================

def cell(value, key=""):

    if value is None or value == "":
        return "—"

    value = str(value)

    try:
        x = float(value)

    except ValueError:

        return (
            value
            .replace("|", "\\|")
            .replace("\n", " ")
        )

    if not math.isfinite(x):
        return "—"

    if key in {"p_raw", "p_holm"}:
        return f"{x:.4g}"

    if "Probability" in key:
        return f"{100 * x:.4f}%"

    if abs(x) < 0.001 and x != 0:
        return f"{x:.4g}"

    return (
        f"{x:,.3f}"
        .rstrip("0")
        .rstrip(".")
    )


def table(data, columns):

    out = [
        "| " + " | ".join(
            label for label, _ in columns
        ) + " |",

        "| " + " | ".join(
            "---" for _ in columns
        ) + " |",
    ]

    for row in data:

        missing = {
            key for _, key in columns
        } - row.keys()

        require(
            not missing,
            f"Missing CSV columns: {sorted(missing)}",
        )

        out.append(
            "| " + " | ".join(
                cell(row[key], key)

                for _, key in columns

            ) + " |"
        )

    return (
        "\n".join(out)
        if data
        else "해당 결과 없음."
    )


# ========================================
# Experiment Verification
# ========================================

def validate_inputs(paths, profile, cpp_only):

    count = verify_run(
        paths["datasets"]
    )

    design = read_json(
        paths["datasets"] / "design_snapshot.json"
    )

    plan = plan_counts(
        design,
        profile,
        cpp_only,
    )

    require(
        count == plan["datasets"],
        "Dataset count mismatch",
    )

    require(
        read_json(
            paths["datasets"] / "manifest.json"
        )["profile"] == profile,

        "Dataset profile mismatch",
    )

    summaries = {}

    for stage in (
        "benchmark",
        "robustness",
        "dynamic",
        "scalability",
    ):

        summary = read_json(
            paths[stage] / "summary.json"
        )

        verify_summary(
            stage,
            summary,
            plan,
        )

        summaries[stage] = summary

    verify_analysis(
        "analysis",
        paths,
        profile,
    )

    verify_analysis(
        "scalability-analysis",
        paths,
        profile,
    )

    return plan, summaries


# ========================================
# Pipeline State Verification
# ========================================

def validate_state(
    paths,
    profile,
    cpp_only,
    plan,
    summaries,
):

    state = read_json(
        paths["state"] / "state.json"
    )

    require(
        state["profile"] == profile
        and state["cppOnly"] is cpp_only,

        "Pipeline profile mismatch",
    )

    require(
        state["plan"] == plan,
        "Pipeline plan changed",
    )

    for stage in STAGES:

        require(
            state["stages"][stage]["status"]
            == "COMPLETED",

            f"Pipeline stage not completed: {stage}",
        )

    require(
        state["stages"]["datasets"]["result"]
        ["manifestSha256"]

        == file_hash(
            paths["datasets"] / "manifest.json"
        ),

        "Dataset manifest changed after pipeline completion",
    )

    for stage, summary in summaries.items():

        require(
            state["stages"][stage]["result"]
            == summary,

            f"Stage summary changed: {stage}",
        )


# ========================================
# Best Observed Algorithm
# ========================================

def best_by_condition(data):

    groups = {}

    for row in data:

        key = (
            row["scale"],
            row["surgeries"],
            row["emergency_target_percent"],
        )

        groups.setdefault(
            key,
            [],
        ).append(row)

    result = []

    for key in sorted(
        groups,
        key=lambda k: (
            int(k[1]),
            int(k[2]),
            k[0],
        ),
    ):

        group = groups[key]

        best = min(
            float(r["objective_mean"])
            for r in group
        )

        result.extend(

            r for r in group

            if float(r["objective_mean"]) == best
        )

    return result


# ========================================
# Report Generation
# ========================================

def render_report(
    paths,
    profile,
    cpp_only,
    plan,
    summaries,
):

    analysis = paths["analysis"]

    sweep = paths["scalability-analysis"]

    manifest = read_json(
        analysis / "analysis_manifest.json"
    )

    benchmark = rows(
        analysis / "benchmark_summary.csv"
    )

    exact = rows(
        analysis / "exact_status.csv"
    )

    gaps = rows(
        analysis / "optimality_summary.csv"
    )

    robust = rows(
        analysis / "robustness_by_cv.csv"
    )

    dynamic = rows(
        analysis / "dynamic_by_scenario.csv"
    )

    tests = rows(
        analysis / "paired_sign_tests.csv"
    )

    recommendations = rows(
        sweep / "recommendations.csv"
    )

    overhead = rows(
        sweep / "robustness_overhead_summary.csv"
    )

    for row in recommendations:

        if row["status"] == "NO_MATCH":

            for key in (
                "algorithm",
                "budget",
                "mean_objective",
                "p95_wall_ms",
            ):

                row.setdefault(key, "")

    require(
        len(exact) == plan["exactRuns"],
        "Exact result count mismatch",
    )

    valid_tests = [

        r for r in tests

        if r["p_holm"] not in ("", None)

        and math.isfinite(
            float(r["p_holm"])
        )
    ]

    significant = [

        r for r in valid_tests

        if float(r["p_holm"]) < 0.05
    ]

    statuses = Counter(

        (
            r["run_status"],
            r["solver_status"],
        )

        for r in exact
    )

    condition = [
        ("수술 수", "surgeries"),

        ("응급 목표 %", "emergency_target_percent"),
    ]

    bm_cols = condition + [
        ("알고리즘", "algorithm"),

        ("데이터셋 수", "n_cases"),

        ("평균 목적함수", "objective_mean"),

        ("평균 미배정", "unassigned_mean"),

        ("평균 응급 미배정", "unassigned_emergency_mean"),

        ("가동률 %", "utilization_pct_mean"),

        ("실행 ms", "optimization_ms_mean"),

        ("Priority 대비 개선 %", "improvement_pct_mean"),
    ]

    lines = [

        "# OR-Optima 실험 결과 보고서",

        "",

        f"- Profile: **{profile.upper()}**",

        f"- CP-SAT 포함: {'아니오' if cpp_only else '예'}",

        f"- 데이터셋 수: {plan['datasets']}",

        f"- 예정 최적화 관련 실행: "
        f"{plan['plannedOptimizationRuns']:,}",

        f"- 예정 평가용 Monte Carlo 시행: "
        f"{plan['monteCarloTrials']:,}",

        "- 분석 입력 및 출력 SHA-256 검증 통과",

        "",

        (
            "**Pilot/C++-only 검증 결과: "
            "최종 연구 결론으로 일반화하지 않는다.**"

            if profile == "pilot" or cpp_only

            else

            "**Full 실험 결과: "
            "합성 데이터와 해당 실행 환경에 한정한다.**"
        ),

        "",

        # ========================================
        # Coverage
        # ========================================

        "## 1. 실험 커버리지",

        "",

        table(
            rows(
                analysis / "coverage.csv"
            ),
            [
                ("실험", "stream"),
                ("계획", "planned"),
                ("기록", "recorded"),
                ("성공", "successful"),
                ("포함 데이터셋", "included_cases"),
            ],
        ),

        "",

        f"- Benchmark 상태: "
        f"{summaries['benchmark']['statusCounts']}",

        f"- Robustness 그룹 상태: "
        f"{summaries['robustness']['statusCounts']}",

        f"- Dynamic 상태: "
        f"{summaries['dynamic']['statusCounts']}",

        f"- Scalability 상태: "
        f"{summaries['scalability']['statusCounts']}",

        "- NO_SOLUTION 및 SKIPPED를 성공으로 합산하지 않는다.",

        "",

        # ========================================
        # Static Scheduling
        # ========================================

        "## 2. 정적 스케줄링",

        "",

        table(
            benchmark,
            bm_cols,
        ),

        "",

        "### 조건별 관측 평균 목적함수가 가장 낮은 알고리즘",

        "",

        table(
            best_by_condition(benchmark),
            bm_cols,
        ),

        "",

        "평균 목적함수 기준의 관측 결과이며 "
        "전역 최적성이나 통계적 우월성의 증명은 아니다.",

        "미배정 및 응급 미배정 지표와 실행시간을 함께 해석한다.",

        "",

        # ========================================
        # Exact Optimization
        # ========================================

        "## 3. CP-SAT 최적성 비교",

        "",

        table(
            [
                {
                    "run": a,
                    "solver": b,
                    "count": n,
                }

                for (a, b), n in sorted(
                    statuses.items()
                )
            ],
            [
                ("실행 상태", "run"),
                ("솔버 상태", "solver"),
                ("건수", "count"),
            ],
        ),

        "",

        table(
            gaps,

            condition + [
                ("알고리즘", "algorithm"),

                ("최적성 gap 평균 %", "optimality_gap_pct_mean"),

                ("최적성 gap 표본", "optimality_gap_pct_count"),

                ("하한 gap 평균 %", "lower_bound_gap_pct_mean"),

                ("하한 gap 표본", "lower_bound_gap_pct_count"),
            ],
        ),

        "",

        "최적성 gap은 증명된 최적해에 대해서만 보고하고 "
        "하한 gap과 구분한다.",

        "빈 값은 0이 아니라 해당 지표를 계산할 수 없음을 뜻한다.",

        "",

        # ========================================
        # Robustness
        # ========================================

        "## 4. 강건성: SA와 Robust SA",

        "",

        table(
            robust,
            [
                ("CV", "cv"),

                ("데이터셋 수", "n_cases"),

                ("SA 평균 비용", "sa_validationMeanObjective_mean"),

                ("Robust 평균 비용", "robust_validationMeanObjective_mean"),

                ("평균 개선 %", "improvement_mean_pct_mean"),

                ("P95 개선 %", "improvement_p95_pct_mean"),

                ("CVaR 개선 %", "improvement_cvar_pct_mean"),

                (
                    "SA 취소 확률",
                    "sa_validationAnyCancellationProbability_mean",
                ),

                (
                    "Robust 취소 확률",
                    "robust_validationAnyCancellationProbability_mean",
                ),
            ],
        ),

        "",

        "개선율이 양수면 SA 대비 비용 감소를 의미한다. "
        "CV별 집계는 여러 문제 규모를 포함하며",

        "개별 사례 개선율의 평균은 집계 비용 간 개선율과 "
        "일반적으로 다르다.",

        "",

        # ========================================
        # Dynamic Rescheduling
        # ========================================

        "## 5. 동적 재스케줄링",

        "",

        table(
            dynamic,
            [
                ("시나리오", "scenario"),

                ("안정성 가중치", "weight"),

                ("데이터셋 수", "n_cases"),

                ("운영 비용", "operational_objective_mean"),

                ("안정성 비용", "stability_cost_mean"),

                ("일정 변경·탈락 건수", "disrupted_surgeries_mean"),

                ("시작 이동 분", "start_shift_minutes_mean"),

                ("응급 미배정", "unassigned_emergency_mean"),

                ("엔진 ms", "engine_ms_mean"),
            ],
        ),

        "",

        "가중치가 다른 결합 목적함수는 직접 비교하지 않고 "
        "운영 비용과 안정성 비용을 분리한다.",

        "",

        # ========================================
        # Statistical Analysis
        # ========================================

        "## 6. 통계 검정",

        "",

        f"- 계산 가능한 검정: {len(valid_tests)}",

        f"- Holm 보정 후 p < 0.05: {len(significant)}",

        "",

        table(
            significant,
            [
                ("연구", "family"),

                ("수술 수", "surgeries"),

                ("응급 목표 %", "emergency_target_percent"),

                ("알고리즘", "algorithm"),

                ("CV", "cv"),

                ("시나리오", "scenario"),

                ("가중치", "weight"),

                ("지표", "metric"),

                ("시드 블록 수", "n_blocks"),

                ("음수", "wins"),

                ("동률", "ties"),

                ("양수", "losses"),

                ("평균 변화량", "mean_delta"),

                ("보정 p", "p_holm"),
            ],
        ),

        "",

        "유의한 차이는 개선과 악화를 모두 포함할 수 있다. "
        "유의하지 않다고 동등성이 증명되는 것은 아니다.",

        "",

        # ========================================
        # Recommendation
        # ========================================

        "## 7. 확장성과 경험적 추천",

        "",

        table(
            recommendations,

            condition + [
                ("제한 ms", "time_limit_ms"),

                ("상태", "status"),

                ("알고리즘", "algorithm"),

                ("예산", "budget"),

                ("평균 목적함수", "mean_objective"),

                ("P95 wall ms", "p95_wall_ms"),
            ],
        ),

        "",

        "P95 실행시간 조건을 충족한 측정된 후보에서 "
        "응급 미배정, 전체 미배정, 목적함수,",

        "P95 실행시간 순으로 비교한다. "
        "NO_MATCH는 해당 조건에 맞는 관측 후보가 없다는 뜻이다.",

        "",

        "### 강건성 계산 비용",

        "",

        table(
            overhead,

            condition + [
                ("SA ms", "sa_ms"),

                ("Robust SA ms", "robust_ms"),

                ("실행시간 비율", "overhead_ratio"),

                ("시나리오 평가 수", "scenario_evaluations"),
            ],
        ),

        "",

        # ========================================
        # Research Limitations
        # ========================================

        "## 8. 연구 해석과 한계",

        "",

        "- 강건성 개선 여부는 CV와 문제 조건에 따라 판단해야 한다.",

        "- 미배정 차이가 목적함수 차이에 크게 영향을 줄 수 있다.",

        "- 계산 예산은 후보 평가 횟수로, 실제 실행시간과 동일하지 않다.",

        "- 합성 데이터 연구이므로 임상적 성능을 주장하지 않는다.",

        "",

        # ========================================
        # Research Provenance
        # ========================================

        "## 9. 근거 파일",

        "",

        f"- 분석 디렉터리: `{analysis}`",

        f"- 확장성 분석 디렉터리: `{sweep}`",

        f"- 분석 manifest SHA-256: "
        f"`{file_hash(analysis / 'analysis_manifest.json')}`",

        f"- 확장성 manifest SHA-256: "
        f"`{file_hash(sweep / 'manifest.json')}`",

        f"- 분석 Python: "
        f"{manifest.get('python', 'unknown')}",

        f"- 분석 Git 정보: "
        f"{manifest.get('git', {})}",

        "",
    ]

    return "\n".join(lines)


# ========================================
# Main
# ========================================

def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima research report generator"
    )

    parser.add_argument(
        "--profile",
        choices=["pilot", "full"],
        default="full",
    )

    parser.add_argument(
        "--cpp-only",
        action="store_true",
    )

    parser.add_argument(
        "--root",
        type=Path,
        default=ROOT / "data/results/phase16",
    )

    parser.add_argument(
        "--output",
        type=Path,
    )

    args = parser.parse_args()

    try:

        root = args.root.resolve()

        paths = layout(
            root,
            args.profile,
            args.cpp_only,
        )

        lock_path = (
            paths["state"].parent
            / f".{args.profile}.lock"
        )

        require(
            paths["state"].is_dir(),
            "Pipeline has not started",
        )

        with lock_path.open("a") as lock:

            fcntl.flock(
                lock,
                fcntl.LOCK_SH | fcntl.LOCK_NB,
            )

            plan, summaries = validate_inputs(
                paths,
                args.profile,
                args.cpp_only,
            )

            validate_state(
                paths,
                args.profile,
                args.cpp_only,
                plan,
                summaries,
            )

            report = render_report(
                paths,
                args.profile,
                args.cpp_only,
                plan,
                summaries,
            )

            output = (
                args.output

                or root / "reports"
                / paths["state"].name
                / "report.md"

            ).resolve()

            output.parent.mkdir(
                parents=True,
                exist_ok=True,
            )

            if output.exists():

                require(
                    output.read_text(
                        encoding="utf-8"
                    ) == report,

                    "Report exists with different content; "
                    "choose a new --output",
                )

            else:

                with output.open(
                    "x",
                    encoding="utf-8",
                ) as f:

                    f.write(report)

            print(
                f"[SUCCESS] Report: {output}"
            )

        return 0

    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        RuntimeError,
    ) as e:

        print(
            f"[FAIL] {e}",
            file=sys.stderr,
        )

        return 1


if __name__ == "__main__":
    raise SystemExit(main())