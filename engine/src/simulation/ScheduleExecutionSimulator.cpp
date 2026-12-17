#include "oroptima/simulation/ScheduleExecutionSimulator.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace oroptima::simulation {

using namespace model;
using namespace scheduler;

namespace {

using WideMinute = std::int64_t;

template<class T>
using Index = std::unordered_map<Id, const T*>;

template<class T>
Index<T> makeIndex(const std::vector<T>& values) {
    Index<T> index;

    for (const auto& value : values) {
        index.emplace(value.id, &value);
    }

    return index;
}

struct ResourceIndex {
    Index<OperatingRoom> rooms;
    Index<Surgeon> surgeons;
    Index<Nurse> nurses;
    Index<Equipment> equipment;
};

// 마지막 근무 종료시간과 연속 근무 구간의 시작시간
struct WorkHistory {
    bool used{};
    Minute lastEnd{};
    Minute blockStart{};
};

struct ExecutionState {
    std::unordered_map<Id, Minute> roomEnds;
    std::unordered_map<Id, Minute> equipmentEnds;

    std::unordered_map<Id, WorkHistory> surgeons;
    std::unordered_map<Id, WorkHistory> nurses;
};

struct StaffBinding {
    const WorkLimits* limits;
    const WorkHistory* history;
};

// 실제 수술시간이 반영된 문제를 생성한다.
ProblemInstance realizeProblem(
    const ProblemInstance& problem,
    const DurationScenario& scenario
) {
    if (scenario.size() != problem.surgeries.size()) {
        throw std::invalid_argument(
            "Scenario must contain every surgery"
        );
    }

    Index<DurationSample> samples;

    for (const auto& sample : scenario) {
        if (
            sample.surgeryId.empty() ||
            sample.actualDuration <= 0 ||
            !samples.emplace(
                sample.surgeryId, &sample
            ).second
        ) {
            throw std::invalid_argument(
                "Invalid or duplicate duration sample"
            );
        }
    }

    auto realized = problem;

    for (auto& surgery : realized.surgeries) {
        const auto it = samples.find(surgery.id);

        if (
            it == samples.end() ||
            it->second->estimatedDuration !=
                surgery.estimatedDuration
        ) {
            throw std::invalid_argument(
                "Scenario does not match surgery: " + surgery.id
            );
        }

        surgery.estimatedDuration =
            it->second->actualDuration;
    }

    return realized;
}

// 기존 자원 배정을 유지하며 가장 이른 실행 가능 구간을 찾는다.
std::optional<TimeWindow> findSlot(
    const ProblemInstance& problem,
    const ScheduleEntry& planned,
    Minute duration,
    const ResourceIndex& resources,
    ExecutionState& state
) {
    WideMinute start = planned.start;
    WideMinute latestEnd = problem.horizonMinutes;

    const auto applyWindow = [&](const TimeWindow& window) {
        start = std::max(
            start, WideMinute{window.start}
        );

        latestEnd = std::min(
            latestEnd, WideMinute{window.end}
        );
    };

    const auto& room =
        *resources.rooms.at(planned.roomId);

    applyWindow(room.availability);

    // 수술실의 직전 수술 종료시간 및 청소시간
    if (const auto it = state.roomEnds.find(planned.roomId);
        it != state.roomEnds.end()) {

        start = std::max(
            start,
            WideMinute{it->second} + room.turnoverMinutes
        );
    }

    std::vector<StaffBinding> staff;

    const auto bindStaff = [&](
        const TimeWindow& availability,
        const WorkLimits& limits,
        WorkHistory& history
    ) {
        applyWindow(availability);

        if (history.used) {
            start = std::max(
                start, WideMinute{history.lastEnd}
            );
        }

        staff.push_back({&limits, &history});
    };

    const auto& surgeon =
        *resources.surgeons.at(planned.surgeonId);

    bindStaff(
        surgeon.availability,
        surgeon.limits,
        state.surgeons[planned.surgeonId]
    );

    for (const auto& id : planned.nurseIds) {
        const auto& nurse =
            *resources.nurses.at(id);

        bindStaff(
            nurse.availability,
            nurse.limits,
            state.nurses[id]
        );
    }

    // 이동형 장비의 이전 점유 종료시간
    for (const auto& id : planned.equipmentIds) {
        applyWindow(
            resources.equipment.at(id)->availability
        );

        if (const auto it = state.equipmentEnds.find(id);
            it != state.equipmentEnds.end()) {

            start = std::max(
                start, WideMinute{it->second}
            );
        }
    }

    // 단일 수술 자체가 최대 연속 근무시간을 초과하는가?
    for (const auto& binding : staff) {
        if (duration > binding.limits->maxContinuousMinutes) {
            return std::nullopt;
        }
    }

    // 모든 의료진이 근무 제한을 만족할 때까지 시작시간을 조정한다.
    // 한 의료진의 휴식시간 반영이 다른 의료진에게 영향을 줄 수 있다.
    while (true) {
        if (start + duration > latestEnd) {
            return std::nullopt;
        }

        const auto before = start;

        for (const auto& binding : staff) {
            const auto& h = *binding.history;
            const auto& limits = *binding.limits;

            if (!h.used) {
                continue;
            }

            const auto restReady =
                WideMinute{h.lastEnd} + limits.minBreakMinutes;

            if (
                start < restReady &&
                start + duration - h.blockStart >
                    limits.maxContinuousMinutes
            ) {
                start = std::max(start, restReady);
            }
        }

        if (start == before) {
            break;
        }
    }

    return TimeWindow{
        static_cast<Minute>(start),
        static_cast<Minute>(start + duration)
    };
}

void updateWork(
    WorkHistory& history,
    const WorkLimits& limits,
    TimeWindow slot
) {
    if (
        !history.used ||
        slot.start - history.lastEnd >= limits.minBreakMinutes
    ) {
        history.blockStart = slot.start;
    }

    history.used = true;
    history.lastEnd = slot.end;
}

void reserveExecuted(
    const ScheduleEntry& entry,
    const ResourceIndex& resources,
    ExecutionState& state
) {
    const TimeWindow slot{
        entry.start,
        entry.end
    };

    state.roomEnds[entry.roomId] = entry.end;

    updateWork(
        state.surgeons[entry.surgeonId],
        resources.surgeons.at(entry.surgeonId)->limits,
        slot
    );

    for (const auto& id : entry.nurseIds) {
        updateWork(
            state.nurses[id],
            resources.nurses.at(id)->limits,
            slot
        );
    }

    for (const auto& id : entry.equipmentIds) {
        state.equipmentEnds[id] = entry.end;
    }
}

void recordDelay(
    ExecutionMetrics& metrics,
    const ScheduleEntry& planned,
    const ScheduleEntry& actual
) {
    const auto startDelay =
        WideMinute{actual.start} - planned.start;

    const auto finishDelay =
        WideMinute{actual.end} - planned.end;

    if (startDelay > 0) {
        ++metrics.delayedStarts;

        metrics.totalStartDelayMinutes += startDelay;

        metrics.maxStartDelayMinutes = std::max(
            metrics.maxStartDelayMinutes,
            startDelay
        );
    }

    if (finishDelay > 0) {
        ++metrics.delayedFinishes;

        metrics.totalFinishDelayMinutes += finishDelay;

        metrics.maxFinishDelayMinutes = std::max(
            metrics.maxFinishDelayMinutes,
            finishDelay
        );
    } else if (finishDelay < 0) {
        ++metrics.earlyFinishes;
    }
}

} // anonymous namespace

