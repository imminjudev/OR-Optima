from __future__ import annotations

import argparse
import copy
import csv
import fcntl
import math
import platform
import subprocess
import sys
import tempfile

from collections import Counter
from pathlib import Path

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

from run_benchmark import (
    normalize,
    run_process,
)


DYNAMIC_DIR = HERE.parent / "dynamic"

sys.path.insert(0, str(DYNAMIC_DIR))

from benchmark import (
    NUMERIC,
    extract_result,
)


DELTA_FIELDS = (
    "operational_objective",
    "stability_cost",
    "disrupted_surgeries",
    "unassigned",
    "unassigned_emergency",
    "start_shift_minutes",
    "overtime_minutes",
    "emergency_waiting_minutes",
)


METRIC_FIELDS = [
    *NUMERIC,
    "complete",
    "operational_delta_vs_seed",
    "new_emergency_assigned",
    "new_emergency_wait_minutes",
    "disrupted_surgeries",
    "baseline_future_surgeries",
    "frozen_surgeries",
    "mutable_surgeries",
    "displaced_surgeries",
    "wall_ms",

    *[
        f"delta_vs_weight0_{k}"
        for k in DELTA_FIELDS
    ],
]


# ========================================
# 1. 실험 계획 생성
# ========================================

def make_plan(manifest, design):

    p = design["profiles"][manifest["profile"]]

    d = design["dynamic"]

    weights = d["stabilityWeights"]

    delays = d["delayMinutes"]

    require(
        weights
        and len(set(weights)) == len(weights)
        and 0 in weights
        and all(
            math.isfinite(w) and w >= 0
            for w in weights
        ),
        "Invalid weights"
    )

    require(
        delays
        and len(set(delays)) == len(delays)
        and all(
            type(m) is int and m > 0
            for m in delays
        ),
        "Invalid delays"
    )

    jobs = [
        {
            **case,

            "group_id":
                f"{case['case_id']}__S{seed}",

            "solver_seed": seed,

            "budget": p["candidateBudget"],

            "weights": sorted(weights),

            "delays": sorted(delays),
        }

        for case in manifest["cases"]

        for seed in p["solverSeeds"]
    ]

    require(
        jobs
        and len({
            j["group_id"] for j in jobs
        }) == len(jobs),

        "Invalid or duplicate groups"
    )

    return jobs


# ========================================
# 2. 의료진 자원 식별
# ========================================

def staff_ids(entry):

    return {
        ("surgeons", entry["surgeonId"])
    } | {
        ("nurses", n)
        for n in entry["nurseIds"]
    }


# ========================================
# 3. 지연 가능한 수술 검사
# ========================================

def can_extend(
    problem,
    entries,
    target,
    delay
):

    end = target["end"] + delay

    if end > problem["horizonMinutes"]:
        return False

    staff = staff_ids(target)

    resources = staff | {
        ("rooms", target["roomId"])
    } | {
        ("equipment", e)
        for e in target["equipmentIds"]
    }

    indexes = {
        k: {
            r["id"]: r
            for r in problem[k]
        }
        for k, _ in resources
    }

    for kind, rid in resources:

        resource = indexes[kind][rid]

        # 자원 사용 가능 시간 검사
        if end > resource["availability"]["end"]:
            return False

        # 의사 및 간호사 연속 근무시간 검사
        if (kind, rid) in staff:

            limits = resource["limits"]

            slots = sorted(
                (
                    e["start"],

                    end
                    if e["surgeryId"] == target["surgeryId"]
                    else e["end"]
                )

                for e in entries

                if e["start"] <= target["start"]

                and (kind, rid) in staff_ids(e)
            )

            block_start = previous_end = slots[0][0]

            for start, finish in slots:

                if (
                    start - previous_end
                    >= limits["minBreakMinutes"]
                ):

                    block_start = start

                if (
                    finish - block_start
                    > limits["maxContinuousMinutes"]
                ):

                    return False

                previous_end = finish

    return True


# ========================================
# 4. 동적 이벤트 생성
# ========================================

