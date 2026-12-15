#pragma once

#include <cstddef>
#include <cstdint>

namespace oroptima::scheduler {

struct ScheduleMetrics {

    // 수술 배정 현황
    std::size_t totalSurgeries{};
    std::size_t assignedSurgeries{};
    std::size_t unassignedSurgeries{};

    std::size_t assignedElective{};
    std::size_t assignedEmergency{};
    std::size_t unassignedEmergency{};

    // 수술시간 및 가동률
    std::int64_t surgeryMinutes{};
    std::int64_t regularCapacityMinutes{};
    std::int64_t regularSurgeryMinutes{};

    // 유휴시간 및 청소시간
    std::int64_t idleMinutes{};
    std::int64_t turnoverMinutes{};

    // 초과근무 시간
    std::int64_t roomOvertimeMinutes{};
    std::int64_t surgeonOvertimeMinutes{};
    std::int64_t nurseOvertimeMinutes{};

    // 환자 대기시간
    std::int64_t electiveWaitingMinutes{};
    std::int64_t emergencyWaitingMinutes{};

    // 전체 일정 소요시간
    std::int64_t makespanMinutes{};

    // 전체 자원 초과근무 시간
    [[nodiscard]]
    std::int64_t totalOvertimeMinutes() const noexcept
    {
        return roomOvertimeMinutes +
               surgeonOvertimeMinutes +
               nurseOvertimeMinutes;
    }

    // 수술실 정규시간 가동률
    [[nodiscard]]
    double utilizationPercent() const noexcept
    {
        return regularCapacityMinutes == 0
            ? 0.0
            : 100.0 * regularSurgeryMinutes /
                regularCapacityMinutes;
    }

    // 수술 배정 완료율
    [[nodiscard]]
    double completionPercent() const noexcept
    {
        return totalSurgeries == 0
            ? 100.0
            : 100.0 * assignedSurgeries /
                totalSurgeries;
    }
};

} // namespace oroptima::scheduler