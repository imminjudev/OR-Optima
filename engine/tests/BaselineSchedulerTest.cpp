#include "oroptima/scheduler/BaselineSchedulers.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <iostream>
#include <stdexcept>
#include <vector>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

// 테스트 결과 검사
void require(bool ok, const char* message)
{
    if (!ok) {
        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message << '\n';
}

// 테스트 문제 생성
ProblemInstance makeProblem()
{
    ProblemInstance p;

    p.id = "BASELINE-TEST";

    // 수술 목록
    p.surgeries = {
        {
            "A",
            "Long",
            Specialty::Orthopedics,
            Priority::Elective,
            90,
            500,
            1,
            {},
            {}
        },
        {
            "B",
            "Short",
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
            "Emergency",
            Specialty::Orthopedics,
            Priority::Emergency,
            60,
            540,
            1,
            {},
            {}
        },
        {
            "D",
            "Short",
            Specialty::Orthopedics,
            Priority::Elective,
            30,
            480,
            1,
            {},
            {}
        }
    };

    // 수술실
    p.rooms = {
        {
            "R1",
            {},
            {480, 1080},
            960,
            30
        }
    };

    // 담당 의사
    p.surgeons = {
        {
            "DR1",
            Specialty::Orthopedics,
            {480, 1080},
            960,
            {}
        }
    };

    // 간호사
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

// 디코더가 수술을 배정한 순서 반환
std::vector<Id> entryOrder(
    const SchedulerResult& r
) {
    std::vector<Id> ids;

    for (
        const auto& e :
        r.decoded.schedule.entries
    ) {
        ids.push_back(e.surgeryId);
    }

    return ids;
}

// 잘못된 입력 거부 여부 검사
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

} // anonymous namespace

int main()
{
    try {

        const auto p = makeProblem();

        FIFOScheduler fifo;
        SPTScheduler spt;
        PriorityScheduler priority;
        GreedyScheduler greedy;

        ConstraintValidator validator;

        const auto a = fifo.run(p);
        const auto b = spt.run(p);
        const auto c = priority.run(p);
        const auto d = greedy.run(p);

        // =========================
        // Test 01: FIFO
        // =========================

        require(
            entryOrder(a) ==
                std::vector<Id>{
                    "B", "D", "A", "C"
                },

            "FIFO order and stable ties"
        );

        // =========================
        // Test 02: SPT
        // =========================

        require(
            entryOrder(b) ==
                std::vector<Id>{
                    "B", "D", "C", "A"
                },

            "SPT order and stable ties"
        );

        // =========================
        // Test 03: Priority
        // =========================

        require(
            entryOrder(c) ==
                std::vector<Id>{
                    "C", "B", "D", "A"
                },

            "Emergency priority order"
        );

        // =========================
        // Test 04~07: 일정 유효성
        // =========================

        for (
            const auto* r :
            {&a, &b, &c, &d}
        ) {
            require(
                r->decoded.isComplete() &&

                validator.validate(
                    p,
                    r->decoded.schedule
                ).isValid(),

                "Complete and valid baseline schedule"
            );
        }

        // =========================
        // Test 08: 후보 평가 횟수
        // =========================

        require(
            a.candidateEvaluations == 1 &&
            b.candidateEvaluations == 1 &&
            c.candidateEvaluations == 1,

            "Single evaluation for sorting rules"
        );

        // =========================
        // Test 09: Greedy 비용 검사
        // =========================

        require(
            d.evaluation.objectiveValue <=
                c.evaluation.objectiveValue,

            "Greedy never worsens initial objective"
        );

        // =========================
        // Test 10: Greedy 후보 개수
        // =========================

        require(
            d.candidateEvaluations == 4,

            "Greedy candidate count"
        );

        // =========================
        // Test 11: 탐색 예산
        // =========================

        const auto limited =
            GreedyScheduler(1).run(p);

        require(
            limited.candidateEvaluations == 1 &&

            limited.evaluation.objectiveValue ==
                c.evaluation.objectiveValue &&

            entryOrder(limited) ==
                entryOrder(c),

            "Greedy budget enforced"
        );

        // =========================
        // Test 12: 실제 목적함수 개선
        // =========================

        auto improvement = p;

        improvement.surgeries.resize(3);

        for (auto& s : improvement.surgeries) {
            s.priority = Priority::Elective;
            s.releaseTime = 480;
        }

        const auto initial =
            priority.run(improvement);

        const auto improved =
            greedy.run(improvement);

        require(
            initial.evaluation.objectiveValue == 600 &&
            improved.evaluation.objectiveValue == 420,

            "Greedy objective improvement 600 to 420"
        );

        // =========================
        // Test 13: 미배정 수술
        // =========================

        auto overloaded = p;

        overloaded.surgeries[0].releaseTime =
            1070;

        const auto partial =
            fifo.run(overloaded);

        require(
            !partial.decoded.isComplete() &&

            partial.evaluation.metrics
                .unassignedSurgeries == 1 &&

            validator.validate(
                overloaded,
                partial.decoded.schedule,
                false
            ).isValid(),

            "Partial schedule and penalty handling"
        );

        // =========================
        // Test 14: 재현성
        // =========================

        const auto repeated =
            greedy.run(p);

        require(
            entryOrder(d) ==
                entryOrder(repeated) &&

            d.evaluation.objectiveValue ==
                repeated.evaluation.objectiveValue,

            "Deterministic repeatability"
        );

        // =========================
        // Test 15: SchedulerFactory
        // =========================

        require(
            SchedulerFactory::create("fifo")
                ->name() == "FIFO" &&

            SchedulerFactory::create("spt")
                ->name() == "SPT" &&

            SchedulerFactory::create("priority")
                ->name() == "Priority" &&

            SchedulerFactory::create("greedy")
                ->name() == "Greedy",

            "Scheduler factory"
        );

        // =========================
        // Test 16: 잘못된 알고리즘
        // =========================

        require(
            rejects([] {
                (void)SchedulerFactory::create(
                    "unknown"
                );
            }),

            "Unknown algorithm rejected"
        );

        // =========================
        // Test 17: 잘못된 탐색 예산
        // =========================

        require(
            rejects([] {
                (void)GreedyScheduler(0);
            }),

            "Zero budget rejected"
        );

        // =========================
        // Test 18: 빈 문제
        // =========================

        auto empty = p;

        empty.surgeries.clear();

        const auto none =
            greedy.run(empty);

        require(
            none.decoded.isComplete() &&

            none.evaluation.objectiveValue == 0 &&

            none.candidateEvaluations == 1,

            "Empty problem handling"
        );

        std::cout
            << "[SUCCESS] Baseline scheduler checks passed.\n";

        return 0;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[FAIL] "
            << e.what() << '\n';

        return 1;
    }
}