#include "oroptima/scheduler/DynamicRescheduler.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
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

    p.id = "DYNAMIC-TEST";
    p.horizonMinutes = 300;

    p.surgeries = {
        {"S1", "Completed", Specialty::GeneralSurgery,
         Priority::Elective, 40, 0, 1, {},
         {EquipmentType::CArm}},

        {"S2", "Running", Specialty::GeneralSurgery,
         Priority::Elective, 50, 0, 1, {},
         {EquipmentType::CArm}},

        {"S3", "Future", Specialty::GeneralSurgery,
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
        {"E1", EquipmentType::CArm, {0, 300}}
    };

    return p;
}

Schedule makeBaseline(const ProblemInstance& p) {
    return {
        p.id,
        {
            {"S1", "OR1", "D1", {"N1"}, {"E1"}, 0, 40},
            {"S2", "OR1", "D1", {"N1"}, {"E1"}, 50, 100},
            {"S3", "OR1", "D1", {"N1"}, {"E1"}, 160, 190}
        }
    };
}

const ScheduleEntry& find(
    const Schedule& schedule,
    const Id& id
) {
    for (const auto& e : schedule.entries) {
        if (e.surgeryId == id) {
            return e;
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

bool sameSchedule(const Schedule& a, const Schedule& b) {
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
        DynamicRescheduler rescheduler;
        ConstraintValidator validator;

        const auto p = makeProblem();
        const auto baseline = makeBaseline(p);

        RescheduleConfig low;
        low.budget = 40;
        low.stabilityWeight = 0.0L;

        const auto result =
            rescheduler.reschedule(p, baseline, 90, low);

        const auto& schedule = result.decoded.schedule;

        require(result.decoded.isComplete(),
                "All surgeries remain assigned");

        require(validator.validate(p, schedule).isValid(),
                "Revised schedule is feasible");

        require(result.frozenSurgeries == 2 &&
                result.mutableSurgeries == 1,
                "Completed and running surgeries classified");

        require(sameEntry(find(schedule, "S1"), baseline.entries[0]),
                "Completed surgery unchanged");

        require(sameEntry(find(schedule, "S2"), baseline.entries[1]),
                "Running surgery unchanged");

        require(find(schedule, "S3").start == 110,
                "Future surgery respects frozen room turnover");

        require(result.combinedObjective <
                    ObjectiveEvaluator{}.evaluate(p, baseline).objectiveValue,
                "Operational improvement found");

        require(result.stability.metrics.totalStartShiftMinutes == 50,
                "Start shift measured correctly");

        require(result.candidateEvaluations <= low.budget &&
                result.trace.size() == result.candidateEvaluations,
                "Evaluation budget and trace are consistent");

        require(result.trace.back().bestObjective ==
                    result.combinedObjective,
                "Trace matches final objective");

        auto high = low;
        high.stabilityWeight = 100.0L;

        const auto stable =
            rescheduler.reschedule(p, baseline, 90, high);

        require(sameSchedule(stable.decoded.schedule, baseline),
                "High stability weight retains baseline");

        require(stable.stability.cost == 0.0L,
                "Unchanged schedule has zero stability cost");

        // 다른 수술실을 활용해 청소시간 대기를 줄인다.
        auto twoRooms = p;
        twoRooms.rooms.push_back(
            {"OR2", {}, {0, 300}, 300, 10}
        );

        const auto moved = rescheduler.reschedule(
            twoRooms, baseline, 90, low
        );

        require(find(moved.decoded.schedule, "S3").roomId == "OR2" &&
                find(moved.decoded.schedule, "S3").start == 100,
                "Room reassignment can reduce waiting");

        require(moved.stability.metrics.roomChanges == 1 &&
                validator.validate(
                    twoRooms, moved.decoded.schedule
                ).isValid(),
                "Room change counted and resource conflicts avoided");

        // 신규 응급 수술을 기존 일정의 빈 시간에 삽입한다.
        auto arrival = p;

        arrival.surgeries.push_back({
            "E", "Emergency", Specialty::GeneralSurgery,
            Priority::Emergency, 30, 90, 1, {},
            {EquipmentType::CArm}
        });

        const auto inserted =
            rescheduler.reschedule(arrival, baseline, 90, high);

        require(inserted.decoded.isComplete(),
                "New emergency is assigned");

        require(find(inserted.decoded.schedule, "E").start == 110,
                "Emergency respects running surgery and turnover");

        require(inserted.stability.metrics.newlyAssignedSurgeries == 1 &&
                inserted.stability.metrics.changedSurgeries == 0,
                "Emergency inserted without changing existing appointments");

        require(validator.validate(
                    arrival, inserted.decoded.schedule
                ).isValid(),
                "Emergency insertion remains feasible");

        // 수용량 부족 시 높은 안정성 가중치보다 응급 배정을 우선한다.
        auto tight = p;
        tight.surgeries = {p.surgeries[2], arrival.surgeries.back()};
        tight.horizonMinutes = 120;
        tight.surgeries[0].estimatedDuration = 60;
        tight.surgeries[1].estimatedDuration = 60;
        tight.surgeries[1].releaseTime = 60;

        tight.rooms[0].availability.end = 120;
        tight.rooms[0].regularEnd = 120;
        tight.surgeons[0].availability.end = 120;
        tight.surgeons[0].regularEnd = 120;
        tight.nurses[0].availability.end = 120;
        tight.nurses[0].regularEnd = 120;
        tight.equipment[0].availability.end = 120;

        const Schedule occupied{
            tight.id,
            {{"S3", "OR1", "D1", {"N1"}, {"E1"}, 60, 120}}
        };

        const auto prioritized =
            rescheduler.reschedule(tight, occupied, 60, high);

        require(prioritized.operational.metrics.unassignedEmergency == 0 &&
                prioritized.operational.metrics.unassignedSurgeries == 1 &&
                prioritized.decoded.unassignedSurgeryIds ==
                    std::vector<Id>{"S3"},
                "Emergency coverage takes precedence over stability");

        require(find(prioritized.decoded.schedule, "E").start == 60,
                "Surgery at current time is still mutable");

        require(validator.validate(
                    tight, prioritized.decoded.schedule, false
                ).isValid(),
                "Partial result remains feasible");

        // 탐색 한도 및 재현성
        auto one = low;
        one.budget = 1;

        const auto limited =
            rescheduler.reschedule(p, baseline, 90, one);

        require(limited.candidateEvaluations == 1 &&
                sameSchedule(limited.decoded.schedule, baseline),
                "Budget one evaluates only the baseline");

        const auto done =
            rescheduler.reschedule(p, baseline, 190, low);

        require(done.frozenSurgeries == 3 &&
                done.mutableSurgeries == 0 &&
                done.candidateEvaluations == 1 &&
                sameSchedule(done.decoded.schedule, baseline),
                "All completed surgeries stay frozen");

        auto repeatConfig = low;
        repeatConfig.seed = 123;

        const auto a = rescheduler.reschedule(
            arrival, baseline, 90, repeatConfig
        );

        const auto b = rescheduler.reschedule(
            arrival, baseline, 90, repeatConfig
        );

        require(sameSchedule(a.decoded.schedule, b.decoded.schedule) &&
                a.combinedObjective == b.combinedObjective &&
                a.candidateEvaluations == b.candidateEvaluations,
                "Same seed produces same result");

        // 잘못된 입력
        require(rejects([&] {
            (void)rescheduler.reschedule(p, baseline, -1);
        }), "Negative current time rejected");

        require(rejects([&] {
            (void)rescheduler.reschedule(p, baseline, 301);
        }), "Current time outside horizon rejected");

        auto invalid = low;
        invalid.budget = 0;

        require(rejects([&] {
            (void)rescheduler.reschedule(p, baseline, 90, invalid);
        }), "Zero budget rejected");

        invalid = low;
        invalid.stabilityWeight =
            std::numeric_limits<long double>::infinity();

        require(rejects([&] {
            (void)rescheduler.reschedule(p, baseline, 90, invalid);
        }), "Nonfinite stability weight rejected");

        auto broken = baseline;
        broken.entries[1].start = 30;
        broken.entries[1].end = 80;

        require(rejects([&] {
            (void)rescheduler.reschedule(p, broken, 90);
        }), "Invalid baseline rejected");

        std::cout << "[SUCCESS] Dynamic rescheduler checks passed.\n";
        return 0;

    } catch (const std::exception& e) {
        std::cerr << "[FAIL] " << e.what() << '\n';
        return 1;
    }
}