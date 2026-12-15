#include "oroptima/scheduler/GeneticAlgorithmScheduler.hpp"
#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace oroptima::scheduler {

using namespace model;

namespace {

// 수술별 배정 가능한 수술실 목록
using EligibleRooms =
    std::unordered_map<Id, std::vector<Id>>;

// 개체
struct Individual {
    Chromosome chromosome;
    long double objective{};
};

// 개체 집단
using Population = std::vector<Individual>;

// ========================================
// 고정 의료 장비 적합성 검사
// ========================================

bool containsTypes(
    std::vector<EquipmentType> available,
    std::vector<EquipmentType> required
) {
    std::sort(
        available.begin(),
        available.end()
    );

    std::sort(
        required.begin(),
        required.end()
    );

    return std::includes(
        available.begin(),
        available.end(),
        required.begin(),
        required.end()
    );
}

// ========================================
// 수술별 배정 가능 수술실 생성
// ========================================

EligibleRooms makeEligibleRooms(
    const ProblemInstance& p
) {
    EligibleRooms result;

    for (const auto& surgery : p.surgeries) {

        auto& choices = result[surgery.id];

        for (const auto& room : p.rooms) {

            if (containsTypes(
                room.fixedEquipment,
                surgery.requiredFixedEquipment
            )) {
                choices.push_back(room.id);
            }
        }
    }

    return result;
}

// ========================================
// 초기 수술 순열 생성
// ========================================

template<class Compare>
std::vector<Id> makeOrder(
    const ProblemInstance& p,
    Compare compare
) {
    std::vector<const Surgery*> items;

    for (const auto& s : p.surgeries) {
        items.push_back(&s);
    }

    std::stable_sort(
        items.begin(),
        items.end(),
        [&](const Surgery* a, const Surgery* b) {
            return compare(*a, *b);
        }
    );

    std::vector<Id> order;

    for (const auto* s : items) {
        order.push_back(s->id);
    }

    return order;
}

// Priority 초기 해
std::vector<Id> priorityOrder(
    const ProblemInstance& p
) {
    return makeOrder(
        p,
        [](const Surgery& a, const Surgery& b) {

            const bool ea =
                a.priority == Priority::Emergency;

            const bool eb =
                b.priority == Priority::Emergency;

            if (ea != eb) {
                return ea;
            }

            return a.releaseTime < b.releaseTime;
        }
    );
}

// SPT 초기 해
std::vector<Id> sptOrder(
    const ProblemInstance& p
) {
    return makeOrder(
        p,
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
}

// FIFO 초기 해
std::vector<Id> fifoOrder(
    const ProblemInstance& p
) {
    return makeOrder(
        p,
        [](const Surgery& a, const Surgery& b) {
            return a.releaseTime < b.releaseTime;
        }
    );
}

// ========================================
// 수술실 유전자 변경
// ========================================

void mutateRoom(
    Chromosome& chromosome,
    const Id& surgeryId,
    const EligibleRooms& eligible,
    std::mt19937& rng
) {
    const auto& choices =
        eligible.at(surgeryId);

    // 0번은 자동 배정
    std::uniform_int_distribution<std::size_t>
        select(0, choices.size());

    const auto choice = select(rng);

    if (choice == 0) {

        chromosome.fixedRooms.erase(
            surgeryId
        );
    }
    else {

        chromosome.fixedRooms[surgeryId] =
            choices[choice - 1];
    }
}

// ========================================
// 염색체 변이
// ========================================

void mutate(
    Chromosome& chromosome,
    const EligibleRooms& eligible,
    std::mt19937& rng
) {
    const auto n =
        chromosome.order.size();

    if (n == 0) {
        return;
    }

    std::uniform_int_distribution<std::size_t>
        firstIndex(0, n - 1);

    const auto i = firstIndex(rng);

    std::uniform_int_distribution<int>
        selectMove(0, 3);

    const auto move = selectMove(rng);

    // 수술실 배정 유전자 변경
    if (move == 3 || n == 1) {

        mutateRoom(
            chromosome,
            chromosome.order[i],
            eligible,
            rng
        );

        return;
    }

    // 서로 다른 두 위치 선택
    std::uniform_int_distribution<std::size_t>
        secondIndex(0, n - 2);

    auto j = secondIndex(rng);

    if (j >= i) {
        ++j;
    }

    // Phase 07에서 구현한 연산 재사용
    applyNeighborhoodMove(
        chromosome.order,
        i,
        j,
        static_cast<NeighborhoodMove>(move)
    );
}

// ========================================
// Tournament Selection
// ========================================

const Individual& tournamentSelect(
    const Population& population,
    std::size_t tournamentSize,
    std::mt19937& rng
) {
    std::uniform_int_distribution<std::size_t>
        select(0, population.size() - 1);

    auto best = select(rng);

    for (
        std::size_t i = 1;
        i < tournamentSize;
        ++i
    ) {
        const auto candidate = select(rng);

        if (
            population[candidate].objective <
            population[best].objective
        ) {
            best = candidate;
        }
    }

    return population[best];
}

// ========================================
// 염색체 교차
// ========================================

Chromosome crossover(
    const Chromosome& a,
    const Chromosome& b,
    std::mt19937& rng
) {
    Chromosome child;

    const auto n = a.order.size();

    // 순열 유전자 교차
    if (n < 2) {

        child.order = a.order;
    }
    else {

        std::uniform_int_distribution<std::size_t>
            select(0, n - 1);

        auto first = select(rng);
        auto last = select(rng);

        if (first > last) {
            std::swap(first, last);
        }

        child.order = orderCrossover(
            a.order,
            b.order,
            first,
            last
        );
    }

    // 수술실 유전자 교차
    std::bernoulli_distribution
        selectParent(0.5);

    for (const auto& id : child.order) {

        const auto& parent =
            selectParent(rng) ? a : b;

        const auto it =
            parent.fixedRooms.find(id);

        if (it != parent.fixedRooms.end()) {

            child.fixedRooms.emplace(
                id,
                it->second
            );
        }
    }

    return child;
}

} // anonymous namespace

// ========================================
// Order Crossover (OX)
// ========================================

std::vector<Id> orderCrossover(
    const std::vector<Id>& parentA,
    const std::vector<Id>& parentB,
    std::size_t first,
    std::size_t last
) {
    const auto n = parentA.size();

    if (
        n == 0 ||
        parentB.size() != n ||
        first > last ||
        last >= n
    ) {
        throw std::invalid_argument(
            "Invalid crossover range"
        );
    }

    const std::unordered_set<Id> idsA(
        parentA.begin(),
        parentA.end()
    );

    const std::unordered_set<Id> idsB(
        parentB.begin(),
        parentB.end()
    );

    // 부모 순열 검증
    if (
        idsA.size() != n ||
        idsB.size() != n ||
        idsA != idsB ||
        idsA.contains("")
    ) {
        throw std::invalid_argument(
            "Parents must be valid permutations"
        );
    }

    std::vector<Id> child(n);

    std::unordered_set<Id> used;

    // 부모 A의 선택 구간 복사
    for (
        std::size_t i = first;
        i <= last;
        ++i
    ) {
        child[i] = parentA[i];

        used.insert(parentA[i]);
    }

    auto write = (last + 1) % n;

    // 부모 B를 순환 탐색하며 빈자리 채우기
    for (
        std::size_t offset = 0;
        offset < n;
        ++offset
    ) {
        const auto read =
            (last + 1 + offset) % n;

        const auto& gene =
            parentB[read];

        if (used.contains(gene)) {
            continue;
        }

        child[write] = gene;

        used.insert(gene);

        write = (write + 1) % n;
    }

    return child;
}

// ========================================
// Constructor
// ========================================

GeneticAlgorithmScheduler::
GeneticAlgorithmScheduler(
    GeneticConfig config
) : config_(config)
{
    if (config_.populationSize < 2) {

        throw std::invalid_argument(
            "Population size must be at least 2"
        );
    }

    if (config_.maxEvaluations == 0) {

        throw std::invalid_argument(
            "Evaluation budget must be positive"
        );
    }

    if (config_.tournamentSize == 0) {

        throw std::invalid_argument(
            "Tournament size must be positive"
        );
    }

    if (
        !std::isfinite(config_.mutationRate) ||
        config_.mutationRate < 0 ||
        config_.mutationRate > 1
    ) {
        throw std::invalid_argument(
            "Invalid mutation rate"
        );
    }
}

// ========================================
// IScheduler Interface
// ========================================

std::string_view
GeneticAlgorithmScheduler::name() const noexcept
{
    return config_.localSearchTrials == 0
        ? "GA"
        : "GA+LS";
}

SchedulerResult GeneticAlgorithmScheduler::run(
    const ProblemInstance& problem
) const {
    return optimize(
        problem,
        false
    ).result;
}

GeneticRun GeneticAlgorithmScheduler::runWithTrace(
    const ProblemInstance& problem
) const {
    return optimize(
        problem,
        true
    );
}

// ========================================
// Genetic Algorithm
// ========================================

GeneticRun GeneticAlgorithmScheduler::optimize(
    const ProblemInstance& problem,
    bool recordTrace
) const {
    // 1. 난수 생성기 초기화
    std::mt19937 rng(config_.seed);

    std::bernoulli_distribution
        shouldMutate(config_.mutationRate);

    std::bernoulli_distribution
        randomRoom(0.25);

    ScheduleDecoder decoder;
    ObjectiveEvaluator evaluator;

    GeneticRun output;

    std::size_t evaluations = 0;
    std::size_t generation = 0;

    // 2. 후보 평가 및 최적 발견 해 갱신
    const auto evaluate = [&](
        Chromosome chromosome
    ) -> Individual {

        auto decoded = decoder.decode(
            problem,
            chromosome.order,
            chromosome.fixedRooms
        );

        auto evaluation = evaluator.evaluate(
            problem,
            decoded.schedule
        );

        const auto objective =
            evaluation.objectiveValue;

        ++evaluations;

        if (
            evaluations == 1 ||

            objective <
                output.result.evaluation.objectiveValue
        ) {
            output.bestChromosome =
                chromosome;

            output.result = {
                std::move(decoded),
                std::move(evaluation),
                evaluations
            };
        }

        return {
            std::move(chromosome),
            objective
        };
    };

    // 세대별 수렴 기록
    const auto record = [&]() {

        if (recordTrace) {

            output.trace.push_back({
                generation,
                evaluations,
                output.result.evaluation.objectiveValue
            });
        }
    };

    // 3. 초기 Priority 개체 생성
    Chromosome initial;

    initial.order =
        priorityOrder(problem);

    Population population;

    population.reserve(
        std::min(
            config_.populationSize,
            config_.maxEvaluations
        )
    );

    population.push_back(
        evaluate(initial)
    );

    // 빈 문제는 탐색할 필요가 없다.
    if (initial.order.empty()) {

        record();

        output.result.candidateEvaluations =
            evaluations;

        return output;
    }

    // 입력이 유효함을 확인한 후 적합 수술실 생성
    const auto eligible =
        makeEligibleRooms(problem);

    // 4. 나머지 초기 집단 생성
    while (
        population.size() <
            config_.populationSize &&

        evaluations <
            config_.maxEvaluations
    ) {
        Chromosome chromosome;

        if (population.size() == 1) {

            chromosome.order =
                sptOrder(problem);
        }
        else if (population.size() == 2) {

            chromosome.order =
                fifoOrder(problem);
        }
        else {

            chromosome.order = initial.order;

            // 무작위 순열 생성
            std::shuffle(
                chromosome.order.begin(),
                chromosome.order.end(),
                rng
            );

            // 일부 수술에 수술실 유전자 부여
            for (const auto& id : chromosome.order) {

                if (randomRoom(rng)) {

                    mutateRoom(
                        chromosome,
                        id,
                        eligible,
                        rng
                    );
                }
            }
        }

        population.push_back(
            evaluate(std::move(chromosome))
        );
    }

    record();

    // 5. 세대 반복
    while (
        evaluations <
        config_.maxEvaluations
    ) {
        ++generation;

        Population next;

        next.reserve(
            population.size()
        );

        // 6. Elitism
        const auto elite = std::min_element(
            population.begin(),
            population.end(),
            [](const Individual& a,
               const Individual& b) {

                return a.objective <
                       b.objective;
            }
        );

        // 이미 평가한 개체는 재평가하지 않는다.
        next.push_back(*elite);

        // 7. 다음 세대 생성
        while (
            next.size() <
                population.size() &&

            evaluations <
                config_.maxEvaluations
        ) {
            // 부모 개체 선택
            const auto& parentA =
                tournamentSelect(
                    population,
                    config_.tournamentSize,
                    rng
                );

            const auto& parentB =
                tournamentSelect(
                    population,
                    config_.tournamentSize,
                    rng
                );

            // 교차
            auto child = crossover(
                parentA.chromosome,
                parentB.chromosome,
                rng
            );

            // 확률적 변이
            if (shouldMutate(rng)) {

                mutate(
                    child,
                    eligible,
                    rng
                );
            }

            // 자식 개체 평가
            auto individual =
                evaluate(std::move(child));

            // 8. Local Search
            for (
                std::size_t trial = 0;

                trial < config_.localSearchTrials &&

                evaluations <
                    config_.maxEvaluations;

                ++trial
            ) {
                auto neighbor =
                    individual.chromosome;

                mutate(
                    neighbor,
                    eligible,
                    rng
                );

                auto candidate =
                    evaluate(std::move(neighbor));

                // 개선되는 해만 수용
                if (
                    candidate.objective <
                    individual.objective
                ) {
                    individual =
                        std::move(candidate);
                }
            }

            next.push_back(
                std::move(individual)
            );
        }

        // 9. 세대 교체
        population = std::move(next);

        // 10. 수렴 과정 기록
        record();
    }

    // 11. 최종 평가 횟수 기록
    output.result.candidateEvaluations =
        evaluations;

    // 12. 최적 발견 해 반환
    return output;
}

} // namespace oroptima::scheduler