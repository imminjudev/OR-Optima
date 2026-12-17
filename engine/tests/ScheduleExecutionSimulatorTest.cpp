#include "oroptima/simulation/ScheduleExecutionSimulator.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::simulation;
using namespace oroptima::scheduler;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout << "[PASS] " << message << '\n';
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

    p.id = "EXECUTION-TEST";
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
            "D1", Specialty::GeneralSurgery,
            {0, 300}, 120, {300, 10}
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

DurationScenario makeScenario(
    const ProblemInstance& p,
    const std::vector<Minute>& durations
) {
    DurationScenario scenario;

    for (std::size_t i = 0; i < p.surgeries.size(); ++i) {
        scenario.push_back({
            p.surgeries[i].id,
            p.surgeries[i].estimatedDuration,
            durations.at(i)
        });
    }

    return scenario;
}

const ScheduleEntry& find(
    const Schedule& schedule,
    const Id& id
) {
    for (const auto& entry : schedule.entries) {
        if (entry.surgeryId == id) {
            return entry;
        }
    }

    throw std::runtime_error(
        "Missing surgery: " + id
    );
}

bool sameEntry(
    const ScheduleEntry& a,
    const ScheduleEntry& b
) {
    return a.surgeryId == b.surgeryId &&
           a.roomId == b.roomId &&
           a.surgeonId == b.surgeonId &&
           a.nurseIds == b.nurseIds &&
           a.equipmentIds == b.equipmentIds &&
           a.start == b.start &&
           a.end == b.end;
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

    for (std::size_t i = 0; i < a.entries.size(); ++i) {
        if (!sameEntry(a.entries[i], b.entries[i])) {
            return false;
        }
    }

    return true;
}

} // anonymous namespace

