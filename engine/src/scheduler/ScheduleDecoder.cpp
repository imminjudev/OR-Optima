#include "oroptima/scheduler/ScheduleDecoder.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"
#include "oroptima/scheduler/ResourceCalendar.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace oroptima::scheduler {

using namespace model;

namespace {

using Calendars =
    std::unordered_map<Id, ResourceCalendar>;

using SurgeryIndex =
    std::unordered_map<Id, const Surgery*>;

struct State {

    Calendars rooms;
    Calendars surgeons;
    Calendars nurses;
    Calendars equipment;
};


// ========================================
// Resource validation
// ========================================

bool within(
    TimeWindow slot,
    TimeWindow availability
) {
    return slot.start >= availability.start &&
           slot.end <= availability.end;
}

bool containsTypes(
    const std::vector<EquipmentType>& available,
    const std::vector<EquipmentType>& required
) {
    auto a = available;
    auto b = required;

    std::sort(a.begin(), a.end());

    std::sort(b.begin(), b.end());

    return std::includes(
        a.begin(),
        a.end(),
        b.begin(),
        b.end()
    );
}

// 기존 예약을 포함해 의료진의 연속 근무 제한을 검사한다.
bool canWork(
    ResourceCalendar& calendar,
    TimeWindow slot,
    const WorkLimits& limits
) {
    if (!calendar.canReserve(slot)) {

        return false;
    }

    auto trial = calendar;

    return trial.reserve(slot) &&
           trial.respectsWorkLimits(limits);
}


// ========================================
// Input validation
// ========================================

SurgeryIndex checkInput(
    const ProblemInstance& p,
    const std::vector<Id>& order,
    const std::vector<ScheduleEntry>& frozenEntries,
    Minute notBefore,
    const RoomAssignments& fixedRooms
) {
    if (
        p.horizonMinutes <= 0 ||
        notBefore < 0 ||
        notBefore > p.horizonMinutes
    ) {
        throw std::invalid_argument(
            "Invalid rescheduling time"
        );
    }

    const auto checkWindow = [&](TimeWindow w) {

        if (
            w.start < 0 ||
            w.start >= w.end ||
            w.end > p.horizonMinutes
        ) {
            throw std::invalid_argument(
                "Invalid resource availability"
            );
        }
    };

    const auto checkRegular = [&](
        TimeWindow w,
        Minute end
    ) {

        checkWindow(w);

        if (end < w.start || end > w.end) {

            throw std::invalid_argument(
                "Invalid regular end"
            );
        }
    };

    std::unordered_set<Id> roomIds;

    // Operating rooms

    for (const auto& r : p.rooms) {

        checkRegular(
            r.availability,
            r.regularEnd
        );

        if (r.turnoverMinutes < 0) {

            throw std::invalid_argument(
                "Invalid turnover"
            );
        }

        roomIds.insert(r.id);
    }

    // Surgeons

    for (const auto& d : p.surgeons) {

        checkRegular(
            d.availability,
            d.regularEnd
        );
    }

    // Nurses

    for (const auto& n : p.nurses) {

        checkRegular(
            n.availability,
            n.regularEnd
        );
    }

    // Equipment

    for (const auto& e : p.equipment) {

        checkWindow(e.availability);
    }

    // Surgery index

    SurgeryIndex surgeries;

    for (const auto& s : p.surgeries) {

        if (
            s.estimatedDuration <= 0 ||
            s.releaseTime < 0 ||
            s.releaseTime > p.horizonMinutes ||
            s.requiredNurses < 0
        ) {
            throw std::invalid_argument(
                "Invalid surgery: " + s.id
            );
        }

        surgeries.emplace(s.id, &s);
    }

    // 고정된 일정의 제약조건 검증

    const auto checked =
        ConstraintValidator{}.validate(
            p,
            Schedule{p.id, frozenEntries},
            false
        );

    if (!checked.isValid()) {

        throw std::invalid_argument(
            "Invalid frozen schedule: " +
            checked.violations.front()
        );
    }

    // 고정 수술과 변경 가능 수술은 중복될 수 없다.

    std::unordered_set<Id> seen;

    std::unordered_set<Id> remainingIds;

    for (const auto& entry : frozenEntries) {

        seen.insert(entry.surgeryId);
    }

    for (const auto& id : order) {

        if (
            !surgeries.contains(id) ||
            !seen.insert(id).second
        ) {
            throw std::invalid_argument(
                "Unknown, duplicate or frozen surgery in order: " +
                id
            );
        }

        remainingIds.insert(id);
    }

    // 모든 수술이 고정 또는 재배정 대상에 포함되어야 한다.

    if (seen.size() != surgeries.size()) {

        throw std::invalid_argument(
            "Frozen entries and order must cover every surgery"
        );
    }

    // 수술실 지정은 재배정 대상에 대해서만 허용한다.

    for (const auto& [surgeryId, roomId] : fixedRooms) {

        if (
            !remainingIds.contains(surgeryId) ||
            !roomIds.contains(roomId)
        ) {
            throw std::invalid_argument(
                "Invalid fixed room assignment"
            );
        }
    }

    return surgeries;
}


// ========================================
// Resource reservation
// ========================================

void reserveEntry(
    State& state,
    const ScheduleEntry& entry,
    Minute turnover
) {
    const TimeWindow slot{
        entry.start,
        entry.end
    };

    const auto book = [&](
        ResourceCalendar& calendar,
        Minute gap = 0
    ) {

        if (!calendar.reserve(slot, gap)) {

            throw std::logic_error(
                "Reservation failed"
            );
        }
    };

    book(
        state.rooms[entry.roomId],
        turnover
    );

    book(state.surgeons[entry.surgeonId]);

    for (const auto& id : entry.nurseIds) {

        book(state.nurses[id]);
    }

    for (const auto& id : entry.equipmentIds) {

        book(state.equipment[id]);
    }
}


// ========================================
// Frozen reservations
// ========================================

void reserveFrozenEntries(
    const ProblemInstance& p,
    const std::vector<ScheduleEntry>& frozenEntries,
    State& state
) {
    std::unordered_map<Id, Minute> turnovers;

    for (const auto& room : p.rooms) {

        turnovers.emplace(
            room.id,
            room.turnoverMinutes
        );
    }

    for (const auto& entry : frozenEntries) {

        reserveEntry(
            state,
            entry,
            turnovers.at(entry.roomId)
        );
    }
}


// ========================================
// Earliest feasible scheduling
// ========================================

std::optional<ScheduleEntry> findEarliest(
    const ProblemInstance& p,
    const Surgery& s,
    const RoomAssignments& fixedRooms,
    State& state,
    Minute notBefore
) {
    if (
        s.estimatedDuration > p.horizonMinutes ||

        static_cast<std::size_t>(
            s.requiredNurses
        ) > p.nurses.size()
    ) {
        return std::nullopt;
    }

    const auto fixed = fixedRooms.find(s.id);

    std::vector<const OperatingRoom*> rooms;

    for (const auto& r : p.rooms) {

        if (
            fixed != fixedRooms.end() &&
            r.id != fixed->second
        ) {
            continue;
        }

        if (containsTypes(
            r.fixedEquipment,
            s.requiredFixedEquipment
        )) {
            rooms.push_back(&r);
        }
    }

    if (rooms.empty()) {

        return std::nullopt;
    }

    // 새 수술은 현재 시각 이전에 시작할 수 없다.

    const Minute first =
        std::max(
            s.releaseTime,
            notBefore
        );

    const Minute last =
        p.horizonMinutes - s.estimatedDuration;

    // 1분 단위로 배정 가능한 시간을 탐색한다.

    for (
        Minute start = first;
        start <= last;
        ++start
    ) {

        const TimeWindow slot{
            start,
            start + s.estimatedDuration
        };

        // =========================
        // 1. Operating room
        // =========================

        const OperatingRoom* room = nullptr;

        for (const auto* r : rooms) {

            if (
                within(slot, r->availability) &&

                state.rooms[r->id].canReserve(
                    slot,
                    r->turnoverMinutes
                )
            ) {
                room = r;

                break;
            }
        }

        if (!room) {

            continue;
        }

        // =========================
        // 2. Surgeon
        // =========================

        const Surgeon* surgeon = nullptr;

        for (const auto& d : p.surgeons) {

            if (
                d.specialty == s.specialty &&

                within(slot, d.availability) &&

                canWork(
                    state.surgeons[d.id],
                    slot,
                    d.limits
                )
            ) {
                surgeon = &d;

                break;
            }
        }

        if (!surgeon) {

            continue;
        }

        // =========================
        // 3. Nurses
        // =========================

        std::vector<Id> nurses;

        const auto needed =
            static_cast<std::size_t>(
                s.requiredNurses
            );

        for (const auto& n : p.nurses) {

            if (nurses.size() == needed) {

                break;
            }

            if (
                within(slot, n.availability) &&

                canWork(
                    state.nurses[n.id],
                    slot,
                    n.limits
                )
            ) {
                nurses.push_back(n.id);
            }
        }

        if (nurses.size() != needed) {

            continue;
        }

        // =========================
        // 4. Mobile equipment
        // =========================

        std::vector<Id> equipment;

        for (
            const auto type :
            s.requiredMobileEquipment
        ) {

            for (const auto& e : p.equipment) {

                if (
                    e.type == type &&

                    within(slot, e.availability) &&

                    std::find(
                        equipment.begin(),
                        equipment.end(),
                        e.id
                    ) == equipment.end() &&

                    state.equipment[e.id]
                        .canReserve(slot)
                ) {
                    equipment.push_back(e.id);

                    break;
                }
            }
        }

        if (
            equipment.size() !=
            s.requiredMobileEquipment.size()
        ) {
            continue;
        }

        // 모든 자원이 확보된 경우에만 예약한다.

        ScheduleEntry entry{
            s.id,
            room->id,
            surgeon->id,
            std::move(nurses),
            std::move(equipment),
            slot.start,
            slot.end
        };

        reserveEntry(
            state,
            entry,
            room->turnoverMinutes
        );

        return entry;
    }

    return std::nullopt;
}

} // anonymous namespace


