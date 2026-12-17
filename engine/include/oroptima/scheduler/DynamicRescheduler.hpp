#pragma once

#include "oroptima/scheduler/ScheduleDecoder.hpp"
#include "oroptima/scheduler/ObjectiveEvaluator.hpp"
#include "oroptima/scheduler/StabilityEvaluator.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace oroptima::scheduler {

struct RescheduleConfig {
    std::size_t budget{100};
    std::uint32_t seed{42};
    long double stabilityWeight{1.0L};
    StabilityWeights stabilityWeights;
};

struct RescheduleTracePoint {
    std::size_t evaluation{};
    std::size_t unassignedEmergency{};
    std::size_t unassignedSurgeries{};
    long double bestObjective{};
    long double operationalObjective{};
    long double stabilityCost{};
};

struct RescheduleResult {
    DecodeResult decoded;
    EvaluationResult operational;
    StabilityResult stability;

    long double combinedObjective{};

    std::size_t candidateEvaluations{};
    std::size_t frozenSurgeries{};
    std::size_t mutableSurgeries{};

    std::vector<RescheduleTracePoint> trace;
};

class DynamicRescheduler {
public:
    [[nodiscard]]
    RescheduleResult reschedule(
        const model::ProblemInstance& problem,
        const model::Schedule& baseline,
        model::Minute currentTime,
        const RescheduleConfig& config = {}
    ) const;

    // 기준 일정과 실행 가능한 초기 일정을 분리한다.
    [[nodiscard]]
    RescheduleResult reschedule(
        const model::ProblemInstance& problem,
        const model::Schedule& baseline,
        const model::Schedule& seedSchedule,
        model::Minute currentTime,
        const RescheduleConfig& config = {}
    ) const;
};

} // namespace oroptima::scheduler