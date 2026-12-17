import tempfile
import unittest

from pathlib import Path

from generate_datasets import (
    HERE,
    case_id,
    read_json,
    write_json,
    file_hash,
)

from run_benchmark import (
    METRICS,
    attach_references,
    build_plan,
    load_rows,
    normalize,
    percent_gap,
)


class BenchmarkTest(unittest.TestCase):

    def setUp(self):

        self.design = read_json(
            HERE / "design.json"
        )

    # ========================================
    # 테스트용 실험 계획
    # ========================================

    def plan(self, profile):

        p = self.design["profiles"][profile]

        cases = [
            {
                "case_id": case_id(
                    scale,
                    seed,
                    percent
                ),

                "surgeries": scale["surgeries"],

                "dataset_seed": seed,

                "emergency_count": (
                    scale["surgeries"] * percent + 50
                ) // 100
            }

            for scale in self.design["scales"]

            if scale["name"] in p["scales"]

            for seed in p["datasetSeeds"]

            for percent in p["emergencyPercentages"]
        ]

        return build_plan(
            {
                "profile": profile,
                "cases": cases
            },

            self.design
        )

    # ========================================
    # CP-SAT 가상 결과
    # ========================================

    def exact_fixture(self, status):

        job = next(
            j

            for j in self.plan("pilot")

            if j["algorithm"] == "cp-sat"
        )

        n = job["surgeries"]

        feasible = status in {
            "FEASIBLE",
            "OPTIMAL"
        }

        raw = {
            "schemaVersion": 1,

            "problemId": job["case_id"],

            "algorithm": "CP-SAT",

            "seed": 42,

            "workers": 1,

            "timeLimitSeconds": 10,

            "status": status,

            "provenOptimal": status == "OPTIMAL",

            "elapsedMs": 15,

            "modelBuildMs": 5,

            "totalOptimizationMs": 20,

            "objective": 100 if feasible else None,

            "bestBound":
                (100 if status == "OPTIMAL" else 80)
                if feasible else None,

            "assigned": n if feasible else None,

            "unassigned": 0 if feasible else None,

            "schedule":
                {"entries": [{}] * n}
                if feasible else None,
        }

        verified = {
            **dict.fromkeys(METRICS, 0),

            "assigned": n,

            "completion_pct": 100,

            "verified": True,

            "problem_id": job["case_id"],

            "status": status,

            "proven_optimal": status == "OPTIMAL",

            "objective": 100,

            "best_bound": raw["bestBound"],
        }

        return job, raw, verified

    # ========================================
    # 1. 전체 실험 횟수 검사
    # ========================================

    def test_plan_sizes(self):

        pilot = self.plan("pilot")

        full = self.plan("full")

        self.assertEqual(
            len(pilot),
            84
        )

        self.assertEqual(
            len(full),
            1578
        )

        self.assertEqual(
            sum(
                j["algorithm"] == "cp-sat"

                for j in full
            ),
            18
        )

        self.assertEqual(
            len({
                j["job_id"]
                for j in full
            }),

            len(full)
        )

    # ========================================
    # 2. CP-SAT 교차 검증 결과 검사
    # ========================================

    def test_verified_exact(self):

        job, raw, verification = self.exact_fixture(
            "OPTIMAL"
        )

        row = normalize(
            job,
            raw,
            verification
        )

        self.assertEqual(
            row["run_status"],
            "OK"
        )

        self.assertTrue(
            row["proven_optimal"]
        )

        verification["objective"] = 99

        with self.assertRaises(ValueError):

            normalize(
                job,
                raw,
                verification
            )

    # ========================================
    # 3. 해를 찾지 못한 경우
    # ========================================

    def test_unknown_has_no_objective(self):

        job, raw, _ = self.exact_fixture(
            "UNKNOWN"
        )

        row = normalize(
            job,
            raw
        )

        self.assertEqual(
            row["run_status"],
            "NO_SOLUTION"
        )

        self.assertFalse(
            row["verified"]
        )

        self.assertNotIn(
            "objective",
            row
        )

    # ========================================
    # 4. 최적성 Gap 및 Lower Bound Gap
    # ========================================

    def test_gap_distinguishes_incumbent_and_bound(self):

        job, raw, verification = self.exact_fixture(
            "FEASIBLE"
        )

        exact = {
            **job,

            **normalize(
                job,
                raw,
                verification
            )
        }

        heuristic = {
            **exact,

            "algorithm": "sa",

            "objective": 90
        }

        self.assertFalse(
            attach_references(
                [exact, heuristic]
            )
        )

        self.assertNotIn(
            "optimality_gap_pct",
            heuristic
        )

        self.assertAlmostEqual(
            heuristic["lower_bound_gap_pct"],
            12.5
        )

        job, raw, verification = self.exact_fixture(
            "OPTIMAL"
        )

        exact = {
            **job,

            **normalize(
                job,
                raw,
                verification
            )
        }

        heuristic = {
            **exact,

            "algorithm": "sa",

            "objective": 120
        }

        self.assertFalse(
            attach_references(
                [exact, heuristic]
            )
        )

        self.assertEqual(
            heuristic["optimality_gap_pct"],
            20
        )

        self.assertIsNone(
            percent_gap(10, 0)
        )

    # ========================================
    # 5. CP-SAT 하한 충돌 검사
    # ========================================

    def test_conflicting_bound(self):

        job, raw, verification = self.exact_fixture(
            "FEASIBLE"
        )

        exact = {
            **job,

            **normalize(
                job,
                raw,
                verification
            )
        }

        heuristic = {
            **exact,

            "algorithm": "ga",

            "objective": 70
        }

        self.assertEqual(
            attach_references(
                [exact, heuristic]
            ),

            {job["case_id"]}
        )

        self.assertNotIn(
            "lower_bound_gap_pct",
            heuristic
        )

    # ========================================
    # 6. 재개 및 결과 무결성 검사
    # ========================================

    def test_resume_hash(self):

        job = self.plan("pilot")[0]

        with tempfile.TemporaryDirectory() as tmp:

            root = Path(tmp)

            folder = root / job["job_id"]

            folder.mkdir()

            result = folder / "result.json"

            write_json(
                result,
                {"test": True}
            )

            row = {
                **job,

                "result_sha256": file_hash(result),

                "run_status": "OK"
            }

            write_json(
                folder / "row.json",
                row
            )

            self.assertEqual(
                load_rows([job], root),
                [row]
            )

            # 결과 파일을 변경하면 재개 시 거부해야 한다.
            write_json(
                result,
                {"test": False}
            )

            with self.assertRaises(ValueError):

                load_rows(
                    [job],
                    root
                )


if __name__ == "__main__":

    unittest.main()