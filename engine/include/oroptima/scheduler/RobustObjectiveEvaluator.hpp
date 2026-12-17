#pragma once

#include "oroptima/simulation/MonteCarloSimulator.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace oroptima::scheduler {

struct RobustObjectiveConfig {
    std::size_t scenarioCount{32};

    std::uint32_t seed{42};

    simulation::DurationUncertaintyConfig uncertainty{};

    // 확정적 목적함수와 확률적 목적함수의 혼합 비율
    double robustnessWeight{0.5};

    // 평균 비용과 상위 꼬리 비용의 혼합 비율
    double tailWeight{0.25};

    // 최악의 상위 비용 분포 비율 (0.1 = 최악 10%)
    double tailFraction{0.10};
};

struct RobustEvaluationResult {
    EvaluationResult nominal;

    simulation::DistributionSummary scenarioObjective;

    // 경험적 CVaR (상위 비용 꼬리의 평균)
    long double tailMeanObjective{};

    // 위험 조정 목적함수
    long double riskAdjustedObjective{};

    // 최종 최소화 목적함수
    long double objectiveValue{};

    long double expectedCancelledSurgeries{};
    long double expectedOvertimeMinutes{};

    double anyCancellationProbability{};
    double anyUnassignedEmergencyProbability{};

    // 동일 시나리오 순서의 비용
    std::vector<long double> scenarioObjectives;
};

class RobustObjectiveEvaluator {
public:
    static constexpr std::size_t maxScenarios = 4096;

    explicit RobustObjectiveEvaluator(
        const model::ProblemInstance& problem,
        const RobustObjectiveConfig& config = {}
    );

    [[nodiscard]]
    const RobustObjectiveConfig& config() const noexcept {
        return config_;
    }

    [[nodiscard]]
    const std::vector<simulation::DurationScenario>&
    scenarios() const noexcept {
        return scenarios_;
    }

    [[nodiscard]]
    static long double upperTailMean(
        std::vector<long double> values,
        double tailFraction
    );

    [[nodiscard]]
    RobustEvaluationResult evaluate(
        const model::Schedule& schedule
    ) const;

private:
    model::ProblemInstance problem_;

    RobustObjectiveConfig config_;

    std::vector<simulation::DurationScenario> scenarios_;
};

} // namespace oroptima::scheduler