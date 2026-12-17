#include "oroptima/simulation/MonteCarloSimulator.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::simulation;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout << "[PASS] " << message << '\n';
}

bool near(long double a, long double b) {
    return std::abs(a - b) <=
        1e-10L * std::max(1.0L, std::abs(b));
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

    p.id = "MONTE-CARLO-TEST";
    p.horizonMinutes = 300;

    p.surgeries = {
        {
            "S1", "First", Specialty::GeneralSurgery,
            Priority::Elective, 40, 0, 1, {},
            {EquipmentType::CArm}
        },
        {
            "S2", "Second", Specialty::GeneralSurgery,
            Priority::Elective, 30, 0, 1, {},
            {EquipmentType::CArm}
        },
        {
            "S3", "Third", Specialty::GeneralSurgery,
            Priority::Emergency, 30, 0, 1, {},
            {EquipmentType::CArm}
        }
    };

    p.rooms = {
        {"OR1", {}, {0, 300}, 120, 10}
    };

    p.surgeons = {
        {
            "D1",
            Specialty::GeneralSurgery,
            {0, 300},
            120,
            {300, 10}
        }
    };

    p.nurses = {
        {"N1", {0, 300}, 120, {300, 10}}
    };

    p.equipment = {
        {"E1", EquipmentType::CArm, {0, 300}}
    };

    return p;
}

Schedule makeSchedule(const ProblemInstance& p) {
    return {
        p.id,
        {
            {"S1", "OR1", "D1", {"N1"}, {"E1"}, 0, 40},
            {"S2", "OR1", "D1", {"N1"}, {"E1"}, 50, 80},
            {"S3", "OR1", "D1", {"N1"}, {"E1"}, 90, 120}
        }
    };
}

} // anonymous namespace

