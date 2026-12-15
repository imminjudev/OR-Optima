#include "oroptima/scheduler/GeneticAlgorithmScheduler.hpp"
#include "oroptima/scheduler/BaselineSchedulers.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <unordered_set>
#include <vector>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

void require(
    bool condition,
    const char* message
) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message << '\n';
}

template<class F>
bool rejects(F f)
{
    try {
        f();
    }
    catch (const std::invalid_argument&) {
        return true;
    }

    return false;
}

// 테스트 문제 생성
ProblemInstance makeProblem()
{
    ProblemInstance p;

    p.id = "GA-TEST";

    p.surgeries = {
        {
            "A",
            "Long Surgery",
            Specialty::Orthopedics,
            Priority::Elective,
            90,
            480,
            1,
            {},
            {}
        },
        {
            "B",
            "Short Surgery",
            Specialty::Orthopedics,
            Priority::Elective,
            30,
            480,
            1,
            {},
            {}
        },
        {
            "C",
            "Medium Surgery",
            Specialty::Orthopedics,
            Priority::Elective,
            60,
            480,
            1,
            {},
            {}
        }
    };

    p.rooms = {
        {
            "R1",
            {},
            {480, 1080},
            960,
            30
        }
    };

    p.surgeons = {
        {
            "D1",
            Specialty::Orthopedics,
            {480, 1080},
            960,
            {}
        }
    };

    p.nurses = {
        {
            "N1",
            {480, 1080},
            960,
            {}
        }
    };

    return p;
}

} // anonymous namespace

