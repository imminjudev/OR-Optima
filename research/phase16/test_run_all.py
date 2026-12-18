import tempfile
import unittest

from pathlib import Path
from unittest.mock import patch

from run_all import (
    HERE,
    commands,
    layout,
    plan_counts,
    read_json,
    run_stage,
    verify_hashes,
    verify_summary,
    file_hash,
)


class PipelineTest(unittest.TestCase):

    def setUp(self):

        self.design = read_json(
            HERE / "design.json"
        )

        self.plan = plan_counts(
            self.design,
            "pilot",
            True,
        )

    def test_full_plan(self):

        p = plan_counts(
            self.design,
            "full",
        )

        self.assertEqual(p["datasets"], 120)
        self.assertEqual(p["exactRuns"], 18)
        self.assertEqual(p["benchmark"], 1578)
        self.assertEqual(p["robustness"], 5760)
        self.assertEqual(p["dynamic"], 5760)
        self.assertEqual(p["scalability"], 4440)

        self.assertEqual(
            p["plannedOptimizationRuns"],
            17538,
        )

        self.assertEqual(
            p["monteCarloTrials"],
            1474560,
        )

    def test_pilot_plan(self):

        self.assertEqual(
            self.plan["benchmark"],
            80,
        )

        self.assertEqual(
            self.plan["robustnessGroups"],
            64,
        )

        self.assertEqual(
            self.plan["robustness"],
            256,
        )

        self.assertEqual(
            self.plan["dynamic"],
            256,
        )

        self.assertEqual(
            self.plan["scalability"],
            152,
        )

        self.assertEqual(
            self.plan["plannedOptimizationRuns"],
            744,
        )

        self.assertEqual(
            plan_counts(
                self.design,
                "pilot",
            )["exactRuns"],
            4,
        )

    def test_paths_and_commands(self):

        root = Path("/tmp/phase16")

        p = layout(
            root,
            "pilot",
            True,
        )

        q = layout(
            root,
            "pilot",
            False,
        )

        self.assertNotEqual(
            p["benchmark"],
            q["benchmark"],
        )

        self.assertNotEqual(
            p["state"],
            q["state"],
        )

        self.assertEqual(
            p["robustness"],
            q["robustness"],
        )

        c = commands(
            p,
            "pilot",
            root / "build",
            True,
            900,
        )

        self.assertIn(
            "--cpp-only",
            c["benchmark"],
        )

        self.assertIn(
            "--analyze",
            c["scalability-analysis"],
        )

        self.assertIn(
            str(p["benchmark"]),
            c["analysis"],
        )

    def test_exact_no_solution(self):

        p = plan_counts(
            self.design,
            "pilot",
        )

        summary = dict(
            planned=84,
            finished=84,
            pending=0,

            statusCounts={
                "OK": 80,
                "NO_SOLUTION": 4,
            },

            referenceConflictCases=[],
        )

        verify_summary(
            "benchmark",
            summary,
            p,
        )

        with self.assertRaises(ValueError):

            verify_summary(
                "benchmark",
                dict(
                    summary,

                    statusCounts={
                        "OK": 79,
                        "NO_SOLUTION": 5,
                    },
                ),
                p,
            )

        with self.assertRaises(ValueError):

            verify_summary(
                "benchmark",
                dict(
                    summary,
                    referenceConflictCases=["case"],
                ),
                p,
            )

    def test_incomplete_or_error(self):

        summary = dict(
            planned=80,
            finished=79,
            pending=1,

            statusCounts={
                "OK": 79,
            },

            referenceConflictCases=[],
        )

        with self.assertRaises(ValueError):

            verify_summary(
                "benchmark",
                summary,
                self.plan,
            )

        with self.assertRaises(ValueError):

            verify_summary(
                "benchmark",
                dict(
                    summary,
                    finished=80,
                    pending=0,

                    statusCounts={
                        "OK": 79,
                        "ERROR": 1,
                    },
                ),
                self.plan,
            )

    def test_dynamic_skips(self):

        summary = dict(
            plannedGroups=16,
            finishedGroups=16,
            pendingGroups=0,

            plannedRuns=256,
            recordedRuns=256,

            statusCounts={
                "OK": 240,
                "SKIPPED": 16,
            },
        )

        verify_summary(
            "dynamic",
            summary,
            self.plan,
        )

        with self.assertRaises(ValueError):

            verify_summary(
                "dynamic",
                dict(
                    summary,
                    recordedRuns=255,
                ),
                self.plan,
            )

    def test_hashes(self):

        with tempfile.TemporaryDirectory() as tmp:

            base = Path(tmp)

            path = base / "report.csv"

            path.write_text(
                "original\n"
            )

            hashes = {
                "report.csv": file_hash(path)
            }

            verify_hashes(
                hashes,
                base,
                required=["report.csv"],
            )

            with self.assertRaises(ValueError):

                verify_hashes(
                    hashes,
                    base,
                    required=["missing.csv"],
                )

            with self.assertRaises(ValueError):

                verify_hashes(
                    {"../outside.csv": "abc"},
                    base,
                )

            path.write_text(
                "changed\n"
            )

            with self.assertRaises(ValueError):

                verify_hashes(
                    hashes,
                    base,
                )

    def test_existing_analysis_is_not_overwritten(self):

        with tempfile.TemporaryDirectory() as tmp:

            base = Path(tmp)

            paths = {
                "analysis": base
            }

            with patch(
                "run_all.run_child"
            ) as launch:

                with patch(
                    "run_all.verify_analysis",
                    return_value={"verified": True},
                ) as verify:

                    self.assertEqual(
                        run_stage(
                            "analysis",
                            paths,
                            ["unused"],
                            "pilot",
                            self.plan,
                        ),

                        {"verified": True},
                    )

                    launch.assert_not_called()

                    verify.assert_called_once()


if __name__ == "__main__":
    unittest.main()