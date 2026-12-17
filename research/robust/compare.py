import argparse
import csv
import hashlib
import json
import math
import subprocess
import sys

from pathlib import Path


def read_json(path):
    return json.loads(
        path.read_text(encoding="utf-8")
    )


def write_json(path, value):
    path.write_text(
        json.dumps(
            value,
            indent=2,
            allow_nan=False,
        ) + "\n",
        encoding="utf-8",
    )


def write_csv(path, rows):
    with path.open(
        "w",
        newline="",
        encoding="utf-8",
    ) as f:
        writer = csv.DictWriter(
            f,
            fieldnames=list(rows[0]),
        )

        writer.writeheader()
        writer.writerows(rows)


def require(condition, message):
    if not condition:
        raise ValueError(message)


# ========================================
# C++ CLI 실행
# ========================================

def run_command(command, log_path, timeout):
    print(
        "[RUN]",
        subprocess.list2cmdline(command),
        flush=True,
    )

    result = subprocess.run(
        command,
        capture_output=True,
        text=True,
        timeout=timeout,
    )

    log_path.write_text(
        result.stdout + "\n" + result.stderr,
        encoding="utf-8",
    )

    if result.returncode != 0:
        raise RuntimeError(
            f"Command failed ({result.returncode}): {log_path}"
        )


# ========================================
# 경험적 CVaR 계산
# ========================================

def upper_tail_mean(values, fraction):
    ordered = sorted(
        values,
        reverse=True,
    )

    mass = len(ordered) * fraction

    if mass <= 1:
        return ordered[0]

    full = min(
        len(ordered),
        math.floor(mass),
    )

    pieces = [
        value / mass
        for value in ordered[:full]
    ]

    if full < len(ordered):
        pieces.append(
            ordered[full] *
            ((mass - full) / mass)
        )

    return math.fsum(pieces)


# ========================================
# 알고리즘별 검증 결과 요약
# ========================================

def summarize(solution, simulation, args):
    s = simulation["summary"]

    r = simulation["risk"]

    nominal = simulation["planned"]["objective"]

    mean = s["objective"]["mean"]

    cvar = upper_tail_mean(
        [
            t["objective"]
            for t in simulation["trials"]
        ],
        args.tail_fraction,
    )

    risk_adjusted = (
        mean +
        args.beta * (cvar - mean)
    )

    validation_objective = (
        nominal +
        args.alpha * (risk_adjusted - nominal)
    )

    return {
        "problemId": solution["problemId"],
        "algorithm": solution["algorithm"],

        "searchSeed": args.search_seed,
        "trainingSeed": args.training_seed,
        "validationSeed": args.validation_seed,
        "validationTrials": args.trials,

        "candidateEvaluations":
            solution["candidateEvaluations"],

        "scenarioEvaluations":
            solution.get("scenarioEvaluations", 0),

        "solveElapsedMs":
            solution["elapsedMs"],

        "simulationElapsedMs":
            simulation["elapsedMs"],

        "plannedObjective":
            nominal,

        "trainingRobustObjective":
            solution.get("robustObjective"),

        "validationMeanObjective":
            mean,

        "validationStdDevObjective":
            s["objective"]["sampleStdDev"],

        "validationP95Objective":
            s["objective"]["p95"],

        "validationCVaR":
            cvar,

        "validationRobustObjective":
            validation_objective,

        "validationMeanOvertimeMinutes":
            s["overtimeMinutes"]["mean"],

        "validationP95OvertimeMinutes":
            s["overtimeMinutes"]["p95"],

        "validationMeanCancelledSurgeries":
            s["cancelledSurgeries"]["mean"],

        "validationMeanEmergencyWaitingMinutes":
            s["emergencyWaitingMinutes"]["mean"],

        "validationMeanUtilizationPercent":
            s["utilizationPercent"]["mean"],

        "validationMeanCompletionPercent":
            s["completionPercent"]["mean"],

        "validationAnyCancellationProbability":
            r["anyCancellationProbability"],

        "validationAnyDelayProbability":
            r["anyDelayProbability"],

        "validationAllCompletedProbability":
            r["allSurgeriesCompletedProbability"],
    }


