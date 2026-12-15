#include "oroptima/scheduler/BaselineSchedulers.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace oroptima::scheduler {

using namespace model;

namespace {

// 수술 원본을 복사하지 않고 포인터를 정렬한다.
template<class Compare>
std::vector<Id> makeOrder(
    const ProblemInstance& problem,
    Compare compare
) {
    std::vector<const Surgery*> items;
    items.reserve(problem.surgeries.size());

    for (const auto& surgery : problem.surgeries) {
        items.push_back(&surgery);
    }

    std::stable_sort(
        items.begin(),
        items.end(),
        [&](const Surgery* a, const Surgery* b) {
            return compare(*a, *b);
        }
    );

    std::vector<Id> order;
    order.reserve(items.size());

    for (const auto* surgery : items) {
        order.push_back(surgery->id);
    }

    return order;
}

// 응급 수술 우선 순열 생성
std::vector<Id> priorityOrder(
    const ProblemInstance& problem
) {
    return makeOrder(
        problem,
        [](const Surgery& a, const Surgery& b) {

            const bool emergencyA =
                a.priority == Priority::Emergency;

            const bool emergencyB =
                b.priority == Priority::Emergency;

            if (emergencyA != emergencyB) {
                return emergencyA;
            }

            return a.releaseTime < b.releaseTime;
        }
    );
}

// 공통 디코더와 평가기를 사용한다.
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
// FIFO Scheduler
// ========================================

std::string_view FIFOScheduler::name() const noexcept
{
    return "FIFO";
}

SchedulerResult FIFOScheduler::run(
    const ProblemInstance& problem
) const {
    const auto order = makeOrder(
        problem,
        [](const Surgery& a, const Surgery& b) {
            return a.releaseTime < b.releaseTime;
        }
    );

    return evaluateOrder(problem, order);
}

// ========================================
// SPT Scheduler
// ========================================

std::string_view SPTScheduler::name() const noexcept
{
    return "SPT";
}

SchedulerResult SPTScheduler::run(
    const ProblemInstance& problem
) const {
    const auto order = makeOrder(
        problem,
        [](const Surgery& a, const Surgery& b) {

            if (
                a.estimatedDuration !=
                b.estimatedDuration
            ) {
                return a.estimatedDuration <
                       b.estimatedDuration;
            }

            return a.releaseTime < b.releaseTime;
        }
    );

    return evaluateOrder(problem, order);
}

// ========================================
// Priority Scheduler
// ========================================

std::string_view PriorityScheduler::name() const noexcept
{
    return "Priority";
}

SchedulerResult PriorityScheduler::run(
    const ProblemInstance& problem
) const {
    return evaluateOrder(
        problem,
        priorityOrder(problem)
    );
}

// ========================================
// Greedy Scheduler
// ========================================

GreedyScheduler::GreedyScheduler(
    std::size_t maxEvaluations
) : maxEvaluations_(maxEvaluations)
{
    if (maxEvaluations_ == 0) {
        throw std::invalid_argument(
            "Greedy budget must be positive"
        );
    }
}

std::string_view GreedyScheduler::name() const noexcept
{
    return "Greedy";
}

SchedulerResult GreedyScheduler::run(
    const ProblemInstance& problem
) const {
    // 1. 초기 수술 순열 생성
    auto order = priorityOrder(problem);

    // 2. 초기 해 평가
    auto best = evaluateOrder(
        problem,
        order
    );

    std::size_t evaluations = 1;

    // 3. 인접한 수술 쌍을 한 번씩 검사
    for (
        std::size_t i = 1;
        i < order.size() &&
        evaluations < maxEvaluations_;
        ++i
    ) {

        // 4. 인접 수술 위치 교환
        std::swap(
            order[i - 1],
            order[i]
        );

        // 5. 새로운 일정 평가
        auto candidate = evaluateOrder(
            problem,
            order
        );

        ++evaluations;

        // 6. 목적함수가 개선되면 수용
        if (
            candidate.evaluation.objectiveValue <
            best.evaluation.objectiveValue
        ) {
            best = std::move(candidate);
        }
        else {
            // 개선되지 않으면 원래 순서로 복원
            std::swap(
                order[i - 1],
                order[i]
            );
        }
    }

    // 7. 전체 후보 평가 횟수 저장
    best.candidateEvaluations = evaluations;

    return best;
}

// ========================================
// Scheduler Factory
// ========================================

std::unique_ptr<IScheduler> SchedulerFactory::create(
    std::string_view algorithm,
    std::size_t greedyBudget
) {
    if (algorithm == "fifo") {
        return std::make_unique<FIFOScheduler>();
    }

    if (algorithm == "spt") {
        return std::make_unique<SPTScheduler>();
    }

    if (algorithm == "priority") {
        return std::make_unique<PriorityScheduler>();
    }

    if (algorithm == "greedy") {
        return std::make_unique<GreedyScheduler>(
            greedyBudget
        );
    }

    throw std::invalid_argument(
        "Unknown algorithm: " +
        std::string(algorithm)
    );
}

} // namespace oroptima::scheduler