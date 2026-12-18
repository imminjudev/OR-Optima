from __future__ import annotations

import argparse
import csv
import fcntl
import math
import platform
import subprocess
import sys
import tempfile

from collections import Counter
from pathlib import Path
from statistics import mean
from types import SimpleNamespace

from generate_datasets import (
    HERE, ROOT, file_hash, git_info, read_json,
    require, verify_run, write_json,
)

from run_benchmark import run_process, normalize


ROBUST_DIR = HERE.parent / "robust"

sys.path.insert(0, str(ROBUST_DIR))

from compare import (
    check_outputs,
    paired_results,
    summarize,
)


DELTA_METRICS = (
    "plannedObjective",
    "validationMeanObjective",
    "validationP95Objective",
    "validationCVaR",
    "validationRobustObjective",
    "validationMeanOvertimeMinutes",
    "validationMeanCancelledSurgeries",
    "validationMeanEmergencyWaitingMinutes",
    "validationAnyCancellationProbability",
    "validationMeanCompletionPercent",
)


# ========================================
# 1. 실험 계획 생성
# ========================================

def make_plan(manifest, design):

    p = design["profiles"][manifest["profile"]]
    r = design["robustness"]

    require(
        r["algorithms"] == ["sa", "robust-sa"],
        "Invalid algorithms"
    )

    seeds = r["trainingScenarioSeeds"]

    require(
        seeds
        and len(set(seeds)) == len(seeds)
        and r["evaluationSeed"] not in seeds,
        "Training/evaluation seed conflict"
    )

    require(
        1 <= r["trainingScenarioCount"] <= 4096
        and 1 <= r["evaluationTrials"] <= 100000,
        "Invalid scenario counts"
    )

    require(
        0 <= r["robustnessWeight"] <= 1
        and 0 <= r["tailWeight"] <= 1
        and 0 < r["tailFraction"] <= 1,
        "Invalid robustness weights"
    )

    require(
        r["cvLevels"]
        and all(
            math.isfinite(cv) and cv >= 0
            for cv in r["cvLevels"]
        ),
        "Invalid CV levels"
    )

    jobs = []

    for case in manifest["cases"]:

        for seed in p["solverSeeds"]:

            for cv in r["cvLevels"]:

                label = format(
                    cv, ".12g"
                ).replace(".", "p")

                jobs.append({
                    **case,

                    "group_id":
                        f"{case['case_id']}__S{seed}__CV{label}",

                    "solver_seed": seed,
                    "cv": cv,
                    "budget": p["candidateBudget"],

                    "training_seeds": seeds,
                    "evaluation_seed": r["evaluationSeed"],
                    "evaluation_trials": r["evaluationTrials"],
                    "training_scenarios": r["trainingScenarioCount"],

                    "alpha": r["robustnessWeight"],
                    "beta": r["tailWeight"],
                    "tail_fraction": r["tailFraction"],
                })

    require(
        jobs
        and len({
            j["group_id"] for j in jobs
        }) == len(jobs),
        "Invalid or duplicate groups"
    )

    return jobs


# ========================================
# 2. 기존 비교 모듈 설정 생성
# ========================================

def settings(job, training_seed):

    return SimpleNamespace(
        search_seed=job["solver_seed"],
        training_seed=training_seed,
        validation_seed=job["evaluation_seed"],

        trials=job["evaluation_trials"],
        scenarios=job["training_scenarios"],
        budget=job["budget"],

        alpha=job["alpha"],
        beta=job["beta"],
        tail_fraction=job["tail_fraction"],

        cv=[job["cv"]] * 3,
    )


# ========================================
# 3. 알고리즘 실행 및 평가
# ========================================

def evaluate(
    job,
    algorithm,
    training_seed,
    problem,
    folder,
    build,
    timeout
):

    folder.mkdir()

    args = settings(job, training_seed)

    solution_path = folder / "solution.json"

    simulation_path = folder / "simulation.json"

    command = [
        build / "oroptima_solve",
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
            *args.cv
        ]

    simulation_command = [
        build / "oroptima_simulate",
        problem,
        solution_path,
        simulation_path,

        args.trials,
        args.validation_seed,

        *args.cv,
    ]

    wall = {}

    for name, cmd in (
        ("solve", command),
        ("simulate", simulation_command)
    ):

        cmd = list(map(str, cmd))

        write_json(
            folder / f"{name}_command.json",
            cmd
        )

        code, wall[name] = run_process(
            cmd,
            timeout,
            folder,
            name
        )

        require(
            code == 0,
            f"{algorithm} {name} exit code {code}"
        )

    solution = read_json(solution_path)

    simulation = read_json(simulation_path)

    # 기존 벤치마크 검증 기능 재사용
    normalize(
        {**job, "algorithm": algorithm},
        solution
    )

    # 기존 Robust SA 비교 검증 기능 재사용
    check_outputs(
        solution,
        simulation,
        algorithm,
        job["case_id"],
        args
    )

    require(
        simulation["schemaVersion"] == 1
        and simulation["simulationType"] == "monte-carlo"
        and simulation["executionPolicy"] == "right-shift-offline",
        "Unexpected simulation policy"
    )

    row = summarize(
        solution,
        simulation,
        args
    )

    if algorithm == "sa":
        row["trainingSeed"] = None

    row.update(
        solveWallMs=wall["solve"],
        simulationWallMs=wall["simulate"]
    )

    return solution, simulation, row


# ========================================
# 4. 동일 시나리오 기반 대응 표본 비교
# ========================================

