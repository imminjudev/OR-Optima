import argparse
import json
import sys

from pathlib import Path
from time import perf_counter

from cp_sat_solver import ExactSolver


def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima CP-SAT Exact Solver"
    )

    parser.add_argument(
        "input",
        help="Input problem JSON file"
    )

    parser.add_argument(
        "output",
        help="Output result JSON file"
    )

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

    args = parser.parse_args()

    try:

        # 1. JSON 입력 데이터 읽기
        input_path = Path(args.input)

        document = json.loads(
            input_path.read_text(encoding="utf-8")
        )

        if document["schemaVersion"] != 1:
            raise ValueError("Unsupported schema version")

        problem = document["problem"]

        # 2. CP-SAT 모델 생성
        build_start = perf_counter()

        solver = ExactSolver(problem)

        build_ms = (
            perf_counter() - build_start
        ) * 1000.0

        # 3. 최적화 실행
        result = solver.solve(
            time_limit=args.time_limit,
            workers=args.workers,
            seed=args.seed
        )

        result["modelBuildMs"] = build_ms

        result["totalOptimizationMs"] = (
            build_ms + result["elapsedMs"]
        )

        # 4. JSON 결과 저장
        output_path = Path(args.output)

        output_path.parent.mkdir(
            parents=True,
            exist_ok=True
        )

        output_path.write_text(
            json.dumps(
                result,
                indent=4,
                ensure_ascii=False
            ) + "\n",
            encoding="utf-8"
        )

        # 5. 실행 결과 출력
        print("=" * 40)
        print(" OR-Optima CP-SAT Exact Solver")
        print("=" * 40)

        print(f"Problem ID     : {result['problemId']}")
        print(f"Status         : {result['status']}")
        print(f"Proven Optimal : {result['provenOptimal']}")
        print(f"Assigned       : {result['assigned']}")
        print(f"Unassigned     : {result['unassigned']}")
        print(f"Objective      : {result['objective']}")
        print(f"Best Bound     : {result['bestBound']}")

        print(
            f"Model Build    : "
            f"{result['modelBuildMs']:.3f} ms"
        )

        print(
            f"Solver Time    : "
            f"{result['elapsedMs']:.3f} ms"
        )

        print(
            f"Total Time     : "
            f"{result['totalOptimizationMs']:.3f} ms"
        )

        print(f"Workers        : {result['workers']}")
        print(f"Seed           : {result['seed']}")
        print(f"Output         : {output_path}")

        print("=" * 40)

        if result["status"] == "OPTIMAL":
            print("[SUCCESS] Optimal solution proven.")
            return 0

        if result["status"] == "FEASIBLE":
            print("[SUCCESS] Feasible solution found.")
            return 0

        print("[INFO] No solution returned.")

        return 2

    except Exception as e:

        print(
            f"[ERROR] {e}",
            file=sys.stderr
        )

        return 1


if __name__ == "__main__":

    sys.exit(main())