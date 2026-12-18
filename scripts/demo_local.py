from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time

from datetime import datetime
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import Request, urlopen
from uuid import uuid4


# ========================================
# Demo Configuration
# ========================================

ROOT = Path(__file__).resolve().parents[1]

BUDGET = 200
SEED = 42

TRIALS = 128
EVAL_SEED = 4001
CV = 0.2

DELAY = 20

EMERGENCY_ID = "DEMO-EMERGENCY"


# ========================================
# Utilities
# ========================================

def require(condition, message):

    if not condition:
        raise ValueError(message)


def write(path, document):

    with path.open(
        "x",
        encoding="utf-8",
    ) as f:

        json.dump(
            document,
            f,
            indent=2,
            ensure_ascii=False,
            allow_nan=False,
        )

        f.write("\n")


# ========================================
# HTTP API Client
# ========================================

class Client:

    def __init__(self, base):

        base = base.rstrip("/")

        url = urlsplit(base)

        require(
            url.scheme == "http"

            and url.hostname in {
                "127.0.0.1",
                "localhost",
            }

            and not url.username
            and not url.password
            and not url.path
            and not url.query
            and not url.fragment,

            "Use a local HTTP base URL",
        )

        self.base = base

    def call(self, path, payload=None):

        method = (
            "GET"
            if payload is None
            else "POST"
        )

        body = (
            None
            if payload is None
            else json.dumps(payload).encode("utf-8")
        )

        request = Request(
            self.base + path,

            data=body,

            method=method,

            headers={
                "Accept": "application/json",
                "Content-Type": "application/json",
            },
        )

        try:

            with urlopen(
                request,

                timeout=300
                if method == "POST"
                else 15,

            ) as response:

                result = json.load(response)

        except HTTPError as e:

            detail = e.read().decode(
                "utf-8",
                errors="replace",
            )[:2000]

            raise ValueError(
                f"{method} {path}: "
                f"HTTP {e.code}: {detail}"
            ) from e

        except (URLError, TimeoutError) as e:

            raise ValueError(
                f"{method} {path}: {e}; "
                "inspect history before retrying POST"
            ) from e

        require(
            isinstance(result, dict),
            "Expected JSON object",
        )

        return result


# ========================================
# Schedule Validation
# ========================================

def entries(result):

    data = result["schedule"]["entries"]

    require(
        isinstance(data, list),
        "Invalid schedule entries",
    )

    index = {
        e["surgeryId"]: e
        for e in data
    }

    require(
        len(index) == len(data),
        "Duplicate surgery assignment",
    )

    return index


def validate_result(
    result,
    algorithm,
    problem_id,
):

    require(
        result["verified"] is True

        and result["hasSolution"] is True,

        f"Unverified or missing {algorithm} solution",
    )

    require(
        result["algorithm"] == algorithm

        and result["problemId"] == problem_id,

        "Unexpected solution identity",
    )

    require(
        len(entries(result)) == result["assigned"],
        "Assigned count mismatch",
    )


# ========================================
# Scheduling Job
# ========================================

def solve(
    api,
    out,
    problem,
    algorithm,
):

    payload = dict(

        algorithm=algorithm,

        budget=BUDGET,

        seed=SEED,

        problemDocument=problem,
    )

    if algorithm == "robust-sa":

        payload["robustOptions"] = dict(

            scenarioCount=32,

            scenarioSeed=3001,

            robustnessWeight=0.5,

            tailWeight=0.25,

            tailFraction=0.1,

            generalSurgeryCv=CV,

            orthopedicsCv=CV,

            cardiacSurgeryCv=CV,
        )

    print(
        f"[SOLVE] {algorithm}",
        flush=True,
    )

    job = api.call(
        "/api/scheduling/jobs",
        payload,
    )

    write(
        out / f"{algorithm}-submitted.json",
        job,
    )

    job_id = job["jobId"]

    require(
        type(job_id) is int and job_id > 0,
        "Invalid job ID",
    )

    print(
        f"  Job ID: {job_id}",
        flush=True,
    )

    deadline = time.monotonic() + 300

    while job["status"] in (
        "PENDING",
        "RUNNING",
    ):

        require(
            time.monotonic() < deadline,

            f"Job {job_id} polling timed out",
        )

        time.sleep(0.5)

        job = api.call(
            f"/api/scheduling/jobs/{job_id}"
        )

        require(
            job["jobId"] == job_id,
            "Job ID mismatch",
        )

    write(
        out / f"{algorithm}-job.json",
        job,
    )

    require(
        job["status"] == "COMPLETED",

        f"Job failed: {job.get('errorMessage')}",
    )

    validate_result(
        job["result"],
        algorithm,
        problem["problem"]["id"],
    )

    return job


