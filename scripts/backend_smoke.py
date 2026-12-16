import argparse
import json
import time
import uuid

from pathlib import Path

from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import Request, urlopen


ROOT = Path(__file__).resolve().parents[1]

ALGORITHMS = [
    "fifo",
    "spt",
    "priority",
    "greedy",
    "sa",
    "ga",
    "ga-ls",
    "cp-sat"
]


def require(condition, message):

    if not condition:

        raise RuntimeError(message)


def main():

    parser = argparse.ArgumentParser()

    parser.add_argument(
        "--url",
        default="http://127.0.0.1:8080"
    )

    parser.add_argument(
        "--problem",
        type=Path,
        default=ROOT / "data/synthetic/small_10.json"
    )

    args = parser.parse_args()

    base_url = args.url.rstrip("/")

    # 공통 HTTP 요청
    def call(path, body=None, expected=200):

        if body is None:

            request = Request(
                base_url + path
            )

        else:

            request = Request(

                base_url + path,

                data=json.dumps(body).encode(),

                headers={
                    "Content-Type": "application/json"
                },

                method="POST"
            )

        try:

            with urlopen(
                request,
                timeout=15
            ) as response:

                status = response.status

                data = json.load(response)

        except HTTPError as error:

            status = error.code

            data = json.loads(
                error.read().decode()
            )

        require(
            status == expected,
            f"Unexpected HTTP {status}: {path}: {data}"
        )

        return data

    print("======================================")
    print(" OR-Optima Backend Smoke Test")
    print("======================================")

    # 1. 시스템 상태
    health = call("/api/system/health")

    require(
        health["status"] == "UP",
        "Backend is not healthy"
    )

    require(
        health["databaseIntegrated"],
        "Database is unavailable"
    )

    require(
        health["engineIntegrated"],
        "Solver is unavailable"
    )

    print("[PASS] System health")

    # 2. 알고리즘 목록
    algorithms = call("/api/system/algorithms")

    available = {
        item["code"]
        for item in algorithms
        if item["backendExecutable"]
    }

    require(
        set(ALGORITHMS) == available,
        "Algorithm availability mismatch"
    )

    print("[PASS] Eight algorithms available")

    # 3. 공통 테스트 데이터
    document = json.loads(
        args.problem.read_text()
    )

    problem = document["problem"]

    # CP-SAT도 빠르게 검증할 수 있도록 수술 2건 사용
    problem["surgeries"] = problem["surgeries"][:2]

    require(
        len(problem["surgeries"]) == 2,
        "Smoke test requires at least two surgeries"
    )

    problem["id"] = (
        "SMOKE-" + uuid.uuid4().hex[:12]
    )

    job_ids = []

    # 4. 알고리즘 8종 순차 실행
    for algorithm in ALGORITHMS:

        request = {

            "algorithm": algorithm,

            "budget": 100,

            "seed": 42,

            "timeLimitSeconds": 30,

            "workers": 1,

            "problemDocument": document
        }

        job = call(

            "/api/scheduling/jobs",

            request,

            expected=202
        )

        job_id = job["jobId"]

        deadline = time.monotonic() + 150

        while time.monotonic() < deadline:

            job = call(
                f"/api/scheduling/jobs/{job_id}"
            )

            if job["status"] in (
                "COMPLETED",
                "FAILED"
            ):

                break

            time.sleep(0.25)

        require(

            job["status"] == "COMPLETED",

            f"Job failed or timed out: {job_id}: {job}"
        )

        result = job["result"]

        require(
            result["verified"],
            f"Unverified result: {algorithm}"
        )

        require(
            result["hasSolution"],
            f"No solution: {algorithm}"
        )

        require(
            result["algorithm"] == algorithm,
            "Algorithm mismatch"
        )

        require(

            result["assigned"]
            + result["unassigned"] == 2,

            "Surgery count mismatch"
        )

        # 데이터셋 조회 검증
        dataset = call(

            f"/api/datasets/{job['datasetId']}"
        )

        require(

            dataset["problemDocument"] == document,

            "Stored problem mismatch"
        )

        # 실험 상세 조회 검증
        experiment = call(

            f"/api/experiments/{job_id}"
        )

        require(

            experiment["experiment"]["status"]
            == "COMPLETED",

            "Experiment status mismatch"
        )

        job_ids.append(job_id)

        print(

            f"[PASS] {algorithm:8} "

            f"job={job_id} "

            f"objective={result['objective']}"
        )

    # 5. 실험 검색
    query = urlencode({

        "problemId": problem["id"],

        "status": "COMPLETED",

        "size": 20
    })

    experiments = call(

        "/api/experiments?" + query
    )

    require(

        experiments["totalElements"] == 8,

        "Experiment count mismatch"
    )

    print("[PASS] Experiment history")

    # 6. 알고리즘 비교
    comparison = call(

        "/api/experiments/compare",

        {"jobIds": job_ids}
    )

    require(

        len(comparison["rows"]) == 8,

        "Comparison count mismatch"
    )

    require(

        comparison["bestObservedObjective"] is not None,

        "Missing best objective"
    )

    print("[PASS] Algorithm comparison")

    # 7. 잘못된 요청 검증
    call(

        "/api/scheduling/jobs",

        {"algorithm": "invalid"},

        expected=400
    )

    call(

        "/api/experiments?page=abc",

        expected=400
    )

    print("[PASS] Error handling")

    # 8. 결과 저장
    output_path = (

        ROOT
        / "data/results/backend/smoke-comparison.json"
    )

    output_path.parent.mkdir(

        parents=True,

        exist_ok=True
    )

    output_path.write_text(

        json.dumps(
            comparison,
            indent=4
        )
    )

    print("======================================")

    print("[SUCCESS] Backend smoke test passed")

    print(f"Result: {output_path}")

    print("======================================")


if __name__ == "__main__":

    main()