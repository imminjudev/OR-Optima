#include "oroptima/scheduler/ObjectiveEvaluator.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace oroptima::scheduler {

using namespace model;

namespace {

// ID 기반 자원 인덱스 생성
template<class T>
auto makeIndex(
    const std::vector<T>& items
) {
    std::unordered_map<Id, const T*> index;

    for (const auto& item : items) {
        index.emplace(item.id, &item);
    }

    return index;
}

// 정규 근무시간 이후의 수술시간 계산
Minute overtime(
    const ScheduleEntry& entry,
    Minute regularEnd
) {
    return std::max(
        0,
        entry.end -
            std::max(entry.start, regularEnd)
    );
}

// 정규 근무시간 내 실제 수술시간 계산
Minute regularUsage(
    const ScheduleEntry& entry,
    TimeWindow availability,
    Minute regularEnd
) {
    return std::max(
        0,
        std::min(entry.end, regularEnd) -
            std::max(
                entry.start,
                availability.start
            )
    );
}

// 입력 데이터 검증
void validateInputs(
    const ProblemInstance& p
) {
    if (p.horizonMinutes <= 0) {
        throw std::invalid_argument(
            "Invalid horizon"
        );
    }

    // 목적함수 가중치 검사
    const auto& w = p.weights;

    for (double value : {
        w.idle,
        w.overtime,
        w.electiveWaiting,
        w.emergencyWaiting
    }) {
        if (
            !std::isfinite(value) ||
            value < 0
        ) {
            throw std::invalid_argument(
                "Invalid objective weight"
            );
        }
    }

    // 가용시간 검사
    const auto checkWindow = [&](TimeWindow a) {
        if (
            a.start < 0 ||
            a.end <= a.start ||
            a.end > p.horizonMinutes
        ) {
            throw std::invalid_argument(
                "Invalid availability"
            );
        }
    };

    // 정규 근무 종료시간 검사
    const auto checkRegular = [&](
        TimeWindow a,
        Minute end
    ) {
        checkWindow(a);

        if (
            end < a.start ||
            end > a.end
        ) {
            throw std::invalid_argument(
                "Invalid regular end"
            );
        }
    };

    // 수술실 검사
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
    }

    // 의사 검사
    for (const auto& d : p.surgeons) {
        checkRegular(
            d.availability,
            d.regularEnd
        );
    }

    // 간호사 검사
    for (const auto& n : p.nurses) {
        checkRegular(
            n.availability,
            n.regularEnd
        );
    }

    // 의료 장비 검사
    for (const auto& e : p.equipment) {
        checkWindow(e.availability);
    }

    // 수술 정보 검사
    for (const auto& s : p.surgeries) {
        if (
            s.estimatedDuration <= 0 ||
            s.releaseTime < 0 ||
            s.releaseTime > p.horizonMinutes ||
            s.requiredNurses < 0 ||

            (
                s.priority != Priority::Elective &&
                s.priority != Priority::Emergency
            )
        ) {
            throw std::invalid_argument(
                "Invalid surgery: " + s.id
            );
        }
    }
}

// 미배정 수술 페널티 계산
long double calculatePenalty(
    const ProblemInstance& p
) {
    const auto& w = p.weights;

    const long double h =
        p.horizonMinutes;

    const long double rooms =
        p.rooms.size();

    const long double staff =
        static_cast<long double>(
            p.surgeons.size()
        ) + p.nurses.size();

    // 유휴시간 및 초과근무 비용 상한
    long double upper =
        h * (
            w.idle * rooms +
            w.overtime * (rooms + staff)
        );

    // 환자 대기시간 비용 상한
    for (const auto& s : p.surgeries) {

        upper += h * (
            s.priority == Priority::Emergency
                ? w.emergencyWaiting
                : w.electiveWaiting
        );
    }

    // 비용 상한보다 큰 페널티 설정
    const long double penalty =
        std::ceil(upper) + 1.0L;

    // 가능한 최종 목적함수 범위 검사
    const long double maxScore =
        upper +
        penalty * p.surgeries.size();

    if (
        !std::isfinite(maxScore) ||
        maxScore >= 1.0e15L ||
        penalty <= upper
    ) {
        throw std::overflow_error(
            "Objective range too large"
        );
    }

    return penalty;
}

} // anonymous namespace

