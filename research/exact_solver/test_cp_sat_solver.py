import unittest

from copy import deepcopy

from cp_sat_solver import ExactSolver


def make_surgery(
    surgery_id,
    duration=60,
    release=0,
    priority="Elective"
):

    return {
        "id": surgery_id,
        "name": "Test Surgery",
        "specialty": "Orthopedics",
        "priority": priority,
        "estimatedDuration": duration,
        "releaseTime": release,
        "requiredNurses": 1,
        "requiredFixedEquipment": [],
        "requiredMobileEquipment": []
    }


def make_problem():

    availability = {
        "start": 0,
        "end": 240
    }

    limits = {
        "maxContinuousMinutes": 100,
        "minBreakMinutes": 20
    }

    return {
        "id": "EXACT-TEST",

        "horizonMinutes": 240,

        "surgeries": [
            make_surgery("S1"),
            make_surgery("S2")
        ],

        "rooms": [
            {
                "id": "R1",
                "fixedEquipment": [],
                "availability": deepcopy(availability),
                "regularEnd": 240,
                "turnoverMinutes": 10
            }
        ],

        "surgeons": [
            {
                "id": "D1",
                "specialty": "Orthopedics",
                "availability": deepcopy(availability),
                "regularEnd": 240,
                "limits": deepcopy(limits)
            }
        ],

        "nurses": [
            {
                "id": "N1",
                "availability": deepcopy(availability),
                "regularEnd": 240,
                "limits": deepcopy(limits)
            }
        ],

        "equipment": [],

        "weights": {
            "idle": 1,
            "overtime": 3,
            "electiveWaiting": 2,
            "emergencyWaiting": 10
        }
    }


def run_solver(problem):

    solver = ExactSolver(problem)

    return solver.solve(
        time_limit=10.0,
        workers=1,
        seed=42
    )


class ExactSolverTest(unittest.TestCase):

    # ========================================
    # Test 01: 최적해 및 연속 근무 제한
    # ========================================

    def test_optimal_schedule(self):

        problem = make_problem()

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        self.assertEqual(
            result["assigned"],
            2
        )

        self.assertEqual(
            result["unassigned"],
            0
        )

        self.assertEqual(
            result["objective"],
            170
        )

        entries = result["schedule"]["entries"]

        self.assertEqual(entries[0]["start"], 0)

        self.assertEqual(entries[0]["end"], 60)

        self.assertEqual(entries[1]["start"], 80)

        self.assertEqual(entries[1]["end"], 140)

        self.assertAlmostEqual(
            result["bestBound"],
            result["objective"]
        )

    # ========================================
    # Test 02: 응급 수술 우선
    # ========================================

    def test_emergency_waiting_weight(self):

        problem = make_problem()

        problem["surgeries"][1]["priority"] = "Emergency"

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        entries = result["schedule"]["entries"]

        self.assertEqual(
            entries[0]["surgeryId"],
            "S2"
        )

        self.assertEqual(
            entries[0]["start"],
            0
        )

        self.assertEqual(
            result["objective"],
            170
        )

    # ========================================
    # Test 03: 초과근무 계산
    # ========================================

    def test_overtime(self):

        problem = make_problem()

        problem["surgeries"] = [
            make_surgery("S1", duration=60)
        ]

        problem["rooms"][0]["regularEnd"] = 50
        problem["surgeons"][0]["regularEnd"] = 50
        problem["nurses"][0]["regularEnd"] = 50

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        # 수술실 10분 + 의사 10분 + 간호사 10분
        # 전체 초과근무 30분 * 가중치 3 = 90

        self.assertEqual(
            result["objective"],
            90
        )

    # ========================================
    # Test 04: 미배정 페널티
    # ========================================

    def test_unassigned_penalty(self):

        problem = make_problem()

        problem["surgeries"][1]["releaseTime"] = 230

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        self.assertEqual(
            result["assigned"],
            1
        )

        self.assertEqual(
            result["unassigned"],
            1
        )

        self.assertEqual(
            result["unassignedSurgeryIds"],
            ["S2"]
        )

        self.assertEqual(
            result["penaltyPerUnassigned"],
            3361
        )

        self.assertEqual(
            result["objective"],
            3361
        )

    # ========================================
    # Test 05: 수술실 고정 장비 제약조건
    # ========================================

    def test_missing_fixed_equipment(self):

        problem = make_problem()

        problem["surgeries"][0][
            "requiredFixedEquipment"
        ] = ["Laparoscope"]

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        self.assertEqual(
            result["unassignedSurgeryIds"],
            ["S1"]
        )

    # ========================================
    # Test 06: 담당 의사 전문과 제약조건
    # ========================================

    def test_wrong_specialty(self):

        problem = make_problem()

        problem["surgeons"][0][
            "specialty"
        ] = "CardiacSurgery"

        result = run_solver(problem)

        self.assertEqual(
            result["assigned"],
            0
        )

        self.assertEqual(
            result["unassigned"],
            2
        )

    # ========================================
    # Test 07: 공유 이동형 의료 장비
    # ========================================

    def test_shared_equipment(self):

        problem = make_problem()

        room = deepcopy(problem["rooms"][0])
        room["id"] = "R2"

        doctor = deepcopy(problem["surgeons"][0])
        doctor["id"] = "D2"

        nurse = deepcopy(problem["nurses"][0])
        nurse["id"] = "N2"

        problem["rooms"].append(room)
        problem["surgeons"].append(doctor)
        problem["nurses"].append(nurse)

        problem["equipment"] = [
            {
                "id": "E1",
                "type": "CArm",
                "availability": {
                    "start": 0,
                    "end": 240
                }
            }
        ]

        for surgery in problem["surgeries"]:

            surgery[
                "requiredMobileEquipment"
            ] = ["CArm"]

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        self.assertEqual(
            result["assigned"],
            2
        )

        entries = result["schedule"]["entries"]

        self.assertLessEqual(
            entries[0]["end"],
            entries[1]["start"]
        )

        self.assertEqual(
            result["objective"],
            120
        )

    # ========================================
    # Test 08: 동일 종류 장비 수량 검사
    # ========================================

    def test_equipment_quantity(self):

        problem = make_problem()

        problem["equipment"] = [
            {
                "id": "E1",
                "type": "CArm",
                "availability": {
                    "start": 0,
                    "end": 240
                }
            }
        ]

        problem["surgeries"][0][
            "requiredMobileEquipment"
        ] = ["CArm", "CArm"]

        result = run_solver(problem)

        self.assertEqual(
            result["unassignedSurgeryIds"],
            ["S1"]
        )

    # ========================================
    # Test 09: 잘못된 가중치
    # ========================================

    def test_invalid_weight(self):

        problem = make_problem()

        problem["weights"]["idle"] = -1

        with self.assertRaises(ValueError):

            ExactSolver(problem)

    # ========================================
    # Test 10: 소수 가중치 제한
    # ========================================

    def test_fractional_weight(self):

        problem = make_problem()

        problem["weights"]["idle"] = 0.5

        with self.assertRaises(ValueError):

            ExactSolver(problem)

    # ========================================
    # Test 11: 빈 스케줄링 문제
    # ========================================

    def test_empty_problem(self):

        problem = make_problem()

        problem["surgeries"] = []

        result = run_solver(problem)

        self.assertEqual(
            result["status"],
            "OPTIMAL"
        )

        self.assertEqual(
            result["objective"],
            0
        )

        self.assertEqual(
            result["assigned"],
            0
        )


if __name__ == "__main__":

    unittest.main(verbosity=2)