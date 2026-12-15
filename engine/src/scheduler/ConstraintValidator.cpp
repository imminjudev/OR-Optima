#include "oroptima/scheduler/ConstraintValidator.hpp"
#include "oroptima/scheduler/ResourceCalendar.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace oroptima::scheduler {

using namespace model;

namespace {

// ID 기반 자원 탐색 자료구조
template<class T>
using Index = std::unordered_map<Id, const T*>;

using Calendars =
    std::unordered_map<Id, ResourceCalendar>;

// 자원 인덱스 생성
template<class T>
Index<T> makeIndex(
    const std::vector<T>& items,
    ValidationResult& result,
    const std::string& kind
) {
    Index<T> index;

    for (const auto& item : items) {
        if (
            item.id.empty() ||
            !index.emplace(item.id, &item).second
        ) {
            result.violations.push_back(
                kind + ": invalid/duplicate ID " +
                item.id
            );
        }
    }

    return index;
}

// ID를 이용한 자원 탐색
template<class T>
const T* lookup(
    const Index<T>& index,
    const Id& id
) {
    const auto it = index.find(id);

    return it == index.end()
        ? nullptr
        : it->second;
}

// 필요한 장비 종류 및 수량을 충족하는지 검사
bool containsTypes(
    std::vector<EquipmentType> available,
    const std::vector<EquipmentType>& required
) {
    std::sort(
        available.begin(),
        available.end()
    );

    auto needs = required;

    std::sort(
        needs.begin(),
        needs.end()
    );

    return std::includes(
        available.begin(),
        available.end(),
        needs.begin(),
        needs.end()
    );
}

} // anonymous namespace

