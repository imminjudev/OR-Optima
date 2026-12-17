#include "oroptima/scheduler/RobustSimulatedAnnealingScheduler.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>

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
        << message
        << '\n';
}

template<class F>
bool rejects(F action) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return true;
    }

    return false;
}

ProblemInstance makeProblem() {
    ProblemInstance p;

    p.id = "ROBUST-SA-TEST";

    p.horizonMinutes = 300;

    p.surgeries = {
        {
            "A",
            "Long",
            Specialty::GeneralSurgery,
            Priority::Elective,
            70,
            0,
            1,
            {},
            {}
        },
        {
            "B",
            "Short",
            Specialty::GeneralSurgery,
            Priority::Elective,
            30,
            0,
            1,
            {},
            {}
        },
        {
            "C",
            "Emergency",
            Specialty::GeneralSurgery,
            Priority::Emergency,
            40,
            0,
            1,
            {},
            {}
        }
    };

    p.rooms = {
        {
            "OR1",
            {},
            {0, 180},
            150,
            10
        }
    };

    p.surgeons = {
        {
            "D1",
            Specialty::GeneralSurgery,
            {0, 300},
            150,
            {300, 10}
        }
    };

    p.nurses = {
        {
            "N1",
            {0, 300},
            150,
            {300, 10}
        }
    };

    return p;
}

bool sameSchedule(
    const Schedule& a,
    const Schedule& b
) {
    if (
        a.instanceId != b.instanceId ||
        a.entries.size() != b.entries.size()
    ) {
        return false;
    }

    for (
        std::size_t i = 0;
        i < a.entries.size();
        ++i
    ) {
        const auto& x =
            a.entries[i];

        const auto& y =
            b.entries[i];

        if (
            x.surgeryId != y.surgeryId ||
            x.roomId != y.roomId ||
            x.surgeonId != y.surgeonId ||
            x.nurseIds != y.nurseIds ||
            x.equipmentIds != y.equipmentIds ||
            x.start != y.start ||
            x.end != y.end
        ) {
            return false;
        }
    }

    return true;
}

bool sameSearch(
    const AnnealingRun& normal,
    const RobustAnnealingRun& robust
) {
    if (
        normal.trace.size() != robust.trace.size() ||
        !sameSchedule(
            normal.result.decoded.schedule,
            robust.result.decoded.schedule
        )
    ) {
        return false;
    }

    for (
        std::size_t i = 0;
        i < normal.trace.size();
        ++i
    ) {
        const auto& a =
            normal.trace[i];

        const auto& b =
            robust.trace[i];

        if (
            a.evaluation != b.evaluation ||
            a.temperature != b.temperature ||
            a.candidateObjective != b.candidateObjective ||
            a.currentObjective != b.currentObjective ||
            a.bestObjective != b.bestObjective ||
            a.accepted != b.accepted ||
            a.move != b.move
        ) {
            return false;
        }
    }

    return true;
}

} // anonymous namespace

