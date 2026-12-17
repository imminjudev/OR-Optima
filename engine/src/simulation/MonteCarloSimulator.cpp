#include "oroptima/simulation/MonteCarloSimulator.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace oroptima::simulation {

DistributionSummary MonteCarloSimulator::summarize(
    std::vector<long double> values
) {
    if (values.empty()) {
        throw std::invalid_argument(
            "Empty distribution"
        );
    }

    DistributionSummary result;

    long double m2 = 0.0L;

    // Welford 알고리즘으로 평균과 표본분산을 계산한다.
    for (const auto value : values) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument(
                "Non-finite observation"
            );
        }

        ++result.count;

        const auto delta =
            value - result.mean;

        result.mean +=
            delta / result.count;

        m2 +=
            delta * (value - result.mean);

        if (
            !std::isfinite(result.mean) ||
            !std::isfinite(m2)
        ) {
            throw std::overflow_error(
                "Distribution statistics overflow"
            );
        }
    }

    if (result.count > 1) {
        result.sampleStdDev = std::sqrt(
            std::max(
                0.0L,
                m2 / (result.count - 1)
            )
        );
    }

    std::sort(
        values.begin(),
        values.end()
    );

    result.minimum = values.front();
    result.maximum = values.back();

    // Nearest-rank 백분위수: ceil(p * N)번째 관측값
    result.p50 =
        values[result.count - result.count / 2 - 1];

    result.p95 =
        values[result.count - result.count / 20 - 1];

    return result;
}

namespace {

template<class T>
DistributionSummary summarizeField(
    const std::vector<MonteCarloTrial>& trials,
    T MonteCarloTrial::* field
) {
    std::vector<long double> values;

    values.reserve(trials.size());

    for (const auto& trial : trials) {
        values.push_back(
            static_cast<long double>(trial.*field)
        );
    }

    return MonteCarloSimulator::summarize(
        std::move(values)
    );
}

MonteCarloTrial makeTrial(
    std::size_t index,
    const DurationScenario& scenario,
    const ExecutionResult& execution
) {
    MonteCarloTrial trial;

    trial.trial = index;

    // 미배정 수술을 포함한 전체 샘플 소요시간 합
    for (const auto& sample : scenario) {
        if (
            trial.sampledTotalDurationMinutes >
                std::numeric_limits<std::int64_t>::max() -
                    sample.actualDuration
        ) {
            throw std::overflow_error(
                "Sampled duration sum overflow"
            );
        }

        trial.sampledTotalDurationMinutes +=
            sample.actualDuration;
    }

    const auto& e = execution.metrics;
    const auto& m = execution.operational.metrics;

    trial.objective =
        execution.operational.objectiveValue;

    trial.executedSurgeries =
        e.executedSurgeries;

    trial.cancelledSurgeries =
        e.cancelledSurgeries;

    trial.unassignedSurgeries =
        m.unassignedSurgeries;

    trial.unassignedEmergency =
        m.unassignedEmergency;

    trial.plannedDurationOverruns =
        e.plannedDurationOverruns;

    trial.delayedStarts =
        e.delayedStarts;

    trial.delayedFinishes =
        e.delayedFinishes;

    trial.totalStartDelayMinutes =
        e.totalStartDelayMinutes;

    trial.maxStartDelayMinutes =
        e.maxStartDelayMinutes;

    trial.totalFinishDelayMinutes =
        e.totalFinishDelayMinutes;

    trial.maxFinishDelayMinutes =
        e.maxFinishDelayMinutes;

    trial.overtimeMinutes =
        m.totalOvertimeMinutes();

    trial.electiveWaitingMinutes =
        m.electiveWaitingMinutes;

    trial.emergencyWaitingMinutes =
        m.emergencyWaitingMinutes;

    trial.makespanMinutes =
        m.makespanMinutes;

    trial.utilizationPercent =
        m.utilizationPercent();

    trial.completionPercent =
        m.completionPercent();

    return trial;
}

MonteCarloSummary summarizeTrials(
    const std::vector<MonteCarloTrial>& trials
) {
    MonteCarloSummary s;

    s.objective = summarizeField(
        trials,
        &MonteCarloTrial::objective
    );

    s.executedSurgeries = summarizeField(
        trials,
        &MonteCarloTrial::executedSurgeries
    );

    s.cancelledSurgeries = summarizeField(
        trials,
        &MonteCarloTrial::cancelledSurgeries
    );

    s.unassignedSurgeries = summarizeField(
        trials,
        &MonteCarloTrial::unassignedSurgeries
    );

    s.unassignedEmergency = summarizeField(
        trials,
        &MonteCarloTrial::unassignedEmergency
    );

    s.totalStartDelayMinutes = summarizeField(
        trials,
        &MonteCarloTrial::totalStartDelayMinutes
    );

    s.maxStartDelayMinutes = summarizeField(
        trials,
        &MonteCarloTrial::maxStartDelayMinutes
    );

    s.totalFinishDelayMinutes = summarizeField(
        trials,
        &MonteCarloTrial::totalFinishDelayMinutes
    );

    s.maxFinishDelayMinutes = summarizeField(
        trials,
        &MonteCarloTrial::maxFinishDelayMinutes
    );

    s.overtimeMinutes = summarizeField(
        trials,
        &MonteCarloTrial::overtimeMinutes
    );

    s.electiveWaitingMinutes = summarizeField(
        trials,
        &MonteCarloTrial::electiveWaitingMinutes
    );

    s.emergencyWaitingMinutes = summarizeField(
        trials,
        &MonteCarloTrial::emergencyWaitingMinutes
    );

    s.makespanMinutes = summarizeField(
        trials,
        &MonteCarloTrial::makespanMinutes
    );

    s.utilizationPercent = summarizeField(
        trials,
        &MonteCarloTrial::utilizationPercent
    );

    s.completionPercent = summarizeField(
        trials,
        &MonteCarloTrial::completionPercent
    );

    return s;
}

MonteCarloRisk calculateRisk(
    const std::vector<MonteCarloTrial>& trials,
    std::size_t plannedSurgeries
) {
    std::size_t cancellation = 0;

    std::size_t startDelay = 0;
    std::size_t finishDelay = 0;
    std::size_t anyDelay = 0;

    std::size_t overtime = 0;
    std::size_t emergency = 0;

    std::size_t allCompleted = 0;
    std::size_t allPlanned = 0;

    long double totalCancelled = 0.0L;

    for (const auto& trial : trials) {
        cancellation +=
            trial.cancelledSurgeries > 0;

        startDelay +=
            trial.delayedStarts > 0;

        finishDelay +=
            trial.delayedFinishes > 0;

        anyDelay +=
            trial.delayedStarts > 0 ||
            trial.delayedFinishes > 0;

        overtime +=
            trial.overtimeMinutes > 0;

        emergency +=
            trial.unassignedEmergency > 0;

        allCompleted +=
            trial.unassignedSurgeries == 0;

        allPlanned +=
            trial.cancelledSurgeries == 0;

        totalCancelled +=
            trial.cancelledSurgeries;
    }

    const auto probability = [&](std::size_t count) {
        return static_cast<double>(count) /
            trials.size();
    };

    MonteCarloRisk risk;

    risk.anyCancellationProbability =
        probability(cancellation);

    risk.anyStartDelayProbability =
        probability(startDelay);

    risk.anyFinishDelayProbability =
        probability(finishDelay);

    risk.anyDelayProbability =
        probability(anyDelay);

    risk.anyOvertimeProbability =
        probability(overtime);

    risk.anyUnassignedEmergencyProbability =
        probability(emergency);

    risk.allSurgeriesCompletedProbability =
        probability(allCompleted);

    risk.allPlannedExecutedProbability =
        probability(allPlanned);

    if (plannedSurgeries > 0) {
        risk.cancelledSurgeryFraction =
            static_cast<double>(
                totalCancelled /
                (
                    static_cast<long double>(
                        plannedSurgeries
                    ) * trials.size()
                )
            );
    }

    return risk;
}

} // anonymous namespace