def build_events(problem, baseline, delays):

    entries = sorted(
        baseline["schedule"]["entries"],

        key=lambda e: (
            e["start"],
            e["surgeryId"]
        )
    )

    surgeries = {
        s["id"]: s
        for s in problem["surgeries"]
    }

    anchor = None

    # 모든 지연시간에서 유효한 공통 대상 선정
    for e in entries:

        now = (
            e["start"]
            + (e["end"] - e["start"]) // 2
        )

        if (
            e["start"] < now < e["end"]

            and any(
                f["start"] >= now
                for f in entries
            )

            and can_extend(
                problem,
                entries,
                e,
                max(delays)
            )
        ):

            anchor = e

            break

    # 지연 대상이 없더라도 응급 사건은 생성한다.
    template = anchor or (
        entries[0] if entries else None
    )

    if template:

        now = (
            template["start"]

            + (
                template["end"]
                - template["start"]
            ) // 2
        )

        surgery = copy.deepcopy(
            surgeries[template["surgeryId"]]
        )

    else:

        surgery = copy.deepcopy(
            min(
                problem["surgeries"],
                key=lambda s: s["id"]
            )
        )

        now = surgery["releaseTime"]

    emergency_id = "P16-NEW-EMERGENCY"

    require(
        emergency_id not in surgeries,
        "Emergency ID collision"
    )

    surgery.update(
        id=emergency_id,
        name="Synthetic emergency arrival"
    )

    surgery.pop("priority", None)

    surgery.pop("releaseTime", None)

    events = [
        (
            "emergency",

            {
                "schemaVersion": 1,

                "type": "emergencyArrival",

                "occurredAt": now,

                "surgery": surgery,
            }
        )
    ]

    for delay in delays:

        events.append(
            (
                f"delay_{delay}",

                {
                    "schemaVersion": 1,

                    "type": "surgeryDelay",

                    "occurredAt": now,

                    "surgeryId": anchor["surgeryId"],

                    "additionalMinutes": delay,
                }

                if anchor else None
            )
        )

    return events


# ========================================
# 5. 일정 인덱스 생성
# ========================================

def schedule_index(schedule):

    entries = schedule["entries"]

    result = {}

    for e in entries:

        require(
            e["surgeryId"] not in result,
            "Duplicate scheduled surgery"
        )

        result[e["surgeryId"]] = {
            **e,

            "nurseIds": sorted(e["nurseIds"]),

            "equipmentIds": sorted(e["equipmentIds"]),
        }

    return result


# ========================================
# 6. 재스케줄링 결과 검증
# ========================================

def check_result(
    result,
    row,
    event,
    baseline,
    problem
):

    metrics = extract_result(
        result,
        row,
        event
    )

    before = schedule_index(
        baseline["schedule"]
    )

    after = schedule_index(
        result["schedule"]
    )

    require(
        schedule_index(
            result["previousSchedule"]
        ) == before,

        "Baseline schedule mismatch"
    )

    now = event["occurredAt"]

    target = event.get("surgeryId")

    expected_problem = copy.deepcopy(problem)

    # 지연 또는 신규 응급 수술이 정확하게
    # 문제 데이터에 반영되었는지 확인
    if target is not None:

        require(
            target in before

            and before[target]["start"]
                < now < before[target]["end"],

            "Invalid delay target"
        )

        for surgery in expected_problem["surgeries"]:

            if surgery["id"] == target:

                surgery["estimatedDuration"] += (
                    event["additionalMinutes"]
                )

    else:

        expected_problem["surgeries"].append({
            **event["surgery"],

            "priority": "Emergency",

            "releaseTime": now,
        })

    require(
        result["problemDocument"]["problem"]
            == expected_problem,

        "Event problem mismatch"
    )

    # 이미 시작한 수술의 시간 및 자원 배정 검증
    for sid, entry in before.items():

        if entry["start"] < now:

            expected = dict(entry)

            if sid == target:

                expected["end"] += (
                    event["additionalMinutes"]
                )

            require(
                after.get(sid) == expected,

                f"Frozen surgery modified: {sid}"
            )

    # 재배정된 수술은 과거에 시작할 수 없다.
    for sid, entry in after.items():

        if (
            sid not in before

            or before[sid]["start"] >= now
        ):

            require(
                entry["start"] >= now,

                f"Scheduled in past: {sid}"
            )

    require(
        math.isclose(
            result["baselineObjective"],
            baseline["objective"],
            rel_tol=1e-12,
            abs_tol=1e-6
        ),

        "Baseline objective mismatch"
    )

    # 결합 목적함수 검증
    require(
        math.isclose(
            metrics["combined_objective"],

            metrics["operational_objective"]
            + row["weight"] * metrics["stability_cost"],

            rel_tol=1e-12,
            abs_tol=1e-6
        ),

        "Combined objective mismatch"
    )

    stability = result["stability"]

    disrupted = (
        stability["changedSurgeries"]
        + stability["droppedSurgeries"]
    )

    future = sum(
        e["start"] >= now
        for e in before.values()
    )

    require(
        stability["baselineFutureSurgeries"] == future

        and disrupted + stability["unchangedSurgeries"] == future,

        "Future surgery counts mismatch"
    )

    metrics.update(
        disrupted_surgeries=disrupted,

        baseline_future_surgeries=future,

        frozen_surgeries=result["frozenSurgeries"],

        mutable_surgeries=result["mutableSurgeries"],

        displaced_surgeries=len(
            result["displacedSurgeryIds"]
        ),
    )

    return metrics


