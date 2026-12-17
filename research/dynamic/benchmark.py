import argparse
import csv
import hashlib
import json
import math
import platform
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path


# 결과 JSON에서 추출할 수치 필드
NUMERIC = {
    "assigned": ("assigned",),
    "unassigned": ("unassigned",),
    "unassigned_emergency": ("metrics", "unassignedEmergency"),
    "seed_unassigned": ("seedMetrics", "unassignedSurgeries"),
    "seed_unassigned_emergency": ("seedMetrics", "unassignedEmergency"),
    "baseline_objective": ("baselineObjective",),
    "seed_objective": ("seedObjective",),
    "operational_objective": ("objective",),
    "combined_objective": ("combinedObjective",),
    "stability_cost": ("stability", "cost"),
    "changed_surgeries": ("stability", "changedSurgeries"),
    "unchanged_surgeries": ("stability", "unchangedSurgeries"),
    "dropped_surgeries": ("stability", "droppedSurgeries"),
    "newly_assigned_surgeries": ("stability", "newlyAssignedSurgeries"),
    "start_shift_minutes": ("stability", "totalStartShiftMinutes"),
    "max_shift_minutes": ("stability", "maxStartShiftMinutes"),
    "stability_percent": ("stability", "stabilityPercent"),
    "room_changes": ("stability", "roomChanges"),
    "surgeon_changes": ("stability", "surgeonChanges"),
    "nurse_changes": ("stability", "nurseChanges"),
    "equipment_changes": ("stability", "equipmentChanges"),
    "emergency_waiting_minutes": ("metrics", "emergencyWaitingMinutes"),
    "elective_waiting_minutes": ("metrics", "electiveWaitingMinutes"),
    "utilization_percent": ("metrics", "utilizationPercent"),
    "overtime_minutes": ("metrics", "totalOvertimeMinutes"),
    "candidate_evaluations": ("candidateEvaluations",),
    "engine_ms": ("elapsedMs",),
}

RAW_FIELDS = [
    "scenario", "event_file", "event_type", "occurred_at",
    "problem_id", "baseline_algorithm",
    "policy", "weight", "seed", "budget", "status",
    "return_code", "error", "result_file", "wall_ms",
    *NUMERIC,
    "complete", "operational_delta_vs_seed",
    "new_emergency_assigned", "new_emergency_wait_minutes",
]

SUMMARY_METRICS = [
    "complete",
    "unassigned",
    "unassigned_emergency",
    "operational_objective",
    "operational_delta_vs_seed",
    "stability_cost",
    "changed_surgeries",
    "dropped_surgeries",
    "start_shift_minutes",
    "stability_percent",
    "emergency_waiting_minutes",
    "new_emergency_assigned",
    "new_emergency_wait_minutes",
    "utilization_percent",
    "overtime_minutes",
    "candidate_evaluations",
    "engine_ms",
    "wall_ms",
]


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def sha256(path):
    digest = hashlib.sha256()

    with path.open("rb") as file:
        for chunk in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(chunk)

    return digest.hexdigest()


def snapshot(source, destination):
    shutil.copy2(source, destination)

    return {
        "original": str(source),
        "file": str(destination.name),
        "sha256": sha256(destination),
    }


def positive_int(value):
    number = int(value)

    if number <= 0:
        raise argparse.ArgumentTypeError("Must be positive")

    return number


def seed_value(value):
    number = int(value)

    if not 0 <= number <= 4294967295:
        raise argparse.ArgumentTypeError("Seed outside uint32 range")

    return number


def weight_value(value):
    number = float(value)

    if not math.isfinite(number) or number < 0:
        raise argparse.ArgumentTypeError("Invalid stability weight")

    return number


def positive_float(value):
    number = float(value)

    if not math.isfinite(number) or number <= 0:
        raise argparse.ArgumentTypeError("Must be finite and positive")

    return number


