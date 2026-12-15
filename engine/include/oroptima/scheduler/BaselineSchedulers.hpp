#pragma once

#include "oroptima/scheduler/IScheduler.hpp"

#include <memory>

namespace oroptima::scheduler {

class FIFOScheduler final : public IScheduler {
public:
    std::string_view name() const noexcept override;

    SchedulerResult run(
        const model::ProblemInstance& problem
    ) const override;
};

class SPTScheduler final : public IScheduler {
public:
    std::string_view name() const noexcept override;

    SchedulerResult run(
        const model::ProblemInstance& problem
    ) const override;
};

class PriorityScheduler final : public IScheduler {
public:
    std::string_view name() const noexcept override;

    SchedulerResult run(
        const model::ProblemInstance& problem
    ) const override;
};

class GreedyScheduler final : public IScheduler {
public:
    explicit GreedyScheduler(
        std::size_t maxEvaluations = 16
    );

    std::string_view name() const noexcept override;

    SchedulerResult run(
        const model::ProblemInstance& problem
    ) const override;

private:
    std::size_t maxEvaluations_;
};

class SchedulerFactory {
public:
    static std::unique_ptr<IScheduler> create(
        std::string_view algorithm,
        std::size_t greedyBudget = 16
    );
};

} // namespace oroptima::scheduler