// ========================================
// Static schedule decoding
// ========================================

DecodeResult ScheduleDecoder::decode(
    const ProblemInstance& problem,
    const std::vector<Id>& surgeryOrder,
    const RoomAssignments& fixedRooms
) const {
    return decodeRemaining(
        problem,
        surgeryOrder,
        {},
        0,
        fixedRooms
    );
}


// ========================================
// Dynamic schedule decoding
// ========================================

DecodeResult ScheduleDecoder::decodeRemaining(
    const ProblemInstance& problem,
    const std::vector<Id>& remainingOrder,
    const std::vector<ScheduleEntry>& frozenEntries,
    Minute notBefore,
    const RoomAssignments& fixedRooms
) const {
    const auto surgeries = checkInput(

        problem,

        remainingOrder,

        frozenEntries,

        notBefore,

        fixedRooms
    );

    State state;

    // 완료, 진행 중 또는 명시적으로 고정된 예약을 복원한다.

    reserveFrozenEntries(
        problem,
        frozenEntries,
        state
    );

    DecodeResult result;

    result.schedule.instanceId = problem.id;

    result.schedule.entries = frozenEntries;

    // 변경 가능한 수술만 재배정한다.

    for (const auto& id : remainingOrder) {

        auto entry = findEarliest(

            problem,

            *surgeries.at(id),

            fixedRooms,

            state,

            notBefore
        );

        if (entry) {

            result.schedule.entries.push_back(
                std::move(*entry)
            );

        } else {

            result.unassignedSurgeryIds.push_back(id);
        }
    }

    // 최종 일정 전체의 제약조건 검증

    const auto checked =
        ConstraintValidator{}.validate(

            problem,

            result.schedule,

            result.isComplete()
        );

    if (!checked.isValid()) {

        throw std::logic_error(

            "Decoder generated invalid schedule: " +

            checked.violations.front()
        );
    }

    return result;
}

} // namespace oroptima::scheduler