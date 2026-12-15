#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <utility>

namespace oroptima::scheduler {

using namespace model;

namespace {

// 이웃 해 연산 이름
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

// 초기 수술 순열 생성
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

    // Priority Scheduling 기반 초기 해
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

// 순열을 일정으로 변환하고 목적함수 계산
SchedulerResult evaluateOrder(
    const ProblemInstance& problem,
    const std::vector<Id>& order
) {
    ScheduleDecoder decoder;
    ObjectiveEvaluator evaluator;

    auto decoded = decoder.decode(
        problem,
        order
    );

    auto evaluation = evaluator.evaluate(
        problem,
        decoded.schedule
    );

    return {
        std::move(decoded),
        std::move(evaluation),
        1
    };
}

} // anonymous namespace

// ========================================
// Neighborhood Operator
// ========================================

void applyNeighborhoodMove(
    std::vector<Id>& order,
    std::size_t from,
    std::size_t to,
    NeighborhoodMove move
) {
    if (
        from >= order.size() ||
        to >= order.size()
    ) {
        throw std::out_of_range(
            "Invalid neighborhood index"
        );
    }

    if (from == to) {
        return;
    }

    switch (move) {

        // 두 수술의 위치 교환
        case NeighborhoodMove::Swap:

            std::swap(
                order[from],
                order[to]
            );

            break;

        // 특정 수술을 다른 위치로 이동
        case NeighborhoodMove::Insert:

            if (from < to) {

                std::rotate(
                    order.begin() + from,
                    order.begin() + from + 1,
                    order.begin() + to + 1
                );
            }
            else {

                std::rotate(
                    order.begin() + to,
                    order.begin() + from,
                    order.begin() + from + 1
                );
            }

            break;

        // 두 위치 사이의 순서를 반전
        case NeighborhoodMove::Reverse:

            std::reverse(
                order.begin() + std::min(from, to),
                order.begin() + std::max(from, to) + 1
            );

            break;

        default:

            throw std::invalid_argument(
                "Unknown neighborhood move"
            );
    }
}

// ========================================
// Metropolis Criterion
// ========================================

bool metropolisAccept(
    long double delta,
    long double temperature,
    long double randomValue
) {
    if (
        !std::isfinite(delta) ||
        !std::isfinite(temperature) ||
        temperature <= 0 ||
        !std::isfinite(randomValue) ||
        randomValue < 0 ||
        randomValue >= 1
    ) {
        throw std::invalid_argument(
            "Invalid Metropolis parameter"
        );
    }

    // 개선되거나 동일한 해는 항상 수용
    if (delta <= 0) {
        return true;
    }

    // 나빠진 해의 수용 확률 계산
    const long double probability =
        std::exp(-delta / temperature);

    return randomValue < probability;
}

// ========================================
// Constructor
// ========================================

SimulatedAnnealingScheduler::
SimulatedAnnealingScheduler(
    AnnealingConfig config
) : config_(config)
{
    if (config_.maxEvaluations == 0) {
        throw std::invalid_argument(
            "Evaluation budget must be positive"
        );
    }

    if (
        !std::isfinite(
            config_.initialTemperature
        ) ||
        config_.initialTemperature < 1e-9
    ) {
        throw std::invalid_argument(
            "Invalid initial temperature"
        );
    }

    if (
        !std::isfinite(config_.coolingRate) ||
        config_.coolingRate <= 0 ||
        config_.coolingRate >= 1
    ) {
        throw std::invalid_argument(
            "Cooling rate must be between 0 and 1"
        );
    }
}

// ========================================
// Scheduler Interface
// ========================================

std::string_view
SimulatedAnnealingScheduler::name() const noexcept
{
    return "SA";
}

SchedulerResult SimulatedAnnealingScheduler::run(
    const ProblemInstance& problem
) const {
    return optimize(
        problem,
        false
    ).result;
}

AnnealingRun
SimulatedAnnealingScheduler::runWithTrace(
    const ProblemInstance& problem
) const {
    return optimize(
        problem,
        true
    );
}

// ========================================
// Simulated Annealing
// ========================================

AnnealingRun SimulatedAnnealingScheduler::optimize(
    const ProblemInstance& problem,
    bool recordTrace
) const {
    // 1. 난수 생성기 초기화
    std::mt19937 rng(config_.seed);

    std::uniform_real_distribution<long double>
        probability(0.0L, 1.0L);

    std::uniform_int_distribution<int>
        moveDistribution(0, 2);

    // 2. 초기 수술 순열 생성
    auto currentOrder =
        makeInitialOrder(problem);

    // 3. 초기 해 평가
    auto best = evaluateOrder(
        problem,
        currentOrder
    );

    long double currentObjective =
        best.evaluation.objectiveValue;

    long double temperature =
        config_.initialTemperature;

    std::size_t evaluations = 1;

    AnnealingRun output;

    // 초기 해 기록
    if (recordTrace) {

        output.trace.push_back({
            evaluations,
            temperature,
            currentObjective,
            currentObjective,
            best.evaluation.objectiveValue,
            true,
            "initial"
        });
    }

    // 수술이 0건 또는 1건이면
    // 순열을 변경할 필요가 없다.
    if (currentOrder.size() < 2) {

        best.candidateEvaluations = evaluations;

        output.result = std::move(best);

        return output;
    }

    // 4. 서로 다른 두 위치를 선택하기 위한 분포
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

    // 5. SA 반복 탐색
    while (
        evaluations < config_.maxEvaluations
    ) {
        // 현재 수술 순열 복사
        auto candidateOrder = currentOrder;

        const std::size_t i = firstIndex(rng);

        std::size_t j = secondIndex(rng);

        // 동일한 위치 선택 방지
        if (j >= i) {
            ++j;
        }

        // 6. 무작위 이웃 연산 선택
        const auto move =
            static_cast<NeighborhoodMove>(
                moveDistribution(rng)
            );

        applyNeighborhoodMove(
            candidateOrder,
            i,
            j,
            move
        );

        // 7. 후보 일정 평가
        auto candidate = evaluateOrder(
            problem,
            candidateOrder
        );

        ++evaluations;

        const long double candidateObjective =
            candidate.evaluation.objectiveValue;

        // 8. 목적함수 차이 계산
        const long double delta =
            candidateObjective -
            currentObjective;

        // 9. Metropolis 수용 여부 결정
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

            // 10. 지금까지 발견한 최적 해 갱신
            if (
                candidateObjective <
                best.evaluation.objectiveValue
            ) {
                best = std::move(candidate);
            }
        }

        // 11. 반복 결과 기록
        if (recordTrace) {

            output.trace.push_back({
                evaluations,
                temperature,
                candidateObjective,
                currentObjective,
                best.evaluation.objectiveValue,
                accepted,
                moveName(move)
            });
        }

        // 12. 기하급수적 냉각
        temperature = std::max(
            1e-9L,
            temperature *
                static_cast<long double>(
                    config_.coolingRate
                )
        );
    }

    // 13. 총 후보 평가 횟수 저장
    best.candidateEvaluations = evaluations;

    // 14. 마지막 해가 아닌 최적 발견 해 반환
    output.result = std::move(best);

    return output;
}

} // namespace oroptima::scheduler