int main() {
    try {
        MonteCarloSimulator simulator;

        // ========================================
        // 1. 통계 계산 검증
        // ========================================

        const auto stats = simulator.summarize(
            {5, 1, 4, 2, 3}
        );

        require(
            stats.count == 5 &&
            stats.mean == 3.0L,
            "Mean and sample count calculated"
        );

        require(
            stats.sampleStdDev &&
            near(
                *stats.sampleStdDev,
                std::sqrt(2.5L)
            ),
            "Sample standard deviation uses N-1"
        );

        require(
            stats.minimum == 1 &&
            stats.maximum == 5 &&
            stats.p50 == 3 &&
            stats.p95 == 5,
            "Min, max and nearest-rank percentiles calculated"
        );

        std::vector<long double> values;

        for (int i = 1; i <= 20; ++i) {
            values.push_back(i);
        }

        const auto quantiles =
            simulator.summarize(values);

        require(
            quantiles.p50 == 10 &&
            quantiles.p95 == 19,
            "Nearest-rank percentiles verified at exact ranks"
        );

        const auto singleStats =
            simulator.summarize({42});

        require(
            !singleStats.sampleStdDev &&
            singleStats.mean == 42 &&
            singleStats.p95 == 42,
            "Single observation has undefined sample deviation"
        );

        require(
            rejects([&] {
                (void)simulator.summarize({});
            }),
            "Empty distribution rejected"
        );

        require(
            rejects([&] {
                (void)simulator.summarize({
                    1,
                    std::numeric_limits<long double>::infinity()
                });
            }),
            "Non-finite observation rejected"
        );

        const auto p = makeProblem();

        const auto schedule = makeSchedule(p);

        // ========================================
        // 2. CV=0 확정적 시나리오 검증
        // ========================================

        MonteCarloConfig config{
            20,
            42,
            {0.0, 0.0, 0.0}
        };

        const auto deterministic =
            simulator.run(
                p,
                schedule,
                config
            );

        require(
            deterministic.trials.size() == 20,
            "Requested number of trials executed"
        );

        require(
            deterministic.summary.objective.mean ==
                deterministic.plannedEvaluation.objectiveValue &&
            deterministic.summary.objective.sampleStdDev == 0.0L,
            "Zero uncertainty preserves objective with zero variance"
        );

        require(
            deterministic.summary.totalStartDelayMinutes.maximum == 0 &&
            deterministic.summary.cancelledSurgeries.maximum == 0,
            "Zero uncertainty causes no delay or cancellation"
        );

        require(
            deterministic.risk.anyDelayProbability == 0 &&
            deterministic.risk.anyCancellationProbability == 0 &&
            deterministic.risk.anyOvertimeProbability == 0 &&
            deterministic.risk.allSurgeriesCompletedProbability == 1 &&
            deterministic.risk.cancelledSurgeryFraction == 0.0,
            "Deterministic risk probabilities calculated"
        );

        config.trials = 1;

        const auto single =
            simulator.run(
                p,
                schedule,
                config
            );

        require(
            single.trials.size() == 1 &&
            !single.summary.objective.sampleStdDev,
            "Single trial supported"
        );

        // ========================================
        // 3. 확률적 시나리오 검증
        // ========================================

        auto constrained = p;

        constrained.rooms[0].availability.end = 120;

        config = {
            300,
            42,
            {0.3, 0.3, 0.3}
        };

        const auto random =
            simulator.run(
                constrained,
                schedule,
                config
            );

        const auto repeated =
            simulator.run(
                constrained,
                schedule,
                config
            );

        require(
            random.trials == repeated.trials,
            "Same seed reproduces all trial metrics"
        );

        auto anotherConfig = config;

        ++anotherConfig.seed;

        require(
            random.trials !=
                simulator.run(
                    constrained,
                    schedule,
                    anotherConfig
                ).trials,
            "Different seed changes sampled scenarios"
        );

        std::size_t anyCancellation = 0;
        std::size_t anyDelay = 0;
        std::size_t totalCancelled = 0;
        std::size_t allCompleted = 0;

        long double totalObjective = 0;

        bool identities = true;

        for (
            std::size_t i = 0;
            i < random.trials.size();
            ++i
        ) {
            const auto& t = random.trials[i];

            identities =
                identities &&
                t.trial == i + 1 &&
                t.executedSurgeries + t.cancelledSurgeries == 3 &&
                t.unassignedSurgeries == t.cancelledSurgeries &&
                t.sampledTotalDurationMinutes > 0;

            anyCancellation +=
                t.cancelledSurgeries > 0;

            anyDelay +=
                t.delayedStarts > 0 ||
                t.delayedFinishes > 0;

            totalCancelled +=
                t.cancelledSurgeries;

            allCompleted +=
                t.unassignedSurgeries == 0;

            totalObjective +=
                t.objective;
        }

        const auto n = random.trials.size();

        require(
            identities,
            "Raw trial identities and numbering preserved"
        );

        require(
            anyCancellation > 0 &&
            anyCancellation < n,
            "Tight room availability exposes cancellation risk"
        );

        require(
            near(
                random.summary.objective.mean,
                totalObjective / n
            ),
            "Objective mean matches raw trials"
        );

        require(
            near(
                random.risk.anyCancellationProbability,
                static_cast<long double>(
                    anyCancellation
                ) / n
            ) &&
            near(
                random.risk.anyDelayProbability,
                static_cast<long double>(
                    anyDelay
                ) / n
            ) &&
            near(
                random.risk.allSurgeriesCompletedProbability,
                static_cast<long double>(
                    allCompleted
                ) / n
            ),
            "Event probabilities match raw trial counts"
        );

        require(
            random.risk.cancelledSurgeryFraction &&
            near(
                *random.risk.cancelledSurgeryFraction,
                static_cast<long double>(
                    totalCancelled
                ) / (n * 3)
            ),
            "Per-surgery cancellation fraction uses correct denominator"
        );

        require(
            random.summary.objective.minimum <=
                random.summary.objective.p95 &&
            random.summary.objective.p95 <=
                random.summary.objective.maximum,
            "P95 lies within observed range"
        );

        // ========================================
        // 4. Common Random Numbers 검증
        // ========================================

        auto partialPlan = schedule;

        partialPlan.entries.pop_back();

        const auto partial =
            simulator.run(
                constrained,
                partialPlan,
                config
            );

        DurationSampler sampler(
            config.seed,
            config.uncertainty
        );

        bool commonSamples = true;

        for (std::size_t i = 0; i < n; ++i) {
            const auto scenario =
                sampler.sampleScenario(constrained);

            std::int64_t sampledTotal = 0;

            for (const auto& sample : scenario) {
                sampledTotal +=
                    sample.actualDuration;
            }

            commonSamples =
                commonSamples &&
                random.trials[i].sampledTotalDurationMinutes ==
                    sampledTotal &&
                partial.trials[i].sampledTotalDurationMinutes ==
                    sampledTotal;
        }

        require(
            commonSamples,
            "Alternative plans use the same sampled duration sequence"
        );

        require(
            partial.risk.anyUnassignedEmergencyProbability == 1 &&
            partial.risk.allSurgeriesCompletedProbability == 0,
            "Initially unassigned emergency included in risk metrics"
        );

        auto reversed = schedule;

        std::reverse(
            reversed.entries.begin(),
            reversed.entries.end()
        );

        require(
            random.trials ==
                simulator.run(
                    constrained,
                    reversed,
                    config
                ).trials,
            "Plan entry order does not change trial results"
        );

        // ========================================
        // 5. 빈 일정 검증
        // ========================================

        const auto empty =
            simulator.run(
                p,
                Schedule{p.id, {}},
                config
            );

        require(
            empty.risk.anyCancellationProbability == 0 &&
            !empty.risk.cancelledSurgeryFraction &&
            empty.risk.allSurgeriesCompletedProbability == 0 &&
            empty.risk.allPlannedExecutedProbability == 1,
            "Empty plan distinguishes unassigned and cancelled"
        );

        require(
            p.surgeries[0].estimatedDuration == 40 &&
            schedule.entries[0].end == 40,
            "Original inputs remain unchanged"
        );

        // ========================================
        // 6. 잘못된 입력 검증
        // ========================================

        auto invalid = config;

        invalid.trials = 0;

        require(
            rejects([&] {
                (void)simulator.run(
                    p,
                    schedule,
                    invalid
                );
            }),
            "Zero trials rejected"
        );

        invalid.trials =
            MonteCarloSimulator::maxTrials + 1;

        require(
            rejects([&] {
                (void)simulator.run(
                    p,
                    schedule,
                    invalid
                );
            }),
            "Excessive trial count rejected"
        );

        invalid = config;

        invalid.uncertainty.generalSurgeryCv = -0.1;

        require(
            rejects([&] {
                (void)simulator.run(
                    p,
                    schedule,
                    invalid
                );
            }),
            "Invalid CV rejected"
        );

        auto badPlan = schedule;

        badPlan.entries[0].end = 39;

        require(
            rejects([&] {
                (void)simulator.run(
                    p,
                    badPlan,
                    config
                );
            }),
            "Invalid plan rejected before sampling"
        );

        std::cout
            << "[SUCCESS] Monte Carlo simulator checks passed.\n";

        return 0;

    } catch (const std::exception& e) {
        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}