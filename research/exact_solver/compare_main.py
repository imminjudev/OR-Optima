import argparse
import csv
import hashlib
import json
import subprocess
import sys

from decimal import Decimal
from io import StringIO
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]

TOLERANCE = Decimal("0.000001")


# ========================================
# 목적함수 격차 계산
# ========================================

def calculate_gap(objective, reference):

    objective = Decimal(str(objective))
    reference = Decimal(str(reference))

    if (
        not objective.is_finite()
        or not reference.is_finite()
        or objective < 0
        or reference < 0
    ):
        raise ValueError("Invalid objective or reference")

    difference = objective - reference

    if difference < -TOLERANCE:

        raise ValueError(
            "Objective is below the reference bound"
        )

    absolute_gap = max(
        Decimal(0),
        difference
    )

    if reference == 0:

        return absolute_gap, None

    relative_gap = (
        absolute_gap / reference * 100
    )

    return absolute_gap, relative_gap


# ========================================
# 파일 SHA-256 계산
# ========================================

def fingerprint(path):

    return hashlib.sha256(
        path.read_bytes()
    ).hexdigest()


# ========================================
# 외부 실행 프로그램 호출
# ========================================

def run_capture(command):

    completed = subprocess.run(
        [str(value) for value in command],
        check=True,
        stdout=subprocess.PIPE,
        text=True
    )

    return completed.stdout


# ========================================
# CP-SAT 실행
# ========================================

def run_exact_solver(
    problem_path,
    result_path,
    time_limit,
    workers,
    seed
):

    script = (
        ROOT
        / "research"
        / "exact_solver"
        / "solve_main.py"
    )

    subprocess.run(
        [
            sys.executable,
            str(script),
            str(problem_path),
            str(result_path),
            "--time-limit",
            str(time_limit),
            "--workers",
            str(workers),
            "--seed",
            str(seed)
        ],
        check=True
    )

    return json.loads(
        result_path.read_text(
            encoding="utf-8"
        ),
        parse_float=Decimal
    )


# ========================================
# C++ 교차 검증
# ========================================

def verify_exact(
    executable,
    problem_path,
    result_path
):

    output = run_capture([
        executable,
        problem_path,
        result_path
    ])

    result = json.loads(
        output,
        parse_float=Decimal
    )

    if result["verified"] is not True:

        raise ValueError(
            "Exact solution verification failed"
        )

    return result


# ========================================
# C++ Baseline 실행
# ========================================

def run_baselines(
    executable,
    problem_path,
    greedy_budget
):

    output = run_capture([
        executable,
        problem_path,
        "all",
        greedy_budget
    ])

    rows = list(
        csv.DictReader(
            StringIO(output)
        )
    )

    expected = {
        "FIFO",
        "SPT",
        "Priority",
        "Greedy"
    }

    actual = {
        row["algorithm"]
        for row in rows
    }

    if actual != expected or len(rows) != 4:

        raise ValueError(
            "Unexpected baseline benchmark results"
        )

    return rows


# ========================================
# CP-SAT 비교용 행 생성
# ========================================

def make_exact_row(
    verified,
    raw
):

    return {
        "algorithm": "CP-SAT",

        "assigned": verified["assigned"],

        "unassigned": verified["unassigned"],

        "unassigned_emergency":
            verified["unassigned_emergency"],

        "completion_pct":
            verified["completion_pct"],

        "utilization_pct":
            verified["utilization_pct"],

        "idle_min":
            verified["idle_min"],

        "overtime_resource_min":
            verified["overtime_resource_min"],

        "elective_wait_min":
            verified["elective_wait_min"],

        "emergency_wait_min":
            verified["emergency_wait_min"],

        "objective":
            verified["objective"],

        # CP-SAT 탐색 횟수는 휴리스틱의
        # 후보 평가 횟수와 직접 비교하지 않는다.
        "candidates": "",

        "elapsed_ms":
            raw["totalOptimizationMs"]
    }


# ========================================
# 비교 결과 계산
# ========================================

def compare_results(
    baselines,
    exact_row,
    verified
):

    optimal = verified["proven_optimal"]

    best_bound = Decimal(
        str(verified["best_bound"])
    )

    exact_objective = Decimal(
        str(verified["objective"])
    )

    # 목적함수는 음수가 될 수 없으므로
    # 음수 하한은 0으로 강화한다.
    if optimal:

        reference = exact_objective
        reference_type = "optimal"

    else:

        reference = max(
            Decimal(0),
            best_bound
        )

        reference_type = "lower_bound"

    rows = [
        dict(row)
        for row in baselines
    ]

    rows.append(
        dict(exact_row)
    )

    for row in rows:

        objective = Decimal(
            str(row["objective"])
        )

        absolute, relative = calculate_gap(
            objective,
            reference
        )

        row["cp_sat_status"] = verified["status"]

        row["cp_sat_objective"] = exact_objective

        row["best_bound"] = best_bound

        row["gap_reference_type"] = reference_type

        row["gap_reference_value"] = reference

        row["absolute_gap"] = absolute

        row["relative_gap_pct"] = (
            ""
            if relative is None
            else f"{relative:.6f}"
        )

    return rows


# ========================================
# CSV 결과 저장
# ========================================