# ========================================
# 7. 안정성 가중치 0 기준 비교
# ========================================

def attach_deltas(rows):

    references = {
        r["scenario"]: r

        for r in rows

        if r["weight"] == 0

        and r["status"] == "OK"
    }

    for row in rows:

        ref = references.get(
            row["scenario"]
        )

        if row["status"] == "OK" and ref:

            for k in DELTA_FIELDS:

                row[f"delta_vs_weight0_{k}"] = (
                    row[k] - ref[k]
                )


def base_row(job, scenario, weight):

    return {
        "scenario": scenario,

        "problem_id": job["case_id"],

        "baseline_algorithm": "sa",

        "weight": weight,

        "seed": job["solver_seed"],

        "budget": job["budget"],

        "event_type":
            "emergencyArrival"
            if scenario == "emergency"
            else "surgeryDelay",

        "occurred_at": None,

        "delay_minutes":
            0
            if scenario == "emergency"
            else int(scenario.split("_")[1]),

        "affected_surgery_id": None,

        "status": "PENDING",

        "error": None,
    }


# ========================================
# 8. 개별 실험 그룹 실행
# ========================================

def run_group(
    job,
    source,
    groups,
    build,
    timeout
):

    problem_path = source / job["dataset_path"]

    with tempfile.TemporaryDirectory(
        prefix=".work-",
        dir=groups
    ) as tmp:

        stage = Path(tmp) / "group"

        stage.mkdir()

        baseline_path = stage / "baseline.json"

        rows = []

        events = []

        try:

            problem = read_json(
                problem_path
            )["problem"]

            command = list(map(str, [
                build / "oroptima_solve",

                problem_path,

                "sa",

                baseline_path,

                job["budget"],

                job["solver_seed"],
            ]))

            write_json(
                stage / "baseline_command.json",
                command
            )

            code, _ = run_process(
                command,
                timeout,
                stage,
                "baseline"
            )

            require(
                code == 0,
                f"Baseline exit code {code}"
            )

            baseline = read_json(
                baseline_path
            )

            normalize(
                {
                    **job,
                    "algorithm": "sa"
                },

                baseline
            )

            events = build_events(
                problem,
                baseline,
                job["delays"]
            )

        except (
            OSError,
            ValueError,
            KeyError,
            TypeError,
            subprocess.SubprocessError
        ) as error:

            scenarios = [
                "emergency",

                *[
                    f"delay_{d}"
                    for d in job["delays"]
                ]
            ]

            rows = [
                {
                    **base_row(job, name, w),

                    "status": "ERROR",

                    "error": str(error)
                }

                for name in scenarios

                for w in job["weights"]
            ]

        # ========================================
        # 이벤트별 재스케줄링
        # ========================================

        for name, event in events:

            event_path = stage / f"{name}.json"

            if event:

                write_json(
                    event_path,
                    event
                )

            for w in job["weights"]:

                row = base_row(job, name, w)

                if event is None:

                    rows.append({
                        **row,

                        "status": "SKIPPED",

                        "error": "No common feasible delay target"
                    })

                    continue

                row.update(
                    occurred_at=event["occurredAt"],

                    affected_surgery_id=(
                        event.get("surgeryId")
                        or event["surgery"]["id"]
                    )
                )

                folder = stage / name / f"W{w}"

                folder.mkdir(parents=True)

                result_path = folder / "result.json"

                command = list(map(str, [
                    build / "oroptima_reschedule",

                    problem_path,

                    baseline_path,

                    event_path,

                    result_path,

                    job["budget"],

                    job["solver_seed"],

                    w,
                ]))

                write_json(
                    folder / "command.json",
                    command
                )

                try:

                    code, row["wall_ms"] = run_process(
                        command,
                        timeout,
                        folder,
                        "solver"
                    )

                    require(
                        code == 0,
                        f"Dynamic exit code {code}"
                    )

                    row.update(
                        check_result(
                            read_json(result_path),

                            row,

                            event,

                            baseline,

                            problem
                        )
                    )

                    row["status"] = "OK"

                except (
                    OSError,
                    ValueError,
                    KeyError,
                    TypeError,
                    subprocess.SubprocessError
                ) as error:

                    row.update(
                        status="ERROR",
                        error=str(error)
                    )

                rows.append(row)

        require(
            file_hash(problem_path) == job["sha256"],
            "Dataset changed"
        )

        attach_deltas(rows)

        record = {
            "job": job,

            "rows": rows,

            "hashes": {
                str(p.relative_to(stage)): file_hash(p)

                for p in stage.rglob("*.json")
            }
        }

        write_json(
            stage / "record.json",
            record
        )

        stage.rename(
            groups / job["group_id"]
        )

        return record


