#pragma once

#include "oroptima/simulation/DurationSampler.hpp"
#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace oroptima::simulation {

struct ExecutionMetrics {
    std::size_t plannedSurgeries{};
    std::size_t executedSurgeries{};
    std::size_t cancelledSurgeries{};
    std::size_t initiallyUnassignedSurgeries{};

    // 예정된 수술 중 실제 소요시간이 예상보다 긴 건수
    std::size_t plannedDurationOverruns{};

    // 실제 실행된 수술의 시작 및 종료 변동
    std::size_t delayedStarts{};
    std::size_t delayedFinishes{};
    std::size_t earlyFinishes{};

    std::int64_t totalStartDelayMinutes{};
    std::int64_t maxStartDelayMinutes{};

    std::int64_t totalFinishDelayMinutes{};
    std::int64_t maxFinishDelayMinutes{};
};

struct ExecutionResult {
    model::ProblemInstance realizedProblem;
    model::Schedule actualSchedule;

    scheduler::EvaluationResult operational;
    ExecutionMetrics metrics;

    std::vector<model::Id> cancelledSurgeryIds;
    std::vector<model::Id> initiallyUnassignedSurgeryIds;
};

class ScheduleExecutionSimulator {
public:
    [[nodiscard]]
    ExecutionResult simulate(
        const model::ProblemInstance& problem,
        const model::Schedule& plannedSchedule,
        const DurationScenario& scenario
    ) const;
};

} // namespace oroptima::simulation