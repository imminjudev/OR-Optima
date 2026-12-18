import tempfile
import unittest

from pathlib import Path

from generate_datasets import (
    HERE,
    case_id,
    read_json,
    write_json,
    file_hash
)

from run_robustness import (
    DELTA_METRICS,
    compare_pair,
    make_plan,
    read_records,
    settings,
)


class RobustnessTest(unittest.TestCase):

    def setUp(self):

        self.design = read_json(
            HERE / "design.json"
        )

    def plan(self, profile):

        p = self.design["profiles"][profile]

        cases = [
            {
                "case_id": case_id(
                    scale,
                    seed,
                    percent
                )
            }

            for scale in self.design["scales"]

            if scale["name"] in p["scales"]

            for seed in p["datasetSeeds"]

            for percent in p["emergencyPercentages"]
        ]

        return make_plan(
            {
                "profile": profile,
                "cases": cases
            },

            self.design
        )

    # ========================================
    # 1. 실험 규모 검증
    # ========================================

    def test_plan_sizes(self):

        pilot = self.plan("pilot")

        full = self.plan("full")

        self.assertEqual(len(pilot), 64)

        self.assertEqual(len(full), 1440)

        self.assertEqual(
            sum(
                len(j["training_seeds"])
                for j in pilot
            ),
            192
        )

        self.assertEqual(
            sum(
                len(j["training_seeds"])
                for j in full
            ),
            4320
        )

    # ========================================
    # 2. 학습 및 평가 시나리오 분리
    # ========================================

    def test_disjoint_seeds_and_same_cv(self):

        for job in self.plan("pilot"):

            for seed in job["training_seeds"]:

                args = settings(job, seed)

                self.assertNotEqual(
                    args.training_seed,
                    args.validation_seed
                )

                self.assertEqual(
                    args.cv,
                    [job["cv"]] * 3
                )

                self.assertEqual(args.trials, 256)

                self.assertEqual(args.scenarios, 32)

        self.design["robustness"]["evaluationSeed"] = 3001

        with self.assertRaises(ValueError):

            self.plan("pilot")

    # ========================================
    # 테스트용 시뮬레이션 데이터
    # ========================================

    def fixtures(self):

        sa = dict.fromkeys(
            DELTA_METRICS,
            100.0
        )

        robust = dict.fromkeys(
            DELTA_METRICS,
            80.0
        )

        robust["trainingSeed"] = 3001

        def trial(index, duration, objective):

            return {
                "trial": index,
                "sampledTotalDurationMinutes": duration,
                "objective": objective,
                "overtimeMinutes": 0,
                "cancelledSurgeries": 0
            }

        x = {
            "trials": [
                trial(1, 100, 90),
                trial(2, 120, 110)
            ]
        }

        y = {
            "trials": [
                trial(1, 100, 70),
                trial(2, 120, 90)
            ]
        }

        return sa, robust, x, y

    # ========================================
    # 3. 대응 표본 개선율 검증
    # ========================================

    def test_paired_deltas(self):

        sa, robust, x, y = self.fixtures()

        pair = compare_pair(
            sa,
            robust,
            x,
            y
        )

        self.assertEqual(
            pair["paired_trials"],
            2
        )

        self.assertEqual(
            pair["mean_paired_objective_delta"],
            -20
        )

        self.assertEqual(
            pair["mean_objective_improvement_pct"],
            20
        )

        self.assertEqual(
            pair["robust_better_fraction"],
            1
        )

        # 기준 목적함수가 0이면 개선율은 정의하지 않는다.
        sa["validationMeanObjective"] = 0

        self.assertIsNone(
            compare_pair(
                sa,
                robust,
                x,
                y
            )["mean_objective_improvement_pct"]
        )

    # ========================================
    # 4. 시나리오 불일치 검증
    # ========================================

    def test_scenario_mismatch(self):

        sa, robust, x, y = self.fixtures()

        y["trials"][1][
            "sampledTotalDurationMinutes"
        ] = 121

        with self.assertRaises(ValueError):

            compare_pair(
                sa,
                robust,
                x,
                y
            )

    # ========================================
    # 5. 실험 결과 무결성 검증
    # ========================================

    def test_resume_integrity(self):

        job = self.plan("pilot")[0]

        with tempfile.TemporaryDirectory() as tmp:

            groups = Path(tmp)

            folder = groups / job["group_id"]

            folder.mkdir()

            result = folder / "solution.json"

            write_json(
                result,
                {"value": 1}
            )

            record = {
                "job": job,
                "status": "OK",

                "hashes": {
                    "solution.json": file_hash(result)
                },
            }

            write_json(
                folder / "record.json",
                record
            )

            self.assertEqual(
                read_records([job], groups),

                [record]
            )

            write_json(
                result,
                {"value": 2}
            )

            with self.assertRaises(ValueError):

                read_records(
                    [job],
                    groups
                )


if __name__ == "__main__":

    unittest.main()