# ========================================
# 실험 결과 및 설정 검증
# ========================================

def check_outputs(
    solution,
    simulation,
    algorithm,
    problem_id,
    args,
):
    require(
        solution["problemId"] ==
            simulation["problemId"] ==
            problem_id

        and solution["algorithm"] ==
            simulation["algorithm"] ==
            algorithm

        and solution["status"] == "FEASIBLE"
        and solution["verified"] is True

        and simulation["status"] == "COMPLETED"
        and simulation["verified"] is True,

        "Invalid solution or validation metadata",
    )

    require(
        solution["seed"] == args.search_seed
        and solution["budget"] == args.budget

        and simulation["config"]["seed"] ==
            args.validation_seed

        and simulation["config"]["trials"] ==
            args.trials

        and simulation["completedTrials"] ==
            args.trials

        and len(simulation["trials"]) ==
            args.trials,

        "Search or validation configuration mismatch",
    )

    expected_cv = dict(zip(
        (
            "generalSurgeryCv",
            "orthopedicsCv",
            "cardiacSurgeryCv",
        ),
        args.cv,
    ))

    require(
        simulation["config"]["uncertainty"] ==
            expected_cv,
        "Validation uncertainty mismatch",
    )

    require(
        math.isclose(
            solution["objective"],
            simulation["planned"]["objective"],
            rel_tol=1e-12,
            abs_tol=1e-9,
        ),
        "Nominal objective mismatch",
    )

    if algorithm == "robust-sa":
        c = solution["robustness"]

        require(
            c["scenarioCount"] == args.scenarios

            and c["scenarioSeed"] ==
                args.training_seed

            and c["robustnessWeight"] ==
                args.alpha

            and c["tailWeight"] ==
                args.beta

            and c["tailFraction"] ==
                args.tail_fraction

            and c["uncertainty"] ==
                expected_cv

            and solution["scenarioEvaluations"] ==
                solution["candidateEvaluations"] *
                args.scenarios,

            "Robust training configuration mismatch",
        )


# ========================================
# 대응 표본 데이터 생성
# ========================================

def paired_results(sa, robust):
    a = sa["trials"]

    b = robust["trials"]

    require(
        len(a) == len(b) and len(a) > 0,
        "Trial count mismatch",
    )

    rows = []

    for index, (x, y) in enumerate(
        zip(a, b),
        start=1,
    ):
        require(
            x["trial"] == y["trial"] == index

            and x["sampledTotalDurationMinutes"] ==
                y["sampledTotalDurationMinutes"],

            f"Scenario duration total mismatch at trial {index}",
        )

        rows.append({
            "trial": index,

            "sampledTotalDurationMinutes":
                x["sampledTotalDurationMinutes"],

            "saObjective":
                x["objective"],

            "robustObjective":
                y["objective"],

            "objectiveDelta":
                y["objective"] - x["objective"],

            "saOvertimeMinutes":
                x["overtimeMinutes"],

            "robustOvertimeMinutes":
                y["overtimeMinutes"],

            "overtimeDelta":
                y["overtimeMinutes"] -
                x["overtimeMinutes"],

            "saCancelledSurgeries":
                x["cancelledSurgeries"],

            "robustCancelledSurgeries":
                y["cancelledSurgeries"],

            "cancelledDelta":
                y["cancelledSurgeries"] -
                x["cancelledSurgeries"],
        })

    return rows


# ========================================
# 명령행 인수
# ========================================

