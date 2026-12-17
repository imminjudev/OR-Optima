#include "oroptima/scheduler/EventDrivenScheduler.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <iostream>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout << "[PASS] " << message << '\n';
}

template<class Exception, class F>
bool rejects(F action) {
    try {
        action();
    } catch (const Exception&) {
        return true;
    }

    return false;
}

EventDrivenState makeState() {
    EventDrivenState state;
    auto& p = state.problem;

    p.id = "EVENT-DRIVEN-TEST";
    p.horizonMinutes = 300;

    p.surgeries = {
        {"S1", "Completed", Specialty::GeneralSurgery,
         Priority::Elective, 40, 0, 1, {},
         {EquipmentType::CArm}},

        {"S2", "Running", Specialty::GeneralSurgery,
         Priority::Elective, 50, 0, 1, {},
         {EquipmentType::CArm}},

        {"S3", "Next", Specialty::GeneralSurgery,
         Priority::Elective, 30, 0, 1, {},
         {EquipmentType::CArm}},

        {"S4", "Later", Specialty::GeneralSurgery,
         Priority::Elective, 30, 0, 1, {},
         {EquipmentType::CArm}}
    };

    p.rooms = {
        {"OR1", {}, {0, 300}, 300, 10}
    };

    p.surgeons = {
        {"D1", Specialty::GeneralSurgery,
         {0, 300}, 300, {300, 10}}
    };

    p.nurses = {
        {"N1", {0, 300}, 300, {300, 10}}
    };

    p.equipment = {
        {"EQ1", EquipmentType::CArm, {0, 300}}
    };

    state.schedule = {
        p.id,
        {
            {"S1", "OR1", "D1", {"N1"}, {"EQ1"}, 0, 40},
            {"S2", "OR1", "D1", {"N1"}, {"EQ1"}, 50, 100},
            {"S3", "OR1", "D1", {"N1"}, {"EQ1"}, 110, 140},
            {"S4", "OR1", "D1", {"N1"}, {"EQ1"}, 170, 200}
        }
    };

    return state;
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

    throw std::runtime_error("Missing surgery: " + id);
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

EmergencyArrivalEvent makeEmergency(Minute at) {
    return {
        at,
        {"EM1", "Emergency", Specialty::GeneralSurgery,
         Priority::Emergency, 20, at, 1, {},
         {EquipmentType::CArm}}
    };
}

} // anonymous namespace

