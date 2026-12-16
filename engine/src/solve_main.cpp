#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/BaselineSchedulers.hpp"
#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"
#include "oroptima/scheduler/GeneticAlgorithmScheduler.hpp"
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

using namespace oroptima;
using json = nlohmann::json;

namespace fs = std::filesystem;

template<class T>
T parseNumber(std::string_view text)
{
    T value{};

    const auto* end = text.data() + text.size();

    const auto result = std::from_chars(
        text.data(),
        end,
        value
    );

    if (result.ec != std::errc{} ||
        result.ptr != end) {
        throw std::invalid_argument(
            "Invalid numeric argument"
        );
    }

    return value;
}

int main(int argc, char* argv[])
{
    if (argc != 6) {

        std::cerr
            << "Usage: oroptima_solve "
            << "<problem.json> "
            << "<algorithm> "
            << "<output.json> "
            << "<budget> <seed>\n";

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

        if (fs::exists(outputPath) &&
            fs::equivalent(inputPath, outputPath)) {

            throw std::invalid_argument(
                "Input and output paths must differ"
            );
        }

        // 1. 문제 인스턴스 로딩
        const auto problem =
            io::ProblemJson::read(inputPath);

        scheduler::SchedulerResult result;

        json trace = json::array();

        const auto started =
            std::chrono::steady_clock::now();

        // 2. SA 실행
        if (algorithm == "sa") {

            scheduler::AnnealingConfig config;

            config.maxEvaluations = budget;
            config.seed = seed;

            scheduler::SimulatedAnnealingScheduler solver(
                config
            );

            auto run = solver.runWithTrace(problem);

            result = std::move(run.result);

            for (const auto& step : run.trace) {

                trace.push_back({

                    {"evaluation", step.evaluation},

                    {"bestObjective",
                        static_cast<double>(
                            step.bestObjective
                        )}
                });
            }
        }

        // 3. GA 및 GA-LS 실행
        else if (
            algorithm == "ga" ||
            algorithm == "ga-ls"
        ) {

            scheduler::GeneticConfig config;

            config.maxEvaluations = budget;
            config.seed = seed;

            config.localSearchTrials =
                algorithm == "ga-ls" ? 1 : 0;

            scheduler::GeneticAlgorithmScheduler solver(
                config
            );

            auto run = solver.runWithTrace(problem);

            result = std::move(run.result);

            for (const auto& step : run.trace) {

                trace.push_back({

                    {"generation", step.generation},

                    {"evaluation", step.evaluations},

                    {"bestObjective",
                        static_cast<double>(
                            step.bestObjective
                        )}
                });
            }
        }

        // 4. Baseline 알고리즘 실행
        else {

            auto solver =
                scheduler::SchedulerFactory::create(
                    algorithm,
                    budget
                );

            result = solver->run(problem);
        }

        const auto finished =
            std::chrono::steady_clock::now();

        const double elapsedMs =
            std::chrono::duration<double, std::milli>(
                finished - started
            ).count();

        // 5. 스케줄 제약조건 검증
        scheduler::ConstraintValidator validator;

        const auto validation = validator.validate(
            problem,
            result.decoded.schedule,
            false
        );

        if (!validation.isValid()) {

            for (const auto& violation :
                validation.violations) {

                std::cerr
                    << "[VIOLATION] "
                    << violation
                    << '\n';
            }

            throw std::runtime_error(
                "Invalid schedule generated"
            );
        }

        // 6. 실제 수술 배정 일정 변환
        auto schedule = result.decoded.schedule;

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

        // 7. 성능 지표
        const auto& metrics =
            result.evaluation.metrics;

        json metricsJson = {

            {"totalSurgeries",
                metrics.totalSurgeries},

            {"assignedSurgeries",
                metrics.assignedSurgeries},

            {"unassignedSurgeries",
                metrics.unassignedSurgeries},

            {"unassignedEmergency",
                metrics.unassignedEmergency},

            {"surgeryMinutes",
                metrics.surgeryMinutes},

            {"completionPercent",
                metrics.completionPercent()},

            {"utilizationPercent",
                metrics.utilizationPercent()},

            {"idleMinutes",
                metrics.idleMinutes},

            {"turnoverMinutes",
                metrics.turnoverMinutes},

            {"totalOvertimeMinutes",
                metrics.totalOvertimeMinutes()},

            {"electiveWaitingMinutes",
                metrics.electiveWaitingMinutes},

            {"emergencyWaitingMinutes",
                metrics.emergencyWaitingMinutes},

            {"makespanMinutes",
                metrics.makespanMinutes}
        };

        // 8. 최종 결과 JSON 구성
        json output = {

            {"schemaVersion", 1},

            {"problemId", problem.id},
            {"algorithm", algorithm},

            {"status", "FEASIBLE"},
            {"provenOptimal", false},

            {"objective",
                static_cast<double>(
                    result.evaluation.objectiveValue
                )},

            {"bestBound", nullptr},

            {"assigned",
                metrics.assignedSurgeries},

            {"unassigned",
                metrics.unassignedSurgeries},

            {"unassignedSurgeryIds",
                result.decoded.unassignedSurgeryIds},

            {"candidateEvaluations",
                result.candidateEvaluations},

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

        // 9. 결과 파일 저장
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

        file << output.dump(4) << '\n';

        file.close();

        if (!file) {
            throw std::runtime_error(
                "Failed to write output file"
            );
        }

        std::cout
            << "[SUCCESS] Schedule generated\n"
            << "Problem   : " << problem.id << '\n'
            << "Algorithm : " << algorithm << '\n'
            << "Assigned  : "
            << metrics.assignedSurgeries << '\n'
            << "Objective : "
            << result.evaluation.objectiveValue << '\n'
            << "Elapsed   : "
            << elapsedMs << " ms\n"
            << "Output    : "
            << outputPath.string() << '\n';

        return 0;
    }

    catch (const std::exception& exception) {

        std::cerr
            << "[ERROR] "
            << exception.what()
            << '\n';

        return 1;
    }
}