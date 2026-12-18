import unittest

import numpy as np
import pandas as pd

from analyze_results import (
    BM,
    META,
    HEURISTICS,
    aggregate,
    benchmark_analysis,
    complete_cells,
    gap,
    holm,
    improvement,
    sign_tests,
    validate_rows,
)


class AnalysisTest(unittest.TestCase):

    # ========================================
    # 1. 반복 실험 완전성 검사
    # ========================================

    def test_complete_repeats(self):

        frame = pd.DataFrame({
            "case": ["A", "A", "B"],

            "seed": [1, 2, 1],

            "value": [3, 5, 9]
        })

        kept = complete_cells(
            frame,

            ["case"],

            ["seed"],

            {
                (1,),
                (2,)
            }
        )

        self.assertEqual(
            kept["case"].tolist(),

            ["A", "A"]
        )

        case = kept.groupby(
            "case",

            as_index=False
        )["value"].mean()

        self.assertEqual(
            case["value"].tolist(),

            [4]
        )

    # ========================================
    # 2. 평균 및 표준편차
    # ========================================

    def test_descriptive_summary(self):

        frame = pd.DataFrame({
            "group": ["A", "A"],

            "value": [2.0, 4.0]
        })

        result = aggregate(
            frame,

            ["group"],

            ["value"]
        ).iloc[0]

        self.assertEqual(
            result["n_cases"],

            2
        )

        self.assertEqual(
            result["value_mean"],

            3
        )

        self.assertAlmostEqual(
            result["value_std"],

            np.sqrt(2)
        )

    # ========================================
    # 3. 개선율 및 Gap 계산
    # ========================================

    def test_improvement_and_gap(self):

        values = improvement(
            pd.Series([100, 0]),

            pd.Series([80, 10])
        )

        self.assertEqual(
            values.iloc[0],

            20
        )

        self.assertTrue(
            np.isnan(values.iloc[1])
        )

        self.assertAlmostEqual(
            gap(90, 80),

            12.5
        )

        self.assertTrue(
            np.isnan(gap(10, 0))
        )

        self.assertEqual(
            gap(0, 0),

            0
        )

    # ========================================
    # 4. 대응 표본 및 Holm 보정
    # ========================================

    def test_sign_blocks_and_holm(self):

        frame = pd.DataFrame({
            "scale": ["small"] * 4,

            "algorithm": ["sa"] * 4,

            "dataset_seed": [1, 1, 2, 2],

            "delta": [-1, -3, -2, -4]
        })

        row = sign_tests(
            frame,

            "bench",

            [
                "scale",
                "algorithm"
            ],

            "delta"
        )[0]

        self.assertEqual(
            row["n_blocks"],

            2
        )

        self.assertEqual(
            row["wins"],

            2
        )

        self.assertEqual(
            row["p_raw"],

            0.5
        )

        adjusted = holm([
            {
                "family": "a",

                "p_raw": 0.01
            },

            {
                "family": "a",

                "p_raw": 0.03
            },

            {
                "family": "a",

                "p_raw": 0.04
            },
        ])

        self.assertEqual(
            [
                r["p_holm"]
                for r in adjusted
            ],

            [0.03, 0.06, 0.06]
        )

    # ========================================
    # CP-SAT 테스트용 데이터
    # ========================================

    def exact_fixture(self):

        case = {
            "case_id": "A",

            "dataset_seed": 1001,

            "scale": "tiny",

            "surgeries": 5,

            "emergency_target_percent": 0,

            "sha256": "hash"
        }

        rows = [
            {
                **case,

                **dict.fromkeys(BM, 100.0),

                "algorithm": a,

                "solver_seed":
                    2001

                    if a in {
                        "sa",
                        "ga",
                        "ga-ls"
                    }

                    else 42,

                "run_status": "OK",

                "verified": True,

                "solver_status": "FEASIBLE",

                "proven_optimal": False,

                "best_bound": np.nan
            }

            for a in HEURISTICS
        ]

        rows.append({
            **case,

            "algorithm": "cp-sat",

            "solver_seed": 42,

            "run_status": "OK",

            "verified": True,

            "objective": 120,

            "solver_status": "FEASIBLE",

            "proven_optimal": False,

            "best_bound": 80
        })

        profile = {
            "solverSeeds": [2001]
        }

        design = {
            "benchmark": {
                "exactMaxSurgeries": 10,

                "exactDatasetSeeds": [1001]
            }
        }

        config = {
            "plannedJobs": 8
        }

        return (
            pd.DataFrame(rows),

            pd.DataFrame([case]),

            profile,

            design,

            config
        )

    # ========================================
    # 5. 정확해법 결과 검증
    # ========================================

    def test_exact_bounds(self):

        raw, cases, profile, design, config = (
            self.exact_fixture()
        )

        _, exact, gaps, _ = benchmark_analysis(
            raw,

            cases,

            profile,

            design,

            config
        )

        self.assertFalse(
            exact.iloc[0]["reference_conflict"]
        )

        self.assertTrue(
            gaps["optimality_gap_pct"].isna().all()
        )

        self.assertTrue(
            (gaps["lower_bound_gap_pct"] == 25).all()
        )

        # 잘못된 하한 검증
        raw.loc[
            raw["algorithm"].eq("cp-sat"),

            "best_bound"
        ] = 110

        _, exact, gaps, _ = benchmark_analysis(
            raw,

            cases,

            profile,

            design,

            config
        )

        self.assertTrue(
            exact.iloc[0]["reference_conflict"]
        )

        self.assertTrue(
            gaps.empty
        )

        # 최적해 증명이 완료된 경우
        ix = raw["algorithm"].eq("cp-sat")

        raw.loc[ix, "best_bound"] = 80

        raw.loc[ix, "objective"] = 80

        raw.loc[ix, "solver_status"] = "OPTIMAL"

        raw.loc[ix, "proven_optimal"] = True

        _, _, gaps, _ = benchmark_analysis(
            raw,

            cases,

            profile,

            design,

            config
        )

        self.assertTrue(
            (
                gaps["optimality_gap_pct"] == 25
            ).all()
        )

    # ========================================
    # 6. 데이터셋 정보 불일치 검사
    # ========================================

    def test_invalid_dataset_metadata(self):

        raw, cases, _, _, _ = self.exact_fixture()

        expected = set(
            raw[[
                "case_id",

                "algorithm",

                "solver_seed"
            ]].itertuples(
                index=False,

                name=None
            )
        )

        raw.loc[0, "sha256"] = "incorrect"

        with self.assertRaises(ValueError):

            validate_rows(
                raw,

                cases,

                [
                    "case_id",

                    "algorithm",

                    "solver_seed"
                ],

                expected
            )


if __name__ == "__main__":

    unittest.main()