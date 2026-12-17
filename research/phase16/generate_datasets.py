from __future__ import annotations

import argparse
import copy
import csv
import hashlib
import json
import platform
import subprocess
import sys
import tempfile

from datetime import datetime, timezone
from pathlib import Path


HERE = Path(__file__).resolve().parent

ROOT = HERE.parents[1]

DEFAULT_DESIGN = HERE / "design.json"

DEFAULT_GENERATOR = ROOT / "engine/build-release/oroptima_generate"


# ========================================
# Common utilities
# ========================================

def require(condition, message):

    if not condition:

        raise ValueError(message)


def sha256(data: bytes) -> str:

    return hashlib.sha256(data).hexdigest()


def file_hash(path: Path) -> str:

    return sha256(path.read_bytes())


def json_bytes(value) -> bytes:

    return (
        json.dumps(
            value,
            ensure_ascii=False,
            indent=2,
            sort_keys=True,
            allow_nan=False
        ) + "\n"
    ).encode("utf-8")


def read_json(path: Path):

    return json.loads(
        path.read_text(encoding="utf-8")
    )


def write_json(path: Path, value):

    path.write_bytes(
        json_bytes(value)
    )


def stable_number(*parts) -> int:

    text = "|".join(
        map(str, parts)
    )

    return int.from_bytes(

        hashlib.sha256(
            text.encode("utf-8")
        ).digest(),

        "big"
    )


# ========================================
# Base dataset fingerprint
# ========================================

def base_signature(document: dict) -> str:

    normalized = copy.deepcopy(document)

    problem = normalized["problem"]

    problem.pop("id", None)

    for surgery in problem["surgeries"]:

        surgery.pop("priority", None)

        surgery.pop("releaseTime", None)

    return sha256(
        json_bytes(normalized)
    )


# ========================================
# Matched emergency assignment
# ========================================

def emergency_assignment(
    problem: dict,
    seed: int,
    percent: int,
    policy: dict
):

    surgeries = problem["surgeries"]

    size = len(surgeries)

    # C++ 생성기와 동일한 반올림 방식
    count = (size * percent + 50) // 100

    ranked = sorted(

        (s["id"] for s in surgeries),

        key=lambda sid: (

            stable_number(
                "priority-v1",
                seed,
                size,
                sid
            ),

            sid
        )
    )

    emergency_ids = set(
        ranked[:count]
    )

    start = policy["emergencyArrivalMin"]

    end = policy["emergencyArrivalMax"]

    arrivals = {

        sid:

        start + stable_number(
            "arrival-v1",
            seed,
            size,
            sid
        ) % (end - start + 1)

        for sid in emergency_ids
    }

    return emergency_ids, arrivals


def case_id(
    scale: dict,
    seed: int,
    emergency_percent: int
) -> str:

    return (
        f"P16-S{scale['surgeries']:03d}"
        f"-E{emergency_percent:03d}"
        f"-D{seed}"
    )


def make_case(
    base: dict,
    scale: dict,
    seed: int,
    percent: int,
    policy: dict
):

    document = copy.deepcopy(base)

    problem = document["problem"]

    problem["id"] = case_id(
        scale,
        seed,
        percent
    )

    emergency_ids, arrivals = emergency_assignment(

        problem,

        seed,

        percent,

        policy
    )

    for surgery in problem["surgeries"]:

        sid = surgery["id"]

        surgery["priority"] = (

            "Emergency"

            if sid in emergency_ids

            else "Elective"
        )

        surgery["releaseTime"] = arrivals.get(

            sid,

            policy["electiveRelease"]
        )

    return document


# ========================================
# Experiment design validation
# ========================================

