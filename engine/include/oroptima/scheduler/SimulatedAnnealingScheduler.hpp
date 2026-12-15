#pragma once

#include "oroptima/scheduler/IScheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace oroptima::scheduler {

// SA 파라미터
struct AnnealingConfig {
    std::size_t maxEvaluations{200};
    std::uint32_t seed{42};

    double initialTemperature{200.0};
    double coolingRate{0.98};
};

// 이웃 해 생성 연산
enum class NeighborhoodMove {
    Swap,
    Insert,
    Reverse
};

// 이웃 해 생성 함수
void applyNeighborhoodMove(
    std::vector<model::Id>& order,
    std::size_t from,
    std::size_t to,
    NeighborhoodMove move
);

// Metropolis 수용 기준
[[nodiscard]]
bool metropolisAccept(
    long double delta,
    long double temperature,
    long double randomValue
);

// 반복별 탐색 기록
struct AnnealingStep {

    std::size_t evaluation{};

    long double temperature{};

    long double candidateObjective{};
    long double currentObjective{};
    long double bestObjective{};

    bool accepted{};

    std::string_view move;
};

// 탐색 결과 및 수렴 기록
struct AnnealingRun {
    SchedulerResult result;
    std::vector<AnnealingStep> trace;
};

// SA 스케줄러
class SimulatedAnnealingScheduler final
    : public IScheduler {

public:

    explicit SimulatedAnnealingScheduler(
        AnnealingConfig config = {}
    );

    [[nodiscard]]
    std::string_view name() const noexcept override;

    [[nodiscard]]
    SchedulerResult run(
        const model::ProblemInstance& problem
    ) const override;

    [[nodiscard]]
    AnnealingRun runWithTrace(
        const model::ProblemInstance& problem
    ) const;

private:

    AnnealingConfig config_;

    [[nodiscard]]
    AnnealingRun optimize(
        const model::ProblemInstance& problem,
        bool recordTrace
    ) const;
};

} // namespace oroptima::scheduler