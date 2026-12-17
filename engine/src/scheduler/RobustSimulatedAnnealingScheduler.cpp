#include "oroptima/scheduler/RobustSimulatedAnnealingScheduler.hpp"

#include <algorithm>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>

namespace oroptima::scheduler {

using namespace model;

namespace {

// ========================================
// 이웃 연산 이름
// ========================================

std::string_view moveName(
    NeighborhoodMove move
) {
    switch (move) {
        case NeighborhoodMove::Swap:
            return "swap";

        case NeighborhoodMove::Insert:
            return "insert";

        case NeighborhoodMove::Reverse:
            return "reverse";
    }

    throw std::invalid_argument(
        "Unknown neighborhood move"
    );
}

// ========================================
// 초기 수술 순열 생성
// ========================================

// 기존 SA와 동일한 초기 순열을 사용한다.
std::vector<Id> makeInitialOrder(
    const ProblemInstance& problem
) {
    std::vector<const Surgery*> items;

    items.reserve(
        problem.surgeries.size()
    );

    for (const auto& surgery : problem.surgeries) {
        items.push_back(&surgery);
    }

    std::stable_sort(
        items.begin(),
        items.end(),
        [](const Surgery* a, const Surgery* b) {
            const bool emergencyA =
                a->priority == Priority::Emergency;

            const bool emergencyB =
                b->priority == Priority::Emergency;

            if (emergencyA != emergencyB) {
                return emergencyA;
            }

            return a->releaseTime < b->releaseTime;
        }
    );

    std::vector<Id> order;

    order.reserve(items.size());

    for (const auto* surgery : items) {
        order.push_back(surgery->id);
    }

    return order;
}

// ========================================
// 후보 일정 평가
// ========================================

struct Candidate {
    DecodeResult decoded;

