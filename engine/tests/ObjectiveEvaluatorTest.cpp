#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

// 테스트 결과 검사
void require(
    bool ok,
    const char* message
) {
    if (!ok) {
        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message
        << '\n';
}

// 부동소수점 비교
bool near(
    long double a,
    long double b
) {
    return std::abs(a - b) < 1e-9L;
}

// 잘못된 입력 거부 여부 확인
template<class F>
bool rejects(F f)
{
    try {
        f();
    }
    catch (const std::invalid_argument&) {
        return true;
    }

    return false;
}

// 테스트용 문제 생성
ProblemInstance makeProblem()
{
    ProblemInstance p;

    p.id = "EVAL-TEST";

    // 수술 목록
    p.surgeries = {
        {
            "A",
            "Surgery A",
            Specialty::Orthopedics,
            Priority::Elective,
            90,
            480,
            1,
            {},
            {}
        },
        {
            "B",
            "Surgery B",
            Specialty::Orthopedics,
            Priority::Emergency,
            60,
            500,
            1,
            {},
            {}
        },
        {
            "C",
            "Surgery C",
            Specialty::Orthopedics,
            Priority::Elective,
            30,
            480,
            1,
            {},
            {}
        },
        {
            "D",
            "Surgery D",
            Specialty::Orthopedics,
            Priority::Emergency,
            45,
            700,
            1,
            {},
            {}
        }
    };

    // 수술실
    p.rooms = {
        {"R1", {}, {480, 1080}, 600, 30},
        {"R2", {}, {480, 1080}, 600, 30}
    };

    // 의사
    p.surgeons = {
        {
            "DR1",
            Specialty::Orthopedics,
            {480, 1080},
            600,
            {}
        },
        {
            "DR2",
            Specialty::Orthopedics,
            {480, 1080},
            600,
            {}
        }
    };

    // 간호사
    p.nurses = {
        {"N1", {480, 1080}, 600, {}},
        {"N2", {480, 1080}, 600, {}}
    };

    return p;
}

} // anonymous namespace

