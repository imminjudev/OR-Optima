#pragma once

#include "oroptima/model/Schedule.hpp"

#include <unordered_map>
#include <vector>

namespace oroptima::scheduler {

using RoomAssignments =
    std::unordered_map<model::Id, model::Id>;

struct DecodeResult {

    model::Schedule schedule;

    std::vector<model::Id> unassignedSurgeryIds;

    [[nodiscard]]
    bool isComplete() const noexcept {
        return unassignedSurgeryIds.empty();
    }
};

class ScheduleDecoder {
public:

    [[nodiscard]]
    DecodeResult decode(
        const model::ProblemInstance& problem,
        const std::vector<model::Id>& surgeryOrder,
        const RoomAssignments& fixedRooms = {}
    ) const;

    // 고정 수술을 유지하고 나머지 수술만 재배정한다.
    [[nodiscard]]
    DecodeResult decodeRemaining(
        const model::ProblemInstance& problem,
        const std::vector<model::Id>& remainingOrder,
        const std::vector<model::ScheduleEntry>& frozenEntries,
        model::Minute notBefore,
        const RoomAssignments& fixedRooms = {}
    ) const;
};

} // namespace oroptima::scheduler