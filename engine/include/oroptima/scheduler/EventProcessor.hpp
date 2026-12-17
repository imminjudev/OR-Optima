#pragma once

#include "oroptima/model/DynamicEvent.hpp"
#include "oroptima/model/Schedule.hpp"

#include <vector>

namespace oroptima::scheduler {

struct EventApplicationResult {
    model::ProblemInstance problem;

    // 안정성 평가의 기준 일정
    model::Schedule previousSchedule;

    // 이벤트 반영 후 제약조건을 만족하는 초기 일정
    model::Schedule seedSchedule;

    // 완료 및 진행 중 수술
    std::vector<model::ScheduleEntry> frozenEntries;

    // 새롭게 충돌하여 기존 예약을 제거한 수술
    std::vector<model::Id> displacedSurgeryIds;

    // 신규, 기존 미배정, 충돌로 제거된 수술 전체
    std::vector<model::Id> unassignedSurgeryIds;

    model::Minute currentTime{};
    model::Id affectedSurgeryId;
};

class EventProcessor {
public:
    [[nodiscard]]
    EventApplicationResult apply(
        const model::ProblemInstance& problem,
        const model::Schedule& schedule,
        const model::DynamicEvent& event
    ) const;
};

} // namespace oroptima::scheduler