# ========================================
# 9. 기존 실험 결과 복원
# ========================================

def load_records(jobs, groups):

    records = []

    for job in jobs:

        folder = groups / job["group_id"]

        if not folder.exists():
            continue

        record = read_json(
            folder / "record.json"
        )

        require(
            record["job"] == job,
            "Saved group mismatch"
        )

        expected = {
            (s, w)

            for s in [
                "emergency",

                *[
                    f"delay_{d}"
                    for d in job["delays"]
                ]
            ]

            for w in job["weights"]
        }

        require(
            len(record["rows"]) == len(expected)

            and {
                (r["scenario"], r["weight"])

                for r in record["rows"]
            } == expected,

            "Saved row set mismatch"
        )

        for name, digest in record["hashes"].items():

            require(
                file_hash(folder / name) == digest,

                f"File changed: {folder / name}"
            )

        records.append(record)

    return records


# ========================================
# 10. CSV 결과 저장
# ========================================

def export(jobs, groups, output):

    records = load_records(
        jobs,
        groups
    )

    rows = []

    for record in records:

        meta = {
            k: v

            for k, v in record["job"].items()

            if k not in ("weights", "delays")
        }

        rows.extend(
            {
                **meta,
                **row
            }

            for row in record["rows"]
        )

    fields = [
        k for k in jobs[0]

        if k not in ("weights", "delays")
    ]

    fields += [
        k for k in base_row(jobs[0], "emergency", 0)

        if k not in fields
    ]

    fields += [
        k for k in METRIC_FIELDS

        if k not in fields
    ]

    temp = output / "dynamic.tmp"

    with temp.open(
        "w",
        newline="",
        encoding="utf-8"
    ) as f:

        writer = csv.DictWriter(
            f,
            fieldnames=fields
        )

        writer.writeheader()

        writer.writerows(rows)

    temp.replace(
        output / "dynamic_runs.csv"
    )

    summary = {
        "plannedGroups": len(jobs),

        "finishedGroups": len(records),

        "pendingGroups": len(jobs) - len(records),

        "plannedRuns": sum(
            (1 + len(j["delays"])) * len(j["weights"])

            for j in jobs
        ),

        "recordedRuns": len(rows),

        "statusCounts": dict(
            Counter(r["status"] for r in rows)
        ),
    }

    write_json(
        output / "summary.tmp",
        summary
    )

    (output / "summary.tmp").replace(
        output / "summary.json"
    )

    print(summary)

    return summary


