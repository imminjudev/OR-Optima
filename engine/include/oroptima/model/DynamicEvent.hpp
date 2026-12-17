#pragma once

#include "oroptima/model/ProblemInstance.hpp"

#include <variant>

namespace oroptima::model {

// 응급 환자 도착 이벤트
struct EmergencyArrivalEvent {
    Minute occurredAt{};
    Surgery surgery;
};

// 진행 중 수술의 종료 예정 시간 연장
struct SurgeryDelayEvent {
    Minute occurredAt{};
    Id surgeryId;
    Minute additionalMinutes{};
};

using DynamicEvent = std::variant<
    EmergencyArrivalEvent,
    SurgeryDelayEvent
>;

} // namespace oroptima::model