def profile_settings(
    design: dict,
    profile_name: str
):

    require(

        design["schemaVersion"] == 1,

        "Unsupported design version"
    )

    profile = design["profiles"][profile_name]

    by_name = {

        s["name"]: s

        for s in design["scales"]
    }

    require(

        len(by_name) == len(design["scales"]),

        "Duplicate scale name"
    )

    require(

        len({
            s["surgeries"]
            for s in design["scales"]
        }) == len(by_name),

        "Surgery counts must be unique across scales"
    )

    scales = [

        by_name[name]

        for name in profile["scales"]
    ]

    seeds = profile["datasetSeeds"]

    percentages = profile["emergencyPercentages"]

    require(

        scales and seeds and percentages,

        "Empty experiment design"
    )

    for values in (
        profile["scales"],
        seeds,
        percentages
    ):

        require(

            len(set(values)) == len(values),

            "Duplicate design level"
        )

    for seed in seeds:

        require(

            type(seed) is int

            and 0 <= seed <= 4294967295,

            "Invalid dataset seed"
        )

    for percent in percentages:

        require(

            type(percent) is int

            and 0 <= percent <= 100,

            "Invalid emergency ratio"
        )

    for scale in scales:

        for key in (

            "surgeries",

            "rooms",

            "surgeons",

            "nurses",

            "mobilePerType"
        ):

            require(

                type(scale[key]) is int

                and scale[key] > 0,

                f"Invalid scale: {key}"
            )

        require(

            scale["surgeons"] >= 3

            and scale["nurses"] >= 3,

            "Insufficient personnel"
        )

    policy = design["arrivalPolicy"]

    require(

        policy["assignment"] == "sha256-ranked-nested-v1",

        "Unknown arrival policy"
    )

    require(

        0 <= policy["electiveRelease"]

        <= policy["emergencyArrivalMin"]

        <= policy["emergencyArrivalMax"]

        <= 1440,

        "Invalid arrival range"
    )

    return scales, seeds, percentages, policy


# ========================================
# Base dataset validation
# ========================================

def validate_base(
    document: dict,
    scale: dict,
    policy: dict
):

    require(

        document["schemaVersion"] == 1,

        "Invalid generator schema"
    )

    problem = document["problem"]

    sizes = {

        "surgeries": scale["surgeries"],

        "rooms": scale["rooms"],

        "surgeons": scale["surgeons"],

        "nurses": scale["nurses"],

        "equipment": 2 * scale["mobilePerType"]
    }

    for field, count in sizes.items():

        items = problem[field]

        require(

            isinstance(items, list)

            and len(items) == count,

            f"Invalid {field} count"
        )

        ids = [

            item["id"]

            for item in items
        ]

        require(

            len(set(ids)) == count,

            f"Duplicate {field} IDs"
        )

    for surgery in problem["surgeries"]:

        require(

            surgery["priority"] == "Elective",

            "Base must contain only elective surgeries"
        )

        require(

            surgery["releaseTime"]
                == policy["electiveRelease"],

            "Invalid base release time"
        )

        require(

            type(surgery["estimatedDuration"]) is int

            and surgery["estimatedDuration"] > 0,

            "Invalid surgery duration"
        )


# ========================================
# Generated case validation
# ========================================

def validate_case(
    document,
    scale,
    seed,
    percent,
    policy
):

    require(

        document["schemaVersion"] == 1,

        "Invalid dataset schema"
    )

    problem = document["problem"]

    require(

        problem["id"] == case_id(
            scale,
            seed,
            percent
        ),

        "Problem ID mismatch"
    )

    sizes = {

        "surgeries": scale["surgeries"],

        "rooms": scale["rooms"],

        "surgeons": scale["surgeons"],

        "nurses": scale["nurses"],

        "equipment": 2 * scale["mobilePerType"]
    }

    for field, count in sizes.items():

        items = problem[field]

        require(

            isinstance(items, list)

            and len(items) == count,

            f"Invalid {field} count"
        )

        require(

            len({
                item["id"]
                for item in items
            }) == count,

            f"Duplicate {field} IDs"
        )

    emergency_ids, arrivals = emergency_assignment(

        problem,

        seed,

        percent,

        policy
    )

    for surgery in problem["surgeries"]:

        sid = surgery["id"]

        priority = (

            "Emergency"

            if sid in emergency_ids

            else "Elective"
        )

        require(

            surgery["priority"] == priority,

            "Priority mismatch"
        )

        require(

            surgery["releaseTime"] == arrivals.get(

                sid,

                policy["electiveRelease"]
            ),

            "Arrival mismatch"
        )

    require(

        problem["horizonMinutes"]
            >= policy["emergencyArrivalMax"],

        "Invalid horizon"
    )

    return len(emergency_ids)


# ========================================
# Manifest generation
# ========================================

