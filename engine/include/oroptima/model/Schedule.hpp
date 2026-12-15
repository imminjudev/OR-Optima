#pragma once

#include "oroptima/model/ProblemInstance.hpp"

namespace oroptima::model {

// 개별 수술 일정
struct ScheduleEntry {
    Id surgeryId;
    Id roomId;
    Id surgeonId;

    std::vector<Id> nurseIds;
    std::vector<Id> equipmentIds;

    Minute start{};
    Minute end{};

    [[nodiscard]]
    Minute duration() const noexcept {
        return end - start;
    }
};

// 전체 수술 일정
struct Schedule {
    Id instanceId;

    std::vector<ScheduleEntry> entries;
};

} // namespace oroptima::model