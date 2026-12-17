#include "oroptima/scheduler/EventDrivenScheduler.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <stdexcept>

namespace oroptima::scheduler {

EventDrivenResult EventDrivenScheduler::apply(
    const EventDrivenState& state,
    const model::DynamicEvent& event,
    const RescheduleConfig& config
) const {
    const auto eventTime = std::visit(
        [](const auto& e) {
            return e.occurredAt;
        },
        event
    );

    // 현재 상태의 시간 검증
    if (
        state.currentTime < 0 ||
        state.currentTime > state.problem.horizonMinutes
    ) {
        throw std::invalid_argument(
            "Invalid simulation state time"
        );
    }

    // 동일 시각의 이벤트는 입력 순서대로 처리한다.
    if (eventTime < state.currentTime) {
        throw std::invalid_argument(
            "Event occurs before current simulation time"
        );
    }

    EventDrivenResult result;

    // 1. 이벤트 반영 및 초기 일정 복구
    result.application = EventProcessor{}.apply(
        state.problem,
        state.schedule,
        event
    );

    const auto& application = result.application;

    // 2. 기존 일정 대비 변경을 최소화하며 재탐색
    result.rescheduled = DynamicRescheduler{}.reschedule(
        application.problem,
        application.previousSchedule,
        application.seedSchedule,
        application.currentTime,
        config
    );

    // 3. 최종 일정의 제약조건 검증
    const auto checked = ConstraintValidator{}.validate(
        application.problem,
        result.rescheduled.decoded.schedule,
        result.rescheduled.decoded.isComplete()
    );

    if (!checked.isValid()) {
        throw std::logic_error(
            "Invalid event-driven schedule: " +
            checked.violations.front()
        );
    }

    return result;
}

} // namespace oroptima::scheduler