def manifest_row(
    document,
    scale,
    seed,
    percent,
    policy,
    path
):

    emergency_count = validate_case(

        document,

        scale,

        seed,

        percent,

        policy
    )

    problem = document["problem"]

    count = len(problem["surgeries"])

    duration = sum(

        s["estimatedDuration"]

        for s in problem["surgeries"]
    )

    capacity = sum(

        r["regularEnd"] - r["availability"]["start"]

        for r in problem["rooms"]
    )

    require(

        capacity > 0,

        "No regular room capacity"
    )

    return {

        "case_id": problem["id"],

        "scale": scale["name"],

        "dataset_seed": seed,

        "surgeries": count,

        "rooms": len(problem["rooms"]),

        "surgeons": len(problem["surgeons"]),

        "nurses": len(problem["nurses"]),

        "mobile_per_type": scale["mobilePerType"],

        "mobile_equipment": len(problem["equipment"]),

        "emergency_target_percent": percent,

        "emergency_count": emergency_count,

        "emergency_actual_percent": round(

            emergency_count / count * 100,

            6
        ),

        "nominal_surgery_minutes": duration,

        "regular_room_capacity_minutes": capacity,

        "nominal_workload_ratio": round(

            duration / capacity,

            6
        ),

        "base_sha256": base_signature(document),

        "dataset_path": f"datasets/{problem['id']}.json",

        "sha256": file_hash(path)
    }


# ========================================
# Environment metadata
# ========================================

def git_info():

    def git(*args):

        try:

            return subprocess.check_output(

                ["git", "-C", str(ROOT), *args],

                text=True,

                stderr=subprocess.DEVNULL,

                timeout=5
            ).strip()

        except (
            OSError,
            subprocess.SubprocessError
        ):

            return None

    status = git("status", "--porcelain")

    return {

        "commit": git("rev-parse", "HEAD"),

        "workingTreeDirty":

            None if status is None else bool(status)
    }


# ========================================
# Dataset generation
# ========================================

def generate_run(

    design_path: Path,

    profile_name: str,

    generator: Path,

    output: Path
):

    generator = generator.resolve()

    output = output.resolve()

    require(

        generator.is_file(),

        f"Generator not found: {generator}"
    )

    require(

        not output.exists(),

        f"Output already exists: {output}"
    )

    design_bytes = design_path.read_bytes()

    design = json.loads(design_bytes)

    scales, seeds, percentages, policy = profile_settings(

        design,

        profile_name
    )

    output.parent.mkdir(

        parents=True,

        exist_ok=True
    )

    # 먼저 임시 폴더에서 생성 및 검증한 다음
    # 성공한 결과만 최종 경로로 이동한다.
    with tempfile.TemporaryDirectory(

        prefix=".phase16-",

        dir=output.parent

    ) as tmp:

        stage = Path(tmp) / "run"

        datasets = stage / "datasets"

        datasets.mkdir(parents=True)

        (stage / "design_snapshot.json").write_bytes(
            design_bytes
        )

        base_path = Path(tmp) / "base.json"

        rows = []

        for scale in scales:

            for seed in seeds:

                base_path.unlink(missing_ok=True)

                # 응급 비율이 0인 원본 문제를 한 번만 생성
                command = [

                    str(generator),

                    str(base_path),

                    str(scale["surgeries"]),

                    str(seed),

                    str(scale["rooms"]),

                    str(scale["surgeons"]),

                    str(scale["nurses"]),

                    str(scale["mobilePerType"]),

                    "0"
                ]

                process = subprocess.run(

                    command,

                    capture_output=True,

                    text=True,

                    timeout=60
                )

                if process.returncode != 0:

                    raise RuntimeError(

                        f"Generator failed: "

                        f"{process.stderr or process.stdout}"
                    )

                base = read_json(base_path)

                validate_base(

                    base,

                    scale,

                    policy
                )

                signature = base_signature(base)

                for percent in percentages:

                    document = make_case(

                        base,

                        scale,

                        seed,

                        percent,

                        policy
                    )

                    path = datasets / (

                        case_id(scale, seed, percent)

                        + ".json"
                    )

                    write_json(path, document)

                    row = manifest_row(

                        document,

                        scale,

                        seed,

                        percent,

                        policy,

                        path
                    )

                    require(

                        row["base_sha256"] == signature,

                        "Base data changed"
                    )

                    rows.append(row)

                    print(

                        f"[DATA] {row['case_id']} "

                        f"emergency={row['emergency_count']}"
                    )

        # CSV manifest
        with (stage / "manifest.csv").open(

            "w",

            newline="",

            encoding="utf-8"

        ) as f:

            writer = csv.DictWriter(

                f,

                fieldnames=list(rows[0])
            )

            writer.writeheader()

            writer.writerows(rows)

        # JSON manifest
        manifest = {

            "schemaVersion": 1,

            "profile": profile_name,

            "createdAt": datetime.now(
                timezone.utc
            ).isoformat(),

            "designSha256": sha256(design_bytes),

            "manifestCsvSha256": file_hash(
                stage / "manifest.csv"
            ),

            "generatorSha256": file_hash(generator),

            "scriptSha256": file_hash(Path(__file__)),

            "pythonVersion": platform.python_version(),

            "platform": platform.platform(),

            "git": git_info(),

            "caseCount": len(rows),

            "cases": rows
        }

        write_json(

            stage / "manifest.json",

            manifest
        )

        verify_run(stage)

        require(

            not output.exists(),

            f"Output already exists: {output}"
        )

        stage.rename(output)

    return len(rows)


