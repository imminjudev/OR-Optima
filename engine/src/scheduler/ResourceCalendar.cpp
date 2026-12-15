#include "oroptima/scheduler/ResourceCalendar.hpp"

#include <algorithm>
#include <cstdint>

namespace oroptima::scheduler {

using namespace model;

bool ResourceCalendar::canReserve(
    TimeWindow slot,
    Minute gap
) const {
    // 잘못된 시간 구간 검사
    if (
        slot.start < 0 ||
        slot.end <= slot.start ||
        gap < 0
    ) {
        return false;
    }

    // 기존 예약과 중복되는지 검사
    for (const auto& used : slots_) {
        if (
            slot.start < std::int64_t{used.end} + gap &&
            used.start < std::int64_t{slot.end} + gap
        ) {
            return false;
        }
    }

    return true;
}

bool ResourceCalendar::reserve(
    TimeWindow slot,
    Minute gap
) {
    if (!canReserve(slot, gap)) {
        return false;
    }

    // 이분탐색으로 삽입 위치 확인
    const auto position = std::lower_bound(
        slots_.begin(),
        slots_.end(),
        slot,
        [](const TimeWindow& a, const TimeWindow& b) {
            return a.start < b.start;
        }
    );

    // 시작시간 기준으로 정렬된 상태 유지
    slots_.insert(position, slot);

    return true;
}

bool ResourceCalendar::respectsWorkLimits(
    const WorkLimits& limits
) const {
    if (
        limits.maxContinuousMinutes <= 0 ||
        limits.minBreakMinutes <= 0
    ) {
        return false;
    }

    if (slots_.empty()) {
        return true;
    }

    Minute blockStart = slots_.front().start;
    Minute previousEnd = blockStart;

    for (const auto& slot : slots_) {

        // 충분한 휴식시간이 있으면 근무 구간 초기화
        if (
            slot.start - previousEnd >=
            limits.minBreakMinutes
        ) {
            blockStart = slot.start;
        }

        // 최대 연속 근무시간 검사
        if (
            slot.end - blockStart >
            limits.maxContinuousMinutes
        ) {
            return false;
        }

        previousEnd = slot.end;
    }

    return true;
}

} // namespace oroptima::scheduler