# ========================================
# Dynamic Event Generation
# ========================================

def make_events(
    problem,
    baseline,
):

    p = problem["problem"]

    index = entries(baseline)

    require(
        bool(index),
        "No scheduled surgeries",
    )

    earliest = min(
        e["start"]
        for e in index.values()
    )

    rooms = {
        r["id"]: r
        for r in p["rooms"]
    }

    doctors = {
        r["id"]: r
        for r in p["surgeons"]
    }

    nurses = {
        r["id"]: r
        for r in p["nurses"]
    }

    equipment = {
        r["id"]: r
        for r in p["equipment"]
    }

    surgeries = {
        r["id"]: r
        for r in p["surgeries"]
    }

    require(
        EMERGENCY_ID not in surgeries,
        "Emergency ID collision",
    )

    for e in sorted(
        index.values(),

        key=lambda x: (
            x["start"],
            x["end"] - x["start"],
            x["surgeryId"],
        ),
    ):

        if (

            e["start"] != earliest

            or e["end"] - e["start"] < 3

        ):

            continue

        staff = [

            doctors[e["surgeonId"]],

        ] + [

            nurses[n]
            for n in e["nurseIds"]
        ]

        resources = [

            rooms[e["roomId"]],

            *staff,

            *[
                equipment[n]
                for n in e["equipmentIds"]
            ],
        ]

        end = e["end"] + DELAY

        duration = end - e["start"]

        if (

            end > p["horizonMinutes"]

            or any(
                end > r["availability"]["end"]

                for r in resources
            )

        ):

            continue

        if any(

            duration
            > r["limits"]["maxContinuousMinutes"]

            for r in staff

        ):

            continue

        occurred = e["start"] + 1

        surgery = surgeries[e["surgeryId"]]

        delay = dict(

            schemaVersion=1,

            type="surgeryDelay",

            occurredAt=occurred,

            surgeryId=e["surgeryId"],

            additionalMinutes=DELAY,
        )

        emergency = dict(

            schemaVersion=1,

            type="emergencyArrival",

            occurredAt=occurred + 1,

            surgery=dict(

                id=EMERGENCY_ID,

                name="Synthetic Emergency Surgery",

                specialty=surgery["specialty"],

                estimatedDuration=30,

                requiredNurses=surgery["requiredNurses"],

                requiredFixedEquipment=surgery[
                    "requiredFixedEquipment"
                ],

                requiredMobileEquipment=surgery[
                    "requiredMobileEquipment"
                ],
            ),
        )

        return delay, emergency

    raise ValueError(
        "No safe demonstration delay target "
        "in the initial schedule"
    )


# ========================================
# Frozen Schedule Verification
# ========================================

def verify_frozen(
    before,
    after,
    event,
):

    old = entries(before)

    new = entries(after)

    for sid, e in old.items():

        if e["start"] >= event["occurredAt"]:

            continue

        require(
            sid in new,

            f"Frozen surgery dropped: {sid}",
        )

        current = new[sid]

        for field in (
            "start",
            "roomId",
            "surgeonId",
        ):

            require(
                e[field] == current[field],

                f"Frozen {field} changed: {sid}",
            )

        for field in (
            "nurseIds",
            "equipmentIds",
        ):

            require(

                sorted(e[field])
                == sorted(current[field]),

                f"Frozen {field} changed: {sid}",
            )

        expected = e["end"]

        if (

            event["type"] == "surgeryDelay"

            and sid == event["surgeryId"]

        ):

            expected += event["additionalMinutes"]

        require(
            current["end"] == expected,

            f"Frozen end changed unexpectedly: {sid}",
        )


