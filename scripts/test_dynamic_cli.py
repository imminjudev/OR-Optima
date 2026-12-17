import json
import subprocess
import sys
import tempfile
from pathlib import Path


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2), encoding="utf-8")


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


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
        raise RuntimeError(result.stdout + result.stderr)

    if not success and result.returncode == 0:
        raise AssertionError("Invalid request was accepted")

    return result


def make_problem():
    def surgery(sid, duration):
        return {
            "id": sid,
            "name": sid,
            "specialty": "GeneralSurgery",
            "priority": "Elective",
            "estimatedDuration": duration,
            "releaseTime": 0,
            "requiredNurses": 1,
            "requiredFixedEquipment": [],
            "requiredMobileEquipment": ["CArm"],
        }

    def staff(sid):
        return {
            "id": sid,
            "availability": {"start": 0, "end": 300},
            "regularEnd": 300,
            "limits": {
                "maxContinuousMinutes": 300,
                "minBreakMinutes": 10,
            },
        }

    return {
        "schemaVersion": 1,
        "problem": {
            "id": "DYNAMIC-CLI-TEST",
            "horizonMinutes": 300,
            "surgeries": [
                surgery("S1", 40),
                surgery("S2", 50),
                surgery("S3", 30),
                surgery("S4", 30),
            ],
            "rooms": [{
                "id": "OR1",
                "fixedEquipment": [],
                "availability": {"start": 0, "end": 300},
                "regularEnd": 300,
                "turnoverMinutes": 10,
            }],
            "surgeons": [{
                **staff("D1"),
                "specialty": "GeneralSurgery",
            }],
            "nurses": [staff("N1")],
            "equipment": [{
                "id": "EQ1",
                "type": "CArm",
                "availability": {"start": 0, "end": 300},
            }],
            "weights": {
                "idle": 1,
                "overtime": 3,
                "electiveWaiting": 2,
                "emergencyWaiting": 10,
            },
        },
    }


def make_baseline():
    entries = []

    for sid, start, end in [
        ("S1", 0, 40),
        ("S2", 50, 100),
        ("S3", 110, 140),
        ("S4", 170, 200),
    ]:
        entries.append({
            "surgeryId": sid,
            "roomId": "OR1",
            "surgeonId": "D1",
            "nurseIds": ["N1"],
            "equipmentIds": ["EQ1"],
            "start": start,
            "end": end,
        })

    return {
        "schemaVersion": 1,
        "problemId": "DYNAMIC-CLI-TEST",
        "algorithm": "sa",
        "status": "FEASIBLE",
        "schedule": {
            "instanceId": "DYNAMIC-CLI-TEST",
            "entries": entries,
        },
    }


def entry(result, sid):
    return next(
        e for e in result["schedule"]["entries"]
        if e["surgeryId"] == sid
    )


def main():
    if len(sys.argv) != 2:
        raise SystemExit(
            "Usage: test_dynamic_cli.py <oroptima_reschedule>"
        )

    executable = Path(sys.argv[1]).resolve(strict=True)

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        problem = root / "problem.json"
        baseline = root / "baseline.json"
        delay = root / "delay.json"
        emergency = root / "emergency.json"
        first = root / "first.json"
        second = root / "second.json"
        repeated = root / "repeated.json"
        invalid = root / "invalid.json"

        write_json(problem, make_problem())
        write_json(baseline, make_baseline())

        delay_doc = {
            "schemaVersion": 1,
            "type": "surgeryDelay",
            "occurredAt": 80,
            "surgeryId": "S2",
            "additionalMinutes": 20,
        }

        emergency_doc = {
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
        }

        write_json(delay, delay_doc)
        write_json(emergency, emergency_doc)

        # 첫 번째 이벤트: 수술 지연
        run(executable, problem, baseline, delay, first, 50, 42, 100)
        a = read_json(first)

        require(a["status"] == "FEASIBLE" and a["verified"],
                "Dynamic result verified")

        require(a["currentTime"] == 80 and a["assigned"] == 4,
                "Delay result retains all surgeries")

        require(a["displacedSurgeryIds"] == ["S3"],
                "Displaced surgery recorded")

        require(entry(a, "S2")["end"] == 120,
                "Running duration extension exported")

        require(entry(a, "S3")["start"] == 130,
                "Conflicting surgery rescheduled")

        require(entry(a, "S4")["start"] == 170,
                "Unaffected appointment preserved")

        require(a["stability"]["totalStartShiftMinutes"] == 20
                and a["stability"]["inProgressEndChanges"] == 1,
                "Stability evaluated against pre-event baseline")

        require(a["problemDocument"]["problem"]["surgeries"][1]
                ["estimatedDuration"] == 70,
                "Updated problem exported")

        require(a["candidateEvaluations"] == len(a["trace"])
                and a["candidateEvaluations"] <= 50,
                "Trace matches evaluation budget")

        require(abs(a["combinedObjective"] -
                    (a["objective"] +
                     a["stabilityWeight"] * a["stability"]["cost"])) < 1e-6,
                "Combined objective consistent")

        # 두 번째 이벤트: 응급 수술 추가
        run(executable, "--continue", first, emergency, second, 50, 42, 100)
        b = read_json(second)

        require(b["currentTime"] == 85 and b["assigned"] == 5,
                "Continuation adds emergency surgery")

        require(b["previousSchedule"] == a["schedule"],
                "Previous optimized schedule reused")

        require(entry(b, "EM1")["start"] >= 85,
                "Emergency respects arrival time")

        require(entry(b, "S2") == entry(a, "S2"),
                "Previously extended surgery stays fixed")

        require(b["stability"]["newlyAssignedSurgeries"] == 1,
                "New assignment reported")

        require(read_json(problem) == make_problem() and
                read_json(baseline) == make_baseline(),
                "Source files unchanged")

        # 동일 입력, 동일 시드
        run(executable, problem, baseline, delay, repeated, 50, 42, 100)
        c = read_json(repeated)

        require(c["schedule"] == a["schedule"] and
                c["trace"] == a["trace"],
                "Same seed reproduces schedule and trace")

        # 잘못된 시각
        write_json(invalid, {**emergency_doc, "occurredAt": 79})

        run(executable, "--continue", first, invalid,
            root / "bad.json", 50, 42, 100, success=False)

        require(not (root / "bad.json").exists(),
                "Out-of-order event rejected without result")

        # 실수형 시간을 정수로 자동 변환하지 않는다.
        write_json(invalid, {**delay_doc, "additionalMinutes": 2.5})

        run(executable, problem, baseline, invalid,
            root / "bad.json", 50, 42, 100, success=False)

        require(not (root / "bad.json").exists(),
                "Fractional time rejected")

        # 기존 입력 파일 덮어쓰기 방지
        run(executable, problem, baseline, delay,
            baseline, 50, 42, 100, success=False)

        require(read_json(baseline) == make_baseline(),
                "Input overwrite prevented")

        print("[SUCCESS] Dynamic CLI integration checks passed.")


if __name__ == "__main__":
    main()