def parse_args():
    parser = argparse.ArgumentParser(
        description="Paired holdout comparison of SA and Robust SA"
    )

    parser.add_argument(
        "problem",
        type=Path,
    )

    parser.add_argument(
        "output_dir",
        type=Path,
    )

    parser.add_argument(
        "--solve",
        default="engine/build-release/oroptima_solve",
    )

    parser.add_argument(
        "--simulate",
        default="engine/build-release/oroptima_simulate",
    )

    parser.add_argument(
        "--budget",
        type=int,
        default=200,
    )

    parser.add_argument(
        "--search-seed",
        type=int,
        default=42,
    )

    parser.add_argument(
        "--training-seed",
        type=int,
        default=4242,
    )

    parser.add_argument(
        "--validation-seed",
        type=int,
        default=9001,
    )

    parser.add_argument(
        "--scenarios",
        type=int,
        default=32,
    )

    parser.add_argument(
        "--trials",
        type=int,
        default=1000,
    )

    parser.add_argument(
        "--alpha",
        type=float,
        default=0.5,
    )

    parser.add_argument(
        "--beta",
        type=float,
        default=0.25,
    )

    parser.add_argument(
        "--tail-fraction",
        type=float,
        default=0.10,
    )

    parser.add_argument(
        "--cv",
        nargs=3,
        type=float,
        default=[0.2, 0.2, 0.2],
    )

    parser.add_argument(
        "--timeout",
        type=float,
        default=600,
    )

    args = parser.parse_args()

    require(
        args.budget > 0,
        "Budget must be positive",
    )

    require(
        1 <= args.scenarios <= 4096,
        "Invalid training scenario count",
    )

    require(
        1 <= args.trials <= 100000,
        "Invalid validation trial count",
    )

    for seed in (
        args.search_seed,
        args.training_seed,
        args.validation_seed,
    ):
        require(
            0 <= seed <= 4294967295,
            "Seed outside uint32 range",
        )

    require(
        args.training_seed != args.validation_seed,
        "Training and validation seeds must differ",
    )

    require(
        0 <= args.alpha <= 1
        and 0 <= args.beta <= 1,
        "Invalid weights",
    )

    require(
        0 < args.tail_fraction <= 1,
        "Invalid tail fraction",
    )

    require(
        all(
            math.isfinite(v) and v >= 0
            for v in args.cv
        ),
        "Invalid CV",
    )

    require(
        math.isfinite(args.timeout)
        and args.timeout > 0,
        "Invalid timeout",
    )

    return args


# ========================================
# 비교 실험
# ========================================

