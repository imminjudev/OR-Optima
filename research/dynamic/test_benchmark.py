import csv
import json
import runpy
import subprocess
import sys
import tempfile
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[2]


def read_csv(path):
    with path.open(newline="", encoding="utf-8") as file:
        return list(csv.DictReader(file))


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2), encoding="utf-8")


def require(condition, message):
    if not condition:
        raise AssertionError(message)

    print(f"[PASS] {message}")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(
            "Usage: test_benchmark.py <oroptima_reschedule>"
        )

    solver = Path(sys.argv[1]).resolve(strict=True)

    # Phase 12-C의 테스트용 문제 및 초기 일정 재사용
    fixtures = runpy.run_path(
        str(PROJECT_ROOT / "scripts/test_dynamic_cli.py")
    )

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        problem = root / "problem.json"
        baseline = root / "baseline.json"
        delay = root / "delay.json"
        emergency = root / "emergency.json"
        invalid = root / "invalid.json"
        output = root / "benchmark"

        write_json(problem, fixtures["make_problem"]())
        write_json(baseline, fixtures["make_baseline"]())

        write_json(delay, {
            "schemaVersion": 1,
            "type": "surgeryDelay",
            "occurredAt": 80,
            "surgeryId": "S2",
            "additionalMinutes": 20,
        })

        write_json(emergency, {
            "schemaVersion": 1,
            "type": "emergencyArrival",
            "occurredAt": 85,
            "surgery": {
                "id": "EM1",
                "name": "Emergency",
                "specialty": "GeneralSurgery",
                "estimatedDuration": 20,
                "requiredNurses": 1,
                "requiredFixedEquipment": [],
                "requiredMobileEquipment": ["CArm"],
            },
        })

        # 아직 시작하지 않은 수술에 지연을 적용하는 잘못된 이벤트
        write_json(invalid, {
            "schemaVersion": 1,
            "type": "surgeryDelay",
            "occurredAt": 80,
            "surgeryId": "S3",
            "additionalMinutes": 20,
        })

        command = [
            sys.executable,
            str(PROJECT_ROOT / "research/dynamic/benchmark.py"),

            "--solver", str(solver),
            "--problem", str(problem),
            "--baseline", str(baseline),
            "--events", str(delay), str(emergency), str(invalid),
            "--output", str(output),
            "--weights", "0", "100",
            "--seeds", "42", "43",
            "--budget", "25",
            "--timeout", "30",
        ]

        result = subprocess.run(
            command, capture_output=True, text=True, timeout=180
        )

        require(result.returncode == 2,
                "Failed scenarios reported via exit code 2")

        rows = read_csv(output / "runs.csv")
        summary = read_csv(output / "summary.csv")

        require(len(rows) == 18,
                "All scenario, seed and policy combinations recorded")

        good = [row for row in rows if row["status"] == "OK"]
        bad = [row for row in rows if row["status"] != "OK"]

        require(len(good) == 12 and len(bad) == 6,
                "Successful and failed runs retained")

        require(all(row["status"] == "ERROR" for row in bad),
                "Engine errors classified")

        require(all(row["error"] for row in bad),
                "Error messages preserved")

        require(all(row["operational_objective"] == "" for row in bad),
                "Failed runs do not contain fabricated metrics")

        require(len(summary) == 9,
                "Summary grouped by scenario and policy")

        failed_groups = [
            row for row in summary
            if row["scenario"] == "scenario_003"
        ]

        require(all(
            row["successful_runs"] == "0"
            and row["failed_runs"] == "2"
            and row["mean_operational_objective"] == ""
            for row in failed_groups
        ), "Failed scenarios have no artificial mean")

        controls = [
            row for row in good if row["policy"] == "seed-only"
        ]

        require(all(
            row["budget"] == "1"
            and row["candidate_evaluations"] == "1"
            for row in controls
        ), "Seed-only control uses exactly one evaluation")

        dynamic_delay = [
            row for row in good
            if row["scenario"] == "scenario_001"
            and row["policy"] == "dynamic"
        ]

        require(all(row["unassigned"] == "0" for row in dynamic_delay),
                "Displaced surgery restored by dynamic optimization")

        dynamic_emergency = [
            row for row in good
            if row["scenario"] == "scenario_002"
            and row["policy"] == "dynamic"
        ]

        require(all(
            row["new_emergency_assigned"] == "1"
            and float(row["new_emergency_wait_minutes"]) >= 0
            for row in dynamic_emergency
        ), "Emergency assignment and waiting time measured")

        control_emergency = [
            row for row in controls
            if row["scenario"] == "scenario_002"
        ]

        require(all(
            row["new_emergency_assigned"] == "0"
            and row["new_emergency_wait_minutes"] == ""
            for row in control_emergency
        ), "Unassigned emergency has undefined waiting time")

        require(all(
            (output / row["result_file"]).is_file()
            for row in good
        ), "Raw solver JSON retained")

        manifest = json.loads(
            (output / "manifest.json").read_text(encoding="utf-8")
        )

        require(len(manifest["events"]) == 3
                and len(manifest["solverSha256"]) == 64,
                "Reproducibility metadata saved")

        require(
            (output / "inputs/problem.json").read_bytes() ==
            problem.read_bytes(),
            "Original experiment inputs snapshotted"
        )

        # 기존 결과 디렉토리 재사용 방지
        repeated = subprocess.run(
            command, capture_output=True, text=True, timeout=180
        )

        require(repeated.returncode == 1,
                "Existing benchmark directory cannot be overwritten")

        require(read_csv(output / "runs.csv") == rows,
                "Previous benchmark results preserved")

        print("[SUCCESS] Dynamic benchmark checks passed.")


if __name__ == "__main__":
    main()