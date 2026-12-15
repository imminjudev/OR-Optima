#pragma once

#include "oroptima/model/Schedule.hpp"
#include "oroptima/scheduler/ScheduleMetrics.hpp"

namespace oroptima::scheduler {

// 일정 평가 결과
struct EvaluationResult {

    ScheduleMetrics metrics;

    // 가중합 비용
    long double weightedCost{};

    // 미배정 수술 1건당 페널티
    long double penaltyPerUnassigned{};

    // 전체 미배정 페널티
    long double unassignedPenalty{};

    // 최종 목적함수 점수
    long double objectiveValue{};
};

class ObjectiveEvaluator {
public:

    [[nodiscard]]
    EvaluationResult evaluate(
        const model::ProblemInstance& problem,
        const model::Schedule& schedule
    ) const;
};

} // namespace oroptima::scheduler