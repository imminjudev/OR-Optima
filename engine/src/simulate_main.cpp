#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/simulation/MonteCarloSimulator.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

using namespace oroptima;
using namespace oroptima::model;
using namespace oroptima::simulation;

using json = nlohmann::json;

namespace fs = std::filesystem;

namespace {

// ========================================
// CLI 사용법
// ========================================

void usage() {
    std::cout
        << "Usage: oroptima_simulate "
        << "<problem.json> "
        << "<solution.json> "
        << "<output.json> "
        << "[<trials> <seed> "
        << "[<generalCv> <orthopedicsCv> <cardiacCv>]]\n";
}

// ========================================
// 입력값 파싱
// ========================================

template<class T>
T parseNumber(
    std::string_view text,
    const char* name
) {
    T value{};

    const auto* end =
        text.data() + text.size();

    const auto parsed =
        std::from_chars(
            text.data(),
            end,
            value
        );

    if (
        parsed.ec != std::errc{} ||
        parsed.ptr != end
    ) {
        throw std::invalid_argument(
            std::string("Invalid argument: ") + name
        );
    }

    return value;
}

int readInt(
    const json& value,
    const char* name
) {
    if (value.is_number_unsigned()) {
        const auto n =
            value.get<std::uint64_t>();

        if (
            n <= static_cast<std::uint64_t>(
                std::numeric_limits<int>::max()
            )
        ) {
            return static_cast<int>(n);
        }

    } else if (value.is_number_integer()) {
        const auto n =
            value.get<std::int64_t>();

        if (
            n >= std::numeric_limits<int>::min() &&
            n <= std::numeric_limits<int>::max()
        ) {
            return static_cast<int>(n);
        }
    }

    throw std::invalid_argument(
        std::string("Invalid integer field: ") + name
    );
}

double number(long double value) {
    const auto converted =
        static_cast<double>(value);

    if (!std::isfinite(converted)) {
        throw std::overflow_error(
            "JSON numeric value overflow"
        );
    }

    return converted;
}

// ========================================
// JSON 입출력
// ========================================

json readJson(const fs::path& path) {
    std::ifstream input(path);

    if (!input) {
        throw std::runtime_error(
            "Cannot open input: " + path.string()
        );
    }

    return json::parse(input);
}

void protectInput(
    const fs::path& input,
    const fs::path& output
) {
    if (
        fs::exists(input) &&
        fs::exists(output) &&
        fs::equivalent(input, output)
    ) {
        throw std::invalid_argument(
            "Input and output paths must differ"
        );
    }
}

void writeJson(
    const fs::path& path,
    const json& document
) {
    if (!path.parent_path().empty()) {
        fs::create_directories(
            path.parent_path()
        );
    }

    std::ofstream output(path);

    if (!output) {
        throw std::runtime_error(
            "Cannot open output: " + path.string()
        );
    }

    output
        << std::setw(2)
        << document
        << '\n';

    output.close();

    if (!output) {
        throw std::runtime_error(
            "Failed to write output"
        );
    }
}

// ========================================
// 기존 솔버 결과 파싱
// ========================================

struct SourcePlan {
    std::string algorithm;
    Schedule schedule;
};

SourcePlan parseSolution(
    const json& document,
    const ProblemInstance& problem
) {
    const auto& version =
        document.at("schemaVersion");

    if (
        !version.is_number_integer() ||
        version != 1
    ) {
        throw std::invalid_argument(
            "Unsupported solution schema version"
        );
    }

    if (
        document.at("problemId").get<Id>() !=
            problem.id
    ) {
        throw std::invalid_argument(
            "Solution problem ID mismatch"
        );
    }

    const auto status =
        document.at("status").get<std::string>();

    if (
        status != "FEASIBLE" &&
        status != "OPTIMAL"
    ) {
        throw std::invalid_argument(
            "Solution has no feasible schedule"
        );
    }

    SourcePlan source;

    source.algorithm =
        document.at("algorithm").get<std::string>();

    if (
        source.algorithm.empty() ||
        source.algorithm == "dynamic" ||
        document.contains("currentTime")
    ) {
        throw std::invalid_argument(
            "A static scheduling result is required"
        );
    }

    // 원본 solver 결과의 verified는 선택적인 필드다.
    if (
        document.contains("verified") &&
        !document.at("verified").get<bool>()
    ) {
        throw std::invalid_argument(
            "Source solution is marked unverified"
        );
    }

    const auto& schedule =
        document.at("schedule");

    source.schedule.instanceId =
        schedule.at("instanceId").get<Id>();

    if (
        source.schedule.instanceId !=
            problem.id
    ) {
        throw std::invalid_argument(
            "Schedule instance ID mismatch"
        );
    }

    const auto& entries =
        schedule.at("entries");

    if (!entries.is_array()) {
        throw std::invalid_argument(
            "Schedule entries must be an array"
        );
    }

    for (const auto& entry : entries) {
        if (
            !entry.at("nurseIds").is_array() ||
            !entry.at("equipmentIds").is_array()
        ) {
            throw std::invalid_argument(
                "Resource IDs must be arrays"
            );
        }

        source.schedule.entries.push_back({
            entry.at("surgeryId").get<Id>(),
            entry.at("roomId").get<Id>(),
            entry.at("surgeonId").get<Id>(),

            entry.at("nurseIds")
                .get<std::vector<Id>>(),

            entry.at("equipmentIds")
                .get<std::vector<Id>>(),

            readInt(
                entry.at("start"),
                "start"
            ),

            readInt(
                entry.at("end"),
                "end"
            )
        });
    }

    return source;
}

// ========================================
// 분포 통계 JSON
// ========================================

json distributionJson(
    const DistributionSummary& d
) {
    return {
        {"count", d.count},

        {"mean", number(d.mean)},

        {
            "sampleStdDev",
            d.sampleStdDev
                ? json(number(*d.sampleStdDev))
                : json(nullptr)
        },

        {"minimum", number(d.minimum)},
        {"maximum", number(d.maximum)},

        {"p50", number(d.p50)},
        {"p95", number(d.p95)}
    };
}

// ========================================
// 전체 요약 JSON
// ========================================

json summaryJson(
    const MonteCarloSummary& s
) {
    return {
        {
            "objective",
            distributionJson(s.objective)
        },
        {
            "executedSurgeries",
            distributionJson(s.executedSurgeries)
        },
        {
            "cancelledSurgeries",
            distributionJson(s.cancelledSurgeries)
        },
        {
            "unassignedSurgeries",
            distributionJson(s.unassignedSurgeries)
        },
        {
            "unassignedEmergency",
            distributionJson(s.unassignedEmergency)
        },
        {
            "totalStartDelayMinutes",
            distributionJson(s.totalStartDelayMinutes)
        },
        {
            "maxStartDelayMinutes",
            distributionJson(s.maxStartDelayMinutes)
        },
        {
            "totalFinishDelayMinutes",
            distributionJson(s.totalFinishDelayMinutes)
        },
        {
            "maxFinishDelayMinutes",
            distributionJson(s.maxFinishDelayMinutes)
        },
        {
            "overtimeMinutes",
            distributionJson(s.overtimeMinutes)
        },
        {
            "electiveWaitingMinutes",
            distributionJson(s.electiveWaitingMinutes)
        },
        {
            "emergencyWaitingMinutes",
            distributionJson(s.emergencyWaitingMinutes)
        },
        {
            "makespanMinutes",
            distributionJson(s.makespanMinutes)
        },
        {
            "utilizationPercent",
            distributionJson(s.utilizationPercent)
        },
        {
            "completionPercent",
            distributionJson(s.completionPercent)
        }
    };
}

// ========================================
// 위험도 JSON
// ========================================

json riskJson(
    const MonteCarloRisk& r
) {
    return {
        {
            "anyCancellationProbability",
            r.anyCancellationProbability
        },
        {
            "anyStartDelayProbability",
            r.anyStartDelayProbability
        },
        {
            "anyFinishDelayProbability",
            r.anyFinishDelayProbability
        },
        {
            "anyDelayProbability",
            r.anyDelayProbability
        },
        {
            "anyOvertimeProbability",
            r.anyOvertimeProbability
        },
        {
            "anyUnassignedEmergencyProbability",
            r.anyUnassignedEmergencyProbability
        },
        {
            "allSurgeriesCompletedProbability",
            r.allSurgeriesCompletedProbability
        },
        {
            "allPlannedExecutedProbability",
            r.allPlannedExecutedProbability
        },
        {
            "cancelledSurgeryFraction",
            r.cancelledSurgeryFraction
                ? json(*r.cancelledSurgeryFraction)
                : json(nullptr)
        }
    };
}

// ========================================
// 개별 시행 결과 JSON
// ========================================

json trialJson(
    const MonteCarloTrial& t
) {
    return {
        {"trial", t.trial},

        {
            "sampledTotalDurationMinutes",
            t.sampledTotalDurationMinutes
        },

        {"objective", number(t.objective)},

        {"executedSurgeries", t.executedSurgeries},
        {"cancelledSurgeries", t.cancelledSurgeries},

        {"unassignedSurgeries", t.unassignedSurgeries},
        {"unassignedEmergency", t.unassignedEmergency},

        {
            "plannedDurationOverruns",
            t.plannedDurationOverruns
        },

        {"delayedStarts", t.delayedStarts},
        {"delayedFinishes", t.delayedFinishes},

        {
            "totalStartDelayMinutes",
            t.totalStartDelayMinutes
        },
        {
            "maxStartDelayMinutes",
            t.maxStartDelayMinutes
        },
        {
            "totalFinishDelayMinutes",
            t.totalFinishDelayMinutes
        },
        {
            "maxFinishDelayMinutes",
            t.maxFinishDelayMinutes
        },

        {"overtimeMinutes", t.overtimeMinutes},

        {
            "electiveWaitingMinutes",
            t.electiveWaitingMinutes
        },
        {
            "emergencyWaitingMinutes",
            t.emergencyWaitingMinutes
        },

        {"makespanMinutes", t.makespanMinutes},

        {"utilizationPercent", t.utilizationPercent},
        {"completionPercent", t.completionPercent}
    };
}

// ========================================
// 기존 확정적 일정 평가 결과
// ========================================

json plannedJson(
    const scheduler::EvaluationResult& value
) {
    const auto& m = value.metrics;

    return {
        {"objective", number(value.objectiveValue)},

        {"weightedCost", number(value.weightedCost)},

        {
            "unassignedPenalty",
            number(value.unassignedPenalty)
        },

        {"metrics", {
            {"totalSurgeries", m.totalSurgeries},

            {"assignedSurgeries", m.assignedSurgeries},
            {"unassignedSurgeries", m.unassignedSurgeries},

            {"unassignedEmergency", m.unassignedEmergency},

            {"surgeryMinutes", m.surgeryMinutes},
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

            {"makespanMinutes", m.makespanMinutes},

            {
                "utilizationPercent",
                m.utilizationPercent()
            },
            {
                "completionPercent",
                m.completionPercent()
            }
        }}
    };
}

// ========================================
// 최종 결과 JSON 구성
// ========================================

json resultJson(
    const ProblemInstance& problem,
    const SourcePlan& source,
    const MonteCarloResult& r,
    double elapsedMs
) {
    json trials = json::array();

    for (const auto& t : r.trials) {
        trials.push_back(
            trialJson(t)
        );
    }

    return {
        {"schemaVersion", 1},

        {"simulationType", "monte-carlo"},
        {"executionPolicy", "right-shift-offline"},

        {"problemId", problem.id},
        {"algorithm", source.algorithm},

        {"status", "COMPLETED"},
        {"verified", true},

        {"elapsedMs", elapsedMs},

        {"config", {
            {"trials", r.config.trials},
            {"seed", r.config.seed},

            {"uncertainty", {
                {
                    "generalSurgeryCv",
                    r.config.uncertainty.generalSurgeryCv
                },
                {
                    "orthopedicsCv",
                    r.config.uncertainty.orthopedicsCv
                },
                {
                    "cardiacSurgeryCv",
                    r.config.uncertainty.cardiacSurgeryCv
                }
            }}
        }},

        {"completedTrials", r.trials.size()},

        {"planned", plannedJson(r.plannedEvaluation)},

        {"summary", summaryJson(r.summary)},

        {"risk", riskJson(r.risk)},

        {"trials", std::move(trials)}
    };
}

} // anonymous namespace

