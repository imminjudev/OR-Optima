#pragma once

#include "oroptima/model/ProblemInstance.hpp"

#include <vector>

namespace oroptima::scheduler {

class ResourceCalendar {
public:
    [[nodiscard]]
    bool canReserve(
        model::TimeWindow slot,
        model::Minute gap = 0
    ) const;

    bool reserve(
        model::TimeWindow slot,
        model::Minute gap = 0
    );

    [[nodiscard]]
    bool respectsWorkLimits(
        const model::WorkLimits& limits
    ) const;

private:
    std::vector<model::TimeWindow> slots_;
};

} // namespace oroptima::scheduler