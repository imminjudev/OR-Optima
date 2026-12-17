#include "oroptima/scheduler/StabilityEvaluator.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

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
bool rejects(F action) {

    try {

        action();

    } catch (const std::invalid_argument&) {

        return true;
    }

    return false;
}

bool close(long double a, long double b) {

    return std::abs(a - b) < 1.0e-8L;
}


// ========================================
// Original schedule
// ========================================

Schedule makeBaseline() {

    return Schedule{

        "STABILITY-TEST",

        {
            {
                "S0", "OR1", "D1",
                {"N1", "N2"}, {"E1"},
                480, 540
            },

            {
                "S1", "OR1", "D1",
                {"N1", "N2"}, {"E1"},
                570, 650
            },

            {
                "S2", "OR1", "D1",
                {"N1", "N2"}, {"E1"},
                660, 720
            },

            {
                "S3", "OR2", "D2",
                {"N3"}, {"E2"},
                730, 790
            },

            {
                "S4", "OR1", "D1",
                {"N1"}, {"E1"},
                800, 860
            },

            {
                "S5", "OR2", "D2",
                {"N3", "N4"}, {"E2", "E3"},
                900, 960
            }
        }
    };
}


// ========================================
// Revised schedule
// ========================================

Schedule makeRevised(
    const Schedule& baseline
) {
    auto revised = baseline;

    // 진행 중인 S1의 예상 종료시간 변경

    revised.entries[1].end = 660;

    // S2: 30분 지연 및 자원 변경

    auto& s2 = revised.entries[2];

    s2.start = 690;
    s2.end = 750;

    s2.roomId = "OR3";
    s2.surgeonId = "D3";

    s2.nurseIds = {"N2", "N5"};

    s2.equipmentIds = {"E4"};

    // S3: 시작시간 20분 앞당김

    revised.entries[3].start = 710;

    revised.entries[3].end = 770;

    // S4: 미배정 처리

    revised.entries.erase(
        revised.entries.begin() + 4
    );

    // S5: 자원 배열 순서만 변경

    std::reverse(

        revised.entries[4].nurseIds.begin(),

        revised.entries[4].nurseIds.end()
    );

    std::reverse(

        revised.entries[4].equipmentIds.begin(),

        revised.entries[4].equipmentIds.end()
    );

    // 새로운 수술 S6 배정

    revised.entries.push_back(

        {
            "S6", "OR1", "D1",
            {"N1"}, {"E1"},
            850, 910
        }
    );

    return revised;
}

} // anonymous namespace


// ========================================
// Main test
// ========================================

