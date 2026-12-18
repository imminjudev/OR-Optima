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

from run_dynamic import (
    DELTA_FIELDS,
    attach_deltas,
    base_row,
    build_events,
    can_extend,
    load_records,
    make_plan,
)


# ========================================
# 테스트용 문제 생성
# ========================================

def fixture():

    availability = {
        "start": 0,
        "end": 400
    }

    limits = {
        "maxContinuousMinutes": 150,
        "minBreakMinutes": 30
    }

    problem = {
        "horizonMinutes": 400,

        "surgeries": [
            {
                "id": "S1",

                "name": "S1",

                "estimatedDuration": 40,

                "priority": "Elective",

                "releaseTime": 0,

                "specialty": "GeneralSurgery",

                "requiredNurses": 1,

                "requiredFixedEquipment": [],

                "requiredMobileEquipment": []
            },

            {
                "id": "S2",

                "name": "S2",

                "estimatedDuration": 40,

                "priority": "Elective",

                "releaseTime": 0,

                "specialty": "GeneralSurgery",

                "requiredNurses": 1,

                "requiredFixedEquipment": [],

                "requiredMobileEquipment": []
            },
        ],

        "rooms": [
            {
                "id": "R1",

                "availability": availability
            }
        ],

        "surgeons": [
            {
                "id": "D1",

                "availability": availability,

                "limits": limits
            }
        ],

        "nurses": [
            {
                "id": "N1",

                "availability": availability,

                "limits": limits
            }
        ],

        "equipment": [],
    }

    def entry(sid, start, end):

        return {
            "surgeryId": sid,

            "start": start,

            "end": end,

            "roomId": "R1",

            "surgeonId": "D1",

            "nurseIds": ["N1"],

            "equipmentIds": []
        }

    baseline = {
        "schedule": {
            "entries": [
                entry("S1", 0, 40),

                entry("S2", 50, 90)
            ]
        }
    }

    return problem, baseline


class DynamicExperimentTest(unittest.TestCase):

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
    # 1. 전체 실험 횟수 검증
    # ========================================

    def test_plan_sizes(self):

        pilot = self.plan("pilot")

        full = self.plan("full")

        self.assertEqual(
            len(pilot),
            16
        )

        self.assertEqual(
            len(full),
            360
        )

        self.assertEqual(
            sum(
                (1 + len(j["delays"])) * len(j["weights"])

                for j in pilot
            ),

            256
        )

        self.assertEqual(
            sum(
                (1 + len(j["delays"])) * len(j["weights"])

                for j in full
            ),

            5760
        )

    # ========================================
    # 2. 동일한 지연 대상 검증
    # ========================================

    def test_common_anchor(self):

        problem, baseline = fixture()

        events = dict(
            build_events(
                problem,

                baseline,

                [10, 30, 60]
            )
        )

        self.assertEqual(
            events["emergency"]["occurredAt"],

            20
        )

        self.assertEqual(
            events["emergency"]["surgery"]["id"],

            "P16-NEW-EMERGENCY"
        )

        self.assertEqual(
            problem["surgeries"][0]["id"],

            "S1"
        )

        for delay in (10, 30, 60):

            event = events[f"delay_{delay}"]

            self.assertEqual(
                event["surgeryId"],

                "S1"
            )

            self.assertEqual(
                event["occurredAt"],

                20
            )

            self.assertEqual(
                event["additionalMinutes"],

                delay
            )

    # ========================================
    # 3. 연속 근무 제한 검증
    # ========================================

    def test_continuous_work_limit(self):

        problem, baseline = fixture()

        entries = baseline["schedule"]["entries"]

        self.assertTrue(
            can_extend(
                problem,

                entries,

                entries[1],

                60
            )
        )

        self.assertFalse(
            can_extend(
                problem,

                entries,

                entries[1],

                61
            )
        )

    # ========================================
    # 4. 지연 대상이 없는 경우
    # ========================================

    def test_no_delay_target(self):

        problem, baseline = fixture()

        baseline["schedule"]["entries"] = (
            baseline["schedule"]["entries"][:1]
        )

        events = dict(
            build_events(
                problem,

                baseline,

                [10, 30, 60]
            )
        )

        self.assertIsNotNone(
            events["emergency"]
        )

        self.assertTrue(
            all(
                events[f"delay_{d}"] is None

                for d in (10, 30, 60)
            )
        )

    # ========================================
    # 5. 가중치 0 기준 비교 검증
    # ========================================

    def test_weight_zero_reference(self):

        ref = {
            "scenario": "emergency",

            "weight": 0,

            "status": "OK",

            **dict.fromkeys(
                DELTA_FIELDS,
                10
            )
        }

        other = {
            **ref,

            "weight": 100,

            "disrupted_surgeries": 3
        }

        attach_deltas(
            [ref, other]
        )

        self.assertEqual(
            other["delta_vs_weight0_disrupted_surgeries"],

            -7
        )

        self.assertEqual(
            other["delta_vs_weight0_operational_objective"],

            0
        )

    # ========================================
    # 6. 실험 재개 및 무결성 검사
    # ========================================

    def test_resume_integrity(self):

        job = self.plan("pilot")[0]

        with tempfile.TemporaryDirectory() as tmp:

            groups = Path(tmp)

            folder = groups / job["group_id"]

            folder.mkdir()

            result = folder / "baseline.json"

            write_json(
                result,

                {"value": 1}
            )

            rows = [
                base_row(job, s, w)

                for s in [
                    "emergency",

                    *[
                        f"delay_{d}"

                        for d in job["delays"]
                    ]
                ]

                for w in job["weights"]
            ]

            record = {
                "job": job,

                "rows": rows,

                "hashes": {
                    "baseline.json": file_hash(result)
                }
            }

            write_json(
                folder / "record.json",

                record
            )

            self.assertEqual(
                load_records(
                    [job],
                    groups
                ),

                [record]
            )

            write_json(
                result,

                {"value": 2}
            )

            with self.assertRaises(ValueError):

                load_records(
                    [job],
                    groups
                )


if __name__ == "__main__":

    unittest.main()