import csv
import math
import sys
import tempfile

from pathlib import Path

from test_simulation_cli import (
    make_problem,
    read_json,
    require,
    run,
    write_json,
)


def main():
    if len(sys.argv) != 3:
        raise SystemExit(
            "Usage: test_robust_cli.py "
            "<oroptima_solve> <oroptima_simulate>"
        )

    solve = Path(sys.argv[1]).resolve(strict=True)

    simulate = Path(sys.argv[2]).resolve(strict=True)

    compare = (
        Path(__file__).resolve().parents[1] /
        "research" /
        "robust" /
        "compare.py"
    )

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        problem = root / "problem.json"

        normal_path = root / "normal.json"

        robust_path = root / "robust.json"

        bad = root / "bad.json"

        write_json(
            problem,
            make_problem(),
        )

        # ========================================
        # 1. 기존 SA와 CV=0인 Robust SA
        # ========================================

        run(
            solve,
            problem,
            "sa",
            normal_path,
            20,
            42,
        )

        normal = read_json(normal_path)

        run(
            solve,
            problem,
            "robust-sa",
            robust_path,

            20,
            42,

            8,
            4242,

            0.5,
            0.25,
            0.1,

            0,
            0,
            0,
        )

        robust = read_json(robust_path)

        require(
            robust["algorithm"] == "robust-sa"

            and robust["status"] == "FEASIBLE"

            and robust["verified"] is True

            and robust["traceObjective"] == "robust",

            "Robust solver JSON metadata exported",
        )

        require(
            robust["objective"] ==
                normal["objective"]

            and robust["robustObjective"] ==
                normal["objective"]

            and robust["schedule"] ==
                normal["schedule"],

            "Zero uncertainty reproduces ordinary SA solution",
        )

        require(
            [
                s["bestObjective"]
                for s in robust["trace"]
            ] == [
                s["bestObjective"]
                for s in normal["trace"]
            ],

            "Zero uncertainty reproduces ordinary SA convergence",
        )

        require(
            robust["candidateEvaluations"] == 20

            and robust["scenarioEvaluations"] == 160

            and robust["robustness"]["trainingObjective"]["count"] == 8,

            "Training scenario count and computational budget exported",
        )

        # ========================================
        # 2. 기본 설정 및 기존 명령어 호환
        # ========================================

        run(
            solve,
            problem,
            "robust-sa",
            robust_path,
            2,
            42,
        )

        defaults = read_json(robust_path)

        require(
            defaults["robustness"]["scenarioCount"] == 32

            and defaults["robustness"]["scenarioSeed"] == 4242,

            "Default robust configuration supported",
        )

        run(
            solve,
            problem,
            "fifo",
            bad,
            20,
            42,
        )

        require(
            read_json(bad)["algorithm"] == "fifo",

            "Existing baseline command still works",
        )

        bad.unlink()

        # ========================================
        # 3. 잘못된 robust 인수
        # ========================================

        run(
            solve,
            problem,
            "robust-sa",
            bad,

            10,
            42,

            0,
            4242,

            0.5,
            0.25,
            0.1,

            0.2,
            0.2,
            0.2,

            success=False,
        )

        run(
            solve,
            problem,
            "robust-sa",
            bad,

            10,
            42,

            8,
            4242,

            1.5,
            0.25,
            0.1,

            0.2,
            0.2,
            0.2,

            success=False,
        )

        run(
            solve,
            problem,
            "sa",
            bad,

            10,
            42,

            8,
            4242,

            0.5,
            0.25,
            0.1,

            0.2,
            0.2,
            0.2,

            success=False,
        )

        require(
            not bad.exists(),

            "Invalid arguments do not create output",
        )

        # ========================================
        # 4. 두 솔버를 실제 실행하는 독립 검증
        # ========================================

        out = root / "comparison"

        options = [
            "--solve", str(solve),

            "--simulate", str(simulate),

            "--budget", "12",

            "--scenarios", "8",

            "--trials", "40",

            "--training-seed", "4242",

            "--validation-seed", "9001",

            "--cv", "0.3", "0.3", "0.3",
        ]

        run(
            sys.executable,
            compare,
            problem,
            out,
            *options,
        )

        manifest = read_json(
            out / "manifest.json"
        )

        pair = read_json(
            out / "comparison.json"
        )

        require(
            manifest["status"] == "COMPLETED"

            and len(manifest["commands"]) == 4

            and manifest["config"]["trainingSeed"] !=
                manifest["config"]["validationSeed"],

            "Comparison executes both algorithms and independent validation",
        )

        with (
            out / "summary.csv"
        ).open(encoding="utf-8") as f:
            summary = list(
                csv.DictReader(f)
            )

        with (
            out / "paired_trials.csv"
        ).open(encoding="utf-8") as f:
            trials = list(
                csv.DictReader(f)
            )

        require(
            [row["algorithm"] for row in summary] ==
                ["sa", "robust-sa"]

            and len(trials) == 40

            and pair["sampledDurationTotalsMatched"] is True,

            "Summary and paired raw trials saved",
        )

        deltas = [
            float(t["objectiveDelta"])
            for t in trials
        ]

        require(
            math.isclose(
                sum(deltas) / len(deltas),
                pair["meanPairedObjectiveDelta"],
                abs_tol=1e-9,
            ),

            "Paired mean difference matches raw data",
        )

        require(
            math.isclose(
                float(
                    summary[1]["validationMeanObjective"]
                ) -
                float(
                    summary[0]["validationMeanObjective"]
                ),

                pair["meanPairedObjectiveDelta"],

                abs_tol=1e-9,
            ),

            "Paired and aggregate objective differences agree",
        )

        # ========================================
        # 5. 실험 결과 보호 및 시드 중복 방지
        # ========================================

        before = (
            out / "manifest.json"
        ).read_bytes()

        run(
            sys.executable,
            compare,
            problem,
            out,

            *options,

            success=False,
        )

        require(
            (
                out / "manifest.json"
            ).read_bytes() == before,

            "Existing comparison directory protected",
        )

        conflict = root / "conflict"

        run(
            sys.executable,
            compare,
            problem,
            conflict,

            *options,

            "--validation-seed",
            "4242",

            success=False,
        )

        require(
            not conflict.exists(),

            "Identical training and validation seeds rejected",
        )

    print(
        "[SUCCESS] Robust CLI and paired comparison checks passed."
    )


if __name__ == "__main__":
    main()