// ========================================
// Main
// ========================================

int main(int argc, char* argv[]) {
    if (
        argc == 2 &&
        std::string_view(argv[1]) == "--help"
    ) {
        usage();

        return 0;
    }

    if (
        argc != 4 &&
        argc != 6 &&
        argc != 9
    ) {
        usage();

        return 1;
    }

    try {
        const fs::path problemPath(argv[1]);
        const fs::path solutionPath(argv[2]);
        const fs::path outputPath(argv[3]);

        // 원본 입력 파일 덮어쓰기 방지
        protectInput(
            problemPath,
            outputPath
        );

        protectInput(
            solutionPath,
            outputPath
        );

        // 시뮬레이션 설정
        MonteCarloConfig config;

        if (argc >= 6) {
            config.trials =
                parseNumber<std::size_t>(
                    argv[4],
                    "trials"
                );

            config.seed =
                parseNumber<std::uint32_t>(
                    argv[5],
                    "seed"
                );
        }

        if (argc == 9) {
            config.uncertainty.generalSurgeryCv =
                parseNumber<double>(
                    argv[6],
                    "generalCv"
                );

            config.uncertainty.orthopedicsCv =
                parseNumber<double>(
                    argv[7],
                    "orthopedicsCv"
                );

            config.uncertainty.cardiacSurgeryCv =
                parseNumber<double>(
                    argv[8],
                    "cardiacCv"
                );
        }

        // 원본 문제 및 기존 일정 로딩
        const auto problem =
            io::ProblemJson::read(problemPath);

        const auto source =
            parseSolution(
                readJson(solutionPath),
                problem
            );

        // Monte Carlo 실행시간 측정
        const auto begin =
            std::chrono::steady_clock::now();

        const auto result =
            MonteCarloSimulator{}.run(
                problem,
                source.schedule,
                config
            );

        const auto elapsedMs =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - begin
            ).count();

        // 결과 저장
        writeJson(
            outputPath,
            resultJson(
                problem,
                source,
                result,
                elapsedMs
            )
        );

        // 콘솔 출력
        std::cout
            << "========================================\n"
            << " OR-Optima Monte Carlo Simulator\n"
            << "========================================\n"

            << std::fixed
            << std::setprecision(3)

            << "Problem           : "
            << problem.id << '\n'

            << "Algorithm         : "
            << source.algorithm << '\n'

            << "Trials            : "
            << result.trials.size() << '\n'

            << "Seed              : "
            << config.seed << '\n'

            << "Planned objective : "
            << result.plannedEvaluation.objectiveValue << '\n'

            << "Mean objective    : "
            << result.summary.objective.mean << '\n'

            << "P95 objective     : "
            << result.summary.objective.p95 << '\n'

            << "Mean overtime     : "
            << result.summary.overtimeMinutes.mean
            << " min\n"

            << "Cancellation risk : "
            << 100 * result.risk.anyCancellationProbability
            << "%\n"

            << "Delay risk        : "
            << 100 * result.risk.anyDelayProbability
            << "%\n"

            << "All completed     : "
            << 100 * result.risk.allSurgeriesCompletedProbability
            << "%\n"

            << "Elapsed           : "
            << elapsedMs
            << " ms\n"

            << "Output            : "
            << outputPath.string() << '\n'

            << "[SUCCESS] Simulation completed.\n";

        return 0;

    } catch (const std::exception& e) {
        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}