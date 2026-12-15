import unittest

from decimal import Decimal

from compare_main import (
    calculate_gap,
    compare_results
)


class OptimalityGapTest(unittest.TestCase):

    # Test 01: 일반적인 최적해 격차
    def test_positive_gap(self):

        absolute, relative = calculate_gap(
            920,
            800
        )

        self.assertEqual(
            absolute,
            Decimal("120")
        )

        self.assertEqual(
            relative,
            Decimal("15")
        )

    # Test 02: 최적해와 동일
    def test_zero_gap(self):

        absolute, relative = calculate_gap(
            800,
            800
        )

        self.assertEqual(absolute, 0)
        self.assertEqual(relative, 0)

    # Test 03: 하한이 0
    def test_zero_reference(self):

        absolute, relative = calculate_gap(
            100,
            0
        )

        self.assertEqual(absolute, 100)
        self.assertIsNone(relative)

    # Test 04: 하한보다 작은 목적함수
    def test_invalid_lower_bound(self):

        with self.assertRaises(ValueError):

            calculate_gap(700, 800)

    # Test 05: 음수 목적함수
    def test_negative_objective(self):

        with self.assertRaises(ValueError):

            calculate_gap(-100, 0)

    # Test 06: OPTIMAL 결과 비교
    def test_optimal_comparison(self):

        baselines = [
            {
                "algorithm": "Greedy",
                "objective": "920"
            }
        ]

        exact = {
            "algorithm": "CP-SAT",
            "objective": 800
        }

        verified = {
            "proven_optimal": True,
            "status": "OPTIMAL",
            "objective": 800,
            "best_bound": 800
        }

        rows = compare_results(
            baselines,
            exact,
            verified
        )

        self.assertEqual(
            rows[0]["gap_reference_type"],
            "optimal"
        )

        self.assertEqual(
            rows[0]["relative_gap_pct"],
            "15.000000"
        )

        self.assertEqual(
            rows[1]["relative_gap_pct"],
            "0.000000"
        )

    # Test 07: FEASIBLE 결과 비교
    def test_feasible_comparison(self):

        baselines = [
            {
                "algorithm": "Greedy",
                "objective": "850"
            }
        ]

        exact = {
            "algorithm": "CP-SAT",
            "objective": 900
        }

        verified = {
            "proven_optimal": False,
            "status": "FEASIBLE",
            "objective": 900,
            "best_bound": 800
        }

        rows = compare_results(
            baselines,
            exact,
            verified
        )

        self.assertEqual(
            rows[0]["gap_reference_type"],
            "lower_bound"
        )

        self.assertEqual(
            rows[0]["relative_gap_pct"],
            "6.250000"
        )

        self.assertEqual(
            rows[1]["relative_gap_pct"],
            "12.500000"
        )

    # Test 08: 음수 하한 처리
    def test_negative_bound_normalization(self):

        exact = {
            "algorithm": "CP-SAT",
            "objective": 100
        }

        verified = {
            "proven_optimal": False,
            "status": "FEASIBLE",
            "objective": 100,
            "best_bound": -10
        }

        rows = compare_results(
            [],
            exact,
            verified
        )

        self.assertEqual(
            rows[0]["gap_reference_value"],
            0
        )

        self.assertEqual(
            rows[0]["absolute_gap"],
            100
        )

        self.assertEqual(
            rows[0]["relative_gap_pct"],
            ""
        )


if __name__ == "__main__":

    unittest.main(verbosity=2)