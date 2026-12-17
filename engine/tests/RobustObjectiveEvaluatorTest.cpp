#include "oroptima/scheduler/RobustObjectiveEvaluator.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;
using namespace oroptima::simulation;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message
        << '\n';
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

    p.id = "ROBUST-OBJECTIVE-TEST";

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
        {"OR1", {}, {0, 120}, 120, 10}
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
        {
            "E1",
            EquipmentType::CArm,
            {0, 300}
        }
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
        using Evaluator = RobustObjectiveEvaluator;

        const std::vector<long double> values{
            1, 2, 3, 4
        };

        // ========================================
        // 1. 경험적 CVaR 검증
        // ========================================

        require(
            near(
                Evaluator::upperTailMean(values, 0.5),
                3.5L
            ),
            "Upper-tail mean averages worst half"
        );

        require(
            near(
                Evaluator::upperTailMean(values, 0.375),
                11.0L / 3
            ),
            "Fractional boundary observation weighted correctly"
        );

        require(
            near(
                Evaluator::upperTailMean(values, 1.0),
                2.5L
            ),
            "Full tail equals arithmetic mean"
        );

        require(
            Evaluator::upperTailMean(values, 0.01) == 4 &&
            Evaluator::upperTailMean({9}, 0.1) == 9,
            "Very small tail and single observation use maximum"
        );

        require(
            rejects([&] {
                (void)Evaluator::upperTailMean(
                    {},
                    0.1
                );
            }),
            "Empty tail rejected"
        );

        require(
            rejects([&] {
                (void)Evaluator::upperTailMean(
                    values,
                    0.0
                );
            }),
            "Zero tail fraction rejected"
        );

        require(
            rejects([&] {
                (void)Evaluator::upperTailMean(
                    {
                        1,
                        std::numeric_limits<long double>::infinity()
                    },
                    0.5
                );
            }),
            "Non-finite tail observation rejected"
        );

        const auto p = makeProblem();

        const auto schedule = makeSchedule(p);

        // ========================================
        // 2. 확정적 시나리오
        // ========================================

        RobustObjectiveConfig config;

        config.scenarioCount = 20;

        config.uncertainty = {
            0.0, 0.0, 0.0
        };

        const Evaluator deterministic(
            p,
            config
        );

        const auto d =
            deterministic.evaluate(schedule);

        require(
            deterministic.scenarios().size() == 20 &&
            d.scenarioObjectives.size() == 20,
            "Fixed scenario bank has requested size"
        );

        require(
            d.objectiveValue ==
                d.nominal.objectiveValue &&
            d.scenarioObjective.mean ==
                d.nominal.objectiveValue &&
            d.tailMeanObjective ==
                d.nominal.objectiveValue,
            "Zero uncertainty reduces to nominal objective"
        );

        require(
            d.expectedCancelledSurgeries == 0 &&
            d.anyCancellationProbability == 0 &&
            d.anyUnassignedEmergencyProbability == 0,
            "Deterministic risk is zero for feasible full plan"
        );

        // ========================================
        // 3. 확률적 시나리오
        // ========================================

        config.scenarioCount = 200;

        config.seed = 42;

        config.uncertainty = {
            0.3, 0.3, 0.3
        };

        const Evaluator robust(
            p,
            config
        );

        const auto first =
            robust.evaluate(schedule);

        const auto again =
            robust.evaluate(schedule);

        require(
            first.scenarioObjectives ==
                again.scenarioObjectives &&
            first.objectiveValue ==
                again.objectiveValue,
            "Repeated candidate evaluation is deterministic"
        );

        const Evaluator sameSeed(
            p,
            config
        );

        require(
            robust.scenarios() ==
                sameSeed.scenarios(),
            "Same seed reproduces complete scenario bank"
        );

        auto different = config;

        ++different.seed;

        require(
            robust.scenarios() !=
                Evaluator(p, different).scenarios(),
            "Different seed generates different scenario bank"
        );

        require(
            first.tailMeanObjective >=
                first.scenarioObjective.mean &&
            first.tailMeanObjective <=
                first.scenarioObjective.maximum + 1e-9L,
            "Upper-tail objective lies between mean and maximum"
        );

        const auto expectedRiskAdjusted =
            (1.0L - config.tailWeight) *
                first.scenarioObjective.mean +
            config.tailWeight *
                first.tailMeanObjective;

        const auto expectedCombined =
            (1.0L - config.robustnessWeight) *
                first.nominal.objectiveValue +
            config.robustnessWeight *
                expectedRiskAdjusted;

        require(
            near(
                first.riskAdjustedObjective,
                expectedRiskAdjusted
            ) &&
            near(
                first.objectiveValue,
                expectedCombined
            ),
            "Robust weighted objective formula verified"
        );

        // ========================================
        // 4. 기존 Monte Carlo 결과와 비교
        // ========================================

        MonteCarloConfig mcConfig{
            config.scenarioCount,
            config.seed,
            config.uncertainty
        };

        const auto mc =
            MonteCarloSimulator{}.run(
                p,
                schedule,
                mcConfig
            );

        bool matching = true;

        for (
            std::size_t i = 0;
            i < mc.trials.size();
            ++i
        ) {
            matching =
                matching &&
                first.scenarioObjectives[i] ==
                    mc.trials[i].objective;
        }

        require(
            matching,
            "Scenario objectives match Monte Carlo results"
        );

        require(
            near(
                first.expectedCancelledSurgeries,
                mc.summary.cancelledSurgeries.mean
            ) &&
            near(
                first.expectedOvertimeMinutes,
                mc.summary.overtimeMinutes.mean
            ) &&
            near(
                first.anyCancellationProbability,
                mc.risk.anyCancellationProbability
            ) &&
            near(
                first.anyUnassignedEmergencyProbability,
                mc.risk.anyUnassignedEmergencyProbability
            ),
            "Risk diagnostics match Monte Carlo results"
        );

        // ========================================
        // 5. 목적함수 가중치 경계값
        // ========================================

        auto nominalConfig = config;

        nominalConfig.robustnessWeight = 0.0;

        const auto nominal =
            Evaluator(
                p,
                nominalConfig
            ).evaluate(schedule);

        require(
            nominal.objectiveValue ==
                nominal.nominal.objectiveValue,
            "Zero robustness weight restores nominal objective"
        );

        auto meanConfig = config;

        meanConfig.robustnessWeight = 1.0;

        meanConfig.tailWeight = 0.0;

        const auto mean =
            Evaluator(
                p,
                meanConfig
            ).evaluate(schedule);

        require(
            near(
                mean.objectiveValue,
                mean.scenarioObjective.mean
            ),
            "Full robustness and zero tail weight selects expected cost"
        );

        auto tailConfig = config;

        tailConfig.robustnessWeight = 1.0;

        tailConfig.tailWeight = 1.0;

        const auto tail =
            Evaluator(
                p,
                tailConfig
            ).evaluate(schedule);

        require(
            near(
                tail.objectiveValue,
                tail.tailMeanObjective
            ),
            "Full tail weight selects empirical CVaR"
        );

        require(
            mean.scenarioObjectives ==
                tail.scenarioObjectives &&
            first.scenarioObjectives ==
                tail.scenarioObjectives,
            "Weight changes do not affect sampled durations"
        );

        // ========================================
        // 6. 서로 다른 후보 일정 평가
        // ========================================

        auto alternative = schedule;

        alternative.entries = {
            {"S2", "OR1", "D1", {"N1"}, {"E1"}, 0, 30},
            {"S1", "OR1", "D1", {"N1"}, {"E1"}, 40, 80},
            {"S3", "OR1", "D1", {"N1"}, {"E1"}, 90, 120}
        };

        const auto bankBefore =
            robust.scenarios();

        const auto alternateResult =
            robust.evaluate(alternative);

        require(
            alternateResult.scenarioObjectives.size() ==
                bankBefore.size() &&
            robust.scenarios() == bankBefore &&
            robust.evaluate(schedule).scenarioObjectives ==
                first.scenarioObjectives,
            "Alternative candidate does not mutate common scenarios"
        );

        auto partial = schedule;

        partial.entries.pop_back();

        const auto partialResult =
            robust.evaluate(partial);

        require(
            partialResult.nominal.metrics.unassignedEmergency == 1 &&
            partialResult.anyUnassignedEmergencyProbability == 1,
            "Initially unassigned emergency appears in risk"
        );

        // ========================================
        // 7. 원본 데이터 변경의 영향 방지
        // ========================================

        auto original = p;

        const Evaluator owned(
            original,
            config
        );

        original.surgeries[0].estimatedDuration = 999;

        require(
            owned.evaluate(schedule).scenarioObjectives ==
                first.scenarioObjectives,
            "Evaluator owns immutable problem snapshot"
        );

        // ========================================
        // 8. 잘못된 입력 검증
        // ========================================

        auto invalid = config;

        invalid.scenarioCount = 0;

        require(
            rejects([&] {
                (void)Evaluator(p, invalid);
            }),
            "Zero scenarios rejected"
        );

        invalid.scenarioCount =
            Evaluator::maxScenarios + 1;

        require(
            rejects([&] {
                (void)Evaluator(p, invalid);
            }),
            "Excessive scenario count rejected"
        );

        invalid = config;

        invalid.robustnessWeight = -1;

        require(
            rejects([&] {
                (void)Evaluator(p, invalid);
            }),
            "Invalid robustness weight rejected"
        );

        invalid = config;

        invalid.tailWeight = 1.1;

        require(
            rejects([&] {
                (void)Evaluator(p, invalid);
            }),
            "Invalid tail weight rejected"
        );

        invalid = config;

        invalid.tailFraction =
            std::numeric_limits<double>::quiet_NaN();

        require(
            rejects([&] {
                (void)Evaluator(p, invalid);
            }),
            "Non-finite tail fraction rejected"
        );

        invalid = config;

        invalid.uncertainty.generalSurgeryCv = -0.2;

        require(
            rejects([&] {
                (void)Evaluator(p, invalid);
            }),
            "Invalid duration variation rejected"
        );

        auto badSchedule = schedule;

        badSchedule.entries[0].end = 39;

        require(
            rejects([&] {
                (void)robust.evaluate(badSchedule);
            }),
            "Invalid candidate schedule rejected"
        );

        std::cout
            << "[SUCCESS] Robust objective evaluator checks passed.\n";

        return 0;

    } catch (const std::exception& e) {
        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}