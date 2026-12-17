#pragma once

#include "oroptima/scheduler/EventProcessor.hpp"
#include "oroptima/scheduler/DynamicRescheduler.hpp"

namespace oroptima::scheduler {

// 현재 시뮬레이션 상태
struct EventDrivenState {
    model::ProblemInstance problem;
    model::Schedule schedule;
    model::Minute currentTime{};
};

// 단일 이벤트 처리 및 재스케줄링 결과
struct EventDrivenResult {
    EventApplicationResult application;
    RescheduleResult rescheduled;

    [[nodiscard]]
    EventDrivenState nextState() const {
        return {
            application.problem,
            rescheduled.decoded.schedule,
            application.currentTime
        };
    }
};

class EventDrivenScheduler {
public:
    [[nodiscard]]
    EventDrivenResult apply(
        const EventDrivenState& state,
        const model::DynamicEvent& event,
        const RescheduleConfig& config = {}
    ) const;
};

} // namespace oroptima::scheduler