def save_csv(
    rows,
    output_path
):

    fields = [
        "algorithm",
        "assigned",
        "unassigned",
        "unassigned_emergency",
        "completion_pct",
        "utilization_pct",
        "idle_min",
        "overtime_resource_min",
        "elective_wait_min",
        "emergency_wait_min",
        "objective",
        "candidates",
        "elapsed_ms",
        "cp_sat_status",
        "cp_sat_objective",
        "best_bound",
        "gap_reference_type",
        "gap_reference_value",
        "absolute_gap",
        "relative_gap_pct",
        "input_sha256",
        "cp_sat_workers",
        "cp_sat_seed",
        "cp_sat_time_limit_sec"
    ]

    output_path.parent.mkdir(
        parents=True,
        exist_ok=True
    )

    with output_path.open(
        "w",
        newline="",
        encoding="utf-8"
    ) as file:

        writer = csv.DictWriter(
            file,
            fieldnames=fields
        )

        writer.writeheader()

        writer.writerows(rows)


# ========================================
# 터미널 결과 출력
# ========================================

def print_results(rows):

    print()
    print("=" * 78)
    print(" OR-Optima Exact Optimization Benchmark")
    print("=" * 78)

    print(
        f"{'Algorithm':<12}"
        f"{'Objective':>16}"
        f"{'Gap (%)':>14}"
        f"{'Time (ms)':>16}"
        f"{'Unassigned':>14}"
    )

    print("-" * 78)

    for row in rows:

        objective = Decimal(
            str(row["objective"])
        )

        elapsed = Decimal(
            str(row["elapsed_ms"])
        )

        gap = row["relative_gap_pct"]

        if gap == "":
            gap = "N/A"
        else:
            gap = f"{Decimal(gap):.2f}"

        print(
            f"{row['algorithm']:<12}"
            f"{objective:>16.2f}"
            f"{gap:>14}"
            f"{elapsed:>16.3f}"
            f"{row['unassigned']:>14}"
        )

    print("-" * 78)

    print(
        "CP-SAT Status :",
        rows[0]["cp_sat_status"]
    )

    print(
        "Best Bound    :",
        rows[0]["best_bound"]
    )

    print(
        "Gap Reference :",
        rows[0]["gap_reference_type"]
    )

    print("=" * 78)


# ========================================
# Main
# ========================================

def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima Exact Solver Benchmark"
    )

    parser.add_argument("input")
    parser.add_argument("exact_output")
    parser.add_argument("csv_output")

    parser.add_argument(
        "--time-limit",
        type=float,
        default=60.0
    )

    parser.add_argument(
        "--workers",
        type=int,
        default=1
    )

    parser.add_argument(
        "--seed",
        type=int,
        default=42
    )

    parser.add_argument(
        "--greedy-budget",
        type=int,
        default=16
    )

    parser.add_argument(
        "--build-dir",
        default=str(
            ROOT / "engine" / "build-release"
        )
    )

    args = parser.parse_args()

    try:

        problem_path = Path(
            args.input
        ).resolve()

        exact_path = Path(
            args.exact_output
        ).resolve()

        csv_path = Path(
            args.csv_output
        ).resolve()

        build_dir = Path(
            args.build_dir
        ).resolve()

        if len({
            problem_path,
            exact_path,
            csv_path
        }) != 3:

            raise ValueError(
                "Input and output paths must differ"
            )

        if args.greedy_budget <= 0:

            raise ValueError(
                "Greedy budget must be positive"
            )

        verify_executable = (
            build_dir / "oroptima_verify_exact"
        )

        benchmark_executable = (
            build_dir / "oroptima_benchmark"
        )

        for executable in [
            verify_executable,
            benchmark_executable
        ]:

            if not executable.is_file():

                raise FileNotFoundError(
                    f"Executable not found: {executable}"
                )

        # 1. 입력 데이터 식별
        input_hash = fingerprint(problem_path)

        # 2. CP-SAT 새로 실행
        print("[STEP 1] Running CP-SAT...", flush=True)

        raw = run_exact_solver(
            problem_path,
            exact_path,
            args.time_limit,
            args.workers,
            args.seed
        )

        # 3. C++ 교차 검증
        print("[STEP 2] Verifying exact solution...", flush=True)

        verified = verify_exact(
            verify_executable,
            problem_path,
            exact_path
        )

        # 4. 기존 알고리즘 실행
        print("[STEP 3] Running baseline algorithms...", flush=True)

        baselines = run_baselines(
            benchmark_executable,
            problem_path,
            args.greedy_budget
        )

        # 5. 입력 데이터 변경 검사
        if fingerprint(problem_path) != input_hash:

            raise ValueError(
                "Input dataset changed during benchmark"
            )

        # 6. 비교 데이터 생성
        exact_row = make_exact_row(
            verified,
            raw
        )

        rows = compare_results(
            baselines,
            exact_row,
            verified
        )

        # 7. 실험 환경 정보 기록
        for row in rows:

            row["input_sha256"] = input_hash

            row["cp_sat_workers"] = args.workers

            row["cp_sat_seed"] = args.seed

            row["cp_sat_time_limit_sec"] = (
                args.time_limit
            )

        # 8. CSV 저장
        print("[STEP 4] Saving benchmark results...", flush=True)

        save_csv(
            rows,
            csv_path
        )

        print_results(rows)

        print(f"[SUCCESS] Saved: {csv_path}")

        return 0

    except Exception as error:

        print(
            f"[ERROR] {error}",
            file=sys.stderr
        )

        return 1


if __name__ == "__main__":

    sys.exit(main())