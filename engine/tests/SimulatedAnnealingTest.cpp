#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"
#include "oroptima/scheduler/BaselineSchedulers.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

// 테스트 결과 검사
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

// 잘못된 입력 검사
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

    p.id = "SA-TEST";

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

        // Test 01: Swap
        std::vector<Id> order{
            "A", "B", "C", "D", "E"
        };

        applyNeighborhoodMove(
            order,
            0,
            3,
            NeighborhoodMove::Swap
        );

        require(
            order == std::vector<Id>{
                "D", "B", "C", "A", "E"
            },
            "Swap neighborhood"
        );

        // Test 02: Forward Insert
        order = {
            "A", "B", "C", "D", "E"
        };

        applyNeighborhoodMove(
            order,
            1,
            3,
            NeighborhoodMove::Insert
        );

        require(
            order == std::vector<Id>{
                "A", "C", "D", "B", "E"
            },
            "Forward insert neighborhood"
        );

        // Test 03: Backward Insert
        applyNeighborhoodMove(
            order,
            3,
            1,
            NeighborhoodMove::Insert
        );

        require(
            order == std::vector<Id>{
                "A", "B", "C", "D", "E"
            },
            "Backward insert neighborhood"
        );

        // Test 04: Reverse
        applyNeighborhoodMove(
            order,
            0,
            3,
            NeighborhoodMove::Reverse
        );

        require(
            order == std::vector<Id>{
                "D", "C", "B", "A", "E"
            },
            "Reverse neighborhood"
        );

        // Test 05: 개선된 해 수용
        require(
            metropolisAccept(-100, 200, 0.99L) &&
            metropolisAccept(0, 200, 0.99L),

            "Improved and equal moves accepted"
        );

        // Test 06: 나빠진 해 확률적 수용
        require(
            metropolisAccept(100, 200, 0.5L) &&
            !metropolisAccept(100, 200, 0.9L),

            "Probabilistic acceptance"
        );

        // Test 07: 저온에서 수용 확률 감소
        require(
            !metropolisAccept(100, 1, 0.5L),

            "Low temperature rejects worse moves"
        );

        // SA 실행 설정
        const auto p = makeProblem();

        AnnealingConfig config;

        config.maxEvaluations = 200;
        config.seed = 42;
        config.initialTemperature = 200;
        config.coolingRate = 0.98;

        SimulatedAnnealingScheduler sa(config);

        PriorityScheduler priority;

        const auto initial = priority.run(p);

        const auto run = sa.runWithTrace(p);

        ConstraintValidator validator;

        // Test 08: 생성된 일정의 유효성
        require(
            run.result.decoded.isComplete() &&

            validator.validate(
                p,
                run.result.decoded.schedule
            ).isValid(),

            "Complete and valid SA schedule"
        );

        // Test 09: 탐색 예산
        require(
            run.result.candidateEvaluations == 200 &&
            run.trace.size() == 200,

            "Evaluation budget enforced"
        );

        // Test 10: 최적 발견 해 보존
        require(
            run.result.evaluation.objectiveValue <=
                initial.evaluation.objectiveValue,

            "Best solution never worsens initial solution"
        );

        // Test 11: 수렴 기록 검증
        bool consistent = true;

        for (
            std::size_t i = 1;
            i < run.trace.size();
            ++i
        ) {
            const auto& previous =
                run.trace[i - 1];

            const auto& current =
                run.trace[i];

            const auto expectedCurrent =
                current.accepted
                    ? current.candidateObjective
                    : previous.currentObjective;

            if (
                current.evaluation != i + 1 ||

                current.currentObjective !=
                    expectedCurrent ||

                current.bestObjective !=
                    std::min(
                        previous.bestObjective,
                        current.currentObjective
                    ) ||

                current.temperature >
                    previous.temperature
            ) {
                consistent = false;
                break;
            }
        }

        require(
            consistent &&

            run.trace.back().bestObjective ==
                run.result.evaluation.objectiveValue,

            "Consistent convergence trace"
        );

        // Test 12: 재현성
        const auto repeated =
            sa.runWithTrace(p);

        bool reproducible =
            repeated.trace.size() ==
            run.trace.size();

        if (reproducible) {

            for (
                std::size_t i = 0;
                i < run.trace.size();
                ++i
            ) {
                const auto& a = run.trace[i];
                const auto& b = repeated.trace[i];

                if (
                    a.candidateObjective !=
                        b.candidateObjective ||

                    a.currentObjective !=
                        b.currentObjective ||

                    a.bestObjective !=
                        b.bestObjective ||

                    a.accepted != b.accepted ||

                    a.move != b.move
                ) {
                    reproducible = false;
                    break;
                }
            }
        }

        require(
            reproducible,

            "Same seed reproduces search trace"
        );

        // Test 13: 기록 활성화 여부와 결과 일치
        const auto withoutTrace =
            sa.run(p);

        require(
            withoutTrace.evaluation.objectiveValue ==
                run.result.evaluation.objectiveValue &&

            withoutTrace.candidateEvaluations ==
                run.result.candidateEvaluations,

            "Trace does not change result"
        );

        // Test 14: 예산 1이면 초기 해 반환
        auto limited = config;

        limited.maxEvaluations = 1;

        const auto initialOnly =
            SimulatedAnnealingScheduler(
                limited
            ).run(p);

        require(
            initialOnly.candidateEvaluations == 1 &&

            initialOnly.evaluation.objectiveValue ==
                initial.evaluation.objectiveValue,

            "Single evaluation returns initial solution"
        );

        // Test 15: 부분 일정 처리
        auto overloaded = p;

        overloaded.surgeries[0].releaseTime =
            1070;

        const auto partial =
            sa.run(overloaded);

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

        const auto none =
            sa.run(empty);

        require(
            none.decoded.isComplete() &&
            none.evaluation.objectiveValue == 0 &&
            none.candidateEvaluations == 1,

            "Empty problem handled"
        );

        // Test 17: 수술 한 건
        auto single = p;

        single.surgeries.resize(1);

        const auto one =
            sa.run(single);

        require(
            one.decoded.isComplete() &&
            one.candidateEvaluations == 1,

            "Single surgery handled"
        );

        // Test 18: 잘못된 설정값 거부
        require(
            rejects([&] {

                auto bad = config;

                bad.maxEvaluations = 0;

                (void)SimulatedAnnealingScheduler(bad);
            }) &&

            rejects([&] {

                auto bad = config;

                bad.initialTemperature = 0;

                (void)SimulatedAnnealingScheduler(bad);
            }) &&

            rejects([&] {

                auto bad = config;

                bad.coolingRate = 1.5;

                (void)SimulatedAnnealingScheduler(bad);
            }),

            "Invalid configuration rejected"
        );

        std::cout
            << "[SUCCESS] SA checks passed.\n";

        std::cout
            << "Initial objective: "
            << initial.evaluation.objectiveValue
            << '\n';

        std::cout
            << "Best objective: "
            << run.result.evaluation.objectiveValue
            << '\n';

        return 0;
    }
    catch (const std::exception& e) {

        std::cerr
            << "[FAIL] "
            << e.what() << '\n';

        return 1;
    }
}