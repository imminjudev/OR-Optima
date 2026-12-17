import contextlib
import io
import os
import tempfile
import unittest

from pathlib import Path

from generate_datasets import (

    DEFAULT_DESIGN,

    DEFAULT_GENERATOR,

    generate_run,

    read_json,

    verify_run
)


class DatasetPreparationTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):

        cls.generator = Path(

            os.environ.get(

                "OROPTIMA_GENERATOR",

                str(DEFAULT_GENERATOR)
            )

        ).resolve()

        if not cls.generator.is_file():

            raise FileNotFoundError(

                f"Build the C++ generator first: "

                f"{cls.generator}"
            )

    def generate(self, profile, output):

        with contextlib.redirect_stdout(io.StringIO()):

            return generate_run(

                DEFAULT_DESIGN,

                profile,

                self.generator,

                output
            )

    # Test 01: 파일럿 개수 및 재현성
    def test_pilot_counts_and_reproducibility(self):

        with tempfile.TemporaryDirectory() as temp:

            root = Path(temp)

            first = root / "first"

            second = root / "second"

            self.assertEqual(
                self.generate("pilot", first),
                8
            )

            self.assertEqual(
                self.generate("pilot", second),
                8
            )

            self.assertEqual(
                verify_run(first),
                8
            )

            self.assertEqual(
                verify_run(second),
                8
            )

            a = read_json(

                first / "manifest.json"

            )["cases"]

            b = read_json(

                second / "manifest.json"

            )["cases"]

            self.assertEqual(a, b)

    # Test 02: 본 실험의 조건 일치 여부
    def test_full_includes_matched_pilot_cases(self):

        with tempfile.TemporaryDirectory() as temp:

            root = Path(temp)

            pilot = root / "pilot"

            full = root / "full"

            self.assertEqual(
                self.generate("pilot", pilot),
                8
            )

            self.assertEqual(
                self.generate("full", full),
                120
            )

            self.assertEqual(
                verify_run(full),
                120
            )

            pilot_rows = read_json(

                pilot / "manifest.json"

            )["cases"]

            full_rows = {

                r["case_id"]: r

                for r in read_json(

                    full / "manifest.json"

                )["cases"]
            }

            for row in pilot_rows:

                self.assertEqual(

                    row,

                    full_rows[row["case_id"]]
                )

            groups = {}

            for row in full_rows.values():

                key = (

                    row["scale"],

                    row["dataset_seed"]
                )

                groups.setdefault(
                    key,
                    []
                ).append(row)

            for group in groups.values():

                group.sort(

                    key=lambda r:
                        r["emergency_target_percent"]
                )

                # 응급 비율 외의 원본 정보 동일 여부
                self.assertEqual(

                    len({

                        r["base_sha256"]

                        for r in group
                    }),

                    1
                )

                previous = {}

                for row in group:

                    document = read_json(

                        full / row["dataset_path"]
                    )

                    arrivals = {

                        s["id"]: s["releaseTime"]

                        for s in document["problem"]["surgeries"]

                        if s["priority"] == "Emergency"
                    }

                    self.assertEqual(

                        len(arrivals),

                        row["emergency_count"]
                    )

                    # 응급 비율이 증가해도 기존 응급 환자의
                    # 도착시간은 변경되지 않아야 한다.
                    for sid, release in previous.items():

                        self.assertEqual(

                            arrivals[sid],

                            release
                        )

                    previous = arrivals

    # Test 03: 기존 실험 결과 덮어쓰기 방지
    def test_existing_directory_is_protected(self):

        with tempfile.TemporaryDirectory() as temp:

            output = Path(temp) / "pilot"

            self.generate("pilot", output)

            with self.assertRaisesRegex(

                ValueError,

                "Output already exists"
            ):

                self.generate("pilot", output)

            self.assertEqual(

                verify_run(output),

                8
            )

    # Test 04: 수정된 데이터셋 감지
    def test_modified_dataset_is_detected(self):

        with tempfile.TemporaryDirectory() as temp:

            output = Path(temp) / "pilot"

            self.generate("pilot", output)

            row = read_json(

                output / "manifest.json"

            )["cases"][0]

            file = output / row["dataset_path"]

            with file.open("ab") as stream:

                stream.write(b" ")

            with self.assertRaisesRegex(

                ValueError,

                "Dataset hash mismatch"
            ):

                verify_run(output)


if __name__ == "__main__":

    unittest.main()