int main()
{
    try {
        // Test 01: OX 교차
        const std::vector<Id> a{
            "A", "B", "C", "D", "E", "F"
        };

        const std::vector<Id> b{
            "D", "F", "A", "E", "C", "B"
        };

        const auto child =
            orderCrossover(a, b, 1, 3);

        require(
            child == std::vector<Id>{
                "E", "B", "C", "D", "F", "A"
            },

            "Order crossover"
        );

        // Test 02: 순열 보존
        const std::unordered_set<Id> genes(
            child.begin(),
            child.end()
        );

        require(
            genes.size() == a.size() &&
            genes == std::unordered_set<Id>(
                a.begin(),
                a.end()
            ),

            "Crossover preserves permutation"
        );

        // Test 03: 잘못된 부모 순열
        require(
            rejects([] {

                (void)orderCrossover(
                    {"A", "A"},
                    {"A", "B"},
                    0,
                    1
                );
            }),

            "Invalid parents rejected"
        );

        // Test 04: 전체 구간 교차
        require(
            orderCrossover(
                a,
                b,
                0,
                a.size() - 1
            ) == a,

            "Full crossover range"
        );

        const auto p = makeProblem();

        GeneticConfig config;

        config.populationSize = 8;
        config.maxEvaluations = 200;
        config.seed = 42;

        GeneticAlgorithmScheduler ga(config);

        ConstraintValidator validator;

        const auto run =
            ga.runWithTrace(p);

        // Test 05: 일정 유효성
        require(
            run.result.decoded.isComplete() &&

            validator.validate(
                p,
                run.result.decoded.schedule
            ).isValid(),

            "Complete and valid GA schedule"
        );

        // Test 06: 탐색 예산
        require(
            run.result.candidateEvaluations == 200 &&

            !run.trace.empty() &&

            run.trace.back().evaluations == 200,

            "Evaluation budget enforced"
        );

        // Test 07: 초기 해 보존
        const auto priority =
            PriorityScheduler().run(p);

        const auto spt =
            SPTScheduler().run(p);

        const auto fifo =
            FIFOScheduler().run(p);

        require(
            run.result.evaluation.objectiveValue <=

                std::min({
                    priority.evaluation.objectiveValue,
                    spt.evaluation.objectiveValue,
                    fifo.evaluation.objectiveValue
                }),

            "Best initial solution preserved"
        );

        // Test 08: 수학적으로 계산한 최적해
        require(
            run.result.evaluation.objectiveValue == 420,

            "Known optimum reached"
        );

        // Test 09: 수렴 기록 단조 감소
        bool monotonic = true;

        for (
            std::size_t i = 1;
            i < run.trace.size();
            ++i
        ) {
            if (
                run.trace[i].bestObjective >
                    run.trace[i - 1].bestObjective ||

                run.trace[i].evaluations <=
                    run.trace[i - 1].evaluations ||

                run.trace[i].generation !=
                    run.trace[i - 1].generation + 1
            ) {
                monotonic = false;
                break;
            }
        }

        require(
            monotonic &&
            run.trace.back().bestObjective ==
                run.result.evaluation.objectiveValue,

            "Monotonic best solution trace"
        );

        // Test 10: 동일 시드 재현성
        const auto repeated =
            ga.runWithTrace(p);

        bool reproducible =
            repeated.trace.size() ==
            run.trace.size();

        if (reproducible) {

            for (
                std::size_t i = 0;
                i < run.trace.size();
                ++i
            ) {
                const auto& x = run.trace[i];
                const auto& y = repeated.trace[i];

                if (
                    x.generation != y.generation ||
                    x.evaluations != y.evaluations ||
                    x.bestObjective != y.bestObjective
                ) {
                    reproducible = false;
                    break;
                }
            }
        }

        require(
            reproducible &&

            repeated.bestChromosome.order ==
                run.bestChromosome.order &&

            repeated.bestChromosome.fixedRooms ==
                run.bestChromosome.fixedRooms,

            "Deterministic seed"
        );

        // Test 11: 염색체와 최종 일정 일치
        const auto rebuilt =
            ScheduleDecoder().decode(
                p,
                run.bestChromosome.order,
                run.bestChromosome.fixedRooms
            );

        const auto checked =
            ObjectiveEvaluator().evaluate(
                p,
                rebuilt.schedule
            );

        require(
            checked.objectiveValue ==
                run.result.evaluation.objectiveValue,

            "Best chromosome matches objective"
        );

        // Test 12: 순수 GA
        auto pureConfig = config;

        pureConfig.localSearchTrials = 0;

        GeneticAlgorithmScheduler pureGA(
            pureConfig
        );

        const auto pure = pureGA.run(p);

        require(
            pureGA.name() == "GA" &&
            ga.name() == "GA+LS" &&

            pure.candidateEvaluations == 200 &&

            pure.decoded.isComplete() &&

            validator.validate(
                p,
                pure.decoded.schedule
            ).isValid(),

            "Pure GA without local search"
        );

        // Test 13: 초기 해만 평가
        auto limited = config;

        limited.maxEvaluations = 1;

        const auto initialOnly =
            GeneticAlgorithmScheduler(
                limited
            ).run(p);

        require(
            initialOnly.candidateEvaluations == 1 &&

            initialOnly.evaluation.objectiveValue ==
                priority.evaluation.objectiveValue,

            "Single evaluation budget"
        );

        // Test 14: 집단 크기보다 작은 예산
        limited.maxEvaluations = 3;

        const auto smallBudget =
            GeneticAlgorithmScheduler(
                limited
            ).run(p);

        require(
            smallBudget.candidateEvaluations == 3,

            "Budget smaller than population"
        );

        // Test 15: 부분 일정
        auto overloaded = p;

        overloaded.surgeries[0].releaseTime =
            1070;

        const auto partial =
            ga.run(overloaded);

        require(
            partial.evaluation.metrics
                .unassignedSurgeries == 1 &&

            validator.validate(
                overloaded,
                partial.decoded.schedule,
                false
            ).isValid(),

            "Partial schedule handled"
        );

        // Test 16: 빈 문제
        auto empty = p;

        empty.surgeries.clear();

        const auto none = ga.run(empty);

        require(
            none.candidateEvaluations == 1 &&
            none.decoded.isComplete() &&
            none.evaluation.objectiveValue == 0,

            "Empty problem handled"
        );

        // Test 17: 수술 한 건 및 수술실 유전자
        auto single = p;

        single.surgeries.resize(1);

        single.rooms[0].regularEnd = 480;

        single.rooms.push_back({
            "R2",
            {EquipmentType::CArm},
            {480, 1080},
            960,
            30
        });

        single.surgeries[0]
            .requiredFixedEquipment = {
                EquipmentType::CArm
            };

        const auto one =
            ga.runWithTrace(single);

        const auto gene =
            one.bestChromosome.fixedRooms.find("A");

        require(
            one.result.decoded.isComplete() &&

            one.result.decoded.schedule.entries[0]
                .roomId == "R2" &&

            (
                gene == one.bestChromosome.fixedRooms.end() ||
                gene->second == "R2"
            ),

            "Compatible room assignment"
        );

        // Test 18: 잘못된 설정 거부
        require(
            rejects([&] {

                auto bad = config;
                bad.populationSize = 1;

                (void)GeneticAlgorithmScheduler(bad);
            }) &&

            rejects([&] {

                auto bad = config;
                bad.maxEvaluations = 0;

                (void)GeneticAlgorithmScheduler(bad);
            }) &&

            rejects([&] {

                auto bad = config;
                bad.mutationRate = 1.5;

                (void)GeneticAlgorithmScheduler(bad);
            }) &&

            rejects([&] {

                auto bad = config;
                bad.tournamentSize = 0;

                (void)GeneticAlgorithmScheduler(bad);
            }),

            "Invalid configuration rejected"
        );

        std::cout
            << "[SUCCESS] Genetic algorithm checks passed.\n"

            << "Priority objective: "
            << priority.evaluation.objectiveValue << '\n'

            << "GA objective: "
            << pure.evaluation.objectiveValue << '\n'

            << "GA+LS objective: "
            << run.result.evaluation.objectiveValue << '\n';

        return 0;
    }
    catch (const std::exception& e) {

        std::cerr
            << "[FAIL] "
            << e.what() << '\n';

        return 1;
    }
}