#include "oroptima/simulation/DurationSampler.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::simulation;

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout << "[PASS] " << message << '\n';
}

template<class Exception, class F>
bool rejects(F action) {
    try {
        action();
    } catch (const Exception&) {
        return true;
    }

    return false;
}

Surgery makeSurgery(
    const Id& id,
    Minute mean,
    Specialty specialty = Specialty::GeneralSurgery
) {
    Surgery surgery;

    surgery.id = id;
    surgery.name = id;
    surgery.specialty = specialty;
    surgery.estimatedDuration = mean;

    return surgery;
}

ProblemInstance makeProblem() {
    ProblemInstance problem;

    problem.id = "DURATION-TEST";

    problem.surgeries = {
        makeSurgery("S3", 180, Specialty::CardiacSurgery),
        makeSurgery("S1", 120, Specialty::GeneralSurgery),
        makeSurgery("S2", 90, Specialty::Orthopedics)
    };

    return problem;
}

} // anonymous namespace

int main() {
    try {
        // 로그정규 모수 변환 검증
        const auto params =
            DurationSampler::parameters(120, 0.25);

        const double expectedMean = std::exp(
            params.logMean +
            params.logStdDev * params.logStdDev / 2.0
        );

        const double expectedCv = std::sqrt(
            std::expm1(params.logStdDev * params.logStdDev)
        );

        require(std::abs(expectedMean - 120.0) < 1e-9,
                "Lognormal mean equals estimated duration");

        require(std::abs(expectedCv - 0.25) < 1e-9,
                "Lognormal coefficient of variation matches input");

        const auto zeroParams =
            DurationSampler::parameters(120, 0.0);

        require(zeroParams.logStdDev == 0.0,
                "Zero uncertainty gives zero log standard deviation");

        // 확정적 소요시간
        const DurationUncertaintyConfig deterministic{
            0.0, 0.0, 0.0
        };

        DurationSampler fixed(42, deterministic);

        const auto p = makeProblem();
        const auto scenario = fixed.sampleScenario(p);

        require(scenario.size() == p.surgeries.size(),
                "Scenario includes every surgery");

        require(std::all_of(
                    scenario.begin(), scenario.end(),
                    [](const DurationSample& sample) {
                        return sample.actualDuration ==
                            sample.estimatedDuration;
                    }
                ),
                "Zero CV preserves all estimated durations");

        require(scenario[0].surgeryId == "S1" &&
                scenario[1].surgeryId == "S2" &&
                scenario[2].surgeryId == "S3",
                "Scenario ordered by surgery ID");

        require(p.surgeries.front().id == "S3" &&
                p.surgeries.front().estimatedDuration == 180,
                "Original problem is unchanged");

        require(scenario[0].deltaMinutes() == 0 &&
                !scenario[0].isOverrun(),
                "Deterministic duration has no overrun");

        const DurationSample overrun{"A", 120, 150};
        const DurationSample shorter{"B", 120, 100};

        require(overrun.deltaMinutes() == 30 &&
                overrun.isOverrun() &&
                shorter.deltaMinutes() == -20 &&
                !shorter.isOverrun(),
                "Duration deviation calculated correctly");

        // 난수 시드 및 배열 순서 독립성
        DurationSampler samplerA(42);
        DurationSampler samplerB(42);
        DurationSampler samplerC(43);

        bool differentSeed = false;
        bool variedAcrossTrials = false;

        DurationScenario previous;

        for (int trial = 0; trial < 20; ++trial) {
            const auto a = samplerA.sampleScenario(p);
            const auto b = samplerB.sampleScenario(p);
            const auto c = samplerC.sampleScenario(p);

            if (a != b) {
                throw std::runtime_error("Same seed mismatch");
            }

            if (a != c) {
                differentSeed = true;
            }

            if (!previous.empty() && a != previous) {
                variedAcrossTrials = true;
            }

            previous = a;
        }

        require(true, "Same seed reproduces multiple scenarios");

        require(differentSeed,
                "Different seeds produce different scenarios");

        require(variedAcrossTrials,
                "Random generator advances between trials");

        auto reordered = p;

        std::reverse(
            reordered.surgeries.begin(),
            reordered.surgeries.end()
        );

        DurationSampler first(123);
        DurationSampler second(123);

        require(first.sampleScenario(p) ==
                    second.sampleScenario(reordered),
                "Same scenario independent of surgery input order");

        // 전문과별 설정
        const DurationUncertaintyConfig specialtyConfig{
            0.0, 0.25, 0.50
        };

        DurationSampler bySpecialty(42, specialtyConfig);

        bool orthoVaries = false;
        bool cardiacVaries = false;

        for (int i = 0; i < 100; ++i) {
            const auto trial =
                bySpecialty.sampleScenario(p);

            if (trial[0].actualDuration != 120) {
                throw std::runtime_error("General surgery CV ignored");
            }

            orthoVaries = orthoVaries ||
                trial[1].actualDuration != 90;

            cardiacVaries = cardiacVaries ||
                trial[2].actualDuration != 180;
        }

        require(orthoVaries && cardiacVaries,
                "Specialty-specific uncertainty configuration respected");

        // 통계적 특성 검사
        constexpr int trials = 50000;

        DurationSampler statistical(
            42, {0.25, 0.25, 0.25}
        );

        const auto surgery = makeSurgery("STAT", 120);

        long double sum = 0.0L;
        long double sumSquares = 0.0L;

        int overrunCount = 0;
        int shorterCount = 0;

        bool positive = true;

        for (int i = 0; i < trials; ++i) {
            const auto sampled = statistical.sample(surgery);

            const long double duration =
                sampled.actualDuration;

            sum += duration;
            sumSquares += duration * duration;

            positive = positive &&
                sampled.actualDuration >= 1;

            if (sampled.isOverrun()) {
                ++overrunCount;
            }

            if (sampled.actualDuration < 120) {
                ++shorterCount;
            }
        }

        const long double sampleMean = sum / trials;

        const long double sampleVariance =
            (sumSquares - sum * sum / trials) /
            (trials - 1);

        const long double sampleCv =
            std::sqrt(sampleVariance) / sampleMean;

        std::cout << "Sample mean : " << sampleMean << '\n';
        std::cout << "Sample CV   : " << sampleCv << '\n';

        require(positive, "All sampled durations are positive");

        require(std::abs(sampleMean - 120.0L) < 1.5L,
                "Sample mean approaches target mean");

        require(std::abs(sampleCv - 0.25L) < 0.015L,
                "Sample CV approaches configured CV");

        require(overrunCount > 0 && shorterCount > 0,
                "Both overruns and early completions observed");

        // 샘플러가 계획 범위에 맞춰 소요시간을 잘라내지 않는다.
        auto shortHorizon = p;
        shortHorizon.horizonMinutes = 60;

        const auto longDurations =
            fixed.sampleScenario(shortHorizon);

        require(longDurations[0].actualDuration == 120 &&
                longDurations[2].actualDuration == 180,
                "Durations are not clipped to planning horizon");

        // 입력 검증
        require(rejects<std::invalid_argument>([] {
            (void)DurationSampler::parameters(0, 0.2);
        }), "Invalid mean rejected");

        require(rejects<std::invalid_argument>([] {
            DurationSampler invalid(42, {-0.1, 0.2, 0.2});
        }), "Negative CV rejected");

        require(rejects<std::invalid_argument>([] {
            DurationSampler invalid(
                42,
                {0.2, std::numeric_limits<double>::infinity(), 0.2}
            );
        }), "Infinite CV rejected");

        require(rejects<std::invalid_argument>([] {
            (void)DurationSampler::parameters(
                120, std::numeric_limits<double>::quiet_NaN()
            );
        }), "NaN CV rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)fixed.sample(makeSurgery("", 120));
        }), "Empty surgery ID rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)fixed.sample(makeSurgery("BAD", -10));
        }), "Negative duration rejected");

        require(rejects<std::invalid_argument>([&] {
            (void)fixed.sample(
                makeSurgery("BAD", 100, static_cast<Specialty>(99))
            );
        }), "Unknown specialty rejected");

        auto duplicate = p;
        duplicate.surgeries.push_back(p.surgeries.front());

        require(rejects<std::invalid_argument>([&] {
            (void)fixed.sampleScenario(duplicate);
        }), "Duplicate surgery ID rejected");

        // 잘못된 시나리오 검사에서 난수를 소비하지 않는다.
        DurationSampler validA(777);
        DurationSampler validB(777);

        (void)rejects<std::invalid_argument>([&] {
            (void)validA.sampleScenario(duplicate);
        });

        require(validA.sampleScenario(p) ==
                    validB.sampleScenario(p),
                "Input rejection does not consume random samples");

        require(fixed.sampleScenario(ProblemInstance{}).empty(),
                "Empty problem yields empty duration scenario");

        std::cout << "[SUCCESS] Duration sampler checks passed.\n";
        return 0;

    } catch (const std::exception& e) {
        std::cerr << "[FAIL] " << e.what() << '\n';
        return 1;
    }
}