import copy
import unittest

from demo_local import (
    Client,
    make_events,
    verify_frozen,
    validate_result,
)


class DemoTest(unittest.TestCase):

    def setUp(self):

        self.entry = dict(

            surgeryId="S1",

            roomId="R1",

            surgeonId="D1",

            nurseIds=["N1"],

            equipmentIds=[],

            start=480,

            end=540,
        )

        self.baseline = dict(

            problemId="P1",

            algorithm="sa",

            verified=True,

            hasSolution=True,

            assigned=1,

            schedule={
                "entries": [self.entry]
            },
        )

        resource = {

            "availability": {
                "end": 1080
            },

            "limits": {
                "maxContinuousMinutes": 240
            },
        }

        self.problem = {

            "problem": {

                "horizonMinutes": 1440,

                "rooms": [
                    dict(resource, id="R1")
                ],

                "surgeons": [
                    dict(resource, id="D1")
                ],

                "nurses": [
                    dict(resource, id="N1")
                ],

                "equipment": [],

                "surgeries": [
                    dict(

                        id="S1",

                        specialty="GeneralSurgery",

                        requiredNurses=1,

                        requiredFixedEquipment=[],

                        requiredMobileEquipment=[],
                    )
                ],
            }
        }

    def test_event_selection(self):

        delay, emergency = make_events(

            self.problem,

            self.baseline,
        )

        self.assertEqual(
            delay["occurredAt"],
            481,
        )

        self.assertEqual(
            delay["additionalMinutes"],
            20,
        )

        self.assertEqual(
            emergency["occurredAt"],
            482,
        )

        self.assertNotEqual(
            emergency["surgery"]["id"],
            "S1",
        )

    def test_no_delay_target(self):

        self.entry["end"] = 720

        with self.assertRaises(ValueError):

            make_events(
                self.problem,
                self.baseline,
            )

    def test_frozen_validation(self):

        delay, _ = make_events(
            self.problem,
            self.baseline,
        )

        after = copy.deepcopy(
            self.baseline
        )

        after["schedule"]["entries"][0]["end"] += 20

        verify_frozen(

            self.baseline,

            after,

            delay,
        )

        after["schedule"]["entries"][0]["roomId"] = "R2"

        with self.assertRaises(ValueError):

            verify_frozen(

                self.baseline,

                after,

                delay,
            )

    def test_result_validation(self):

        validate_result(

            self.baseline,

            "sa",

            "P1",
        )

        self.baseline["verified"] = False

        with self.assertRaises(ValueError):

            validate_result(

                self.baseline,

                "sa",

                "P1",
            )

    def test_local_only(self):

        self.assertEqual(

            Client(
                "http://127.0.0.1:8080"
            ).base,

            "http://127.0.0.1:8080",
        )

        with self.assertRaises(ValueError):

            Client(
                "https://example.com"
            )


if __name__ == "__main__":
    unittest.main()