ExecutionResult ScheduleExecutionSimulator::simulate(
    const ProblemInstance& problem,
    const Schedule& plannedSchedule,
    const DurationScenario& scenario
) const {
    ObjectiveEvaluator evaluator;

    // 초기 일정 자체가 유효한지 먼저 검증한다.
    (void)evaluator.evaluate(
        problem,
        plannedSchedule
    );

    ExecutionResult result;

    result.realizedProblem = realizeProblem(
        problem,
        scenario
    );

    result.actualSchedule.instanceId = problem.id;

    const auto& realized = result.realizedProblem;

    const auto surgeries = makeIndex(
        realized.surgeries
    );

    const ResourceIndex resources{
        makeIndex(realized.rooms),
        makeIndex(realized.surgeons),
        makeIndex(realized.nurses),
        makeIndex(realized.equipment)
    };

    std::unordered_set<Id> plannedIds;

    auto ordered = plannedSchedule.entries;

    std::sort(
        ordered.begin(),
        ordered.end(),
        [](const ScheduleEntry& a, const ScheduleEntry& b) {
            return std::tie(a.start, a.roomId, a.surgeryId) <
                   std::tie(b.start, b.roomId, b.surgeryId);
        }
    );

    auto& metrics = result.metrics;

    metrics.plannedSurgeries = ordered.size();

    for (const auto& entry : ordered) {
        plannedIds.insert(entry.surgeryId);
    }

    for (const auto& surgery : problem.surgeries) {
        if (!plannedIds.contains(surgery.id)) {
            result.initiallyUnassignedSurgeryIds.push_back(
                surgery.id
            );
        }
    }

    metrics.initiallyUnassignedSurgeries =
        result.initiallyUnassignedSurgeryIds.size();

    ExecutionState state;

    // 예정 순서대로 실행한다.
    for (const auto& planned : ordered) {
        const auto duration =
            surgeries.at(planned.surgeryId)->estimatedDuration;

        if (duration > planned.duration()) {
            ++metrics.plannedDurationOverruns;
        }

        const auto slot = findSlot(
            realized,
            planned,
            duration,
            resources,
            state
        );

        if (!slot) {
            result.cancelledSurgeryIds.push_back(
                planned.surgeryId
            );

            ++metrics.cancelledSurgeries;

            continue;
        }

        auto actual = planned;

        actual.start = slot->start;
        actual.end = slot->end;

        reserveExecuted(
            actual,
            resources,
            state
        );

        recordDelay(
            metrics,
            planned,
            actual
        );

        result.actualSchedule.entries.push_back(actual);

        ++metrics.executedSurgeries;
    }

    // 실제 발생한 수술시간을 기준으로 제약조건과 비용을 평가한다.
    result.operational = evaluator.evaluate(
        realized,
        result.actualSchedule
    );

    return result;
}

} // namespace oroptima::simulation