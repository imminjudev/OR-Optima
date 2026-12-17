#pragma once

#include "oroptima/model/ProblemInstance.hpp"

#include <cstdint>
#include <random>
#include <vector>

namespace oroptima::simulation {

// 전문과별 소요시간 변동계수
struct DurationUncertaintyConfig {
    double generalSurgeryCv{0.20};
    double orthopedicsCv{0.20};
    double cardiacSurgeryCv{0.20};
};

// 로그정규분포의 모수
struct LognormalParameters {
    double logMean{};
    double logStdDev{};
};

struct DurationSample {
    model::Id surgeryId;
    model::Minute estimatedDuration{};
    model::Minute actualDuration{};

    [[nodiscard]]
    std::int64_t deltaMinutes() const noexcept {
        return static_cast<std::int64_t>(actualDuration) -
               estimatedDuration;
    }

    [[nodiscard]]
    bool isOverrun() const noexcept {
        return actualDuration > estimatedDuration;
    }

    bool operator==(const DurationSample&) const = default;
};

using DurationScenario = std::vector<DurationSample>;

class DurationSampler {
public:
    explicit DurationSampler(
        std::uint32_t seed = 42,
        const DurationUncertaintyConfig& config = {}
    );

    [[nodiscard]]
    static LognormalParameters parameters(
        model::Minute mean,
        double cv
    );

    [[nodiscard]]
    DurationSample sample(
        const model::Surgery& surgery
    );

    [[nodiscard]]
    DurationScenario sampleScenario(
        const model::ProblemInstance& problem
    );

private:
    DurationUncertaintyConfig config_;
    std::mt19937 rng_;

    [[nodiscard]]
    double coefficientOfVariation(
        model::Specialty specialty
    ) const;

    void validateSurgery(
        const model::Surgery& surgery
    ) const;
};

} // namespace oroptima::simulation