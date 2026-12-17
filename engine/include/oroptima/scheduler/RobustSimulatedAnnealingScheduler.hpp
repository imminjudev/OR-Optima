#pragma once

#include "oroptima/scheduler/RobustObjectiveEvaluator.hpp"
#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"

namespace oroptima::scheduler {

struct RobustAnnealingConfig {
    AnnealingConfig search{};

    // 탐색 난수와 시나리오 난수는 별개로 관리한다.
    RobustObjectiveConfig robust{32, 4242};
};

struct RobustAnnealingStep {
    std::size_t evaluation{};

    long double temperature{};

    // 강건 목적함수
    long double candidateObjective{};
    long double currentObjective{};
    long double bestObjective{};

    // 해당 후보 및 현재/최적 일정의 확정적 목적함수
    long double candidateNominalObjective{};
    long double currentNominalObjective{};
    long double bestNominalObjective{};

    bool accepted{};

    std::string_view move;

    bool operator==(const RobustAnnealingStep&) const = default;
};

struct RobustAnnealingRun {
    // 기존 인터페이스와 동일하게 evaluation은 확정적 평가 결과다.
    SchedulerResult result;

    // 최적 발견 일정의 강건 평가 결과
    RobustEvaluationResult robustEvaluation;

    // 최적 발견 수술 순열
    std::vector<model::Id> bestOrder;

    // 후보 평가 횟수 * 평가용 시나리오 수
    std::size_t scenarioEvaluations{};

    // 수렴 기록
    std::vector<RobustAnnealingStep> trace;
};

class RobustSimulatedAnnealingScheduler {
public:
    explicit RobustSimulatedAnnealingScheduler(
        RobustAnnealingConfig config = {}
    );

    [[nodiscard]]
    std::string_view name() const noexcept;

    [[nodiscard]]
    RobustAnnealingRun run(
        const model::ProblemInstance& problem
    ) const;

    [[nodiscard]]
    RobustAnnealingRun runWithTrace(
        const model::ProblemInstance& problem
    ) const;

private:
    RobustAnnealingConfig config_;

    [[nodiscard]]
    RobustAnnealingRun optimize(
        const model::ProblemInstance& problem,
        bool recordTrace
    ) const;
};

} // namespace oroptima::scheduler