import copy
import json
import math
import statistics
import subprocess
import sys
import tempfile

from pathlib import Path


def write_json(path, value):
    path.write_text(
        json.dumps(value),
        encoding="utf-8",
    )


def read_json(path):
    return json.loads(
        path.read_text(encoding="utf-8")
    )


def require(condition, message):
    if not condition:
        raise AssertionError(message)

    print(f"[PASS] {message}")


def run(executable, *args, success=True):
    result = subprocess.run(
        [str(executable), *map(str, args)],
        capture_output=True,
        text=True,
        timeout=60,
    )

    if success and result.returncode != 0:
        raise RuntimeError(
            result.stdout + result.stderr
        )

    if not success and result.returncode == 0:
        raise AssertionError(
            "Invalid request was accepted"
        )

    return result


def make_problem():
    def surgery(sid, duration, priority):
        return {
            "id": sid,
            "name": sid,
            "specialty": "GeneralSurgery",
            "priority": priority,
            "estimatedDuration": duration,
            "releaseTime": 0,
            "requiredNurses": 1,
            "requiredFixedEquipment": [],
            "requiredMobileEquipment": ["CArm"],
        }

    def staff(sid):
        return {
            "id": sid,
            "availability": {
                "start": 0,
                "end": 300,
            },
            "regularEnd": 120,
            "limits": {
                "maxContinuousMinutes": 300,
                "minBreakMinutes": 10,
            },
        }

    return {
        "schemaVersion": 1,
        "problem": {
            "id": "SIMULATION-CLI-TEST",
            "horizonMinutes": 300,

            "surgeries": [
                surgery("S1", 40, "Elective"),
                surgery("S2", 30, "Elective"),
                surgery("S3", 30, "Emergency"),
            ],

            "rooms": [{
                "id": "OR1",
                "fixedEquipment": [],

                "availability": {
                    "start": 0,
                    "end": 120,
                },

                "regularEnd": 120,
                "turnoverMinutes": 10,
            }],

            "surgeons": [{
                **staff("D1"),
                "specialty": "GeneralSurgery",
            }],

            "nurses": [
                staff("N1")
            ],

            "equipment": [{
                "id": "EQ1",
                "type": "CArm",

                "availability": {
                    "start": 0,
                    "end": 300,
                },
            }],

            "weights": {
                "idle": 1,
                "overtime": 3,
                "electiveWaiting": 2,
                "emergencyWaiting": 10,
            },
        },
    }


def make_solution():
    return {
        "schemaVersion": 1,
        "problemId": "SIMULATION-CLI-TEST",

        "algorithm": "sa",

        "status": "FEASIBLE",

        # 저장된 값을 신뢰하지 않고 재평가하는지 검증
        "objective": -123,

        "schedule": {
            "instanceId": "SIMULATION-CLI-TEST",

            "entries": [
                {
                    "surgeryId": sid,
                    "roomId": "OR1",
                    "surgeonId": "D1",

                    "nurseIds": ["N1"],
                    "equipmentIds": ["EQ1"],

                    "start": start,
                    "end": end,
                }
                for sid, start, end in [
                    ("S1", 0, 40),
                    ("S2", 50, 80),
                    ("S3", 90, 120),
                ]
            ],
        },
    }


