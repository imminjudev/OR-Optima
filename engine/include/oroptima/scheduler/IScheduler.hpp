#pragma once

#include "oroptima/scheduler/ScheduleDecoder.hpp"
#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <cstddef>
#include <string_view>

namespace oroptima::scheduler {

struct SchedulerResult {
    DecodeResult decoded;
    EvaluationResult evaluation;
    std::size_t candidateEvaluations{};
};

class IScheduler {
public:
    virtual ~IScheduler() = default;

    [[nodiscard]]
    virtual std::string_view name() const noexcept = 0;

    [[nodiscard]]
    virtual SchedulerResult run(
        const model::ProblemInstance& problem
    ) const = 0;
};

} // namespace oroptima::scheduler