int main() {
    try {
        const auto p =
            makeProblem();

        RobustAnnealingConfig config;

        config.search.maxEvaluations = 60;

        config.search.seed = 42;

        config.robust.scenarioCount = 16;

        config.robust.seed = 4242;

        config.robust.uncertainty = {
            0.3, 0.3, 0.3
        };

        const RobustSimulatedAnnealingScheduler
            solver(config);

        const auto run =
            solver.runWithTrace(p);

        ConstraintValidator validator;

        // ========================================
        // 1. 일정 유효성 및 탐색 예산
        // ========================================

        require(
            run.result.decoded.isComplete() &&
            validator.validate(
                p,
                run.result.decoded.schedule
            ).isValid(),
            "Robust SA returns a complete feasible schedule"
        );

        require(
            run.result.candidateEvaluations ==
                config.search.maxEvaluations &&
            run.trace.size() ==
                config.search.maxEvaluations,
            "Candidate evaluation budget enforced"
        );

        require(
            run.scenarioEvaluations ==
                config.search.maxEvaluations *
                config.robust.scenarioCount,
            "Scenario execution count tracked separately"
        );

        require(
            run.bestOrder.size() ==
                p.surgeries.size() &&
            sameSchedule(
                ScheduleDecoder{}.decode(
                    p,
                    run.bestOrder
                ).schedule,
                run.result.decoded.schedule
            ),
            "Best order reproduces returned schedule"
        );

        require(
            run.robustEvaluation.objectiveValue <=
                run.trace.front().bestObjective,
            "Best robust objective never worsens initial solution"
        );

        require(
            run.result.evaluation.objectiveValue ==
                run.robustEvaluation.nominal.objectiveValue,
            "Nominal and robust objectives kept distinct"
        );

        // ========================================
        // 2. 수렴 기록 검증
        // ========================================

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

            const auto expectedNominal =
                current.accepted
                    ? current.candidateNominalObjective
                    : previous.currentNominalObjective;

            const auto expectedBestNominal =
                current.currentObjective <
                    previous.bestObjective
                    ? current.currentNominalObjective
                    : previous.bestNominalObjective;

            consistent =
                consistent &&

                current.evaluation == i + 1 &&

                current.currentObjective ==
                    expectedCurrent &&

                current.currentNominalObjective ==
                    expectedNominal &&

                current.bestObjective ==
                    std::min(
                        previous.bestObjective,
                        current.currentObjective
                    ) &&

                current.bestNominalObjective ==
                    expectedBestNominal &&

                current.temperature <=
                    previous.temperature;
        }

        require(
            consistent &&
            run.trace.back().bestObjective ==
                run.robustEvaluation.objectiveValue &&
            run.trace.back().bestNominalObjective ==
                run.result.evaluation.objectiveValue,
            "Trace follows accepted candidates and best-so-far robust objective"
        );

        const RobustObjectiveEvaluator evaluator(
            p,
            config.robust
        );

        const auto checked =
            evaluator.evaluate(
                run.result.decoded.schedule
            );

        require(
            checked.objectiveValue ==
                run.robustEvaluation.objectiveValue &&
            checked.scenarioObjectives ==
                run.robustEvaluation.scenarioObjectives,
            "Returned schedule independently re-evaluates to reported robust score"
        );

        // ========================================
        // 3. 재현성 및 trace 독립성
        // ========================================

        const auto repeated =
            solver.runWithTrace(p);

        require(
            run.trace == repeated.trace &&
            run.bestOrder == repeated.bestOrder &&
            run.robustEvaluation.scenarioObjectives ==
                repeated.robustEvaluation.scenarioObjectives,
            "Same seeds reproduce full search trace"
        );

        const auto noTrace =
            solver.run(p);

        require(
            noTrace.trace.empty() &&
            noTrace.bestOrder == run.bestOrder &&
            noTrace.robustEvaluation.objectiveValue ==
                run.robustEvaluation.objectiveValue &&
            noTrace.scenarioEvaluations ==
                run.scenarioEvaluations,
            "Trace recording does not affect search"
        );

        // ========================================
        // 4. 기존 SA와 동일 탐색 공간 검증
        // ========================================

        const auto normal =
            SimulatedAnnealingScheduler(
                config.search
            ).runWithTrace(p);

        auto zeroUncertainty =
            config;

        zeroUncertainty.robust.uncertainty = {
            0.0, 0.0, 0.0
        };

        require(
            sameSearch(
                normal,
                RobustSimulatedAnnealingScheduler(
                    zeroUncertainty
                ).runWithTrace(p)
            ),
            "Zero uncertainty reproduces ordinary SA search exactly"
        );

        auto nominalOnly =
            config;

        nominalOnly.robust.robustnessWeight = 0.0;

        require(
            sameSearch(
                normal,
                RobustSimulatedAnnealingScheduler(
                    nominalOnly
                ).runWithTrace(p)
            ),
            "Zero robustness weight reproduces ordinary SA search"
        );

        // ========================================
        // 5. 탐색 예산 및 특수 상황
        // ========================================

        auto limited = config;

        limited.search.maxEvaluations = 1;

        const auto initial =
            RobustSimulatedAnnealingScheduler(
                limited
            ).runWithTrace(p);

        require(
            initial.result.candidateEvaluations == 1 &&
            initial.trace.size() == 1 &&
            initial.bestOrder ==
                std::vector<Id>{"C", "A", "B"} &&
            initial.robustEvaluation.objectiveValue ==
                run.trace.front().candidateObjective,
            "One-evaluation budget returns initial priority solution"
        );

        auto overloaded = p;

        overloaded.surgeries[0].releaseTime = 179;

        const auto partial =
            solver.run(overloaded);

        require(
            partial.result.evaluation.metrics.unassignedSurgeries == 1 &&
            validator.validate(
                overloaded,
                partial.result.decoded.schedule,
                false
            ).isValid(),
            "Valid partial schedule handled"
        );

        auto empty = p;

        empty.surgeries.clear();

        const auto none =
            solver.run(empty);

        require(
            none.result.decoded.isComplete() &&
            none.result.candidateEvaluations == 1 &&
            none.scenarioEvaluations ==
                config.robust.scenarioCount &&
            none.bestOrder.empty(),
            "Empty problem evaluated once"
        );

        auto single = p;

        single.surgeries.resize(1);

        const auto one =
            solver.run(single);

        require(
            one.result.decoded.isComplete() &&
            one.result.candidateEvaluations == 1 &&
            one.scenarioEvaluations ==
                config.robust.scenarioCount,
            "Single-surgery problem evaluated once"
        );

        // ========================================
        // 6. 설정 검증
        // ========================================

        auto bad = config;

        bad.search.maxEvaluations = 0;

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                );
            }),
            "Zero search budget rejected"
        );

        bad = config;

        bad.search.initialTemperature = 0;

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                );
            }),
            "Invalid initial temperature rejected"
        );

        bad = config;

        bad.search.coolingRate = 1.5;

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                );
            }),
            "Invalid cooling rate rejected"
        );

        bad = config;

        bad.robust.scenarioCount = 0;

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                );
            }),
            "Zero scenario count rejected"
        );

        bad.robust.scenarioCount =
            RobustObjectiveEvaluator::maxScenarios + 1;

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                );
            }),
            "Excessive scenario count rejected"
        );

        bad = config;

        bad.search.maxEvaluations =
            std::numeric_limits<std::size_t>::max();

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                );
            }),
            "Scenario evaluation count overflow rejected"
        );

        bad = config;

        bad.robust.tailWeight = 2.0;

        require(
            rejects([&] {
                (void)RobustSimulatedAnnealingScheduler(
                    bad
                ).run(p);
            }),
            "Invalid robust weights rejected at run initialization"
        );

        std::cout
            << "Initial robust objective: "
            << run.trace.front().bestObjective
            << '\n';

        std::cout
            << "Best robust objective: "
            << run.robustEvaluation.objectiveValue
            << '\n';

        std::cout
            << "[SUCCESS] Robust SA checks passed.\n";

        return 0;

    } catch (const std::exception& e) {
        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}