import argparse
import csv
import sys

from io import StringIO
from pathlib import Path

from exact_solver.compare_main import (
    fingerprint,
    run_capture,
    run_baselines,
    run_exact_solver,
    verify_exact,
    make_exact_row,
    compare_results,
    print_results
)


ROOT = Path(__file__).resolve().parents[1]


# 개별 메타휴리스틱 실행
def run_algorithm(command, expected_name):

    output = run_capture(command)

    rows = list(
        csv.DictReader(StringIO(output))
    )

    if (
        len(rows) != 1
        or rows[0]["algorithm"] != expected_name
    ):
        raise ValueError(
            f"Unexpected result: {expected_name}"
        )

    return rows[0]


# CSV 저장
def save_results(rows, path):

    path.parent.mkdir(
        parents=True,
        exist_ok=True
    )

    fields = list(
        dict.fromkeys(
            key
            for row in rows
            for key in row
        )
    )

    with path.open(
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


# 휴리스틱 비교 결과 출력
def print_heuristics(rows):

    print()
    print("=" * 76)

    print(
        f"{'Algorithm':<12}"
        f"{'Objective':>16}"
        f"{'Candidates':>14}"
        f"{'Time (ms)':>16}"
        f"{'Unassigned':>14}"
    )

    print("-" * 76)

    for row in rows:

        print(
            f"{row['algorithm']:<12}"
            f"{float(row['objective']):>16.2f}"
            f"{row['candidates']:>14}"
            f"{float(row['elapsed_ms']):>16.3f}"
            f"{row['unassigned']:>14}"
        )

    print("=" * 76)


def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima Integrated Benchmark"
    )

    parser.add_argument("input")
    parser.add_argument("output")

    parser.add_argument(
        "--budget",
        type=int,
        default=200
    )

    parser.add_argument(
        "--seed",
        type=int,
        default=42
    )

    parser.add_argument(
        "--population",
        type=int,
        default=16
    )

    parser.add_argument(
        "--mutation",
        type=float,
        default=0.20
    )

    parser.add_argument(
        "--local-trials",
        type=int,
        default=1
    )

    parser.add_argument(
        "--tournament",
        type=int,
        default=3
    )

    parser.add_argument(
        "--temperature",
        type=float,
        default=200
    )

    parser.add_argument(
        "--cooling",
        type=float,
        default=0.98
    )

    parser.add_argument(
        "--build-dir",
        default=str(
            ROOT / "engine" / "build-release"
        )
    )

    # CP-SAT은 선택적으로 실행
    parser.add_argument(
        "--exact-output",
        default=None
    )

    parser.add_argument(
        "--time-limit",
        type=float,
        default=10.0
    )

    parser.add_argument(
        "--workers",
        type=int,
        default=1
    )

    args = parser.parse_args()

    try:

        if (
            args.budget < 1
            or args.population < 2
            or args.tournament < 1
            or args.local_trials < 1
            or not 0 <= args.mutation <= 1
            or not 0 <= args.seed <= 2**31 - 1
            or args.workers < 1
            or not args.time_limit > 0
        ):
            raise ValueError(
                "Invalid benchmark configuration"
            )

        problem = Path(args.input).resolve()
        output = Path(args.output).resolve()
        build = Path(args.build_dir).resolve()

        paths = [problem, output]

        exact_path = None

        if args.exact_output:

            exact_path = Path(
                args.exact_output
            ).resolve()

            paths.append(exact_path)

        if len(set(paths)) != len(paths):

            raise ValueError(
                "Input and output paths must differ"
            )

        input_hash = fingerprint(problem)

        baseline = build / "oroptima_benchmark"
        sa = build / "oroptima_sa"
        ga = build / "oroptima_ga"
        verifier = build / "oroptima_verify_exact"

        executables = [baseline, sa, ga]

        if exact_path:
            executables.append(verifier)

        for executable in executables:

            if not executable.is_file():

                raise FileNotFoundError(
                    f"Executable not found: {executable}"
                )

        # 1. 기존 Baseline 알고리즘
        print(
            "[STEP 1] Running baselines...",
            flush=True
        )

        rows = run_baselines(
            baseline,
            problem,
            args.budget
        )

        # 2. Simulated Annealing
        print(
            "[STEP 2] Running SA...",
            flush=True
        )

        rows.append(
            run_algorithm(
                [
                    sa,
                    problem,
                    args.budget,
                    args.seed,
                    args.temperature,
                    args.cooling
                ],
                "SA"
            )
        )

        # 3. 순수 Genetic Algorithm
        print(
            "[STEP 3] Running GA...",
            flush=True
        )

        rows.append(
            run_algorithm(
                [
                    ga,
                    problem,
                    args.budget,
                    args.seed,
                    args.population,
                    args.mutation,
                    0,
                    args.tournament
                ],
                "GA"
            )
        )

        # 4. Genetic Algorithm + Local Search
        print(
            "[STEP 4] Running GA+LS...",
            flush=True
        )

        rows.append(
            run_algorithm(
                [
                    ga,
                    problem,
                    args.budget,
                    args.seed,
                    args.population,
                    args.mutation,
                    args.local_trials,
                    args.tournament
                ],
                "GA+LS"
            )
        )

        # 5. 선택적 CP-SAT 실행 및 검증
        if exact_path:

            print(
                "[STEP 5] Running CP-SAT...",
                flush=True
            )

            raw = run_exact_solver(
                problem,
                exact_path,
                args.time_limit,
                args.workers,
                args.seed
            )

            verified = verify_exact(
                verifier,
                problem,
                exact_path
            )

            exact_row = make_exact_row(
                verified,
                raw
            )

            rows = compare_results(
                rows,
                exact_row,
                verified
            )

        # 6. 입력 데이터 변경 여부 검사
        if fingerprint(problem) != input_hash:

            raise ValueError(
                "Input dataset changed during benchmark"
            )

        # 7. 실험 설정 기록
        for row in rows:

            row["input_sha256"] = input_hash
            row["requested_budget"] = args.budget

            row["seed"] = (
                args.seed
                if row["algorithm"] in [
                    "SA", "GA", "GA+LS", "CP-SAT"
                ]
                else ""
            )

            row["population"] = (
                args.population
                if row["algorithm"] in ["GA", "GA+LS"]
                else ""
            )

            row["mutation_rate"] = (
                args.mutation
                if row["algorithm"] in ["GA", "GA+LS"]
                else ""
            )

            row["local_search_trials"] = (
                args.local_trials
                if row["algorithm"] == "GA+LS"
                else 0
                if row["algorithm"] == "GA"
                else ""
            )

            row["tournament_size"] = (
                args.tournament
                if row["algorithm"] in ["GA", "GA+LS"]
                else ""
            )

            row["initial_temperature"] = (
                args.temperature
                if row["algorithm"] == "SA"
                else ""
            )

            row["cooling_rate"] = (
                args.cooling
                if row["algorithm"] == "SA"
                else ""
            )

            row["cp_sat_workers"] = (
                args.workers if exact_path else ""
            )

            row["cp_sat_time_limit_sec"] = (
                args.time_limit if exact_path else ""
            )

        # 8. 결과 저장
        save_results(rows, output)

        if exact_path:
            print_results(rows)
        else:
            print_heuristics(rows)

        print(
            f"[SUCCESS] Saved: {output}"
        )

        return 0

    except KeyboardInterrupt:

        print(
            "\n[INFO] Benchmark interrupted.",
            file=sys.stderr
        )

        return 130

    except Exception as error:

        print(
            f"[ERROR] {error}",
            file=sys.stderr
        )

        return 1


if __name__ == "__main__":

    sys.exit(main())