def compare(args):
    problem = args.problem.resolve(strict=True)

    solver = Path(args.solve).resolve(strict=True)

    simulator = Path(args.simulate).resolve(strict=True)

    problem_id = read_json(problem)["problem"]["id"]

    # 새 디렉토리만 사용해 기존 실험을 보호한다.
    out = args.output_dir.resolve()

    out.mkdir(
        parents=True,
        exist_ok=False,
    )

    digest = hashlib.sha256(
        problem.read_bytes()
    ).hexdigest()

    manifest = {
        "schemaVersion": 1,

        "status": "RUNNING",

        "problem": str(problem),
        "problemId": problem_id,
        "problemSha256": digest,

        "solver": str(solver),
        "simulator": str(simulator),

        "config": {
            "budget": args.budget,

            "searchSeed": args.search_seed,
            "trainingSeed": args.training_seed,
            "validationSeed": args.validation_seed,

            "scenarios": args.scenarios,
            "trials": args.trials,

            "alpha": args.alpha,
            "beta": args.beta,
            "tailFraction": args.tail_fraction,

            "cv": args.cv,

            "timeout": args.timeout,
        },

        "commands": [],
    }

    manifest_path = out / "manifest.json"

    write_json(
        manifest_path,
        manifest,
    )

    def execute(command, log_name):
        command = list(map(str, command))

        manifest["commands"].append(command)

        write_json(
            manifest_path,
            manifest,
        )

        run_command(
            command,
            out / log_name,
            args.timeout,
        )

    try:
        solutions = {}

        simulations = {}

        # 1. 일반 SA와 Robust SA 실행
        for algorithm in ("sa", "robust-sa"):
            solution_path = (
                out / f"{algorithm}_solution.json"
            )

            simulation_path = (
                out / f"{algorithm}_validation.json"
            )

            command = [
                solver,
                problem,
                algorithm,
                solution_path,
                args.budget,
                args.search_seed,
            ]

            if algorithm == "robust-sa":
                command += [
                    args.scenarios,
                    args.training_seed,

                    args.alpha,
                    args.beta,
                    args.tail_fraction,

                    *args.cv,
                ]

            execute(
                command,
                f"{algorithm}_solve.log",
            )

            # 2. 동일한 독립 시나리오에서 평가
            execute(
                [
                    simulator,
                    problem,
                    solution_path,
                    simulation_path,

                    args.trials,
                    args.validation_seed,

                    *args.cv,
                ],
                f"{algorithm}_validation.log",
            )

            solutions[algorithm] = read_json(
                solution_path
            )

            simulations[algorithm] = read_json(
                simulation_path
            )

            check_outputs(
                solutions[algorithm],
                simulations[algorithm],
                algorithm,
                problem_id,
                args,
            )

        # 실험 중 문제 데이터가 변경되지 않았는지 확인
        require(
            hashlib.sha256(
                problem.read_bytes()
            ).hexdigest() == digest,

            "Problem file changed during comparison",
        )

        # 3. 알고리즘별 요약 결과
        rows = [
            summarize(
                solutions[a],
                simulations[a],
                args,
            )
            for a in ("sa", "robust-sa")
        ]

        # 4. 대응 표본 비교
        paired = paired_results(
            simulations["sa"],
            simulations["robust-sa"],
        )

        deltas = [
            row["objectiveDelta"]
            for row in paired
        ]

        comparison = {
            "pairedTrialCount":
                len(paired),

            "sampledDurationTotalsMatched":
                True,

            "meanPairedObjectiveDelta":
                math.fsum(deltas) / len(deltas),

            "robustBetterFraction":
                sum(d < 0 for d in deltas) / len(deltas),

            "equalFraction":
                sum(d == 0 for d in deltas) / len(deltas),

            "robustWorseFraction":
                sum(d > 0 for d in deltas) / len(deltas),
        }

        write_csv(
            out / "summary.csv",
            rows,
        )

        write_csv(
            out / "paired_trials.csv",
            paired,
        )

        write_json(
            out / "comparison.json",
            comparison,
        )

        manifest["status"] = "COMPLETED"

        write_json(
            manifest_path,
            manifest,
        )

        # 5. 콘솔 비교 결과
        print("\n" + "=" * 78)

        print(
            f"{'Metric':36}"
            f"{'SA':>20}"
            f"{'Robust SA':>20}"
        )

        for key in (
            "plannedObjective",
            "validationMeanObjective",
            "validationP95Objective",
            "validationCVaR",
            "validationRobustObjective",
            "validationMeanOvertimeMinutes",
            "validationAnyCancellationProbability",
            "solveElapsedMs",
        ):
            print(
                f"{key:36}"
                f"{rows[0][key]:20.4f}"
                f"{rows[1][key]:20.4f}"
            )

        print("=" * 78)

        print(
            "Mean paired delta:",
            comparison["meanPairedObjectiveDelta"],
        )

        print(
            "[SUCCESS] Comparison saved:",
            out,
        )

    except Exception as exc:
        manifest["status"] = "FAILED"

        manifest["error"] = str(exc)

        write_json(
            manifest_path,
            manifest,
        )

        raise


def main():
    try:
        compare(parse_args())

        return 0

    except (
        ValueError,
        OSError,
        RuntimeError,
        KeyError,
        subprocess.SubprocessError,
    ) as exc:
        print(
            "[FAIL]",
            exc,
            file=sys.stderr,
        )

        return 1


if __name__ == "__main__":
    sys.exit(main())