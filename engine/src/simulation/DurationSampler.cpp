#include "oroptima/simulation/DurationSampler.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace oroptima::simulation {

using namespace model;

DurationSampler::DurationSampler(
    std::uint32_t seed,
    const DurationUncertaintyConfig& config
)
    : config_(config),
      rng_(seed)
{
    // 모든 전문과의 변동계수를 미리 검증한다.
    (void)parameters(1, config_.generalSurgeryCv);
    (void)parameters(1, config_.orthopedicsCv);
    (void)parameters(1, config_.cardiacSurgeryCv);
}

LognormalParameters DurationSampler::parameters(
    Minute mean,
    double cv
) {
    if (
        mean <= 0 ||
        !std::isfinite(cv) ||
        cv < 0.0
    ) {
        throw std::invalid_argument(
            "Invalid duration mean or coefficient of variation"
        );
    }

    // sigma^2 = log(1 + CV^2)
    // 큰 CV에서도 제곱 오버플로를 방지한다.
    const double inverse =
        cv > 1.0 ? 1.0 / cv : 0.0;

    const double logVariance =
        cv <= 1.0
            ? std::log1p(cv * cv)
            : 2.0 * std::log(cv) +
                std::log1p(inverse * inverse);

    const double sigma = std::sqrt(logVariance);

    // mu = log(mean) - sigma^2 / 2
    const double mu =
        std::log(static_cast<double>(mean)) -
        logVariance / 2.0;

    return {mu, sigma};
}

double DurationSampler::coefficientOfVariation(
    Specialty specialty
) const {
    switch (specialty) {
        case Specialty::GeneralSurgery:
            return config_.generalSurgeryCv;

        case Specialty::Orthopedics:
            return config_.orthopedicsCv;

        case Specialty::CardiacSurgery:
            return config_.cardiacSurgeryCv;
    }

    throw std::invalid_argument("Unknown surgery specialty");
}

void DurationSampler::validateSurgery(
    const Surgery& surgery
) const {
    if (
        surgery.id.empty() ||
        surgery.estimatedDuration <= 0
    ) {
        throw std::invalid_argument(
            "Invalid surgery ID or estimated duration"
        );
    }

    (void)coefficientOfVariation(surgery.specialty);
}

DurationSample DurationSampler::sample(
    const Surgery& surgery
) {
    validateSurgery(surgery);

    const auto distributionParameters = parameters(
        surgery.estimatedDuration,
        coefficientOfVariation(surgery.specialty)
    );

    // 변동계수가 0이면 확정적 소요시간을 반환한다.
    if (distributionParameters.logStdDev == 0.0) {
        return {
            surgery.id,
            surgery.estimatedDuration,
            surgery.estimatedDuration
        };
    }

    std::lognormal_distribution<double> distribution(
        distributionParameters.logMean,
        distributionParameters.logStdDev
    );

    const double draw = distribution(rng_);

    if (!std::isfinite(draw)) {
        throw std::overflow_error(
            "Non-finite sampled duration: " + surgery.id
        );
    }

    // 분 단위로 반올림하고 최소 1분을 보장한다.
    const double rounded =
        std::max(1.0, std::round(draw));

    if (rounded >
        static_cast<double>(std::numeric_limits<Minute>::max())) {
        throw std::overflow_error(
            "Sampled duration exceeds Minute range: " +
            surgery.id
        );
    }

    return {
        surgery.id,
        surgery.estimatedDuration,
        static_cast<Minute>(rounded)
    };
}

DurationScenario DurationSampler::sampleScenario(
    const ProblemInstance& problem
) {
    std::vector<const Surgery*> surgeries;

    surgeries.reserve(problem.surgeries.size());

    for (const auto& surgery : problem.surgeries) {
        validateSurgery(surgery);

        surgeries.push_back(&surgery);
    }

    // 수술 ID를 기준으로 샘플링 순서를 고정한다.
    // 초기 배열의 순서나 솔버의 일정에 의존하지 않는다.
    std::sort(
        surgeries.begin(), surgeries.end(),
        [](const Surgery* a, const Surgery* b) {
            return a->id < b->id;
        }
    );

    // 잘못된 입력 검증을 난수 생성 전에 완료한다.
    for (std::size_t i = 1; i < surgeries.size(); ++i) {
        if (surgeries[i - 1]->id == surgeries[i]->id) {
            throw std::invalid_argument(
                "Duplicate surgery ID: " + surgeries[i]->id
            );
        }
    }

    DurationScenario scenario;

    scenario.reserve(surgeries.size());

    for (const auto* surgery : surgeries) {
        scenario.push_back(sample(*surgery));
    }

    return scenario;
}

} // namespace oroptima::simulation