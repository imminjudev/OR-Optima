#pragma once

#include "oroptima/model/Schedule.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace oroptima::scheduler {

// 안정성 비용 가중치
struct StabilityWeights {

    long double startShiftPerMinute{1.0L};

    long double roomChange{60.0L};

    long double surgeonChange{40.0L};

    long double nurseChange{20.0L};

    long double equipmentChange{20.0L};

    long double droppedSurgery{1000.0L};
};


// 일정 안정성 평가 지표
struct StabilityMetrics {

    // 고정 수술

    std::size_t completedSurgeries{};

    std::size_t inProgressSurgeries{};

    std::size_t inProgressEndChanges{};

    // 기존 예정 수술의 변경 현황

    std::size_t baselineFutureSurgeries{};

    std::size_t retainedSurgeries{};

    std::size_t changedSurgeries{};

    std::size_t unchangedSurgeries{};

    std::size_t droppedSurgeries{};

    std::size_t newlyAssignedSurgeries{};

    // 시작시간 변경

    std::size_t startTimeChanges{};

    std::size_t earlierStarts{};

    std::size_t laterStarts{};

    // 자원 변경

    std::size_t roomChanges{};

    std::size_t surgeonChanges{};

    std::size_t nurseChanges{};

    std::size_t equipmentChanges{};

    // 예상 수술시간 자체의 변경은 별도로 기록한다.

    std::size_t futureDurationChanges{};

    std::int64_t totalStartShiftMinutes{};

    std::int64_t maxStartShiftMinutes{};


    // 일정 안정성 비율

    [[nodiscard]]
    std::optional<double> stabilityPercent() const noexcept {

        if (baselineFutureSurgeries == 0) {

            return std::nullopt;
        }

        return 100.0 *
            static_cast<double>(unchangedSurgeries) /
            static_cast<double>(baselineFutureSurgeries);
    }


    // 유지된 예정 수술의 평균 시작시간 변경량

    [[nodiscard]]
    std::optional<double> meanStartShiftMinutes() const noexcept {

        if (retainedSurgeries == 0) {

            return std::nullopt;
        }

        return static_cast<double>(totalStartShiftMinutes) /
            static_cast<double>(retainedSurgeries);
    }
};


// 안정성 평가 결과
struct StabilityResult {

    StabilityMetrics metrics;

    long double cost{};
};


class StabilityEvaluator {
public:

    [[nodiscard]]
    StabilityResult evaluate(
        const model::Schedule& baseline,
        const model::Schedule& revised,
        model::Minute currentTime,
        const StabilityWeights& weights = {}
    ) const;
};

} // namespace oroptima::scheduler