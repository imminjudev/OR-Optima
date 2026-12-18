import json
import tempfile
import unittest

from pathlib import Path

from build_report import (
    STAGES,
    best_by_condition,
    cell,
    file_hash,
    table,
    validate_state,
)


class ReportTest(unittest.TestCase):

    def test_number_format(self):

        self.assertEqual(
            cell("0"),
            "0",
        )

        self.assertEqual(
            cell("1234.5"),
            "1,234.5",
        )

        self.assertEqual(
            cell(""),
            "—",
        )

        self.assertEqual(
            cell("nan"),
            "—",
        )

        self.assertEqual(
            cell("1e-8", "p_holm"),
            "1e-08",
        )

        self.assertEqual(
            cell("0.125", "validationProbability"),
            "12.5000%",
        )

    def test_markdown_table(self):

        self.assertIn(
            r"a\|b",

            table(
                [{"x": "a|b"}],
                [("X", "x")],
            ),
        )

        self.assertEqual(
            table(
                [],
                [("X", "x")],
            ),

            "해당 결과 없음.",
        )

        with self.assertRaises(ValueError):

            table(
                [{"y": "3"}],
                [("X", "x")],
            )

    def test_condition_winners_and_ties(self):

        base = dict(
            scale="small",

            surgeries="10",

            emergency_target_percent="0",
        )

        data = [
            dict(
                base,
                algorithm="sa",
                objective_mean="10",
            ),

            dict(
                base,
                algorithm="ga",
                objective_mean="10",
            ),

            dict(
                base,
                algorithm="fifo",
                objective_mean="20",
            ),

            dict(
                base,
                algorithm="fifo",
                objective_mean="4",
                emergency_target_percent="30",
            ),
        ]

        self.assertEqual(

            [
                r["algorithm"]

                for r in best_by_condition(data)
            ],

            ["sa", "ga", "fifo"],
        )

    def test_pipeline_completion_and_snapshot(self):

        with tempfile.TemporaryDirectory() as tmp:

            root = Path(tmp)

            paths = {
                "state": root,
                "datasets": root,
            }

            manifest = (
                root / "manifest.json"
            )

            manifest.write_text("{}")

            stages = {
                s: {
                    "status": "COMPLETED"
                }

                for s in STAGES
            }

            stages["datasets"]["result"] = {
                "manifestSha256": file_hash(manifest)
            }

            stages["benchmark"]["result"] = {
                "finished": 80
            }

            plan = {
                "datasets": 8
            }

            summaries = {
                "benchmark": {
                    "finished": 80
                }
            }

            state = dict(
                profile="pilot",

                cppOnly=True,

                plan=plan,

                stages=stages,
            )

            path = root / "state.json"

            def save():

                path.write_text(
                    json.dumps(state)
                )

            save()

            validate_state(
                paths,
                "pilot",
                True,
                plan,
                summaries,
            )

            stages["dynamic"]["status"] = "RUNNING"

            save()

            with self.assertRaises(ValueError):

                validate_state(
                    paths,
                    "pilot",
                    True,
                    plan,
                    summaries,
                )

            stages["dynamic"]["status"] = "COMPLETED"

            save()

            manifest.write_text(
                '{"changed":true}'
            )

            with self.assertRaises(ValueError):

                validate_state(
                    paths,
                    "pilot",
                    True,
                    plan,
                    summaries,
                )


if __name__ == "__main__":
    unittest.main()