def compare_pair(
    sa,
    robust,
    sa_simulation,
    robust_simulation
):

    trials = paired_results(
        sa_simulation,
        robust_simulation
    )

    deltas = [
        t["objectiveDelta"]
        for t in trials
    ]

    row = {
        "training_seed": robust["trainingSeed"],
        "paired_trials": len(trials)
    }

    for name in DELTA_METRICS:

        row[f"sa_{name}"] = sa[name]

        row[f"robust_{name}"] = robust[name]

        row[f"delta_{name}"] = (
            robust[name] - sa[name]
        )

    baseline = sa["validationMeanObjective"]

    row["mean_objective_improvement_pct"] = (
        (
            baseline
            - robust["validationMeanObjective"]
        ) / baseline * 100

        if baseline > 0 else None
    )

    row["mean_paired_objective_delta"] = mean(
        deltas
    )

    row["robust_better_fraction"] = (
        sum(d < 0 for d in deltas) / len(deltas)
    )

    row["equal_fraction"] = (
        sum(d == 0 for d in deltas) / len(deltas)
    )

    row["robust_worse_fraction"] = (
        sum(d > 0 for d in deltas) / len(deltas)
    )

    return row


# ========================================
# 5. 실험 그룹 실행
# ========================================

def run_group(job, source, groups, build, timeout):

    final = groups / job["group_id"]

    problem = source / job["dataset_path"]

    with tempfile.TemporaryDirectory(
        prefix=".work-",
        dir=groups
    ) as tmp:

        stage = Path(tmp) / "group"

        stage.mkdir()

        record = {
            "job": job,
            "status": "OK",
            "runs": [],
            "pairs": []
        }

        try:

            # 일반 SA는 학습 시나리오를 사용하지 않는다.
            # 그룹에서 한 번만 생성하고 평가한다.

            sa, sa_sim, sa_row = evaluate(
                job,
                "sa",
                job["training_seeds"][0],
                problem,
                stage / "sa",
                build,
                timeout
            )

            runs = [sa_row]

            pairs = []

            for seed in job["training_seeds"]:

                robust, robust_sim, robust_row = evaluate(
                    job,
                    "robust-sa",
                    seed,
                    problem,
                    stage / f"robust-sa_{seed}",
                    build,
                    timeout
                )

                require(
                    sa["candidateEvaluations"]
                        == robust["candidateEvaluations"],
                    "Unequal candidate evaluations"
                )

                pair = compare_pair(
                    sa_row,
                    robust_row,
                    sa_sim,
                    robust_sim
                )

                # CV=0에서는 기존 SA와 동일해야 한다.
                if job["cv"] == 0:

                    require(
                        sa["schedule"] == robust["schedule"]
                        and pair["equal_fraction"] == 1.0,
                        "Zero-CV schedules or objectives differ"
                    )

                runs.append(robust_row)

                pairs.append(pair)

            require(
                file_hash(problem) == job["sha256"],
                "Dataset changed"
            )

            record.update(
                runs=runs,
                pairs=pairs
            )

        except (
            OSError,
            ValueError,
            KeyError,
            TypeError,
            RuntimeError,
            subprocess.SubprocessError
        ) as error:

            record.update(
                status="ERROR",
                error=str(error)
            )

        # 결과와 실행 명령 기록의 무결성 해시
        record["hashes"] = {
            str(path.relative_to(stage)): file_hash(path)

            for path in stage.rglob("*.json")

            if path.is_file()
        }

        write_json(
            stage / "record.json",
            record
        )

        # 완료된 그룹만 최종 경로로 이동
        stage.rename(final)

    return record


# ========================================
# 6. 이전 실험 결과 복원
# ========================================

def read_records(jobs, groups):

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

        for name, digest in record["hashes"].items():

            require(
                file_hash(folder / name) == digest,
                f"File changed: {folder / name}"
            )

        records.append(record)

    return records


# ========================================
# 7. CSV 파일 저장
# ========================================

def csv_export(path, rows, fallback):

    temp = path.with_suffix(".tmp")

    fields = list(rows[0]) if rows else fallback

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

    temp.replace(path)


def export(jobs, groups, output):

    records = read_records(jobs, groups)

    runs, pairs, errors = [], [], []

    for record in records:

        meta = {
            k: v
            for k, v in record["job"].items()
            if k != "training_seeds"
        }

        if record["status"] == "OK":

            runs.extend(
                {**meta, **row}
                for row in record["runs"]
            )

            pairs.extend(
                {**meta, **row}
                for row in record["pairs"]
            )

        else:

            errors.append({
                **meta,
                "error": record["error"]
            })

    csv_export(
        output / "robustness_runs.csv",
        runs,
        ["group_id", "algorithm"]
    )

    csv_export(
        output / "robustness_pairs.csv",
        pairs,
        ["group_id", "training_seed"]
    )

    csv_export(
        output / "errors.csv",
        errors,
        ["group_id", "error"]
    )

    summary = {
        "plannedGroups": len(jobs),
        "finishedGroups": len(records),
        "pendingGroups": len(jobs) - len(records),

        "statusCounts": dict(
            Counter(r["status"] for r in records)
        ),

        "algorithmRuns": len(runs),
        "pairedComparisons": len(pairs),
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
# 8. Main
# ========================================

def main():

    parser = argparse.ArgumentParser(
        description="Phase 16-C robustness experiment"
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

            or ROOT / "data/results/phase16/robustness" / args.profile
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
            read_json(source / "design_snapshot.json")
        )

        # ========================================
        # 실험 재현성 기록
        # ========================================

        files = [
            Path(__file__),
            HERE / "generate_datasets.py",
            HERE / "run_benchmark.py",
            ROBUST_DIR / "compare.py",

            build / "oroptima_solve",
            build / "oroptima_simulate"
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

                (output / "config.tmp").replace(config_path)

            groups.mkdir(exist_ok=True)

            done = {
                r["job"]["group_id"]
                for r in read_records(jobs, groups)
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
                        record["status"],
                        record.get("error", ""),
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