# ========================================
# Integrity verification
# ========================================

def verify_run(directory: Path):

    directory = directory.resolve()

    manifest = read_json(

        directory / "manifest.json"
    )

    require(

        manifest["schemaVersion"] == 1,

        "Invalid manifest schema"
    )

    design_path = directory / "design_snapshot.json"

    require(

        file_hash(design_path)

            == manifest["designSha256"],

        "Design hash mismatch"
    )

    require(

        file_hash(directory / "manifest.csv")

            == manifest["manifestCsvSha256"],

        "CSV manifest hash mismatch"
    )

    design = read_json(design_path)

    scales, seeds, percentages, policy = profile_settings(

        design,

        manifest["profile"]
    )

    expected = {

        case_id(s, seed, percent): (
            s,
            seed,
            percent
        )

        for s in scales

        for seed in seeds

        for percent in percentages
    }

    rows = manifest["cases"]

    require(

        manifest["caseCount"]

            == len(rows)

            == len(expected),

        "Case count mismatch"
    )

    require(

        {row["case_id"] for row in rows}

            == set(expected),

        "Case ID mismatch"
    )

    files = {

        path.name

        for path in (
            directory / "datasets"
        ).glob("*.json")
    }

    require(

        files == {
            cid + ".json"
            for cid in expected
        },

        "Dataset file set mismatch"
    )

    group_hashes = {}

    for row in rows:

        cid = row["case_id"]

        scale, seed, percent = expected[cid]

        path = (

            directory

            / "datasets"

            / (cid + ".json")
        )

        require(

            file_hash(path) == row["sha256"],

            f"Dataset hash mismatch: {cid}"
        )

        actual = manifest_row(

            read_json(path),

            scale,

            seed,

            percent,

            policy,

            path
        )

        require(

            actual == row,

            f"Manifest row mismatch: {cid}"
        )

        group = (

            scale["name"],

            seed
        )

        previous = group_hashes.setdefault(

            group,

            actual["base_sha256"]
        )

        require(

            previous == actual["base_sha256"],

            f"Unmatched base case: {cid}"
        )

    with (directory / "manifest.csv").open(

        newline="",

        encoding="utf-8"

    ) as f:

        csv_rows = list(csv.DictReader(f))

    require(

        csv_rows == [

            {
                key: str(value)

                for key, value in row.items()
            }

            for row in rows
        ],

        "CSV and JSON manifests differ"
    )

    return len(rows)


# ========================================
# CLI
# ========================================

def main():

    parser = argparse.ArgumentParser(

        description="OR-Optima Phase 16 dataset preparation"
    )

    sub = parser.add_subparsers(

        dest="command",

        required=True
    )

    generate = sub.add_parser("generate")

    generate.add_argument(

        "--profile",

        choices=["pilot", "full"],

        required=True
    )

    generate.add_argument(

        "--design",

        type=Path,

        default=DEFAULT_DESIGN
    )

    generate.add_argument(

        "--generator",

        type=Path,

        default=DEFAULT_GENERATOR
    )

    generate.add_argument(

        "--output",

        type=Path
    )

    verify = sub.add_parser("verify")

    verify.add_argument(

        "--output",

        type=Path,

        required=True
    )

    args = parser.parse_args()

    try:

        if args.command == "generate":

            output = args.output or (

                ROOT

                / "data/results/phase16"

                / args.profile
            )

            count = generate_run(

                args.design,

                args.profile,

                args.generator,

                output
            )

            print(

                f"[SUCCESS] {count} datasets generated: "

                f"{output.resolve()}"
            )

        else:

            count = verify_run(args.output)

            print(

                f"[SUCCESS] {count} datasets verified"
            )

        return 0

    except (

        OSError,

        ValueError,

        KeyError,

        TypeError,

        RuntimeError,

        subprocess.SubprocessError

    ) as error:

        print(

            f"[FAIL] {error}",

            file=sys.stderr
        )

        return 1


if __name__ == "__main__":

    raise SystemExit(main())