def parse_args():
    parser = argparse.ArgumentParser(
        description="OR-Optima dynamic scenario benchmark"
    )

    parser.add_argument(
        "--solver", type=Path,
        default=Path("engine/build-release/oroptima_reschedule")
    )
    parser.add_argument("--problem", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--events", type=Path, nargs="+", required=True)
    parser.add_argument("--output", type=Path, required=True)

    parser.add_argument(
        "--weights", type=weight_value, nargs="+",
        default=[0.0, 0.5, 1.0, 5.0, 10.0, 50.0]
    )
    parser.add_argument(
        "--seeds", type=seed_value, nargs="+",
        default=[42, 43, 44]
    )
    parser.add_argument(
        "--budget", type=positive_int, default=500
    )
    parser.add_argument(
        "--timeout", type=positive_float, default=60.0
    )

    args = parser.parse_args()

    if len(set(args.weights)) != len(args.weights):
        parser.error("Duplicate weights")

    if len(set(args.seeds)) != len(args.seeds):
        parser.error("Duplicate seeds")

    return args


def extract_number(document, keys, optional=False):
    value = document

    for key in keys:
        value = value[key]

    if value is None and optional:
        return None

    if (
        isinstance(value, bool)
        or not isinstance(value, (int, float))
        or not math.isfinite(value)
    ):
        raise ValueError(f"Invalid numeric result: {'.'.join(keys)}")

    return value


def extract_result(result, row, event):
    # 솔버가 검증한 정상 결과인지 검사
    if (
        result["schemaVersion"] != 1
        or result["problemId"] != row["problem_id"]
        or result["algorithm"] != "dynamic"
        or result["status"] != "FEASIBLE"
        or result["verified"] is not True
        or result["hasSolution"] is not True
        or result["event"] != event
        or result["currentTime"] != event["occurredAt"]
        or result["seed"] != row["seed"]
        or result["budget"] != row["budget"]
        or result["stabilityWeight"] != row["weight"]
    ):
        raise ValueError("Unexpected solver result metadata")

    values = {
        name: extract_number(
            result, keys, optional=(name == "stability_percent")
        )
        for name, keys in NUMERIC.items()
    }

    evaluations = values["candidate_evaluations"]

    if not 1 <= evaluations <= row["budget"]:
        raise ValueError("Evaluation budget violated")

    if len(result["trace"]) != evaluations:
        raise ValueError("Trace length mismatch")

    metrics = result["metrics"]

    if (
        values["assigned"] != metrics["assignedSurgeries"]
        or values["unassigned"] != metrics["unassignedSurgeries"]
        or values["assigned"] + values["unassigned"] !=
            metrics["totalSurgeries"]
        or len(result["unassignedSurgeryIds"]) != values["unassigned"]
        or len(result["schedule"]["entries"]) != values["assigned"]
    ):
        raise ValueError("Inconsistent assignment counts")

    values["complete"] = int(values["unassigned"] == 0)

    # 이벤트 후 동일한 문제의 초기 일정과 비교
    values["operational_delta_vs_seed"] = (
        values["operational_objective"] - values["seed_objective"]
    )

    if event["type"] == "emergencyArrival":
        surgery_id = event["surgery"]["id"]

        matches = [
            e for e in result["schedule"]["entries"]
            if e["surgeryId"] == surgery_id
        ]

        if len(matches) > 1:
            raise ValueError("Duplicate emergency assignment")

        values["new_emergency_assigned"] = int(bool(matches))

        if matches:
            wait = matches[0]["start"] - event["occurredAt"]

            if wait < 0:
                raise ValueError("Negative emergency waiting time")

            values["new_emergency_wait_minutes"] = wait

    return values


def execute(solver, problem, baseline, event_path,
            output, row, event, timeout):
    command = [
        str(solver), str(problem), str(baseline),
        str(event_path), str(output),
        str(row["budget"]), str(row["seed"]), str(row["weight"])
    ]

    started = time.perf_counter()

    try:
        process = subprocess.run(
            command,
            capture_output=True,
            text=True,
            timeout=timeout,
        )

        row["return_code"] = process.returncode

        if process.returncode != 0:
            row["status"] = "ERROR"
            row["error"] = (
                process.stderr.strip() or process.stdout.strip()
                or f"Exit code {process.returncode}"
            )[-2000:]

        else:
            row.update(extract_result(read_json(output), row, event))
            row["status"] = "OK"

    except subprocess.TimeoutExpired:
        row["status"] = "TIMEOUT"
        row["error"] = f"Exceeded {timeout} seconds"

    except OSError as error:
        row["status"] = "IO_ERROR"
        row["error"] = str(error)

    except (ValueError, KeyError, TypeError, IndexError, OverflowError) as error:
        row["status"] = "INVALID_OUTPUT"
        row["error"] = str(error)

    finally:
        row["wall_ms"] = (time.perf_counter() - started) * 1000

        if output.exists():
            row["result_file"] = f"runs/{output.name}"

    return row


def write_summary(path, rows):
    grouped = {}

    for row in rows:
        key = (
            row["scenario"], row["event_type"],
            row["policy"], row["weight"], row["budget"]
        )
        grouped.setdefault(key, []).append(row)

    fields = [
        "scenario", "event_type", "policy", "weight", "budget",
        "runs", "successful_runs", "failed_runs", "success_rate",
    ]

    for name in SUMMARY_METRICS:
        fields.extend([f"n_{name}", f"mean_{name}", f"std_{name}"])

    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=fields)
        writer.writeheader()

        for key, group in grouped.items():
            good = [row for row in group if row["status"] == "OK"]

            summary = dict(zip(fields[:5], key))

            summary.update({
                "runs": len(group),
                "successful_runs": len(good),
                "failed_runs": len(group) - len(good),
                "success_rate": len(good) / len(group),
            })

            for name in SUMMARY_METRICS:
                values = [
                    row[name] for row in good
                    if row.get(name) is not None
                ]

                summary[f"n_{name}"] = len(values)
                summary[f"mean_{name}"] = (
                    statistics.mean(values) if values else None
                )
                summary[f"std_{name}"] = (
                    statistics.stdev(values) if len(values) >= 2 else None
                )

            writer.writerow(summary)