ValidationResult ConstraintValidator::validate(
    const ProblemInstance& problem,
    const Schedule& schedule,
    bool requireAll
) const {
    ValidationResult result;

    const auto fail =
        [&](const std::string& message) {
            result.violations.push_back(message);
        };

    // 문제 ID 검사
    if (schedule.instanceId != problem.id) {
        fail("Instance ID mismatch");
    }

    if (problem.horizonMinutes <= 0) {
        fail("Invalid horizon");
    }

    // 자원별 Hash Map 생성
    const auto surgeries =
        makeIndex(problem.surgeries, result, "Surgery");

    const auto rooms =
        makeIndex(problem.rooms, result, "Room");

    const auto surgeons =
        makeIndex(problem.surgeons, result, "Surgeon");

    const auto nurses =
        makeIndex(problem.nurses, result, "Nurse");

    const auto equipment =
        makeIndex(problem.equipment, result, "Equipment");

    // 자원별 사용시간 관리
    Calendars roomCalendars;
    Calendars surgeonCalendars;
    Calendars nurseCalendars;
    Calendars equipmentCalendars;

    std::unordered_set<Id> assigned;

    // 공통 자원 예약 검사 함수
    const auto book = [&](
        Calendars& calendars,
        const Id& id,
        TimeWindow availability,
        TimeWindow slot,
        Minute gap,
        const std::string& label
    ) {
        if (
            slot.start < availability.start ||
            slot.end > availability.end
        ) {
            fail(label + ": outside availability");
        }

        if (!calendars[id].reserve(slot, gap)) {
            fail(
                label +
                ": overlap or insufficient turnover"
            );
        }
    };

    // 전체 수술 일정 검사
    for (const auto& entry : schedule.entries) {

        const auto prefix =
            entry.surgeryId + ": ";

        const auto* surgery =
            lookup(surgeries, entry.surgeryId);

        // 수술 ID 검사
        if (!surgery) {
            fail(prefix + "unknown surgery");
            continue;
        }

        // 중복 수술 검사
        if (!assigned.insert(entry.surgeryId).second) {
            fail(prefix + "duplicate surgery");
        }

        // 시간 구간 검사
        if (
            entry.start < 0 ||
            entry.end <= entry.start ||
            entry.end > problem.horizonMinutes
        ) {
            fail(prefix + "invalid time interval");
            continue;
        }

        const TimeWindow slot{
            entry.start,
            entry.end
        };

        // 예상 수술시간 검사
        if (
            entry.duration() !=
            surgery->estimatedDuration
        ) {
            fail(prefix + "duration mismatch");
        }

        // 환자 도착시간 검사
        if (entry.start < surgery->releaseTime) {
            fail(prefix + "starts before release");
        }

        // =========================
        // 수술실 검사
        // =========================

        const auto* room =
            lookup(rooms, entry.roomId);

        if (!room) {
            fail(prefix + "unknown room");
        }
        else {
            if (!containsTypes(
                room->fixedEquipment,
                surgery->requiredFixedEquipment
            )) {
                fail(
                    prefix +
                    "missing fixed equipment"
                );
            }

            book(
                roomCalendars,
                room->id,
                room->availability,
                slot,
                room->turnoverMinutes,
                prefix + room->id
            );
        }

        // =========================
        // 의사 검사
        // =========================

        const auto* surgeon =
            lookup(surgeons, entry.surgeonId);

        if (!surgeon) {
            fail(prefix + "unknown surgeon");
        }
        else {
            if (
                surgeon->specialty !=
                surgery->specialty
            ) {
                fail(
                    prefix +
                    "wrong surgeon specialty"
                );
            }

            book(
                surgeonCalendars,
                surgeon->id,
                surgeon->availability,
                slot,
                0,
                prefix + surgeon->id
            );
        }

        // =========================
        // 간호사 검사
        // =========================

        std::unordered_set<Id> usedNurses;

        if (
            surgery->requiredNurses < 0 ||
            entry.nurseIds.size() <
                static_cast<std::size_t>(
                    surgery->requiredNurses
                )
        ) {
            fail(prefix + "insufficient nurses");
        }

        for (const auto& id : entry.nurseIds) {

            if (!usedNurses.insert(id).second) {
                fail(prefix + "duplicate nurse " + id);
                continue;
            }

            const auto* nurse =
                lookup(nurses, id);

            if (!nurse) {
                fail(prefix + "unknown nurse " + id);
            }
            else {
                book(
                    nurseCalendars,
                    id,
                    nurse->availability,
                    slot,
                    0,
                    prefix + id
                );
            }
        }

        // =========================
        // 이동형 의료 장비 검사
        // =========================

        std::unordered_set<Id> usedEquipment;

        std::vector<EquipmentType> assignedTypes;

        for (const auto& id : entry.equipmentIds) {

            if (!usedEquipment.insert(id).second) {
                fail(
                    prefix +
                    "duplicate equipment " + id
                );
                continue;
            }

            const auto* unit =
                lookup(equipment, id);

            if (!unit) {
                fail(
                    prefix +
                    "unknown equipment " + id
                );
            }
            else {
                assignedTypes.push_back(unit->type);

                book(
                    equipmentCalendars,
                    id,
                    unit->availability,
                    slot,
                    0,
                    prefix + id
                );
            }
        }

        if (!containsTypes(
            assignedTypes,
            surgery->requiredMobileEquipment
        )) {
            fail(prefix + "missing mobile equipment");
        }
    }

    // =========================
    // 의사 연속 근무시간 검사
    // =========================

    for (const auto& surgeon : problem.surgeons) {
        if (!surgeonCalendars[surgeon.id]
                .respectsWorkLimits(surgeon.limits)) {
            fail(
                surgeon.id +
                ": continuous work limit exceeded"
            );
        }
    }

    // =========================
    // 간호사 연속 근무시간 검사
    // =========================

    for (const auto& nurse : problem.nurses) {
        if (!nurseCalendars[nurse.id]
                .respectsWorkLimits(nurse.limits)) {
            fail(
                nurse.id +
                ": continuous work limit exceeded"
            );
        }
    }

    // =========================
    // 미배정 수술 검사
    // =========================

    if (requireAll) {
        for (const auto& surgery : problem.surgeries) {
            if (!assigned.contains(surgery.id)) {
                fail(
                    surgery.id +
                    ": unassigned surgery"
                );
            }
        }
    }

    return result;
}

} // namespace oroptima::scheduler