int main() {
    try {
        ScheduleExecutionSimulator simulator;
        ConstraintValidator validator;

        const auto p = makeProblem();
        const auto baseline = makeSchedule(p);

        // 1. 변동성이 없는 경우 기존 일정 그대로 실행
        DurationSampler sampler(
            42,
            {0.0, 0.0, 0.0}
        );

        const auto deterministic = simulator.simulate(
            p,
            baseline,
            sampler.sampleScenario(p)
        );

        require(
            sameSchedule(
                deterministic.actualSchedule,
                baseline
            ),
            "Zero uncertainty reproduces planned schedule"
        );

        require(
            deterministic.operational.objectiveValue ==
                ObjectiveEvaluator{}.evaluate(
                    p, baseline
                ).objectiveValue,
            "Deterministic execution preserves objective"
        );

        // 2. S1이 20분 길어지는 경우
        const auto increased = makeScenario(
            p,
            {60, 30, 30}
        );

        const auto delayed = simulator.simulate(
            p,
            baseline,
            increased
        );

        const auto& actual = delayed.actualSchedule;

        require(
            find(actual, "S1").end == 60,
            "Actual duration reflected"
        );

        require(
            find(actual, "S2").start == 70 &&
            find(actual, "S3").start == 110,
            "Delay propagates through room turnover"
        );

        require(
            delayed.metrics.plannedSurgeries == 3 &&
            delayed.metrics.executedSurgeries == 3 &&
            delayed.metrics.cancelledSurgeries == 0,
            "All planned surgeries executed"
        );

        require(
            delayed.metrics.plannedDurationOverruns == 1 &&
            delayed.metrics.delayedStarts == 2 &&
            delayed.metrics.delayedFinishes == 3,
            "Overrun and propagated delays distinguished"
        );

        require(
            delayed.metrics.totalStartDelayMinutes == 40 &&
            delayed.metrics.maxStartDelayMinutes == 20,
            "Start delays calculated"
        );

        require(
            delayed.metrics.totalFinishDelayMinutes == 60 &&
            delayed.metrics.maxFinishDelayMinutes == 20,
            "Finish delays calculated"
        );

        require(
            delayed.operational.metrics.totalOvertimeMinutes() == 60 &&
            delayed.operational.metrics.emergencyWaitingMinutes == 110,
            "Realized overtime and patient waiting evaluated"
        );

        require(
            validator.validate(
                delayed.realizedProblem,
                actual
            ).isValid(),
            "Realized schedule passes resource validation"
        );

        require(
            p.surgeries[0].estimatedDuration == 40 &&
            baseline.entries[0].end == 40 &&
            delayed.realizedProblem.surgeries[0].estimatedDuration == 60,
            "Original problem and schedule remain unchanged"
        );

        // 3. 이전 수술이 일찍 끝나도 예정 시작시간을 앞당기지 않는다.
        const auto shorter = simulator.simulate(
            p,
            baseline,
            makeScenario(p, {20, 30, 30})
        );

        require(
            find(shorter.actualSchedule, "S1").end == 20 &&
            find(shorter.actualSchedule, "S2").start == 50 &&
            find(shorter.actualSchedule, "S3").start == 90,
            "Early finish does not pull later appointments forward"
        );

        require(
            shorter.metrics.earlyFinishes == 1 &&
            shorter.metrics.delayedStarts == 0,
            "Early completion measured"
        );

        // 4. 서로 다른 수술실의 자원 공유 검사
        auto pair = p;

        pair.surgeries.resize(2);

        pair.rooms.push_back(
            {"OR2", {}, {0, 300}, 120, 10}
        );

        pair.surgeons.push_back({
            "D2", Specialty::GeneralSurgery,
            {0, 300}, 120, {300, 10}
        });

        pair.nurses.push_back({
            "N2", {0, 300}, 120, {300, 10}
        });

        pair.equipment.push_back({
            "E2", EquipmentType::CArm, {0, 300}
        });

        const Schedule parallel{
            pair.id,
            {
                {"S1", "OR1", "D1", {"N1"}, {"E1"}, 0, 40},
                {"S2", "OR2", "D2", {"N2"}, {"E2"}, 40, 70}
            }
        };

        const auto pairScenario = makeScenario(
            pair,
            {60, 30}
        );

        const auto independent = simulator.simulate(
            pair,
            parallel,
            pairScenario
        );

        require(
            find(independent.actualSchedule, "S2").start == 40,
            "Independent resources allow concurrent execution"
        );

        auto sharedDoctor = parallel;

        sharedDoctor.entries[1].surgeonId = "D1";

        require(
            find(
                simulator.simulate(
                    pair,
                    sharedDoctor,
                    pairScenario
                ).actualSchedule,
                "S2"
            ).start == 60,
            "Shared surgeon propagates delay between rooms"
        );

        auto sharedNurse = parallel;

        sharedNurse.entries[1].nurseIds = {"N1"};

        require(
            find(
                simulator.simulate(
                    pair,
                    sharedNurse,
                    pairScenario
                ).actualSchedule,
                "S2"
            ).start == 60,
            "Shared nurse propagates delay between rooms"
        );

        auto sharedEquipment = parallel;

        sharedEquipment.entries[1].equipmentIds = {"E1"};

        require(
            find(
                simulator.simulate(
                    pair,
                    sharedEquipment,
                    pairScenario
                ).actualSchedule,
                "S2"
            ).start == 60,
            "Shared mobile equipment propagates delay between rooms"
        );

        // 5. 연속 근무 제한으로 추가 휴식시간이 필요한 경우
        auto limited = p;

        limited.surgeries.resize(2);

        limited.surgeons[0].limits = {90, 20};

        auto limitedSchedule = baseline;

        limitedSchedule.entries.resize(2);

        const auto rested = simulator.simulate(
            limited,
            limitedSchedule,
            makeScenario(limited, {60, 40})
        );

        require(
            find(rested.actualSchedule, "S2").start == 80,
            "Required staff break shifts next surgery"
        );

        require(
            validator.validate(
                rested.realizedProblem,
                rested.actualSchedule
            ).isValid(),
            "Work limit remains satisfied"
        );

        // 6. 자원 가용시간이 부족한 경우
        auto constrained = p;

        constrained.rooms[0].availability.end = 120;

        const auto cancelled = simulator.simulate(
            constrained,
            baseline,
            increased
        );

        require(
            cancelled.cancelledSurgeryIds ==
                std::vector<Id>{"S3"} &&
            cancelled.metrics.cancelledSurgeries == 1,
            "Surgery cancelled when resources exceed availability"
        );

        require(
            cancelled.operational.metrics.unassignedEmergency == 1 &&
            cancelled.operational.metrics.unassignedSurgeries == 1,
            "Cancelled emergency included in unassigned metrics"
        );

        require(
            validator.validate(
                cancelled.realizedProblem,
                cancelled.actualSchedule,
                false
            ).isValid(),
            "Partial execution remains feasible"
        );

        // 7. 실제 수술시간이 의료진 최대 연속 근무시간을 초과하는 경우
        const auto tooLong = simulator.simulate(
            p,
            baseline,
            makeScenario(p, {310, 30, 30})
        );

        require(
            tooLong.cancelledSurgeryIds ==
                std::vector<Id>{"S1"} &&
            find(tooLong.actualSchedule, "S2").start == 50,
            "Impossible surgery cancelled without blocking later work"
        );

        // 8. 전체 계획 범위 초과
        const auto horizon = simulator.simulate(
            p,
            baseline,
            makeScenario(p, {40, 30, 230})
        );

        require(
            horizon.cancelledSurgeryIds ==
                std::vector<Id>{"S3"},
            "Planning horizon is a hard bound"
        );

        // 9. 기존 미배정과 실행 중 취소 건수 구분
        auto partialPlan = baseline;

        partialPlan.entries.pop_back();

        const auto partial = simulator.simulate(
            p,
            partialPlan,
            increased
        );

        require(
            partial.initiallyUnassignedSurgeryIds ==
                std::vector<Id>{"S3"} &&
            partial.metrics.initiallyUnassignedSurgeries == 1 &&
            partial.metrics.cancelledSurgeries == 0,
            "Initially unassigned surgery counted separately"
        );

        require(
            partial.operational.metrics.unassignedSurgeries == 1,
            "Operational metrics include initially unassigned cases"
        );

        const auto empty = simulator.simulate(
            p,
            Schedule{p.id, {}},
            increased
        );

        require(
            empty.actualSchedule.entries.empty() &&
            empty.metrics.initiallyUnassignedSurgeries == 3,
            "Empty plan executes no surgeries"
        );

        // 10. 초기 일정 순서가 달라도 동일한 재현 결과
        auto reversed = baseline;

        std::reverse(
            reversed.entries.begin(),
            reversed.entries.end()
        );

        require(
            sameSchedule(
                simulator.simulate(
                    p,
                    reversed,
                    increased
                ).actualSchedule,
                actual
            ),
            "Replay independent of input entry order"
        );

        // 11. 잘못된 입력 검증
        auto bad = increased;

        bad.pop_back();

        require(
            rejects([&] {
                (void)simulator.simulate(
                    p, baseline, bad
                );
            }),
            "Missing duration sample rejected"
        );

        bad = increased;
        bad[1].surgeryId = "S1";

        require(
            rejects([&] {
                (void)simulator.simulate(
                    p, baseline, bad
                );
            }),
            "Duplicate duration sample rejected"
        );

        bad = increased;
        bad[1].surgeryId = "UNKNOWN";

        require(
            rejects([&] {
                (void)simulator.simulate(
                    p, baseline, bad
                );
            }),
            "Unknown duration sample rejected"
        );

        bad = increased;
        bad[0].actualDuration = 0;

        require(
            rejects([&] {
                (void)simulator.simulate(
                    p, baseline, bad
                );
            }),
            "Nonpositive actual duration rejected"
        );

        bad = increased;
        bad[0].estimatedDuration = 31;

        require(
            rejects([&] {
                (void)simulator.simulate(
                    p, baseline, bad
                );
            }),
            "Scenario estimate mismatch rejected"
        );

        auto overlap = baseline;

        overlap.entries[1].start = 30;
        overlap.entries[1].end = 60;

        require(
            rejects([&] {
                (void)simulator.simulate(
                    p, overlap, increased
                );
            }),
            "Invalid initial plan rejected"
        );

        std::cout
            << "[SUCCESS] Schedule execution simulator checks passed.\n";

        return 0;

    } catch (const std::exception& e) {
        std::cerr
            << "[FAIL] " << e.what() << '\n';

        return 1;
    }
}