def main():
    if len(sys.argv) != 2:
        raise SystemExit(
            "Usage: test_simulation_cli.py "
            "<oroptima_simulate>"
        )

    executable = Path(
        sys.argv[1]
    ).resolve(strict=True)

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        problem = root / "problem.json"
        solution = root / "solution.json"

        output = root / "nested" / "result.json"

        bad = root / "bad.json"
        rejected = root / "rejected.json"

        original = make_solution()

        write_json(
            problem,
            make_problem(),
        )

        write_json(
            solution,
            original,
        )

        # ========================================
        # 1. 확정적 실행
        # ========================================

        run(
            executable,
            problem,
            solution,
            output,
            10,
            42,
            0,
            0,
            0,
        )

        result = read_json(output)

        require(
            result["schemaVersion"] == 1
            and result["status"] == "COMPLETED"
            and result["verified"] is True
            and result["executionPolicy"] == "right-shift-offline"
            and result["algorithm"] == "sa",
            "Simulation result metadata is valid",
        )

        require(
            result["completedTrials"] == 10
            and len(result["trials"]) == 10
            and result["config"]["seed"] == 42,
            "Trial count and configuration exported",
        )

        planned = result["planned"]["objective"]

        require(
            planned != original["objective"]
            and result["summary"]["objective"]["mean"] == planned
            and result["summary"]["objective"]["sampleStdDev"] == 0,
            "Nominal objective recomputed and deterministic results match",
        )

        require(
            result["risk"]["anyCancellationProbability"] == 0
            and result["risk"]["anyDelayProbability"] == 0
            and result["risk"]["allSurgeriesCompletedProbability"] == 1,
            "Deterministic risk metrics exported",
        )

        # ========================================
        # 2. 단일 시행 및 기본 인수
        # ========================================

        run(
            executable,
            problem,
            solution,
            output,
            1,
            42,
            0,
            0,
            0,
        )

        single = read_json(output)

        require(
            single["summary"]["objective"]["sampleStdDev"] is None,
            "Undefined sample deviation serialized as null",
        )

        run(
            executable,
            problem,
            solution,
            output,
        )

        defaults = read_json(output)

        require(
            defaults["completedTrials"] == 1000
            and defaults["config"]["seed"] == 42
            and defaults["config"]["uncertainty"]["generalSurgeryCv"] == 0.2,
            "Default configuration supported",
        )

        # ========================================
        # 3. 확률적 실행
        # ========================================

        args = (
            problem,
            solution,
            output,
            200,
            42,
            0.3,
            0.3,
            0.3,
        )

        run(executable, *args)

        first = read_json(output)

        run(executable, *args)

        second = read_json(output)

        require(
            first["trials"] == second["trials"]
            and first["summary"] == second["summary"]
            and first["risk"] == second["risk"],
            "Repeated seed reproduces simulation JSON values",
        )

        trials = first["trials"]

        objectives = [
            trial["objective"]
            for trial in trials
        ]

        s = first["summary"]["objective"]

        n = len(trials)

        require(
            math.isclose(
                s["mean"],
                statistics.mean(objectives),
            )
            and math.isclose(
                s["sampleStdDev"],
                statistics.stdev(objectives),
            )
            and s["p95"] ==
                sorted(objectives)[math.ceil(0.95 * n) - 1],
            "Exported statistics match raw trial results",
        )

        cancellation = sum(
            t["cancelledSurgeries"] > 0
            for t in trials
        )

        require(
            0 < cancellation < n
            and math.isclose(
                first["risk"]["anyCancellationProbability"],
                cancellation / n,
            ),
            "Cancellation risk matches raw trial counts",
        )

        require(
            [t["trial"] for t in trials] ==
                list(range(1, n + 1))
            and all(
                t["executedSurgeries"] +
                t["cancelledSurgeries"] == 3
                for t in trials
            ),
            "Trial numbering and count identities exported",
        )

        # ========================================
        # 4. 공통 랜덤 시나리오 및 미배정 처리
        # ========================================

        partial = copy.deepcopy(original)

        partial["algorithm"] = "ga"

        partial["schedule"]["entries"].pop()

        write_json(
            bad,
            partial,
        )

        run(
            executable,
            problem,
            bad,
            output,
            200,
            42,
            0.3,
            0.3,
            0.3,
        )

        other = read_json(output)

        require(
            other["algorithm"] == "ga"
            and [
                t["sampledTotalDurationMinutes"]
                for t in trials
            ] == [
                t["sampledTotalDurationMinutes"]
                for t in other["trials"]
            ],
            "Alternative plan uses identical sampled duration totals",
        )

        require(
            other["risk"]["anyUnassignedEmergencyProbability"] == 1
            and other["risk"]["allSurgeriesCompletedProbability"] == 0,
            "Initially unassigned surgery is reflected in risk",
        )

        empty = copy.deepcopy(original)

        empty["schedule"]["entries"] = []

        write_json(
            bad,
            empty,
        )

        run(
            executable,
            problem,
            bad,
            output,
            5,
            42,
        )

        empty_result = read_json(output)

        require(
            empty_result["risk"]["cancelledSurgeryFraction"] is None
            and empty_result["risk"]["anyCancellationProbability"] == 0,
            "Empty plan cancellation fraction is null",
        )

        # ========================================
        # 5. 잘못된 명령행 인수
        # ========================================

        for arguments in [
            (0, 42),
            (-1, 42),
            (100001, 42),
            (1, 4294967296),
            (1, 42, -0.1, 0.2, 0.2),
            (1, 42, "nan", 0.2, 0.2),
            (1, 42, "0.2x", 0.2, 0.2),
            (1,),
        ]:
            run(
                executable,
                problem,
                solution,
                rejected,
                *arguments,
                success=False,
            )

        require(
            not rejected.exists(),
            "Invalid command arguments rejected without writing output",
        )

        # ========================================
        # 6. 잘못된 솔버 결과
        # ========================================

        for field, value in [
            ("schemaVersion", 2),
            ("problemId", "UNKNOWN"),
            ("status", "UNKNOWN"),
            ("algorithm", "dynamic"),
            ("verified", False),
        ]:
            invalid = copy.deepcopy(original)

            invalid[field] = value

            write_json(
                bad,
                invalid,
            )

            run(
                executable,
                problem,
                bad,
                rejected,
                2,
                42,
                success=False,
            )

        require(
            not rejected.exists(),
            "Invalid source metadata rejected",
        )

        for field, value in [
            ("start", 0.5),
            ("end", 2147483648),
            ("end", 39),
            ("nurseIds", {"id": "N1"}),
        ]:
            invalid = copy.deepcopy(original)

            invalid["schedule"]["entries"][0][field] = value

            write_json(
                bad,
                invalid,
            )

            run(
                executable,
                problem,
                bad,
                rejected,
                2,
                42,
                success=False,
            )

        require(
            not rejected.exists(),
            "Invalid schedule fields and constraints rejected",
        )

        # ========================================
        # 7. 입력 파일 덮어쓰기 방지
        # ========================================

        problem_before = problem.read_bytes()
        solution_before = solution.read_bytes()

        run(
            executable,
            problem,
            solution,
            problem,
            2,
            42,
            success=False,
        )

        run(
            executable,
            problem,
            solution,
            solution,
            2,
            42,
            success=False,
        )

        require(
            problem.read_bytes() == problem_before
            and solution.read_bytes() == solution_before,
            "Input files protected from overwriting",
        )

    print(
        "[SUCCESS] Simulation CLI integration checks passed."
    )


if __name__ == "__main__":
    main()