int main()
{
    try {

        const auto p = makeProblem();

        // 일부 수술만 배정된 일정
        const Schedule partial{
            p.id,
            {
                {
                    "B",
                    "R1",
                    "DR1",
                    {"N1"},
                    {},
                    630,
                    690
                },
                {
                    "C",
                    "R2",
                    "DR2",
                    {"N2"},
                    {},
                    570,
                    600
                },
                {
                    "A",
                    "R1",
                    "DR1",
                    {"N1"},
                    {},
                    480,
                    570
                }
            }
        };

        ObjectiveEvaluator evaluator;

        const auto result =
            evaluator.evaluate(
                p,
                partial
            );

        const auto& m = result.metrics;

        // =========================
        // Test 01: 수술 배정 건수
        // =========================

        require(
            m.totalSurgeries == 4 &&
            m.assignedSurgeries == 3 &&
            m.unassignedSurgeries == 1 &&
            m.assignedElective == 2 &&
            m.assignedEmergency == 1 &&
            m.unassignedEmergency == 1,

            "Assignment counts"
        );

        // =========================
        // Test 02: 전체 수술시간
        // =========================

        require(
            m.surgeryMinutes == 180,

            "Surgery minutes"
        );

        // =========================
        // Test 03: 수술실 가동률
        // =========================

        require(
            m.regularCapacityMinutes == 240 &&
            m.regularSurgeryMinutes == 120 &&
            near(
                m.utilizationPercent(),
                50.0
            ),

            "Regular utilization"
        );

        // =========================
        // Test 04: 내부 유휴시간
        // =========================

        require(
            m.idleMinutes == 30 &&
            m.turnoverMinutes == 30,

            "Internal idle and turnover"
        );

        // =========================
        // Test 05: 초과근무
        // =========================

        require(
            m.roomOvertimeMinutes == 60 &&
            m.surgeonOvertimeMinutes == 60 &&
            m.nurseOvertimeMinutes == 60 &&
            m.totalOvertimeMinutes() == 180,

            "Resource overtime"
        );

        // =========================
        // Test 06: 환자 대기시간
        // =========================

        require(
            m.electiveWaitingMinutes == 90 &&
            m.emergencyWaitingMinutes == 130,

            "Waiting minutes"
        );

        // =========================
        // Test 07: Makespan 및 완료율
        // =========================

        require(
            m.makespanMinutes == 210 &&
            near(
                m.completionPercent(),
                75.0
            ),

            "Makespan and completion"
        );

        // =========================
        // Test 08: 가중합 비용
        // =========================

        require(
            near(
                result.weightedCost,
                2050
            ),

            "Weighted cost"
        );

        // =========================
        // Test 09: 미배정 페널티
        // =========================

        require(
            near(
                result.penaltyPerUnassigned,
                63361
            ) &&
            near(
                result.unassignedPenalty,
                63361
            ) &&
            near(
                result.objectiveValue,
                65411
            ),

            "Unassigned penalty and objective"
        );

        // =========================
        // Test 10: 완전 일정 우선
        // =========================

        auto full = partial;

        full.entries.push_back({
            "D",
            "R2",
            "DR2",
            {"N2"},
            {},
            720,
            765
        });

        const auto complete =
            evaluator.evaluate(
                p,
                full
            );

        require(
            complete.metrics.unassignedSurgeries == 0 &&
            complete.unassignedPenalty == 0 &&

            complete.objectiveValue <
                result.objectiveValue,

            "Complete schedule preferred"
        );

        // =========================
        // Test 11: 빈 일정
        // =========================

        const auto empty =
            evaluator.evaluate(
                p,
                Schedule{p.id, {}}
            );

        require(
            empty.metrics.unassignedSurgeries == 4 &&
            empty.metrics.makespanMinutes == 0 &&

            near(
                empty.metrics.utilizationPercent(),
                0
            ) &&

            near(
                empty.weightedCost,
                0
            ) &&

            near(
                empty.objectiveValue,
                4 * result.penaltyPerUnassigned
            ),

            "Empty schedule penalty"
        );

        // =========================
        // Test 12: 중복 일정 거부
        // =========================

        auto bad = partial;

        bad.entries[0].start = 560;
        bad.entries[0].end = 620;

        require(
            rejects([&]() {
                (void)evaluator.evaluate(
                    p,
                    bad
                );
            }),

            "Overlap rejected"
        );

        // =========================
        // Test 13: 음수 가중치 거부
        // =========================

        auto changed = p;

        changed.weights.idle = -1;

        require(
            rejects([&]() {
                (void)evaluator.evaluate(
                    changed,
                    partial
                );
            }),

            "Negative weight rejected"
        );

        // =========================
        // Test 14: 무한대 가중치 거부
        // =========================

        changed = p;

        changed.weights.overtime =
            std::numeric_limits<double>::infinity();

        require(
            rejects([&]() {
                (void)evaluator.evaluate(
                    changed,
                    partial
                );
            }),

            "Nonfinite weight rejected"
        );

        // =========================
        // Test 15: 잘못된 근무시간
        // =========================

        changed = p;

        changed.rooms[0].regularEnd = 470;

        require(
            rejects([&]() {
                (void)evaluator.evaluate(
                    changed,
                    partial
                );
            }),

            "Invalid regular end rejected"
        );

        // =========================
        // Test 16: 가중치가 모두 0
        // =========================

        changed = p;

        changed.weights = {0, 0, 0, 0};

        const auto zero =
            evaluator.evaluate(
                changed,
                partial
            );

        require(
            near(zero.weightedCost, 0) &&
            near(zero.objectiveValue, 1),

            "Zero weights retain penalty"
        );

        std::cout
            << "[SUCCESS] Objective evaluator checks passed.\n";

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