# ========================================
# Dynamic Rescheduling
# ========================================

def revision(
    api,
    out,
    job_id,
    before,
    event,
    parent=None,
):

    name = (
        "delay"
        if parent is None
        else "emergency"
    )

    path = (

        f"/api/experiments/{job_id}/reschedules"

        if parent is None

        else

        f"/api/reschedules/{parent}/events"
    )

    write(
        out / f"{name}-event.json",
        event,
    )

    detail = api.call(
        path,

        dict(
            budget=100,

            seed=SEED,

            stabilityWeight=1.0,

            event=event,
        ),
    )

    write(
        out / f"{name}-revision.json",
        detail,
    )

    require(

        detail["experimentId"] == job_id

        and detail["parentRevisionId"] == parent,

        "Revision linkage mismatch",
    )

    require(

        type(detail["revisionId"]) is int

        and detail["revisionId"] > 0,

        "Invalid revision ID",
    )

    result = detail["result"]

    validate_result(
        result,
        "dynamic",
        before["problemId"],
    )

    require(

        result["currentTime"] == event["occurredAt"]

        and result["event"]["type"] == event["type"],

        "Event mismatch",
    )

    verify_frozen(
        before,
        result,
        event,
    )

    if event["type"] == "emergencyArrival":

        surgeries = result[
            "problemDocument"
        ]["problem"]["surgeries"]

        require(

            any(

                s["id"] == EMERGENCY_ID

                and s["priority"] == "Emergency"

                for s in surgeries
            ),

            "Emergency surgery missing from revised problem",
        )

    saved = api.call(
        f"/api/reschedules/{detail['revisionId']}"
    )

    require(

        saved["revisionId"] == detail["revisionId"]

        and saved["experimentId"] == job_id

        and saved["parentRevisionId"] == parent

        and saved["result"] == result,

        "Stored revision differs",
    )

    print(

        f"[DYNAMIC] {name}: "
        f"revision={detail['revisionId']}, "
        f"assigned={result['assigned']}, "
        f"changed={result['stability']['changedSurgeries']}",

        flush=True,
    )

    return detail


# ========================================
# Monte Carlo Evaluation
# ========================================

def simulate(
    api,
    out,
    job,
):

    job_id = job["jobId"]

    algorithm = job["algorithm"]

    payload = dict(

        trials=TRIALS,

        seed=EVAL_SEED,

        generalSurgeryCv=CV,

        orthopedicsCv=CV,

        cardiacSurgeryCv=CV,
    )

    detail = api.call(
        f"/api/experiments/{job_id}/simulations",

        payload,
    )

    write(
        out / f"{algorithm}-simulation.json",
        detail,
    )

    r = detail["result"]

    require(

        detail["experimentId"] == job_id

        and r["verified"] is True

        and r["algorithm"] == algorithm

        and r["problemId"]
        == job["result"]["problemId"],

        "Simulation mismatch",
    )

    require(

        r["completedTrials"] == TRIALS

        and len(r["trials"]) == TRIALS

        and r["config"]["seed"] == EVAL_SEED

        and all(

            r["config"]["uncertainty"][k] == CV

            for k in (
                "generalSurgeryCv",
                "orthopedicsCv",
                "cardiacSurgeryCv",
            )
        ),

        "Evaluation configuration mismatch",
    )

    sim_id = detail["simulationId"]

    require(

        type(sim_id) is int

        and sim_id > 0,

        "Invalid simulation ID",
    )

    saved = api.call(
        f"/api/simulations/{sim_id}"
    )

    require(

        saved["simulationId"] == sim_id

        and saved["experimentId"] == job_id

        and saved["result"] == r,

        "Stored simulation differs",
    )

    return detail


# ========================================
# Result Summary
# ========================================

def summarize(job, sim):

    result = job["result"]

    r = sim["result"]

    return dict(

        jobId=job["jobId"],

        simulationId=sim["simulationId"],

        objective=result["objective"],

        assigned=result["assigned"],

        utilizationPercent=result[
            "metrics"
        ]["utilizationPercent"],

        mean=r["summary"]["objective"]["mean"],

        p95=r["summary"]["objective"]["p95"],

        cancellationProbability=r[
            "risk"
        ]["anyCancellationProbability"],
    )