// 전체 수술 일정 평가
EvaluationResult ObjectiveEvaluator::evaluate(
    const ProblemInstance& p,
    const Schedule& schedule
) const {
    // =========================
    // 1. 입력 및 일정 검증
    // =========================

    validateInputs(p);

    ConstraintValidator validator;

    const auto validation =
        validator.validate(
            p,
            schedule,
            false
        );

    if (!validation.isValid()) {
        throw std::invalid_argument(
            "Invalid schedule: " +
            validation.violations.front()
        );
    }

    // =========================
    // 2. 평가 결과 초기화
    // =========================

    EvaluationResult result;

    auto& m = result.metrics;

    result.penaltyPerUnassigned =
        calculatePenalty(p);

    m.totalSurgeries =
        p.surgeries.size();

    m.assignedSurgeries =
        schedule.entries.size();

    m.unassignedSurgeries =
        m.totalSurgeries -
        m.assignedSurgeries;

    // =========================
    // 3. 자원 인덱스 생성
    // =========================

    const auto surgeries =
        makeIndex(p.surgeries);

    const auto rooms =
        makeIndex(p.rooms);

    const auto surgeons =
        makeIndex(p.surgeons);

    const auto nurses =
        makeIndex(p.nurses);

    // 수술실별 일정 저장
    std::unordered_map<
        Id,
        std::vector<const ScheduleEntry*>
    > roomEntries;

    // 배정 완료된 수술 ID
    std::unordered_set<Id> assigned;

    // =========================
    // 4. 정규 운영 가능 시간
    // =========================

    for (const auto& r : p.rooms) {

        m.regularCapacityMinutes +=
            r.regularEnd -
            r.availability.start;
    }

    Minute firstStart =
        p.horizonMinutes;

    Minute lastEnd = 0;

    // =========================
    // 5. 개별 수술 평가
    // =========================

    for (const auto& entry : schedule.entries) {

        const auto& s =
            *surgeries.at(entry.surgeryId);

        const auto& r =
            *rooms.at(entry.roomId);

        const auto& d =
            *surgeons.at(entry.surgeonId);

        assigned.insert(entry.surgeryId);

        roomEntries[entry.roomId]
            .push_back(&entry);

        // 전체 일정 시작 및 종료시간
        firstStart = std::min(
            firstStart,
            entry.start
        );

        lastEnd = std::max(
            lastEnd,
            entry.end
        );

        // 전체 수술시간
        m.surgeryMinutes +=
            entry.duration();

        // 정규시간 내 수술시간
        m.regularSurgeryMinutes +=
            regularUsage(
                entry,
                r.availability,
                r.regularEnd
            );

        // 수술실 초과근무
        m.roomOvertimeMinutes +=
            overtime(
                entry,
                r.regularEnd
            );

        // 의사 초과근무
        m.surgeonOvertimeMinutes +=
            overtime(
                entry,
                d.regularEnd
            );

        // 간호사 초과근무
        for (const auto& id : entry.nurseIds) {

            m.nurseOvertimeMinutes +=
                overtime(
                    entry,
                    nurses.at(id)->regularEnd
                );
        }

        // 환자 대기시간
        const auto waiting =
            entry.start - s.releaseTime;

        if (
            s.priority ==
            Priority::Emergency
        ) {
            ++m.assignedEmergency;

            m.emergencyWaitingMinutes +=
                waiting;
        }
        else {
            ++m.assignedElective;

            m.electiveWaitingMinutes +=
                waiting;
        }
    }

    // =========================
    // 6. 미배정 응급 수술 검사
    // =========================

    for (const auto& s : p.surgeries) {

        if (
            s.priority == Priority::Emergency &&
            !assigned.contains(s.id)
        ) {
            ++m.unassignedEmergency;
        }
    }

    // =========================
    // 7. 유휴시간 및 청소시간
    // =========================

    for (auto& [id, entries] : roomEntries) {

        // 시작시간 기준 정렬
        std::sort(
            entries.begin(),
            entries.end(),
            [](
                const ScheduleEntry* a,
                const ScheduleEntry* b
            ) {
                return a->start < b->start;
            }
        );

        const auto turnover =
            rooms.at(id)->turnoverMinutes;

        for (
            std::size_t i = 1;
            i < entries.size();
            ++i
        ) {
            // 이전 수술과 다음 수술 사이 간격
            const auto gap =
                entries[i]->start -
                entries[i - 1]->end;

            // 필수 청소시간
            m.turnoverMinutes += turnover;

            // 청소시간을 제외한 유휴시간
            m.idleMinutes +=
                std::max(
                    0,
                    gap - turnover
                );
        }
    }

    // =========================
    // 8. Makespan 계산
    // =========================

    if (!schedule.entries.empty()) {
        m.makespanMinutes =
            lastEnd - firstStart;
    }

    // =========================
    // 9. 가중합 목적함수 계산
    // =========================

    const auto& w = p.weights;

    result.weightedCost =

        static_cast<long double>(w.idle) *
            m.idleMinutes +

        static_cast<long double>(w.overtime) *
            m.totalOvertimeMinutes() +

        static_cast<long double>(w.electiveWaiting) *
            m.electiveWaitingMinutes +

        static_cast<long double>(w.emergencyWaiting) *
            m.emergencyWaitingMinutes;

    // =========================
    // 10. 미배정 페널티 계산
    // =========================

    result.unassignedPenalty =
        result.penaltyPerUnassigned *
        m.unassignedSurgeries;

    // =========================
    // 11. 최종 목적함수
    // =========================

    result.objectiveValue =
        result.weightedCost +
        result.unassignedPenalty;

    return result;
}

} // namespace oroptima::scheduler