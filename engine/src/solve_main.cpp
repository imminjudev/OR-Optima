#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/BaselineSchedulers.hpp"
#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"
#include "oroptima/scheduler/GeneticAlgorithmScheduler.hpp"
#include "oroptima/scheduler/RobustSimulatedAnnealingScheduler.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

using namespace oroptima;

using json = nlohmann::json;

namespace fs = std::filesystem;

namespace {

template<class T>
T parseNumber(std::string_view text) {
    T value{};

    const auto* end =
        text.data() + text.size();

    const auto result =
        std::from_chars(
            text.data(),
            end,
            value
        );

    if (
        result.ec != std::errc{} ||
        result.ptr != end
    ) {
        throw std::invalid_argument(
            "Invalid numeric argument"
        );
    }

    return value;
}

void usage() {
    std::cerr
        << "Usage: oroptima_solve "
        << "<problem.json> <algorithm> "
        << "<output.json> <budget> <seed>\n"

        << "For robust-sa, optional arguments: "
        << "<scenarios> <scenarioSeed> <alpha> <beta> "
        << "<tailFraction> <generalCv> "
        << "<orthopedicsCv> <cardiacCv>\n";
}

// ========================================
// 분포 통계 JSON
// ========================================

json distributionJson(
    const simulation::DistributionSummary& d
) {
    return {
        {"count", d.count},

        {"mean", static_cast<double>(d.mean)},

        {
            "sampleStdDev",
            d.sampleStdDev
                ? json(static_cast<double>(*d.sampleStdDev))
                : json(nullptr)
        },

        {"minimum", static_cast<double>(d.minimum)},
        {"maximum", static_cast<double>(d.maximum)},

        {"p50", static_cast<double>(d.p50)},
        {"p95", static_cast<double>(d.p95)}
    };
}

// ========================================
// Robust SA 전용 JSON
// ========================================

json robustnessJson(
    const scheduler::RobustAnnealingConfig& config,
    const scheduler::RobustAnnealingRun& run
) {
    const auto& c = config.robust;

    const auto& r = run.robustEvaluation;

    return {
        {"scenarioCount", c.scenarioCount},
        {"scenarioSeed", c.seed},

        {"robustnessWeight", c.robustnessWeight},
        {"tailWeight", c.tailWeight},
        {"tailFraction", c.tailFraction},

        {"uncertainty", {
            {
                "generalSurgeryCv",
                c.uncertainty.generalSurgeryCv
            },
            {
                "orthopedicsCv",
                c.uncertainty.orthopedicsCv
            },
            {
                "cardiacSurgeryCv",
                c.uncertainty.cardiacSurgeryCv
            }
        }},

        {
            "trainingObjective",
            distributionJson(r.scenarioObjective)
        },

        {
            "tailMeanObjective",
            static_cast<double>(r.tailMeanObjective)
        },
        {
            "riskAdjustedObjective",
            static_cast<double>(r.riskAdjustedObjective)
        },

        {
            "expectedCancelledSurgeries",
            static_cast<double>(r.expectedCancelledSurgeries)
        },
        {
            "expectedOvertimeMinutes",
            static_cast<double>(r.expectedOvertimeMinutes)
        },

        {
            "anyCancellationProbability",
            r.anyCancellationProbability
        },
        {
            "anyUnassignedEmergencyProbability",
            r.anyUnassignedEmergencyProbability
        },

        {"bestOrder", run.bestOrder}
    };
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    if (argc != 6 && argc != 14) {
        usage();

        return 1;
    }

    try {
        const fs::path inputPath(argv[1]);

        const std::string algorithm(argv[2]);

        const fs::path outputPath(argv[3]);

        const auto budget =
            parseNumber<std::size_t>(argv[4]);

        const auto seed =
            parseNumber<std::uint32_t>(argv[5]);

        if (budget == 0) {
            throw std::invalid_argument(
                "Budget must be positive"
            );
        }

        if (
            argc == 14 &&
            algorithm != "robust-sa"
        ) {
            throw std::invalid_argument(
                "Robust arguments require algorithm robust-sa"
            );
        }

        if (
            fs::exists(outputPath) &&
            fs::equivalent(inputPath, outputPath)
        ) {
            throw std::invalid_argument(
                "Input and output paths must differ"
            );
        }

        const auto problem =
            io::ProblemJson::read(inputPath);

        scheduler::SchedulerResult result;

        json trace = json::array();

        json robustness = nullptr;

        std::size_t scenarioEvaluations = 0;

        double robustObjective = 0;

        const auto started =
            std::chrono::steady_clock::now();

        // ========================================
        // 1. 일반 SA
        // ========================================

        if (algorithm == "sa") {
            scheduler::AnnealingConfig config;

            config.maxEvaluations = budget;

            config.seed = seed;

            auto run =
                scheduler::SimulatedAnnealingScheduler(
                    config
                ).runWithTrace(problem);

            result = std::move(run.result);

            for (const auto& step : run.trace) {
                trace.push_back({
                    {"evaluation", step.evaluation},

                    {
                        "bestObjective",
                        static_cast<double>(
                            step.bestObjective
                        )
                    }
                });
            }
        }

        // ========================================
        // 2. 강건 SA
        // ========================================

        else if (algorithm == "robust-sa") {
            scheduler::RobustAnnealingConfig config;

            config.search.maxEvaluations = budget;

            config.search.seed = seed;

            if (argc == 14) {
                config.robust.scenarioCount =
                    parseNumber<std::size_t>(argv[6]);

                config.robust.seed =
                    parseNumber<std::uint32_t>(argv[7]);

                config.robust.robustnessWeight =
                    parseNumber<double>(argv[8]);

                config.robust.tailWeight =
                    parseNumber<double>(argv[9]);

                config.robust.tailFraction =
                    parseNumber<double>(argv[10]);

                config.robust.uncertainty.generalSurgeryCv =
                    parseNumber<double>(argv[11]);

                config.robust.uncertainty.orthopedicsCv =
                    parseNumber<double>(argv[12]);

                config.robust.uncertainty.cardiacSurgeryCv =
                    parseNumber<double>(argv[13]);
            }

            auto run =
                scheduler::RobustSimulatedAnnealingScheduler(
                    config
                ).runWithTrace(problem);

            robustObjective =
                static_cast<double>(
                    run.robustEvaluation.objectiveValue
                );

            scenarioEvaluations =
                run.scenarioEvaluations;

            robustness =
                robustnessJson(
                    config,
                    run
                );

            for (const auto& step : run.trace) {
                trace.push_back({
                    {"evaluation", step.evaluation},

                    {
                        "temperature",
                        static_cast<double>(step.temperature)
                    },
                    {
                        "candidateObjective",
                        static_cast<double>(step.candidateObjective)
                    },
                    {
                        "currentObjective",
                        static_cast<double>(step.currentObjective)
                    },
                    {
                        "bestObjective",
                        static_cast<double>(step.bestObjective)
                    },

                    {
                        "candidateNominalObjective",
                        static_cast<double>(
                            step.candidateNominalObjective
                        )
                    },
                    {
                        "currentNominalObjective",
                        static_cast<double>(
                            step.currentNominalObjective
                        )
                    },
                    {
                        "bestNominalObjective",
                        static_cast<double>(
                            step.bestNominalObjective
                        )
                    },

                    {"accepted", step.accepted},

                    {"move", std::string(step.move)}
                });
            }

            result = std::move(run.result);
        }

        // ========================================
        // 3. GA 및 GA-LS
        // ========================================

        else if (
            algorithm == "ga" ||
            algorithm == "ga-ls"
        ) {
            scheduler::GeneticConfig config;

            config.maxEvaluations = budget;

            config.seed = seed;

            config.localSearchTrials =
                algorithm == "ga-ls" ? 1 : 0;

            auto run =
                scheduler::GeneticAlgorithmScheduler(
                    config
                ).runWithTrace(problem);

            result = std::move(run.result);

            for (const auto& step : run.trace) {
                trace.push_back({
                    {"generation", step.generation},

                    {"evaluation", step.evaluations},

                    {
                        "bestObjective",
                        static_cast<double>(
                            step.bestObjective
                        )
                    }
                });
            }
        }

        // ========================================
        // 4. 기존 Baseline 알고리즘
        // ========================================

        else {
            auto solver =
                scheduler::SchedulerFactory::create(
                    algorithm,
                    budget
                );

            result =
                solver->run(problem);
        }

        const auto finished =
            std::chrono::steady_clock::now();

        const double elapsedMs =
            std::chrono::duration<double, std::milli>(
                finished - started
            ).count();

        // ========================================
        // 5. 일정 검증
        // ========================================

        scheduler::ConstraintValidator validator;

        const auto validation =
            validator.validate(
                problem,
                result.decoded.schedule,
                false
            );

        if (!validation.isValid()) {
            for (
                const auto& violation :
                validation.violations
            ) {
                std::cerr
                    << "[VIOLATION] "
                    << violation
                    << '\n';
            }

            throw std::runtime_error(
                "Invalid schedule generated"
            );
        }

        // ========================================
        // 6. 일정 JSON 변환
        // ========================================

        auto schedule =
            result.decoded.schedule;

        std::sort(
            schedule.entries.begin(),
            schedule.entries.end(),
            [](const auto& a, const auto& b) {
                if (a.start != b.start) {
                    return a.start < b.start;
                }

                if (a.roomId != b.roomId) {
                    return a.roomId < b.roomId;
                }

                return a.surgeryId < b.surgeryId;
            }
        );

        json entries = json::array();

        for (const auto& entry : schedule.entries) {
            entries.push_back({
                {"surgeryId", entry.surgeryId},
                {"roomId", entry.roomId},
                {"surgeonId", entry.surgeonId},

                {"nurseIds", entry.nurseIds},
                {"equipmentIds", entry.equipmentIds},

                {"start", entry.start},
                {"end", entry.end}
            });
        }

        // ========================================
        // 7. 기존 확정적 평가 지표
        // ========================================

        const auto& m =
            result.evaluation.metrics;

        json metricsJson = {
            {"totalSurgeries", m.totalSurgeries},

            {"assignedSurgeries", m.assignedSurgeries},
            {"unassignedSurgeries", m.unassignedSurgeries},
            {"unassignedEmergency", m.unassignedEmergency},

            {"surgeryMinutes", m.surgeryMinutes},

            {"completionPercent", m.completionPercent()},
            {"utilizationPercent", m.utilizationPercent()},

            {"idleMinutes", m.idleMinutes},
            {"turnoverMinutes", m.turnoverMinutes},

            {
                "totalOvertimeMinutes",
                m.totalOvertimeMinutes()
            },

            {
                "electiveWaitingMinutes",
                m.electiveWaitingMinutes
            },
            {
                "emergencyWaitingMinutes",
                m.emergencyWaitingMinutes
            },

            {"makespanMinutes", m.makespanMinutes}
        };

        // ========================================
        // 8. 기존 JSON 계약 유지
        // ========================================

        json output = {
            {"schemaVersion", 1},

            {"problemId", problem.id},
            {"algorithm", algorithm},

            {"status", "FEASIBLE"},
            {"verified", true},
            {"provenOptimal", false},

            // 모든 알고리즘에서 확정적 비용을 저장한다.
            {
                "objective",
                static_cast<double>(
                    result.evaluation.objectiveValue
                )
            },

            {"bestBound", nullptr},

            {"assigned", m.assignedSurgeries},
            {"unassigned", m.unassignedSurgeries},

            {
                "unassignedSurgeryIds",
                result.decoded.unassignedSurgeryIds
            },

            {
                "candidateEvaluations",
                result.candidateEvaluations
            },

            {"elapsedMs", elapsedMs},

            {"budget", budget},
            {"seed", seed},

            {"metrics", metricsJson},

            {"schedule", {
                {"instanceId", schedule.instanceId},
                {"entries", entries}
            }},

            {"trace", trace}
        };

        // ========================================
        // 9. robust-sa 전용 지표
        // ========================================

        if (algorithm == "robust-sa") {
            output["robustObjective"] =
                robustObjective;

            output["scenarioEvaluations"] =
                scenarioEvaluations;

            output["traceObjective"] =
                "robust";

            output["robustness"] =
                std::move(robustness);
        }

        // ========================================
        // 10. 결과 저장
        // ========================================

        if (!outputPath.parent_path().empty()) {
            fs::create_directories(
                outputPath.parent_path()
            );
        }

        std::ofstream file(outputPath);

        if (!file) {
            throw std::runtime_error(
                "Cannot open output file"
            );
        }

        file
            << output.dump(4)
            << '\n';

        file.close();

        if (!file) {
            throw std::runtime_error(
                "Failed to write output file"
            );
        }

        std::cout
            << "[SUCCESS] Schedule generated\n"

            << "Problem   : "
            << problem.id << '\n'

            << "Algorithm : "
            << algorithm << '\n'

            << "Assigned  : "
            << m.assignedSurgeries << '\n'

            << "Objective : "
            << result.evaluation.objectiveValue << '\n';

        if (algorithm == "robust-sa") {
            std::cout
                << "Robust objective     : "
                << robustObjective << '\n'

                << "Scenario evaluations : "
                << scenarioEvaluations << '\n';
        }

        std::cout
            << "Elapsed   : "
            << elapsedMs
            << " ms\n"

            << "Output    : "
            << outputPath.string()
            << '\n';

        return 0;

    } catch (const std::exception& exception) {
        std::cerr
            << "[ERROR] "
            << exception.what()
            << '\n';

        return 1;
    }
}