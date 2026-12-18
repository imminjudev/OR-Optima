import unittest

import pandas as pd

from generate_datasets import (
    HERE,
    read_json,
)

from run_scalability import (
    make_plan,
    trace_points,
    pareto_and_recommend,
    summarize_runs,
    METRICS,
)


class ScalabilityTest(unittest.TestCase):

    # ========================================
    # 1. 전체 실험 횟수 검사
    # ========================================

    def test_plan_sizes(self):

        design = read_json(
            HERE / "design.json"
        )

        for profile, count, expected in (
            ("pilot", 8, 152),

            ("full", 120, 4440)
        ):

            manifest = {
                "profile": profile,

                "cases": [
                    {
                        "case_id": str(i)
                    }

                    for i in range(count)
                ]
            }

            jobs, repeated = make_plan(
                manifest,

                design
            )

            self.assertEqual(
                len(jobs),

                expected
            )

            self.assertEqual(
                len({
                    j["job_id"]
                    for j in jobs
                }),

                expected
            )

            self.assertEqual(
                len(repeated),

                expected // count
            )

    # ========================================
    # 2. 수렴 체크포인트 검증
    # ========================================

    def test_trace_checkpoints(self):

        result = {
            "candidateEvaluations": 50,

            "objective": 80,

            "trace": [
                {
                    "evaluation": 16,

                    "bestObjective": 100
                },

                {
                    "evaluation": 32,

                    "bestObjective": 90
                },

                {
                    "evaluation": 50,

                    "bestObjective": 80
                },
            ]
        }

        self.assertEqual(
            trace_points(
                result,

                [5, 20, 40, 50]
            ),

            [
                (20, 16, 100),

                (40, 32, 90),

                (50, 50, 80)
            ]
        )

        result["trace"][1]["bestObjective"] = 110

        with self.assertRaises(ValueError):

            trace_points(
                result,

                [20, 50]
            )

    # ========================================
    # 3. 최종 목적함수 불일치 검사
    # ========================================

    def test_trace_final_mismatch(self):

        result = {
            "candidateEvaluations": 20,

            "objective": 99,

            "trace": [
                {
                    "evaluation": 20,

                    "bestObjective": 100
                }
            ]
        }

        with self.assertRaises(ValueError):

            trace_points(
                result,

                [20]
            )

    # ========================================
    # 4. Pareto 및 시간 예산별 추천 검사
    # ========================================

    def test_pareto_and_recommend(self):

        meta = {
            "scale": "small",

            "surgeries": 10,

            "emergency_target_percent": 30
        }

        def row(a, obj, ms, emergency=0):

            return {
                **meta,

                "algorithm": a,

                "budget": 20,

                "mean_emergency_unassigned": emergency,

                "mean_unassigned": emergency,

                "mean_objective": obj,

                "p95_wall_ms": ms
            }

        frame = pd.DataFrame([
            row("sa", 100, 10),

            row("ga", 110, 20),

            row("ga-ls", 90, 30),

            row("priority", 50, 5, 1),
        ])

        marked, recs = pareto_and_recommend(
            frame,

            [1, 15, 40]
        )

        self.assertFalse(
            marked.loc[
                marked["algorithm"].eq("ga"),

                "pareto"
            ].iloc[0]
        )

        self.assertEqual(
            recs.iloc[0]["status"],

            "NO_MATCH"
        )

        self.assertEqual(
            recs.iloc[1]["algorithm"],

            "sa"
        )

        self.assertEqual(
            recs.iloc[2]["algorithm"],

            "ga-ls"
        )

    # ========================================
    # 5. 공정한 비교 데이터셋 검사
    # ========================================

    def test_balanced_cases(self):

        repeated = {
            ("priority", 1, 42),

            ("sa", 20, 2001)
        }

        def row(cid, a, b, seed, objective):

            return {
                "case_id": cid,

                "dataset_seed": 1001,

                "scale": "small",

                "surgeries": 10,

                "emergency_target_percent": 0,

                "algorithm": a,

                "budget": b,

                "solver_seed": seed,

                "run_status": "OK",

                "verified": True,

                **dict.fromkeys(METRICS, 1.0),

                "objective": objective,
            }

        rows = [
            row("A", "priority", 1, 42, 100),

            row("A", "sa", 20, 2001, 80),

            row("B", "priority", 1, 42, 10)
        ]

        balanced, case, summary = summarize_runs(
            rows,

            repeated
        )

        self.assertEqual(
            set(balanced["case_id"]),

            {"A"}
        )

        self.assertEqual(
            case.loc[
                case["algorithm"].eq("sa"),

                "improvement_pct"
            ].iloc[0],

            20
        )


if __name__ == "__main__":

    unittest.main()