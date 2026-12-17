#include "oroptima/scheduler/StabilityEvaluator.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace oroptima::scheduler {

using namespace model;

namespace {

using EntryIndex =
    std::unordered_map<Id, const ScheduleEntry*>;


// ========================================
// Resource ID validation
// ========================================

void checkResourceIds(
    const std::vector<Id>& ids
) {
    std::unordered_set<Id> seen;

    for (const auto& id : ids) {

        if (
            id.empty() ||
            !seen.insert(id).second
        ) {
            throw std::invalid_argument(
                "Invalid or duplicate resource ID"
            );
        }
    }
}


// ========================================
// Schedule index
// ========================================

EntryIndex makeIndex(
    const Schedule& schedule
) {
    EntryIndex index;

    for (const auto& entry : schedule.entries) {

        if (
            entry.surgeryId.empty() ||
            entry.roomId.empty() ||
            entry.surgeonId.empty() ||
            entry.start < 0 ||
            entry.end <= entry.start
        ) {
            throw std::invalid_argument(
                "Invalid schedule entry"
            );
        }

        checkResourceIds(entry.nurseIds);

        checkResourceIds(entry.equipmentIds);

        if (
            !index.emplace(
                entry.surgeryId,
                &entry
            ).second
        ) {
            throw std::invalid_argument(
                "Duplicate surgery: " +
                entry.surgeryId
            );
        }
    }

    return index;
}


// ========================================
// Weight validation
// ========================================

void validateWeights(
    const StabilityWeights& w
) {
    const long double values[] = {

        w.startShiftPerMinute,

        w.roomChange,

        w.surgeonChange,

        w.nurseChange,

        w.equipmentChange,

        w.droppedSurgery
    };

    for (const auto value : values) {

        if (
            !std::isfinite(value) ||
            value < 0.0L
        ) {
            throw std::invalid_argument(
                "Invalid stability weight"
            );
        }
    }
}


// ========================================
// Resource comparison
// ========================================

// 배열 순서가 아닌 실제 자원 구성을 비교한다.

bool sameIds(
    std::vector<Id> a,
    std::vector<Id> b
) {
    if (a.size() != b.size()) {

        return false;
    }

    std::sort(a.begin(), a.end());

    std::sort(b.begin(), b.end());

    return a == b;
}

bool sameResources(
    const ScheduleEntry& a,
    const ScheduleEntry& b
) {
    return

        a.roomId == b.roomId &&

        a.surgeonId == b.surgeonId &&

        sameIds(
            a.nurseIds,
            b.nurseIds
        ) &&

        sameIds(
            a.equipmentIds,
            b.equipmentIds
        );
}


// ========================================
// Frozen surgery evaluation
// ========================================

void evaluateFrozen(
    const ScheduleEntry& before,
    const ScheduleEntry* after,
    Minute currentTime,
    StabilityMetrics& m
) {
    // 시작시간 및 자원 배정은 변경할 수 없다.

    if (
        !after ||

        before.start != after->start ||

        !sameResources(before, *after)
    ) {
        throw std::invalid_argument(

            "Frozen assignment changed: " +

            before.surgeryId
        );
    }

    // 완료된 수술

    if (before.end <= currentTime) {

        ++m.completedSurgeries;

        if (before.end != after->end) {

            throw std::invalid_argument(

                "Completed surgery end changed: " +

                before.surgeryId
            );
        }

    } else {

        // 진행 중 수술

        ++m.inProgressSurgeries;

        // 진행 중 수술의 예상 종료시간은 변경될 수 있다.
        // 단, 현재 시각보다 이전으로 변경할 수는 없다.

        if (after->end < currentTime) {

            throw std::invalid_argument(

                "Ongoing surgery ends before current time: " +

                before.surgeryId
            );
        }

        if (before.end != after->end) {

            ++m.inProgressEndChanges;
        }
    }
}


// ========================================
// Future surgery evaluation
// ========================================

void evaluateFuture(
    const ScheduleEntry& before,
    const ScheduleEntry* after,
    Minute currentTime,
    StabilityMetrics& m
) {
    ++m.baselineFutureSurgeries;

    // 기존 배정 수술이 미배정으로 변경된 경우

    if (!after) {

        ++m.droppedSurgeries;

        return;
    }

    // 새로운 일정은 현재 시각 이전에 시작할 수 없다.

    if (after->start < currentTime) {

        throw std::invalid_argument(

            "Future surgery moved into the past: " +

            before.surgeryId
        );
    }

    ++m.retainedSurgeries;

    // 시작시간 변화량

    const std::int64_t delta =

        static_cast<std::int64_t>(after->start) -

        static_cast<std::int64_t>(before.start);

    const std::int64_t shift =
        delta < 0 ? -delta : delta;

    // 자원 변경 확인

    const bool changedRoom =
        before.roomId != after->roomId;

    const bool changedSurgeon =
        before.surgeonId != after->surgeonId;

    const bool changedNurses =
        !sameIds(
            before.nurseIds,
            after->nurseIds
        );

    const bool changedEquipment =
        !sameIds(
            before.equipmentIds,
            after->equipmentIds
        );

    // =========================
    // Start time changes
    // =========================

    if (delta != 0) {

        ++m.startTimeChanges;

        if (delta < 0) {

            ++m.earlierStarts;

        } else {

            ++m.laterStarts;
        }

        m.totalStartShiftMinutes += shift;

        m.maxStartShiftMinutes = std::max(

            m.maxStartShiftMinutes,

            shift
        );
    }

    // =========================
    // Resource changes
    // =========================

    if (changedRoom) {

        ++m.roomChanges;
    }

    if (changedSurgeon) {

        ++m.surgeonChanges;
    }

    if (changedNurses) {

        ++m.nurseChanges;
    }

    if (changedEquipment) {

        ++m.equipmentChanges;
    }

    // 예상 소요시간 변경을 별도로 기록한다.

    if (before.duration() != after->duration()) {

        ++m.futureDurationChanges;
    }

    // 예상 수술시간 변화는 배정 변경 비용에서 제외한다.

    if (

        delta != 0 ||

        changedRoom ||

        changedSurgeon ||

        changedNurses ||

        changedEquipment

    ) {

        ++m.changedSurgeries;

    } else {

        ++m.unchangedSurgeries;
    }
}


// ========================================
// Weighted stability cost
// ========================================

long double calculateCost(
    const StabilityMetrics& m,
    const StabilityWeights& w
) {
    const long double cost =

        w.startShiftPerMinute *
            m.totalStartShiftMinutes +

        w.roomChange *
            m.roomChanges +

        w.surgeonChange *
            m.surgeonChanges +

        w.nurseChange *
            m.nurseChanges +

        w.equipmentChange *
            m.equipmentChanges +

        w.droppedSurgery *
            m.droppedSurgeries;

    if (!std::isfinite(cost)) {

        throw std::overflow_error(
            "Stability cost overflow"
        );
    }

    return cost;
}

} // anonymous namespace