int main() {
    try {
        EventDrivenScheduler scheduler;
        ConstraintValidator validator;

        const auto original = makeState();

        RescheduleConfig config;
        config.budget = 50;
        config.seed = 42;
        config.stabilityWeight = 100.0L;

        // 진행 중 수술 20분 지연
        const SurgeryDelayEvent delay{80, "S2", 20};

        const auto delayed =
            scheduler.apply(original, delay, config);

        const auto next = delayed.nextState();
        const auto& revised = delayed.rescheduled;

        require(next.currentTime == 80,
                "Simulation clock advances to event time");

        require(next.problem.surgeries[1].estimatedDuration == 70,
                "Problem duration updated");

        require(delayed.application.displacedSurgeryIds ==
                    std::vector<Id>{"S3"},
                "Conflicting appointment detected before rescheduling");

        require(revised.decoded.isComplete(),
                "Displaced surgery assigned again");

        require(validator.validate(
                    next.problem, next.schedule
                ).isValid(),
                "Final delay schedule is feasible");

        auto expected = find(original.schedule, "S2");
        expected.end = 120;

        require(sameEntry(find(next.schedule, "S2"), expected),
                "Delayed running surgery keeps extended end");

        require(sameEntry(
                    find(next.schedule, "S1"),
                    find(original.schedule, "S1")
                ),
                "Completed surgery remains unchanged");

        require(find(next.schedule, "S3").start == 130,
                "Displaced surgery respects new end and turnover");

        require(sameEntry(
                    find(next.schedule, "S4"),
                    find(original.schedule, "S4")
                ),
                "Unaffected appointment preserved");

        const auto& metrics = revised.stability.metrics;

        require(metrics.inProgressEndChanges == 1,
                "Running extension measured against original schedule");

        require(metrics.changedSurgeries == 1 &&
                metrics.totalStartShiftMinutes == 20 &&
                metrics.newlyAssignedSurgeries == 0 &&
                metrics.droppedSurgeries == 0,
                "Restored appointment compared against original baseline");

        require(revised.stability.cost == 20.0L,
                "Stability cost measures actual start shift");

        require(revised.candidateEvaluations <= config.budget &&
                revised.trace.size() == revised.candidateEvaluations,
                "Reschedule budget and trace respected");

        require(original.currentTime == 0 &&
                original.problem.surgeries[1].estimatedDuration == 50 &&
                find(original.schedule, "S2").end == 100,
                "Original state is unchanged");

        // 응급 수술 연속 이벤트
        const auto emergency = makeEmergency(85);

        const auto arrived =
            scheduler.apply(next, emergency, config);

        const auto afterArrival = arrived.nextState();

        require(afterArrival.currentTime == 85 &&
                afterArrival.problem.surgeries.size() == 5,
                "Emergency event advances state and adds surgery");

        require(arrived.rescheduled.decoded.isComplete() &&
                arrived.rescheduled.operational.metrics.unassignedEmergency == 0,
                "Emergency assigned successfully");

        require(find(afterArrival.schedule, "EM1").start >= 85,
                "Emergency never starts before arrival");

        require(sameEntry(
                    find(afterArrival.schedule, "S2"),
                    find(next.schedule, "S2")
                ),
                "Previously extended surgery remains frozen");

        require(validator.validate(
                    afterArrival.problem, afterArrival.schedule
                ).isValid(),
                "Consecutive event schedule is feasible");

        require(arrived.rescheduled.stability.metrics.newlyAssignedSurgeries == 1,
                "Emergency counted as a new assignment");

        require(sameSchedule(
                    arrived.application.previousSchedule,
                    next.schedule
                ),
                "Second event uses preceding optimized schedule");

        // 동일 시각 이벤트는 입력 순서대로 처리
        const auto sameTime = scheduler.apply(
            next, makeEmergency(80), config
        );

        require(sameTime.nextState().currentTime == 80,
                "Same-time event allowed");

        // 탐색 예산 1: 초기 일정만 반환
        auto one = config;
        one.budget = 1;

        const auto limited = scheduler.apply(
            original, delay, one
        );

        require(limited.rescheduled.candidateEvaluations == 1 &&
                sameSchedule(
                    limited.rescheduled.decoded.schedule,
                    limited.application.seedSchedule
                ) &&
                limited.rescheduled.decoded.unassignedSurgeryIds ==
                    std::vector<Id>{"S3"},
                "Budget one returns feasible seed");

        require(limited.rescheduled.stability.metrics.droppedSurgeries == 1,
                "Pending surgery remains visible in stability evaluation");

        // 자원 부족으로 배정 불가능한 신규 수술
        auto impossible = makeEmergency(85);
        impossible.surgery.specialty = Specialty::CardiacSurgery;

        const auto partial = scheduler.apply(
            next, impossible, config
        );

        require(partial.rescheduled.operational.metrics.unassignedEmergency == 1 &&
                partial.rescheduled.decoded.unassignedSurgeryIds ==
                    std::vector<Id>{"EM1"},
                "Unassignable emergency remains pending");

        require(validator.validate(
                    partial.application.problem,
                    partial.rescheduled.decoded.schedule,
                    false
                ).isValid(),
                "Partial schedule remains feasible");

        // 재현성
        const auto repeated = scheduler.apply(
            original, delay, config
        );

        require(sameSchedule(
                    repeated.rescheduled.decoded.schedule,
                    revised.decoded.schedule
                ) &&
                repeated.rescheduled.combinedObjective ==
                    revised.combinedObjective,
                "Same seed and inputs reproduce result");

        // 기존 API와 새 API가 동일한 입력에서 호환되는지 확인
        DynamicRescheduler rescheduler;

        const auto legacy = rescheduler.reschedule(
            original.problem, original.schedule, 80, config
        );

        const auto explicitSeed = rescheduler.reschedule(
            original.problem, original.schedule,
            original.schedule, 80, config
        );

        require(sameSchedule(
                    legacy.decoded.schedule,
                    explicitSeed.decoded.schedule
                ) &&
                legacy.combinedObjective == explicitSeed.combinedObjective,
                "Original rescheduler API remains compatible");

        require(rejects<std::invalid_argument>([&] {
            (void)scheduler.apply(next, makeEmergency(79), config);
        }), "Out-of-order event rejected");

        auto badState = original;
        badState.currentTime = -1;

        require(rejects<std::invalid_argument>([&] {
            (void)scheduler.apply(badState, delay, config);
        }), "Invalid state clock rejected");

        auto badConfig = config;
        badConfig.budget = 0;

        require(rejects<std::invalid_argument>([&] {
            (void)scheduler.apply(original, delay, badConfig);
        }), "Invalid reschedule configuration rejected");

        auto alteredSeed = delayed.application.seedSchedule;
        alteredSeed.entries[0].start = 1;
        alteredSeed.entries[0].end = 41;

        require(rejects<std::invalid_argument>([&] {
            (void)rescheduler.reschedule(
                next.problem, original.schedule,
                alteredSeed, 80, config
            );
        }), "Seed cannot change completed surgery");

        require(rejects<std::domain_error>([&] {
            (void)scheduler.apply(
                original, SurgeryDelayEvent{80, "S2", 300}, config
            );
        }), "Unrepresentable frozen delay is reported");

        std::cout << "[SUCCESS] Event-driven scheduler checks passed.\n";
        return 0;

    } catch (const std::exception& e) {
        std::cerr << "[FAIL] " << e.what() << '\n';
        return 1;
    }
}