    RobustEvaluationResult evaluation;
};

Candidate evaluateOrder(
    const ProblemInstance& problem,
    const std::vector<Id>& order,
    const RobustObjectiveEvaluator& evaluator
) {
    auto decoded =
        ScheduleDecoder{}.decode(
            problem,
            order
        );

    auto evaluation =
        evaluator.evaluate(
            decoded.schedule
        );

    return {
        std::move(decoded),
        std::move(evaluation)
    };
}

} // anonymous namespace

// ========================================
// Constructor
// ========================================

RobustSimulatedAnnealingScheduler::
RobustSimulatedAnnealingScheduler(
    RobustAnnealingConfig config
)
    : config_(config)
{
    // 기존 SA와 같은 탐색 파라미터 검증을 적용한다.
    (void)SimulatedAnnealingScheduler(
        config_.search
    );

    if (
        config_.robust.scenarioCount == 0 ||
        config_.robust.scenarioCount >
            RobustObjectiveEvaluator::maxScenarios
    ) {
        throw std::invalid_argument(
            "Invalid robust scenario count"
        );
    }

    // 시나리오 평가 횟수 카운터의 오버플로 방지
    if (
        config_.search.maxEvaluations >
            std::numeric_limits<std::size_t>::max() /
                config_.robust.scenarioCount
    ) {
        throw std::invalid_argument(
            "Scenario evaluation budget overflow"
        );
    }
}

// ========================================
// Public interface
// ========================================

std::string_view
RobustSimulatedAnnealingScheduler::name() const noexcept {
    return "Robust-SA";
}

RobustAnnealingRun
RobustSimulatedAnnealingScheduler::run(
    const ProblemInstance& problem
) const {
    return optimize(
        problem,
        false
    );
}

RobustAnnealingRun
RobustSimulatedAnnealingScheduler::runWithTrace(
    const ProblemInstance& problem
) const {
    return optimize(
        problem,
        true
    );
}

// ========================================
// Robust Simulated Annealing
// ========================================

RobustAnnealingRun
RobustSimulatedAnnealingScheduler::optimize(
    const ProblemInstance& problem,
    bool recordTrace
) const {
    // 1. 고정 시나리오 은행 생성
    const RobustObjectiveEvaluator evaluator(
        problem,
        config_.robust
    );

    // 2. 탐색용 난수 생성기 초기화
    std::mt19937 rng(
        config_.search.seed
    );

    std::uniform_real_distribution<long double>
        probability(0.0L, 1.0L);

    std::uniform_int_distribution<int>
        moveDistribution(0, 2);

    // 3. 기존 SA와 같은 초기 순열 및 디코더 사용
    auto currentOrder =
        makeInitialOrder(problem);

    auto bestOrder =
        currentOrder;

    auto best =
        evaluateOrder(
            problem,
            currentOrder,
            evaluator
        );

    long double currentObjective =
        best.evaluation.objectiveValue;

    long double currentNominal =
        best.evaluation.nominal.objectiveValue;

    long double temperature =
        config_.search.initialTemperature;

    std::size_t evaluations = 1;

    RobustAnnealingRun output;

    // 초기 해 기록
    if (recordTrace) {
        output.trace.push_back({
            evaluations,
            temperature,

            currentObjective,
            currentObjective,
            best.evaluation.objectiveValue,

            currentNominal,
            currentNominal,
            best.evaluation.nominal.objectiveValue,

            true,
            "initial"
        });
    }

    // 4. 수술 순열이 두 건 이상인 경우만 탐색
    if (currentOrder.size() >= 2) {
        std::uniform_int_distribution<std::size_t>
            firstIndex(
                0,
                currentOrder.size() - 1
            );

        std::uniform_int_distribution<std::size_t>
            secondIndex(
                0,
                currentOrder.size() - 2
            );

        while (
            evaluations < config_.search.maxEvaluations
        ) {
            // 현재 순열을 복사하여 이웃 해 생성
            auto candidateOrder =
                currentOrder;

            const std::size_t i =
                firstIndex(rng);

            std::size_t j =
                secondIndex(rng);

            // 동일한 위치가 선택되지 않도록 보정
            if (j >= i) {
                ++j;
            }

            const auto move =
                static_cast<NeighborhoodMove>(
                    moveDistribution(rng)
                );

            // 기존 SA의 Swap, Insert, Reverse 연산 재사용
            applyNeighborhoodMove(
                candidateOrder,
                i,
                j,
                move
            );

            // 5. 동일한 시나리오 은행으로 강건 평가
            auto candidate =
                evaluateOrder(
                    problem,
                    candidateOrder,
                    evaluator
                );

            ++evaluations;

            const long double candidateObjective =
                candidate.evaluation.objectiveValue;

            const long double candidateNominal =
                candidate.evaluation.nominal.objectiveValue;

            const long double delta =
                candidateObjective -
                currentObjective;

            // 6. 강건 목적함수 차이로 Metropolis 수용 결정
            const bool accepted =
                metropolisAccept(
                    delta,
                    temperature,
                    probability(rng)
                );

            if (accepted) {
                currentOrder =
                    std::move(candidateOrder);

                currentObjective =
                    candidateObjective;

                currentNominal =
                    candidateNominal;

                // 7. 강건 목적함수가 가장 낮은 일정 보존
                if (
                    candidateObjective <
                        best.evaluation.objectiveValue
                ) {
                    best =
                        std::move(candidate);

                    bestOrder =
                        currentOrder;
                }
            }

            // 수렴 기록
            if (recordTrace) {
                output.trace.push_back({
                    evaluations,
                    temperature,

                    candidateObjective,
                    currentObjective,
                    best.evaluation.objectiveValue,

                    candidateNominal,
                    currentNominal,
                    best.evaluation.nominal.objectiveValue,

                    accepted,
                    moveName(move)
                });
            }

            // 기하급수적 냉각
            temperature =
                std::max(
                    1e-9L,
                    temperature *
                        static_cast<long double>(
                            config_.search.coolingRate
                        )
                );
        }
    }

    // 8. 최종 해의 확정적 평가와 강건 평가를 각각 보존
    output.result = {
        std::move(best.decoded),
        best.evaluation.nominal,
        evaluations
    };

    output.robustEvaluation =
        std::move(best.evaluation);

    output.bestOrder =
        std::move(bestOrder);

    output.scenarioEvaluations =
        evaluations *
        evaluator.scenarios().size();

    return output;
}

} // namespace oroptima::scheduler