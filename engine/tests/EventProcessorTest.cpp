#include "oroptima/scheduler/EventProcessor.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"
#include "oroptima/scheduler/StabilityEvaluator.hpp"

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

template<class Exception, class F>
bool rejects(F action) {
    try {
        action();
    } catch (const Exception&) {
        return true;
    }

    return false;
}

ProblemInstance makeProblem() {
    ProblemInstance p;

    p.id = "EVENT-TEST";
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
        {"E1", EquipmentType::CArm, {0, 300}}
    };

    return p;
}

Schedule makeSchedule(const ProblemInstance& p) {
    return {
        p.id,
        {
            {"S1", "OR1", "D1", {"N1"}, {"E1"}, 0, 40},
            {"S2", "OR1", "D1", {"N1"}, {"E1"}, 50, 100},
            {"S3", "OR1", "D1", {"N1"}, {"E1"}, 110, 140},
            {"S4", "OR1", "D1", {"N1"}, {"E1"}, 170, 200}
        }
    };
}

const ScheduleEntry& find(
    const Schedule& s,
    const Id& id
) {
    for (const auto& entry : s.entries) {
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

} // anonymous namespace

int main() {
    try {
        EventProcessor processor;
        ConstraintValidator validator;

        const auto p = makeProblem();
        const auto schedule = makeSchedule(p);

        EmergencyArrivalEvent emergency{
            80,
            {"E1-NEW", "New emergency",
             Specialty::GeneralSurgery,
             Priority::Elective, 20, 0, 1, {},
             {EquipmentType::CArm}}
        };

        const auto arrival = processor.apply(
            p, schedule, emergency
        );

        require(arrival.problem.surgeries.size() == 5 &&
                p.surgeries.size() == 4,
                "Emergency added without changing original problem");

        const auto& added = arrival.problem.surgeries.back();

        require(added.priority == Priority::Emergency &&
                added.releaseTime == 80 &&
                arrival.currentTime == 80 &&
                arrival.affectedSurgeryId == "E1-NEW",
                "Emergency priority and arrival time normalized");

        require(arrival.seedSchedule.entries.size() == 4 &&
                arrival.displacedSurgeryIds.empty(),
                "Emergency arrival retains existing appointments");

        require(arrival.frozenEntries.size() == 2,
                "Completed and ongoing surgeries frozen");

        require(arrival.unassignedSurgeryIds ==
                    std::vector<Id>{"E1-NEW"},
                "New emergency remains pending");

        require(validator.validate(
                    arrival.problem, arrival.seedSchedule, false
                ).isValid(),
                "Emergency seed schedule is feasible");

        // 실제 수술 지연
        const SurgeryDelayEvent delay{80, "S2", 20};

        const auto delayed = processor.apply(
            p, schedule, delay
        );

        require(delayed.problem.surgeries[1].estimatedDuration == 70 &&
                p.surgeries[1].estimatedDuration == 50,
                "Duration extended without modifying original problem");

        require(find(delayed.seedSchedule, "S2").end == 120 &&
                find(delayed.previousSchedule, "S2").end == 100 &&
                find(schedule, "S2").end == 100,
                "Updated end and historical baseline separated");

        auto expected = find(schedule, "S2");
        expected.end = 120;

        require(sameEntry(
                    find(delayed.seedSchedule, "S2"), expected
                ),
                "Running surgery keeps start and all resources");

        require(sameEntry(
                    find(delayed.seedSchedule, "S1"),
                    find(schedule, "S1")
                ),
                "Completed surgery unchanged");

        require(delayed.displacedSurgeryIds ==
                    std::vector<Id>{"S3"} &&
                delayed.unassignedSurgeryIds ==
                    std::vector<Id>{"S3"},
                "Conflicting future surgery displaced");

        require(sameEntry(
                    find(delayed.seedSchedule, "S4"),
                    find(schedule, "S4")
                ),
                "Unaffected appointment retained");

        require(validator.validate(
                    delayed.problem, delayed.seedSchedule, false
                ).isValid(),
                "Delay seed schedule is feasible");

        const auto stability = StabilityEvaluator{}.evaluate(
            delayed.previousSchedule,
            delayed.seedSchedule,
            delayed.currentTime
        );

        require(stability.metrics.inProgressEndChanges == 1 &&
                stability.metrics.droppedSurgeries == 1,
                "Delay state can be evaluated against old baseline");

        // 직접 겹치지 않아도 청소시간 부족으로 충돌
        const auto cleanup = processor.apply(
            p, schedule, SurgeryDelayEvent{80, "S2", 5}
        );

        require(cleanup.displacedSurgeryIds ==
                    std::vector<Id>{"S3"},
                "Turnover conflict detected");

        // 충분한 간격이 있으면 미래 예약을 유지한다.
        auto relaxed = schedule;
        relaxed.entries[2].start = 130;
        relaxed.entries[2].end = 160;
        relaxed.entries[3].start = 180;
        relaxed.entries[3].end = 210;

        const auto retained = processor.apply(
            p, relaxed, delay
        );

        require(retained.displacedSurgeryIds.empty() &&
                retained.unassignedSurgeryIds.empty(),
                "No appointment removed when sufficient gap exists");

        // 이미 미배정된 수술도 유지
        auto partial = schedule;
        partial.entries.pop_back();

        const auto pending = processor.apply(
            p, partial, emergency
        );

        require(pending.unassignedSurgeryIds ==
                    std::vector<Id>{"S4", "E1-NEW"},
                "Previously unassigned surgery remains pending");

        // 준비된 결과에 이어 다음 이벤트 적용 가능
        const auto next = processor.apply(
            arrival.problem,
            arrival.seedSchedule,
            delay
        );

        require(next.unassignedSurgeryIds ==
                    std::vector<Id>{"S3", "E1-NEW"},
                "Consecutive event states preserve pending surgeries");

        auto duplicate = emergency;
        duplicate.surgery.id = "S1";

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(p, schedule, duplicate);
        }), "Duplicate surgery ID rejected");

        auto invalidArrival = emergency;
        invalidArrival.surgery.estimatedDuration = 0;

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(p, schedule, invalidArrival);
        }), "Invalid emergency duration rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{-1, "S2", 20}
            );
        }), "Negative event time rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{301, "S2", 20}
            );
        }), "Event after horizon rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{80, "S2", 0}
            );
        }), "Zero delay rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{80, "S1", 20}
            );
        }), "Completed surgery cannot be delayed");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{80, "S3", 20}
            );
        }), "Future surgery cannot receive ongoing delay");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{100, "S2", 20}
            );
        }), "Delay at original completion time rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(
                p, schedule, SurgeryDelayEvent{50, "S2", 20}
            );
        }), "Surgery starting at event time is not frozen");

        require(rejects<std::domain_error>([&] {
            (void)processor.apply(
                p, schedule,
                SurgeryDelayEvent{
                    80, "S2", std::numeric_limits<Minute>::max()
                }
            );
        }), "Delay exceeding horizon rejected without integer overflow");

        auto limited = p;
        limited.surgeons[0].limits.maxContinuousMinutes = 60;

        require(rejects<std::domain_error>([&] {
            (void)processor.apply(limited, schedule, delay);
        }), "Infeasible frozen work limit reported");

        auto broken = schedule;
        broken.entries[2].start = 90;
        broken.entries[2].end = 120;

        require(rejects<std::invalid_argument>([&] {
            (void)processor.apply(p, broken, emergency);
        }), "Invalid input schedule rejected");

        std::cout << "[SUCCESS] Event processor checks passed.\n";
        return 0;

    } catch (const std::exception& e) {
        std::cerr << "[FAIL] " << e.what() << '\n';
        return 1;
    }
}