MonteCarloResult MonteCarloSimulator::run(
    const model::ProblemInstance& problem,
    const model::Schedule& plannedSchedule,
    const MonteCarloConfig& config
) const {
    if (
        config.trials == 0 ||
        config.trials > maxTrials
    ) {
        throw std::invalid_argument(
            "Trial count must be between 1 and 100000"
        );
    }

    MonteCarloResult result;

    result.config = config;

    result.plannedEvaluation =
        scheduler::ObjectiveEvaluator{}.evaluate(
            problem,
            plannedSchedule
        );

    // 난수 생성기를 한 번만 초기화한다.
    DurationSampler sampler(
        config.seed,
        config.uncertainty
    );

    ScheduleExecutionSimulator simulator;

    result.trials.reserve(config.trials);

    for (std::size_t i = 0; i < config.trials; ++i) {
        try {
            // 매 시행마다 동일한 원본 문제 및 일정에서 시작한다.
            const auto scenario =
                sampler.sampleScenario(problem);

            const auto execution =
                simulator.simulate(
                    problem,
                    plannedSchedule,
                    scenario
                );

            result.trials.push_back(
                makeTrial(
                    i + 1,
                    scenario,
                    execution
                )
            );

        } catch (const std::exception& e) {
            // 실패한 시행을 누락시키면 결과가 편향될 수 있다.
            throw std::runtime_error(
                "Monte Carlo trial " +
                std::to_string(i + 1) +
                " failed: " +
                e.what()
            );
        }
    }

    result.summary =
        summarizeTrials(result.trials);

    result.risk =
        calculateRisk(
            result.trials,
            plannedSchedule.entries.size()
        );

    return result;
}

} // namespace oroptima::simulation