int main() {

    try {

        StabilityEvaluator evaluator;

        const auto baseline = makeBaseline();

        const auto revised = makeRevised(baseline);

        const Minute now = 600;

        // =========================
        // Test 01
        // 동일한 일정
        // =========================

        const auto identical =
            evaluator.evaluate(
                baseline,
                baseline,
                now
            );

        require(

            identical.cost == 0.0L &&

            identical.metrics.unchangedSurgeries == 4 &&

            identical.metrics.stabilityPercent() == 100.0,

            "Identical schedule has zero stability cost"
        );

        // =========================
        // Test 02
        // 기존 일정과 재배정 일정 비교
        // =========================

        const auto result =
            evaluator.evaluate(
                baseline,
                revised,
                now
            );

        const auto& m = result.metrics;

        require(

            m.completedSurgeries == 1 &&

            m.inProgressSurgeries == 1 &&

            m.inProgressEndChanges == 1,

            "Completed and ongoing surgeries counted separately"
        );

        require(

            m.baselineFutureSurgeries == 4 &&

            m.retainedSurgeries == 3 &&

            m.changedSurgeries == 2 &&

            m.unchangedSurgeries == 1 &&

            m.droppedSurgeries == 1 &&

            m.newlyAssignedSurgeries == 1,

            "Rescheduling counts are correct"
        );

        require(

            m.startTimeChanges == 2 &&

            m.earlierStarts == 1 &&

            m.laterStarts == 1 &&

            m.totalStartShiftMinutes == 50 &&

            m.maxStartShiftMinutes == 30,

            "Absolute time shifts are correct"
        );

        require(

            m.roomChanges == 1 &&

            m.surgeonChanges == 1 &&

            m.nurseChanges == 1 &&

            m.equipmentChanges == 1,

            "Resource changes are counted by surgery"
        );

        require(

            m.stabilityPercent() == 25.0 &&

            m.meanStartShiftMinutes().has_value() &&

            close(

                *m.meanStartShiftMinutes(),

                50.0L / 3.0L
            ),

            "Stability percentage and mean shift are correct"
        );

        require(

            close(result.cost, 1190.0L),

            "Weighted stability cost is 1190"
        );

        // =========================
        // Test 03
        // 사용자 지정 가중치
        // =========================

        const StabilityWeights custom{

            2.0L,

            0.0L,

            0.0L,

            0.0L,

            0.0L,

            0.0L
        };

        require(

            close(

                evaluator.evaluate(

                    baseline,

                    revised,

                    now,

                    custom

                ).cost,

                100.0L
            ),

            "Custom stability weights are applied"
        );

        // =========================
        // Test 04
        // 배열 순서 변경 무시
        // =========================

        auto reordered = baseline;

        std::reverse(
            reordered.entries.begin(),
            reordered.entries.end()
        );

        for (auto& entry : reordered.entries) {

            std::reverse(
                entry.nurseIds.begin(),
                entry.nurseIds.end()
            );

            std::reverse(
                entry.equipmentIds.begin(),
                entry.equipmentIds.end()
            );
        }

        require(

            evaluator.evaluate(

                baseline,

                reordered,

                now

            ).cost == 0.0L,

            "Entry and resource ordering do not affect stability"
        );

        // =========================
        // Test 05
        // 예상 수술시간 변화
        // =========================

        auto durationChange = baseline;

        durationChange.entries[2].end += 15;

        const auto durationResult =
            evaluator.evaluate(
                baseline,
                durationChange,
                now
            );

        require(

            durationResult.cost == 0.0L &&

            durationResult.metrics.futureDurationChanges == 1 &&

            durationResult.metrics.unchangedSurgeries == 4,

            "External duration change is recorded separately"
        );

        // =========================
        // Test 06
        // 예정 수술이 없는 경우
        // =========================

        const auto allCompleted =
            evaluator.evaluate(
                baseline,
                baseline,
                1000
            );

        require(

            !allCompleted.metrics
                .stabilityPercent().has_value() &&

            !allCompleted.metrics
                .meanStartShiftMinutes().has_value(),

            "No future surgeries means stability is unavailable"
        );

        // =========================
        // Test 07
        // 기존 예정 수술 전체 미배정
        // =========================

        auto allDropped = baseline;

        allDropped.entries.resize(2);

        const auto droppedResult =
            evaluator.evaluate(
                baseline,
                allDropped,
                now
            );

        require(

            droppedResult.metrics.droppedSurgeries == 4 &&

            droppedResult.metrics.stabilityPercent() == 0.0 &&

            !droppedResult.metrics
                .meanStartShiftMinutes().has_value() &&

            close(droppedResult.cost, 4000.0L),

            "Dropping all future surgeries incurs penalties"
        );

        // =========================
        // Test 08
        // 새로운 수술 배정
        // =========================

        const Schedule empty{
            baseline.instanceId,
            {}
        };

        const Schedule added{

            baseline.instanceId,

            {
                {
                    "NEW",
                    "OR1",
                    "D1",
                    {},
                    {},
                    600,
                    650
                }
            }
        };

        const auto newResult =
            evaluator.evaluate(
                empty,
                added,
                now
            );

        require(

            newResult.metrics.newlyAssignedSurgeries == 1 &&

            newResult.cost == 0.0L &&

            !newResult.metrics.stabilityPercent().has_value(),

            "New assignments are tracked without disruption penalty"
        );

        // =========================
        // Test 09
        // 현재 시각과 시작시간이 같은 경우
        // =========================

        const Schedule atBoundary{

            baseline.instanceId,

            {
                {
                    "S", "OR1", "D1",
                    {}, {},
                    600, 660
                }
            }
        };

        auto moved = atBoundary;

        moved.entries[0].start = 615;

        moved.entries[0].end = 675;

        require(

            evaluator.evaluate(

                atBoundary,

                moved,

                now

            ).metrics.changedSurgeries == 1,

            "Surgery starting at current time remains mutable"
        );

        // =========================
        // Test 10
        // 잘못된 입력 거부
        // =========================

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    revised,
                    -1
                );

            }),

            "Negative current time rejected"
        );

        auto wrongId = revised;

        wrongId.instanceId = "OTHER";

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    wrongId,
                    now
                );

            }),

            "Different instance IDs rejected"
        );

        auto duplicate = revised;

        duplicate.entries.push_back(
            duplicate.entries.back()
        );

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    duplicate,
                    now
                );

            }),

            "Duplicate surgery ID rejected"
        );

        auto invalidTime = revised;

        invalidTime.entries.back().end =
            invalidTime.entries.back().start;

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    invalidTime,
                    now
                );

            }),

            "Invalid time interval rejected"
        );

        auto duplicateResource = revised;

        duplicateResource.entries.back().nurseIds = {
            "N1", "N1"
        };

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    duplicateResource,
                    now
                );

            }),

            "Duplicate resource ID rejected"
        );

        // =========================
        // Test 11
        // 고정 수술 변경 방지
        // =========================

        auto changedFrozen = baseline;

        changedFrozen.entries[1].roomId = "OR2";

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    changedFrozen,
                    now
                );

            }),

            "Frozen resource change rejected"
        );

        auto droppedFrozen = baseline;

        droppedFrozen.entries.erase(
            droppedFrozen.entries.begin()
        );

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    droppedFrozen,
                    now
                );

            }),

            "Dropped frozen surgery rejected"
        );

        auto changedCompleted = baseline;

        changedCompleted.entries[0].end += 5;

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    changedCompleted,
                    540
                );

            }),

            "Completed end cannot be changed at the boundary"
        );

        auto pastEnd = baseline;

        pastEnd.entries[1].end = 599;

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    pastEnd,
                    now
                );

            }),

            "Ongoing surgery cannot end in the past"
        );

        // =========================
        // Test 12
        // 과거 시간으로 배정 금지
        // =========================

        auto pastStart = baseline;

        pastStart.entries[2].start = 590;

        pastStart.entries[2].end = 650;

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    baseline,
                    pastStart,
                    now
                );

            }),

            "Future surgery cannot be moved into the past"
        );

        auto pastNew = added;

        pastNew.entries[0].start = 590;

        require(

            rejects([&] {

                (void)evaluator.evaluate(
                    empty,
                    pastNew,
                    now
                );

            }),

            "New surgery cannot be assigned in the past"
        );

        // =========================
        // Test 13
        // 가중치 검증
        // =========================

        StabilityWeights negative;

        negative.roomChange = -1.0L;

        require(

            rejects([&] {

                (void)evaluator.evaluate(

                    baseline,

                    revised,

                    now,

                    negative
                );

            }),

            "Negative stability weight rejected"
        );

        StabilityWeights infinite;

        infinite.startShiftPerMinute =
            std::numeric_limits<long double>::infinity();

        require(

            rejects([&] {

                (void)evaluator.evaluate(

                    baseline,

                    revised,

                    now,

                    infinite
                );

            }),

            "Infinite stability weight rejected"
        );

        std::cout
            << "[SUCCESS] Stability evaluator checks passed.\n";

        return 0;

    } catch (const std::exception& e) {

        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}