#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/SimulatedAnnealingScheduler.hpp"

#include <charconv>
#include <chrono>
#include <exception>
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

// 실행 인자 숫자 변환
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

// 수렴 과정 CSV 저장
void saveTrace(
    const fs::path& path,
    const std::vector<
        scheduler::AnnealingStep
    >& trace
) {
    if (!path.parent_path().empty()) {

        fs::create_directories(
            path.parent_path()
        );
    }

    std::ofstream file(path);

    if (!file) {
        throw std::runtime_error(
            "Cannot open trace output file"
        );
    }

    file << std::setprecision(
        std::numeric_limits<long double>
            ::max_digits10
    );

    file
        << "evaluation,"
        << "temperature,"
        << "candidate_objective,"
        << "current_objective,"
        << "best_objective,"
        << "accepted,"
        << "move\n";

    for (const auto& step : trace) {

        file
            << step.evaluation << ','
            << step.temperature << ','
            << step.candidateObjective << ','
            << step.currentObjective << ','
            << step.bestObjective << ','
            << (step.accepted ? 1 : 0) << ','
            << step.move << '\n';
    }

    if (!file) {
        throw std::runtime_error(
            "Failed to write trace"
        );
    }
}

// 벤치마크 결과 출력
void printResult(
    const scheduler::SchedulerResult& result,
    double elapsed
) {
    const auto& m =
        result.evaluation.metrics;

    // 기존 Baseline Benchmark와 동일한 형식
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

        << "SA" << ','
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
    if (argc < 2 || argc > 7) {

        std::cerr
            << "Usage: oroptima_sa "
            << "<problem.json> "
            << "[budget] [seed] "
            << "[initial_temperature] "
            << "[cooling_rate] "
            << "[trace.csv]\n";

        return 1;
    }

    try {

        // 1. SA 설정
        scheduler::AnnealingConfig config;

        if (argc >= 3) {
            config.maxEvaluations =
                parseNumber<std::size_t>(argv[2]);
        }

        if (argc >= 4) {
            config.seed =
                parseNumber<std::uint32_t>(argv[3]);
        }

        if (argc >= 5) {
            config.initialTemperature =
                parseNumber<double>(argv[4]);
        }

        if (argc >= 6) {
            config.coolingRate =
                parseNumber<double>(argv[5]);
        }

        const bool recordTrace = argc == 7;

        const fs::path inputPath(argv[1]);

        if (
            recordTrace &&
            fs::exists(argv[6]) &&
            fs::equivalent(inputPath, argv[6])
        ) {
            throw std::invalid_argument(
                "Trace path must differ from input path"
            );
        }

        // 2. 입력 데이터 로딩
        const auto problem =
            io::ProblemJson::read(inputPath);

        // 3. SA 객체 생성
        scheduler::SimulatedAnnealingScheduler sa(
            config
        );

        std::cerr
            << "Problem ID: "
            << problem.id << '\n'

            << "Algorithm: SA\n"

            << "Budget: "
            << config.maxEvaluations << '\n'

            << "Seed: "
            << config.seed << '\n'

            << "Initial Temperature: "
            << config.initialTemperature << '\n'

            << "Cooling Rate: "
            << config.coolingRate << '\n';

        // 4. 실행시간 측정 시작
        const auto start =
            std::chrono::steady_clock::now();

        scheduler::AnnealingRun run;

        // 5. SA 실행
        if (recordTrace) {
            run = sa.runWithTrace(problem);
        }
        else {
            run.result = sa.run(problem);
        }

        const auto finish =
            std::chrono::steady_clock::now();

        const double elapsed =
            std::chrono::duration<
                double,
                std::milli
            >(finish - start).count();

        // 6. 수렴 기록 저장
        if (recordTrace) {

            saveTrace(
                argv[6],
                run.trace
            );

            std::cerr
                << "Trace saved: "
                << argv[6] << '\n';
        }

        // 7. 성능 평가 결과 출력
        printResult(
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