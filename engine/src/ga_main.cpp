#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/GeneticAlgorithmScheduler.hpp"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <system_error>

using namespace oroptima;

namespace fs = std::filesystem;

namespace {

// 실행 인자 변환
template<class T>
T parseNumber(std::string_view text)
{
    T value{};

    const auto* end =
        text.data() + text.size();

    const auto result = std::from_chars(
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

// 수렴 기록 저장
void saveTrace(
    const fs::path& path,
    const std::vector<scheduler::GeneticStep>& trace
) {
    if (!path.parent_path().empty()) {

        fs::create_directories(
            path.parent_path()
        );
    }

    std::ofstream file(path);

    if (!file) {
        throw std::runtime_error(
            "Cannot open trace output"
        );
    }

    file << std::setprecision(
        std::numeric_limits<long double>
            ::max_digits10
    );

    file
        << "generation,"
        << "evaluations,"
        << "best_objective\n";

    for (const auto& step : trace) {

        file
            << step.generation << ','
            << step.evaluations << ','
            << step.bestObjective << '\n';
    }

    if (!file) {
        throw std::runtime_error(
            "Failed to write trace"
        );
    }
}

// 벤치마크 결과 출력
void printResult(
    std::string_view name,
    const scheduler::SchedulerResult& result,
    double elapsed
) {
    const auto& m =
        result.evaluation.metrics;

    std::cout
        << "algorithm,"
        << "assigned,"
        << "unassigned,"
        << "unassigned_emergency,"
        << "completion_pct,"
        << "utilization_pct,"
        << "idle_min,"
        << "overtime_resource_min,"
        << "elective_wait_min,"
        << "emergency_wait_min,"
        << "objective,"
        << "candidates,"
        << "elapsed_ms\n";

    std::cout
        << std::fixed
        << std::setprecision(6)

        << name << ','
        << m.assignedSurgeries << ','
        << m.unassignedSurgeries << ','
        << m.unassignedEmergency << ','
        << m.completionPercent() << ','
        << m.utilizationPercent() << ','
        << m.idleMinutes << ','
        << m.totalOvertimeMinutes() << ','
        << m.electiveWaitingMinutes << ','
        << m.emergencyWaitingMinutes << ','
        << result.evaluation.objectiveValue << ','
        << result.candidateEvaluations << ','
        << elapsed << '\n';
}

} // anonymous namespace

int main(int argc, char* argv[])
{
    if (argc < 2 || argc > 9) {

        std::cerr
            << "Usage: oroptima_ga "
            << "<problem.json> "
            << "[budget] [seed] [population] "
            << "[mutation_rate] "
            << "[local_search_trials] "
            << "[tournament_size] [trace.csv]\n";

        return 1;
    }

    try {
        // 1. GA 파라미터 설정
        scheduler::GeneticConfig config;

        if (argc >= 3) {
            config.maxEvaluations =
                parseNumber<std::size_t>(argv[2]);
        }

        if (argc >= 4) {
            config.seed =
                parseNumber<std::uint32_t>(argv[3]);
        }

        if (argc >= 5) {
            config.populationSize =
                parseNumber<std::size_t>(argv[4]);
        }

        if (argc >= 6) {
            config.mutationRate =
                parseNumber<double>(argv[5]);
        }

        if (argc >= 7) {
            config.localSearchTrials =
                parseNumber<std::size_t>(argv[6]);
        }

        if (argc >= 8) {
            config.tournamentSize =
                parseNumber<std::size_t>(argv[7]);
        }

        const bool recordTrace = argc == 9;

        const fs::path inputPath(argv[1]);

        if (
            recordTrace &&
            fs::exists(argv[8]) &&
            fs::equivalent(inputPath, argv[8])
        ) {
            throw std::invalid_argument(
                "Trace path must differ from input"
            );
        }

        // 2. 입력 데이터 읽기
        const auto problem =
            io::ProblemJson::read(inputPath);

        // 3. GA 객체 생성
        scheduler::GeneticAlgorithmScheduler ga(
            config
        );

        std::cerr
            << "Problem ID: "
            << problem.id << '\n'

            << "Algorithm: "
            << ga.name() << '\n'

            << "Budget: "
            << config.maxEvaluations << '\n'

            << "Seed: "
            << config.seed << '\n'

            << "Population: "
            << config.populationSize << '\n'

            << "Mutation Rate: "
            << config.mutationRate << '\n'

            << "Local Search Trials: "
            << config.localSearchTrials << '\n'

            << "Tournament Size: "
            << config.tournamentSize << '\n';

        // 4. 실행시간 측정 시작
        const auto start =
            std::chrono::steady_clock::now();

        scheduler::GeneticRun run;

        // 5. GA 실행
        if (recordTrace) {

            run = ga.runWithTrace(problem);
        }
        else {

            run.result = ga.run(problem);
        }

        const auto finish =
            std::chrono::steady_clock::now();

        const double elapsed =
            std::chrono::duration<
                double,
                std::milli
            >(finish - start).count();

        // 6. 수렴 과정 저장
        if (recordTrace) {

            saveTrace(
                argv[8],
                run.trace
            );

            std::cerr
                << "Trace saved: "
                << argv[8] << '\n';
        }

        // 7. 최종 결과 출력
        printResult(
            ga.name(),
            run.result,
            elapsed
        );

        return 0;
    }
    catch (const std::exception& e) {

        std::cerr
            << "[ERROR] "
            << e.what() << '\n';

        return 1;
    }
}