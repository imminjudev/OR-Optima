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
};

} // namespace oroptima::scheduler