# ========================================
# Demo Pipeline
# ========================================

def run_demo(
    api,
    out,
    problem,
):

    sa = solve(
        api,
        out,
        problem,
        "sa",
    )

    robust = solve(
        api,
        out,
        problem,
        "robust-sa",
    )

    delay_event, emergency_event = make_events(
        problem,
        sa["result"],
    )

    first = revision(

        api,

        out,

        sa["jobId"],

        sa["result"],

        delay_event,
    )

    second = revision(

        api,

        out,

        sa["jobId"],

        first["result"],

        emergency_event,

        first["revisionId"],
    )

    first_eval = simulate(
        api,
        out,
        sa,
    )

    second_eval = simulate(
        api,
        out,
        robust,
    )

    s = summarize(
        sa,
        first_eval,
    )

    r = summarize(
        robust,
        second_eval,
    )

    summary = {

        "problemId": problem["problem"]["id"],

        "sa": s,

        "robust-sa": r,

        "delayRevisionId": first["revisionId"],

        "emergencyRevisionId": second["revisionId"],

        "emergencyAssigned":

            EMERGENCY_ID in entries(second["result"]),

        "evaluationTrialsPerAlgorithm": TRIALS,

        "evaluationSeed": EVAL_SEED,

        "cv": CV,

        "caution":

            "Single synthetic instance; "
            "not evidence of general superiority",

        "pages": {

            "sa":

                f"/results.html?jobId={sa['jobId']}",

            "robust":

                f"/results.html?jobId={robust['jobId']}",

            "delay":

                f"/dynamic.html?jobId={sa['jobId']}"
                f"&revisionId={first['revisionId']}",

            "emergency":

                f"/dynamic.html?jobId={sa['jobId']}"
                f"&revisionId={second['revisionId']}",

            "robustness":

                f"/robustness.html?jobId={robust['jobId']}",
        },
    }

    write(
        out / "summary.json",
        summary,
    )

    return summary


# ========================================
# Main
# ========================================

def main():

    parser = argparse.ArgumentParser(
        description="OR-Optima local demo (creates DB records)"
    )

    parser.add_argument(

        "--base-url",

        default="http://127.0.0.1:8080",
    )

    parser.add_argument(

        "--output",

        type=Path,
    )

    args = parser.parse_args()

    out = (

        args.output

        or ROOT / "data/results/demo" / (

            datetime.now().strftime("%Y%m%d-%H%M%S")

            + "-"

            + uuid4().hex[:8]
        )

    ).resolve()

    try:

        api = Client(args.base_url)

        health = api.call(
            "/api/system/health"
        )

        require(

            health["status"] == "UP"

            and health["engineIntegrated"] is True

            and health["databaseIntegrated"] is True,

            "System is not healthy",
        )

        out.mkdir(
            parents=True,
            exist_ok=False,
        )

        write(
            out / "health.json",
            health,
        )

        print(
            f"[DEMO] Output: {out}",
            flush=True,
        )

        generator = (
            ROOT / "engine/build-release/oroptima_generate"
        )

        subprocess.run(
            [
                str(generator),

                str(out / "generated.json"),

                "10",
                "42",
                "3",
                "6",
                "9",
                "2",
                "10",
            ],

            check=True,

            timeout=60,
        )

        problem = json.loads(

            (out / "generated.json").read_text(
                encoding="utf-8"
            )
        )

        problem["problem"]["id"] = (
            "DEMO-42-" + uuid4().hex[:12]
        )

        write(
            out / "problem.json",
            problem,
        )

        summary = run_demo(
            api,
            out,
            problem,
        )

        print(
            json.dumps(
                summary,
                indent=2,
                ensure_ascii=False,
            )
        )

        print(
            f"[SUCCESS] Demo: {out / 'summary.json'}"
        )

        return 0

    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        subprocess.SubprocessError,

    ) as e:

        print(

            f"[FAIL] {e}. Retained output: {out}; "
            "inspect DB history before retrying.",

            file=sys.stderr,
        )

        return 1


if __name__ == "__main__":
    raise SystemExit(main())