def benchmark(args):
    solver = args.solver.resolve(strict=True)
    source_problem = args.problem.resolve(strict=True)
    source_baseline = args.baseline.resolve(strict=True)
    sources = [path.resolve(strict=True) for path in args.events]

    if len(set(sources)) != len(sources):
        raise ValueError("Duplicate event file")

    problem_document = read_json(source_problem)
    baseline_document = read_json(source_baseline)

    if (
        problem_document["schemaVersion"] != 1
        or baseline_document["schemaVersion"] != 1
        or "problemDocument" in baseline_document
    ):
        raise ValueError("Expected original problem and static baseline")

    problem_id = problem_document["problem"]["id"]

    if (
        baseline_document["problemId"] != problem_id
        or baseline_document["schedule"]["instanceId"] != problem_id
    ):
        raise ValueError("Problem ID mismatch")

    # 기존 실험을 덮어쓰지 않는다.
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)

    inputs = root / "inputs"
    runs = root / "runs"

    inputs.mkdir()
    runs.mkdir()

    problem = inputs / "problem.json"
    baseline = inputs / "baseline.json"

    manifest = {
        "schemaVersion": 1,
        "solver": str(solver),
        "solverSha256": sha256(solver),
        "platform": platform.platform(),
        "python": platform.python_version(),
        "problemId": problem_id,
        "problem": snapshot(source_problem, problem),
        "baseline": snapshot(source_baseline, baseline),
        "weights": args.weights,
        "seeds": args.seeds,
        "budget": args.budget,
        "timeoutSeconds": args.timeout,
        "seedOnlyBudget": 1,
        "events": [],
    }

    scenarios = []

    for i, source in enumerate(sources, start=1):
        scenario = f"scenario_{i:03d}"
        path = inputs / f"{scenario}.json"

        metadata = snapshot(source, path)
        event = read_json(path)

        if not isinstance(event, dict):
            raise ValueError(f"Invalid event document: {source}")

        metadata["scenario"] = scenario
        manifest["events"].append(metadata)

        scenarios.append((scenario, source.name, path, event))

    (root / "manifest.json").write_text(
        json.dumps(manifest, indent=2), encoding="utf-8"
    )

    policies = [("seed-only", 0.0, 1)] + [
        ("dynamic", weight, args.budget)
        for weight in args.weights
    ]

    total = len(scenarios) * len(args.seeds) * len(policies)
    rows = []

    with (root / "runs.csv").open(
        "w", newline="", encoding="utf-8"
    ) as file:
        writer = csv.DictWriter(file, fieldnames=RAW_FIELDS)
        writer.writeheader()

        for scenario, name, event_path, event in scenarios:
            for seed in args.seeds:
                for policy, weight, budget in policies:
                    index = len(rows) + 1
                    output = runs / f"run_{index:06d}.json"

                    row = {
                        "scenario": scenario,
                        "event_file": name,
                        "event_type": event.get("type", ""),
                        "occurred_at": event.get("occurredAt", ""),
                        "problem_id": problem_id,
                        "baseline_algorithm": baseline_document.get(
                            "algorithm", ""
                        ),
                        "policy": policy,
                        "weight": weight,
                        "seed": seed,
                        "budget": budget,
                    }

                    execute(
                        solver, problem, baseline, event_path,
                        output, row, event, args.timeout
                    )

                    rows.append(row)
                    writer.writerow(row)
                    file.flush()

                    print(
                        f"[{index}/{total}] {scenario} "
                        f"{policy} weight={weight} seed={seed} "
                        f"{row['status']}",
                        flush=True,
                    )

    write_summary(root / "summary.csv", rows)

    failed = sum(row["status"] != "OK" for row in rows)

    print(f"Completed : {len(rows)}")
    print(f"Successful: {len(rows) - failed}")
    print(f"Failed    : {failed}")
    print(f"Output    : {root}")

    # 실패 실험도 모두 CSV에 남긴 뒤 종료 코드로 알린다.
    return 2 if failed else 0


def main():
    try:
        return benchmark(parse_args())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"[ERROR] {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())