#include "oroptima/scheduler/EventProcessor.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"
#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace oroptima::scheduler {

using namespace model;

namespace {

bool knownSpecialty(Specialty value) {
    switch (value) {
        case Specialty::GeneralSurgery:
        case Specialty::Orthopedics:
        case Specialty::CardiacSurgery:
            return true;
    }

    return false;
}

bool knownEquipment(EquipmentType value) {
    switch (value) {
        case EquipmentType::CArm:
        case EquipmentType::Ultrasound:
        case EquipmentType::Laparoscope:
        case EquipmentType::HeartLungMachine:
            return true;
    }

    return false;
}

void addEmergency(
    EventApplicationResult& result,
    const EmergencyArrivalEvent& event
) {
    auto surgery = event.surgery;

    if (
        surgery.id.empty() ||
        surgery.estimatedDuration <= 0 ||
        surgery.requiredNurses < 0 ||
        !knownSpecialty(surgery.specialty)
    ) {
        throw std::invalid_argument(
            "Invalid emergency surgery"
        );
    }

    if (
        !std::all_of(
            surgery.requiredFixedEquipment.begin(),
            surgery.requiredFixedEquipment.end(),
            knownEquipment
        ) ||
        !std::all_of(
            surgery.requiredMobileEquipment.begin(),
            surgery.requiredMobileEquipment.end(),
            knownEquipment
        )
    ) {
        throw std::invalid_argument(
            "Invalid emergency equipment type"
        );
    }

    auto& surgeries = result.problem.surgeries;

    const auto duplicate = std::any_of(
        surgeries.begin(), surgeries.end(),
        [&](const Surgery& existing) {
            return existing.id == surgery.id;
        }
    );

    if (duplicate) {
        throw std::invalid_argument(
            "Duplicate emergency surgery ID: " + surgery.id
        );
    }

    // 이벤트 발생 시각을 실제 환자 도착 시각으로 사용
    surgery.priority = Priority::Emergency;
    surgery.releaseTime = event.occurredAt;

    result.affectedSurgeryId = surgery.id;

    surgeries.push_back(std::move(surgery));
}

void extendRunning(
    EventApplicationResult& result,
    const SurgeryDelayEvent& event
) {
    if (event.additionalMinutes <= 0) {
        throw std::invalid_argument(
            "Delay must be positive"
        );
    }

    auto& frozen = result.frozenEntries;

    const auto entry = std::find_if(
        frozen.begin(), frozen.end(),
        [&](const ScheduleEntry& e) {
            return e.surgeryId == event.surgeryId;
        }
    );

    // start < currentTime < end 인 수술만 지연 가능
    if (
        entry == frozen.end() ||
        entry->end <= event.occurredAt
    ) {
        throw std::invalid_argument(
            "Delay target must be an ongoing surgery"
        );
    }

    const auto newEnd =
        static_cast<std::int64_t>(entry->end) +
        event.additionalMinutes;

    // 시간 범위를 벗어나는 사건은 자동 수정하지 않는다.
    if (newEnd > result.problem.horizonMinutes) {
        throw std::domain_error(
            "Delay exceeds planning horizon"
        );
    }

    auto& surgeries = result.problem.surgeries;

    const auto surgery = std::find_if(
        surgeries.begin(), surgeries.end(),
        [&](const Surgery& s) {
            return s.id == event.surgeryId;
        }
    );

    if (surgery == surgeries.end()) {
        throw std::logic_error(
            "Frozen surgery missing from problem"
        );
    }

    entry->end = static_cast<Minute>(newEnd);
    surgery->estimatedDuration = entry->duration();

    result.affectedSurgeryId = event.surgeryId;
}

void collectUnassigned(EventApplicationResult& result) {
    std::unordered_set<Id> assigned;

    for (const auto& entry : result.seedSchedule.entries) {
        assigned.insert(entry.surgeryId);
    }

    for (const auto& surgery : result.problem.surgeries) {
        if (!assigned.contains(surgery.id)) {
            result.unassignedSurgeryIds.push_back(surgery.id);
        }
    }
}

} // anonymous namespace

EventApplicationResult EventProcessor::apply(
    const ProblemInstance& problem,
    const Schedule& schedule,
    const DynamicEvent& event
) const {
    const auto now = std::visit(
        [](const auto& e) {
            return e.occurredAt;
        },
        event
    );

    if (
        problem.id.empty() ||
        now < 0 ||
        now > problem.horizonMinutes
    ) {
        throw std::invalid_argument(
            "Invalid event time or problem ID"
        );
    }

    ObjectiveEvaluator objective;
    ConstraintValidator validator;

    // 기존 입력 자체가 유효한지 검증
    (void)objective.evaluate(problem, schedule);

    EventApplicationResult result;

    result.problem = problem;
    result.previousSchedule = schedule;
    result.currentTime = now;

    std::vector<ScheduleEntry> future;

    for (const auto& entry : schedule.entries) {
        if (entry.start < now) {
            result.frozenEntries.push_back(entry);
        } else {
            future.push_back(entry);
        }
    }

    if (const auto* arrival =
            std::get_if<EmergencyArrivalEvent>(&event)) {

        addEmergency(result, *arrival);

        // 응급 수술 추가 자체는 기존 예약을 무효화하지 않는다.
        result.seedSchedule = schedule;

    } else {
        const auto& delay =
            std::get<SurgeryDelayEvent>(event);

        extendRunning(result, delay);

        result.seedSchedule.instanceId = problem.id;
        result.seedSchedule.entries = result.frozenEntries;

        // 진행 중 수술의 실제 연장 결과 자체가
        // 기존 자원 제약을 위반하는 경우 자동 재배정 불가
        const auto frozenCheck = validator.validate(
            result.problem,
            result.seedSchedule,
            false
        );

        if (!frozenCheck.isValid()) {
            throw std::domain_error(
                "Frozen schedule infeasible after delay: " +
                frozenCheck.violations.front()
            );
        }

        // 기존 예정 수술을 시간순으로 복원한다.
        std::sort(
            future.begin(), future.end(),
            [](const ScheduleEntry& a, const ScheduleEntry& b) {
                return std::tie(a.start, a.surgeryId) <
                       std::tie(b.start, b.surgeryId);
            }
        );

        for (const auto& entry : future) {
            result.seedSchedule.entries.push_back(entry);

            const auto checked = validator.validate(
                result.problem,
                result.seedSchedule,
                false
            );

            if (!checked.isValid()) {
                result.seedSchedule.entries.pop_back();

                result.displacedSurgeryIds.push_back(
                    entry.surgeryId
                );
            }
        }
    }

    // 이벤트 반영 후 초기 일정 전체 검증
    (void)objective.evaluate(
        result.problem,
        result.seedSchedule
    );

    collectUnassigned(result);

    return result;
}

} // namespace oroptima::scheduler