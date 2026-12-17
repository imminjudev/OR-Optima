#include "oroptima/scheduler/RobustObjectiveEvaluator.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>

namespace oroptima::scheduler {

using namespace simulation;

namespace {

// ========================================
// 설정값 검증
// ========================================

void validateFraction(
    double value,
    const char* name,
    bool positive
) {
    if (
        !std::isfinite(value) ||
        value < 0.0 ||
        value > 1.0 ||
        (positive && value == 0.0)
    ) {
        throw std::invalid_argument(
            std::string("Invalid fraction: ") + name
        );
    }
}

void validateConfig(
    const RobustObjectiveConfig& config
) {
    if (
        config.scenarioCount == 0 ||
        config.scenarioCount >
            RobustObjectiveEvaluator::maxScenarios
    ) {
        throw std::invalid_argument(
            "Scenario count must be between 1 and 4096"
        );
    }

    validateFraction(
        config.robustnessWeight,
        "robustnessWeight",
        false
    );

    validateFraction(
        config.tailWeight,
        "tailWeight",
        false
    );

    validateFraction(
        config.tailFraction,
        "tailFraction",
        true
    );
}

} // anonymous namespace

// ========================================
// 시나리오 은행 생성
// ========================================

RobustObjectiveEvaluator::RobustObjectiveEvaluator(
    const model::ProblemInstance& problem,
    const RobustObjectiveConfig& config
)
    : problem_(problem),
      config_(config)
{
    validateConfig(config_);

    // 문제 자체가 유효한지 확인한다.
    // 빈 일정은 허용된다.
    (void)ObjectiveEvaluator{}.evaluate(
        problem_,
        model::Schedule{problem_.id, {}}
    );

    DurationSampler sampler(
        config_.seed,
        config_.uncertainty
    );

    scenarios_.reserve(
        config_.scenarioCount
    );

    // 모든 후보 일정이 공유할 시나리오를
    // 최초 한 번만 생성한다.
    for (
        std::size_t i = 0;
        i < config_.scenarioCount;
        ++i
    ) {
        scenarios_.push_back(
            sampler.sampleScenario(problem_)
        );
    }
}

// ========================================
// 상위 꼬리 평균 계산
// ========================================

long double RobustObjectiveEvaluator::upperTailMean(
    std::vector<long double> values,
    double tailFraction
) {
    validateFraction(
        tailFraction,
        "tailFraction",
        true
    );

    if (values.empty()) {
        throw std::invalid_argument(
            "Empty tail distribution"
        );
    }

    for (const auto value : values) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument(
                "Non-finite tail observation"
            );
        }
    }

    // 비용이 큰 순서대로 정렬한다.
    std::sort(
        values.begin(),
        values.end(),
        std::greater<long double>{}
    );

    // 모든 값이 동일하면 해당 값을 반환한다.
    if (values.front() == values.back()) {
        return values.front();
    }

    const long double mass =
        static_cast<long double>(tailFraction) *
        values.size();

    // 꼬리의 질량이 관측값 하나 이하라면 최댓값이다.
    if (mass <= 1.0L) {
        return values.front();
    }

    const auto fullCount = std::min(
        values.size(),
        static_cast<std::size_t>(
            std::floor(mass)
        )
    );

    // 최악의 관측값들을 꼬리 질량에 맞춰 가중 평균한다.
    long double result = 0.0L;

    for (
        std::size_t i = 0;
        i < fullCount;
        ++i
    ) {
        result += values[i] / mass;
    }

    // 경계에 걸친 관측값은 해당 비율만 포함한다.
    if (fullCount < values.size()) {
        const auto fraction =
            mass -
            static_cast<long double>(fullCount);

        result +=
            values[fullCount] *
            (fraction / mass);
    }

    if (!std::isfinite(result)) {
        throw std::overflow_error(
            "Tail mean overflow"
        );
    }

    return result;
}

// ========================================
// 강건 목적함수 평가
// ========================================

RobustEvaluationResult RobustObjectiveEvaluator::evaluate(
    const model::Schedule& schedule
) const {
    RobustEvaluationResult result;

    // 1. 기존 목적함수 및 제약조건 평가
    result.nominal =
        ObjectiveEvaluator{}.evaluate(
            problem_,
            schedule
        );

    ScheduleExecutionSimulator simulator;

    result.scenarioObjectives.reserve(
        scenarios_.size()
    );

    std::size_t cancellationCount = 0;

    std::size_t emergencyCount = 0;

    long double totalCancelled = 0.0L;

    long double totalOvertime = 0.0L;

    // 2. 후보 일정을 고정 시나리오 각각에서 실행한다.
    for (
        std::size_t i = 0;
        i < scenarios_.size();
        ++i
    ) {
        try {
            const auto execution =
                simulator.simulate(
                    problem_,
                    schedule,
                    scenarios_[i]
                );

            const auto& m =
                execution.operational.metrics;

            result.scenarioObjectives.push_back(
                execution.operational.objectiveValue
            );

            cancellationCount +=
                execution.metrics.cancelledSurgeries > 0;

            emergencyCount +=
                m.unassignedEmergency > 0;

            totalCancelled +=
                execution.metrics.cancelledSurgeries;

            totalOvertime +=
                m.totalOvertimeMinutes();

        } catch (const std::exception& e) {
            throw std::runtime_error(
                "Robust scenario " +
                std::to_string(i + 1) +
                " failed: " +
                e.what()
            );
        }
    }

    // 3. 확률적 목적함수 분포 계산
    result.scenarioObjective =
        MonteCarloSimulator::summarize(
            result.scenarioObjectives
        );

    // 4. CVaR 계산
    result.tailMeanObjective =
        upperTailMean(
            result.scenarioObjectives,
            config_.tailFraction
        );

    const auto mean =
        result.scenarioObjective.mean;

    // 5. 평균과 꼬리 평균의 가중합
    result.riskAdjustedObjective =
        mean +
        config_.tailWeight *
            (result.tailMeanObjective - mean);

    const auto nominal =
        result.nominal.objectiveValue;

    // 6. 확정적 비용과 위험 조정 비용의 가중합
    result.objectiveValue =
        nominal +
        config_.robustnessWeight *
            (result.riskAdjustedObjective - nominal);

    // 7. 추가 강건성 지표
    const auto n =
        scenarios_.size();

    result.expectedCancelledSurgeries =
        totalCancelled / n;

    result.expectedOvertimeMinutes =
        totalOvertime / n;

    result.anyCancellationProbability =
        static_cast<double>(cancellationCount) / n;

    result.anyUnassignedEmergencyProbability =
        static_cast<double>(emergencyCount) / n;

    return result;
}

} // namespace oroptima::scheduler