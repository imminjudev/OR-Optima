#pragma once

#include "oroptima/scheduler/IScheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace oroptima::scheduler {

// 유전 알고리즘 설정
struct GeneticConfig {
    std::size_t populationSize{16};
    std::size_t maxEvaluations{200};
    std::size_t tournamentSize{3};

    double mutationRate{0.20};

    std::size_t localSearchTrials{1};
    std::uint32_t seed{42};
};

// 염색체
struct Chromosome {

    // 수술 배정 순서
    std::vector<model::Id> order;

    // 수술별 지정 수술실
    // 지정하지 않은 수술은 자동 배정
    RoomAssignments fixedRooms;
};

// 순열 교차 연산
[[nodiscard]]
std::vector<model::Id> orderCrossover(
    const std::vector<model::Id>& parentA,
    const std::vector<model::Id>& parentB,
    std::size_t first,
    std::size_t last
);

// 세대별 수렴 기록
struct GeneticStep {
    std::size_t generation{};
    std::size_t evaluations{};
    long double bestObjective{};
};

// 전체 최적화 결과
struct GeneticRun {
    SchedulerResult result;
    Chromosome bestChromosome;
    std::vector<GeneticStep> trace;
};

// GA 스케줄러
class GeneticAlgorithmScheduler final
    : public IScheduler {

public:

    explicit GeneticAlgorithmScheduler(
        GeneticConfig config = {}
    );

    [[nodiscard]]
    std::string_view name() const noexcept override;

    [[nodiscard]]
    SchedulerResult run(
        const model::ProblemInstance& problem
    ) const override;

    [[nodiscard]]
    GeneticRun runWithTrace(
        const model::ProblemInstance& problem
    ) const;

private:

    GeneticConfig config_;

    [[nodiscard]]
    GeneticRun optimize(
        const model::ProblemInstance& problem,
        bool recordTrace
    ) const;
};

} // namespace oroptima::scheduler