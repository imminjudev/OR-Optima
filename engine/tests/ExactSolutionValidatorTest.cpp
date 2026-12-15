#include "oroptima/scheduler/ExactSolutionValidator.hpp"

#include <nlohmann/json.hpp>

#include <iostream>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

using json = nlohmann::json;

namespace {

void require(
    bool condition,
    const char* message
) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message
        << '\n';
}

template<class F>
bool rejects(F f)
{
    try {
        f();
    }
    catch (const std::exception&) {
        return true;
    }

    return false;
}

// Python 테스트와 동일한 문제
ProblemInstance makeProblem()
{
    ProblemInstance p;

    p.id = "EXACT-TEST";
    p.horizonMinutes = 240;

    p.surgeries = {
        {
            "S1",
            "Test Surgery 1",
            Specialty::Orthopedics,
            Priority::Elective,
            60,
            0,
            1,
            {},
            {}
        },
        {
            "S2",
            "Test Surgery 2",
            Specialty::Orthopedics,
            Priority::Elective,
            60,
            0,
            1,
            {},
            {}
        }
    };

    p.rooms = {
        {"R1", {}, {0, 240}, 240, 10}
    };

    p.surgeons = {
        {
            "D1",
            Specialty::Orthopedics,
            {0, 240},
            240,
            {100, 20}
        }
    };

    p.nurses = {
        {"N1", {0, 240}, 240, {100, 20}}
    };

    return p;
}

// 정상 CP-SAT 결과
json makeResult()
{
    return json::parse(R"JSON(
    {
        "schemaVersion": 1,
        "problemId": "EXACT-TEST",
        "algorithm": "CP-SAT",
        "status": "OPTIMAL",
        "provenOptimal": true,
        "objective": 170,
        "bestBound": 170.0,
        "penaltyPerUnassigned": 3361,
        "assigned": 2,
        "unassigned": 0,
        "unassignedSurgeryIds": [],
        "schedule": {
            "instanceId": "EXACT-TEST",
            "entries": [
                {
                    "surgeryId": "S1",
                    "roomId": "R1",
                    "surgeonId": "D1",
                    "nurseIds": ["N1"],
                    "equipmentIds": [],
                    "start": 0,
                    "end": 60
                },
                {
                    "surgeryId": "S2",
                    "roomId": "R1",
                    "surgeonId": "D1",
                    "nurseIds": ["N1"],
                    "equipmentIds": [],
                    "start": 80,
                    "end": 140
                }
            ]
        }
    }
    )JSON");
}

} // anonymous namespace

int main()
{
    try {

        const auto p = makeProblem();
        const auto good = makeResult();

        ExactSolutionValidator validator;

        const auto result =
            validator.verify(p, good.dump());

        // Test 01: 정상 일정
        require(
            result.schedule.entries.size() == 2,
            "Valid exact schedule"
        );

        // Test 02: 목적함수 일치
        require(
            result.evaluation.objectiveValue == 170 &&
            result.reportedObjective == 170,
            "Cross-language objective match"
        );

        // Test 03: 최적성 상태
        require(
            result.provenOptimal &&
            result.bestBound == 170,
            "Optimal status and bound"
        );

        const auto rejected = [&](const json& bad) {

            return rejects([&] {
                (void)validator.verify(p, bad.dump());
            });
        };

        // Test 04: 잘못된 목적함수
        auto bad = good;
        bad["objective"] = 171;

        require(
            rejected(bad),
            "Objective mismatch rejected"
        );

        // Test 05: 시간 중복
        bad = good;

        bad["schedule"]["entries"][1]["start"] = 50;
        bad["schedule"]["entries"][1]["end"] = 110;

        require(
            rejected(bad),
            "Resource overlap rejected"
        );

        // Test 06: 연속 근무시간 위반
        bad = good;

        bad["schedule"]["entries"][1]["start"] = 70;
        bad["schedule"]["entries"][1]["end"] = 130;

        require(
            rejected(bad),
            "Work limit violation rejected"
        );

        // Test 07: 문제 ID 불일치
        bad = good;
        bad["problemId"] = "WRONG";

        require(
            rejected(bad),
            "Problem ID mismatch rejected"
        );

        // Test 08: 배정 건수 오류
        bad = good;
        bad["assigned"] = 1;

        require(
            rejected(bad),
            "Assigned count mismatch rejected"
        );

        // Test 09: 미배정 목록 오류
        bad = good;
        bad["unassignedSurgeryIds"] = {"S1"};

        require(
            rejected(bad),
            "Unassigned list mismatch rejected"
        );

        // Test 10: 미배정 페널티 오류
        bad = good;
        bad["penaltyPerUnassigned"] = 100;

        require(
            rejected(bad),
            "Penalty mismatch rejected"
        );

        // Test 11: 목적함수 하한 오류
        bad = good;
        bad["bestBound"] = 200;

        require(
            rejected(bad),
            "Invalid lower bound rejected"
        );

        // Test 12: 최적 상태와 하한 불일치
        bad = good;
        bad["bestBound"] = 100;

        require(
            rejected(bad),
            "Inconsistent optimal bound rejected"
        );

        // Test 13: FEASIBLE 상태 허용
        auto feasible = good;

        feasible["status"] = "FEASIBLE";
        feasible["provenOptimal"] = false;
        feasible["bestBound"] = 100;

        const auto accepted =
            validator.verify(p, feasible.dump());

        require(
            !accepted.provenOptimal &&
            accepted.bestBound == 100,
            "Feasible solution accepted"
        );

        // Test 14: 해가 없는 상태 거부
        bad = good;
        bad["status"] = "UNKNOWN";

        require(
            rejected(bad),
            "Unknown status rejected"
        );

        // Test 15: 부분 일정 검증
        auto partial = feasible;

        partial["schedule"]["entries"].erase(1);

        partial["assigned"] = 1;
        partial["unassigned"] = 1;
        partial["unassignedSurgeryIds"] = {"S2"};
        partial["objective"] = 3361;

        const auto partialResult =
            validator.verify(p, partial.dump());

        require(
            partialResult.evaluation.metrics
                .unassignedSurgeries == 1 &&

            partialResult.evaluation.objectiveValue
                == 3361,

            "Partial exact schedule verified"
        );

        // Test 16: 잘못된 시간 자료형
        bad = good;
        bad["schedule"]["entries"][0]["start"] = 0.5;

        require(
            rejected(bad),
            "Fractional time rejected"
        );

        std::cout
            << "[SUCCESS] Exact verification checks passed.\n";

        return 0;
    }
    catch (const std::exception& e) {

        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}