// ========================================
// Schedule stability evaluation
// ========================================

StabilityResult StabilityEvaluator::evaluate(

    const Schedule& baseline,

    const Schedule& revised,

    Minute currentTime,

    const StabilityWeights& weights

) const {

    if (currentTime < 0) {

        throw std::invalid_argument(
            "Invalid current time"
        );
    }

    if (

        baseline.instanceId.empty() ||

        baseline.instanceId != revised.instanceId

    ) {

        throw std::invalid_argument(
            "Instance ID mismatch"
        );
    }

    validateWeights(weights);

    const auto baselineIndex =
        makeIndex(baseline);

    const auto revisedIndex =
        makeIndex(revised);

    StabilityResult result;

    auto& m = result.metrics;

    // =========================
    // 기존 배정 수술 비교
    // =========================

    for (const auto& before : baseline.entries) {

        const auto it =
            revisedIndex.find(before.surgeryId);

        const ScheduleEntry* after =

            it == revisedIndex.end()

                ? nullptr

                : it->second;

        if (before.start < currentTime) {

            evaluateFrozen(

                before,

                after,

                currentTime,

                m
            );

        } else {

            evaluateFuture(

                before,

                after,

                currentTime,

                m
            );
        }
    }

    // =========================
    // 새롭게 배정된 수술 검사
    // =========================

    for (const auto& after : revised.entries) {

        if (!baselineIndex.contains(after.surgeryId)) {

            if (after.start < currentTime) {

                throw std::invalid_argument(

                    "New assignment starts before current time: " +

                    after.surgeryId
                );
            }

            ++m.newlyAssignedSurgeries;
        }
    }

    // =========================
    // 안정성 비용 계산
    // =========================

    result.cost =
        calculateCost(m, weights);

    return result;
}

} // namespace oroptima::scheduler