# ========================================
# 11. Main
# ========================================

def main():

    parser = argparse.ArgumentParser(
        description="Phase 16-D dynamic experiments"
    )

    parser.add_argument(
        "--profile",
        choices=["pilot", "full"],
        required=True
    )

    parser.add_argument(
        "--datasets",
        type=Path
    )

    parser.add_argument(
        "--output",
        type=Path
    )

    parser.add_argument(
        "--build-dir",
        type=Path,
        default=ROOT / "engine/build-release"
    )

    parser.add_argument(
        "--limit",
        type=int
    )

    parser.add_argument(
        "--job-timeout",
        type=float,
        default=900
    )

    args = parser.parse_args()

    try:

        require(
            args.limit is None or args.limit > 0,
            "Invalid limit"
        )

        require(
            math.isfinite(args.job_timeout)
            and args.job_timeout > 0,
            "Invalid timeout"
        )

        source = (
            args.datasets

            or ROOT / "data/results/phase16" / args.profile
        ).resolve()

        output = (
            args.output

            or ROOT / "data/results/phase16/dynamic" / args.profile
        ).resolve()

        require(
            output != source

            and output not in source.parents

            and source not in output.parents,

            "Invalid output location"
        )

        build = args.build_dir.resolve()

        verify_run(source)

        manifest = read_json(
            source / "manifest.json"
        )

        require(
            manifest["profile"] == args.profile,
            "Profile mismatch"
        )

        jobs = make_plan(
            manifest,

            read_json(
                source / "design_snapshot.json"
            )
        )

        files = [
            Path(__file__),

            HERE / "generate_datasets.py",

            HERE / "run_benchmark.py",

            DYNAMIC_DIR / "benchmark.py",

            build / "oroptima_solve",

            build / "oroptima_reschedule"
        ]

        config = {
            "schemaVersion": 1,

            "profile": args.profile,

            "manifestSha256": file_hash(
                source / "manifest.json"
            ),

            "files": {
                str(p.resolve()): file_hash(p)

                for p in files
            },

            "python": sys.version,

            "platform": platform.platform(),

            "timeout": args.job_timeout,

            "plannedGroups": len(jobs),
        }

        output.mkdir(
            parents=True,
            exist_ok=True
        )

        with (output / ".lock").open("a") as lock:

            fcntl.flock(
                lock,

                fcntl.LOCK_EX | fcntl.LOCK_NB
            )

            config_path = output / "config.json"

            groups = output / "groups"

            if config_path.exists():

                require(
                    read_json(config_path)["config"] == config,

                    "Configuration changed; "
                    "choose a new output directory"
                )

            else:

                require(
                    not groups.exists(),
                    "Groups exist without config"
                )

                write_json(
                    output / "config.tmp",

                    {
                        "config": config,

                        "git": git_info()
                    }
                )

                (output / "config.tmp").replace(
                    config_path
                )

            groups.mkdir(exist_ok=True)

            done = {
                r["job"]["group_id"]

                for r in load_records(
                    jobs,
                    groups
                )
            }

            pending = [
                j for j in jobs

                if j["group_id"] not in done
            ]

            print(
                f"[PLAN] {len(jobs)} groups; "

                f"{len(done)} finished; "

                f"{len(pending)} pending"
            )

            interrupted = False

            try:

                for i, job in enumerate(
                    pending[:args.limit],

                    start=len(done) + 1
                ):

                    print(
                        f"[{i}/{len(jobs)}] {job['group_id']}",

                        flush=True
                    )

                    record = run_group(
                        job,

                        source,

                        groups,

                        build,

                        args.job_timeout
                    )

                    print(
                        " ",

                        dict(
                            Counter(
                                r["status"]

                                for r in record["rows"]
                            )
                        ),

                        flush=True
                    )

            except KeyboardInterrupt:

                interrupted = True

            finally:

                summary = export(
                    jobs,
                    groups,
                    output
                )

            return (
                130 if interrupted

                else int(
                    bool(
                        summary["statusCounts"].get("ERROR")
                    )
                )
            )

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