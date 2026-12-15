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

// 의료 자원별 예약 상태
struct State {
    Calendars rooms;
    Calendars surgeons;
    Calendars nurses;
    Calendars equipment;
};

// 가용시간 검사
bool within(
    TimeWindow slot,
    TimeWindow availability
) {
    return
        slot.start >= availability.start &&
        slot.end <= availability.end;
}

// 필요한 장비 종류 및 수량 검사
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

// 의료진 근무 가능 여부 검사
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

// 입력 데이터 검증
SurgeryIndex checkInput(
    const ProblemInstance& p,
    const std::vector<Id>& order,
    const RoomAssignments& fixedRooms
) {
    ConstraintValidator validator;

    const auto checked = validator.validate(
        p,
        Schedule{p.id, {}},
        false
    );

    if (!checked.isValid()) {
        throw std::invalid_argument(
            checked.violations.front()
        );
    }

    // 자원 가용시간 검사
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

    // 정규 근무 종료시간 검사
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

    // 수술실 정보 검사
    std::unordered_set<Id> roomIds;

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

    // 의료진 가용시간 검사
    for (const auto& d : p.surgeons) {
        checkRegular(
            d.availability,
            d.regularEnd
        );
    }

    for (const auto& n : p.nurses) {
        checkRegular(
            n.availability,
            n.regularEnd
        );
    }

    // 의료 장비 가용시간 검사
    for (const auto& e : p.equipment) {
        checkWindow(e.availability);
    }

    // 수술 인덱스 생성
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

    // 모든 수술이 순열에 포함되어 있는지 검사
    if (order.size() != surgeries.size()) {
        throw std::invalid_argument(
            "Order must contain every surgery"
        );
    }

    // 수술 순열 중복 검사
    std::unordered_set<Id> seen;

    for (const auto& id : order) {
        if (
            !surgeries.contains(id) ||
            !seen.insert(id).second
        ) {
            throw std::invalid_argument(
                "Unknown or duplicate surgery: " + id
            );
        }
    }

    // 지정 수술실 검사
    for (const auto& [surgeryId, roomId] : fixedRooms) {
        if (
            !surgeries.contains(surgeryId) ||
            !roomIds.contains(roomId)
        ) {
            throw std::invalid_argument(
                "Invalid fixed room assignment"
            );
        }
    }

    return surgeries;
}

// 가장 이른 배정 가능 시간 탐색
std::optional<ScheduleEntry> findEarliest(
    const ProblemInstance& p,
    const Surgery& s,
    const RoomAssignments& fixedRooms,
    State& state
) {
    // 기본적인 배정 가능성 검사
    if (
        s.estimatedDuration > p.horizonMinutes ||
        static_cast<std::size_t>(s.requiredNurses) >
            p.nurses.size()
    ) {
        return std::nullopt;
    }

    const auto fixed = fixedRooms.find(s.id);

    // 수술에 적합한 수술실 목록 생성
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

    // 가능한 마지막 수술 시작시간
    const Minute last =
        p.horizonMinutes - s.estimatedDuration;

    // 1분 단위 시작시간 탐색
    for (
        Minute start = s.releaseTime;
        start <= last;
        ++start
    ) {
        const TimeWindow slot{
            start,
            start + s.estimatedDuration
        };

        // =========================
        // 수술실 탐색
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
        // 담당 의사 탐색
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
        // 간호사 탐색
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
        // 이동형 의료 장비 탐색
        // =========================

        std::vector<Id> equipment;

        for (const auto type : s.requiredMobileEquipment) {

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

        // =========================
        // 실제 자원 예약
        // =========================

        // 모든 자원을 확보한 경우에만 예약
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
            state.rooms[room->id],
            room->turnoverMinutes
        );

        book(state.surgeons[surgeon->id]);

        for (const auto& id : nurses) {
            book(state.nurses[id]);
        }

        for (const auto& id : equipment) {
            book(state.equipment[id]);
        }

        // 일정 배정 결과 반환
        return ScheduleEntry{
            s.id,
            room->id,
            surgeon->id,
            std::move(nurses),
            std::move(equipment),
            slot.start,
            slot.end
        };
    }

    // 배정 가능한 시간이 없는 경우
    return std::nullopt;
}

} // anonymous namespace

// 전체 수술 순열 디코딩
DecodeResult ScheduleDecoder::decode(
    const ProblemInstance& problem,
    const std::vector<Id>& surgeryOrder,
    const RoomAssignments& fixedRooms
) const {
    // 입력 데이터 검증
    const auto surgeries = checkInput(
        problem,
        surgeryOrder,
        fixedRooms
    );

    // 의료 자원 상태 초기화
    State state;

    DecodeResult result;

    result.schedule.instanceId = problem.id;

    // 수술 순열을 순서대로 처리
    for (const auto& id : surgeryOrder) {

        auto entry = findEarliest(
            problem,
            *surgeries.at(id),
            fixedRooms,
            state
        );

        if (entry) {
            result.schedule.entries.push_back(
                std::move(*entry)
            );
        }
        else {
            result.unassignedSurgeryIds.push_back(id);
        }
    }

    // 생성된 일정의 제약조건 검증
    ConstraintValidator validator;

    const auto checked = validator.validate(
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