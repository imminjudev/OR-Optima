#pragma once

#include "oroptima/simulation/ScheduleExecutionSimulator.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace oroptima::simulation {

struct MonteCarloConfig {
    std::size_t trials{1000};
    std::uint32_t seed{42};

    DurationUncertaintyConfig uncertainty{};
};

struct DistributionSummary {
    std::size_t count{};

    long double mean{};

    std::optional<long double> sampleStdDev;

    long double minimum{};
    long double maximum{};

    long double p50{};
    long double p95{};
};

struct MonteCarloTrial {
    std::size_t trial{};

    // 전체 수술의 샘플 소요시간 합 (미배정 포함)
    std::int64_t sampledTotalDurationMinutes{};

    long double objective{};

    std::size_t executedSurgeries{};
    std::size_t cancelledSurgeries{};
    std::size_t unassignedSurgeries{};
    std::size_t unassignedEmergency{};

    std::size_t plannedDurationOverruns{};
    std::size_t delayedStarts{};
    std::size_t delayedFinishes{};

    std::int64_t totalStartDelayMinutes{};
    std::int64_t maxStartDelayMinutes{};

    std::int64_t totalFinishDelayMinutes{};
    std::int64_t maxFinishDelayMinutes{};

    std::int64_t overtimeMinutes{};

    std::int64_t electiveWaitingMinutes{};
    std::int64_t emergencyWaitingMinutes{};

    std::int64_t makespanMinutes{};

    double utilizationPercent{};
    double completionPercent{};

    bool operator==(const MonteCarloTrial&) const = default;
};

struct MonteCarloSummary {
    DistributionSummary objective;

    DistributionSummary executedSurgeries;
    DistributionSummary cancelledSurgeries;
    DistributionSummary unassignedSurgeries;
    DistributionSummary unassignedEmergency;

    DistributionSummary totalStartDelayMinutes;
    DistributionSummary maxStartDelayMinutes;

    DistributionSummary totalFinishDelayMinutes;
    DistributionSummary maxFinishDelayMinutes;

    DistributionSummary overtimeMinutes;

    DistributionSummary electiveWaitingMinutes;
    DistributionSummary emergencyWaitingMinutes;

    DistributionSummary makespanMinutes;

    DistributionSummary utilizationPercent;
    DistributionSummary completionPercent;
};

struct MonteCarloRisk {
    // 확률은 모두 0~1
    double anyCancellationProbability{};

    double anyStartDelayProbability{};
    double anyFinishDelayProbability{};
    double anyDelayProbability{};

    double anyOvertimeProbability{};
    double anyUnassignedEmergencyProbability{};

    double allSurgeriesCompletedProbability{};
    double allPlannedExecutedProbability{};

    // 전체 취소 건수 / 전체 예정 수술 건수
    // 예정 수술이 0건이면 정의하지 않는다.
    std::optional<double> cancelledSurgeryFraction;
};

struct MonteCarloResult {
    MonteCarloConfig config;

    scheduler::EvaluationResult plannedEvaluation;

    std::vector<MonteCarloTrial> trials;

    MonteCarloSummary summary;
    MonteCarloRisk risk;
};

class MonteCarloSimulator {
public:
    static constexpr std::size_t maxTrials = 100000;

    [[nodiscard]]
    static DistributionSummary summarize(
        std::vector<long double> values
    );

    [[nodiscard]]
    MonteCarloResult run(
        const model::ProblemInstance& problem,
        const model::Schedule& plannedSchedule,
        const MonteCarloConfig& config = {}
    ) const;
};

} // namespace oroptima::simulation