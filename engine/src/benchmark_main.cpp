#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/BaselineSchedulers.hpp"

#include <charconv>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

using namespace oroptima;

namespace {

// Greedy 후보 평가 횟수 파싱
std::size_t parseBudget(std::string_view text)
{
    std::size_t budget{};

    const auto* end =
        text.data() + text.size();

    const auto result =
        std::from_chars(
            text.data(),
            end,
            budget
        );

    if (
        result.ec != std::errc{} ||
        result.ptr != end ||
        budget == 0
    ) {
        throw std::invalid_argument(
            "Invalid greedy budget"
        );
    }

    return budget;
}

// CSV 헤더 출력
void printHeader()
{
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
}

// 개별 알고리즘 벤치마크
void runBenchmark(
    const model::ProblemInstance& problem,
    std::string_view algorithm,
    std::size_t greedyBudget
) {
    // 알고리즘 객체 생성
    auto scheduler =
        scheduler::SchedulerFactory::create(
            algorithm,
            greedyBudget
        );

    // 실행시간 측정 시작
    const auto start =
        std::chrono::steady_clock::now();

    // 스케줄링 알고리즘 실행
    const auto result =
        scheduler->run(problem);

    // 실행시간 측정 종료
    const auto finish =
        std::chrono::steady_clock::now();

    // 밀리초 단위 실행시간 계산
    const double elapsed =
        std::chrono::duration<
            double,
            std::milli
        >(finish - start).count();

    const auto& m =
        result.evaluation.metrics;

    // CSV 형식 결과 출력
    std::cout
        << scheduler->name() << ','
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
    if (argc < 2 || argc > 4) {
        std::cerr
            << "Usage: oroptima_benchmark "
            << "<problem.json> "
            << "[all|fifo|spt|priority|greedy] "
            << "[greedy_budget]\n";

        return 1;
    }

    try {
        // 실행할 알고리즘
        const std::string_view selected =
            argc >= 3 ? argv[2] : "all";

        // Greedy 탐색 예산
        const std::size_t greedyBudget =
            argc == 4
                ? parseBudget(argv[3])
                : 16;

        if (
            argc == 4 &&
            selected != "all" &&
            selected != "greedy"
        ) {
            throw std::invalid_argument(
                "Budget is only for all or greedy"
            );
        }

        std::vector<std::string_view> algorithms;

        // 전체 알고리즘 실행
        if (selected == "all") {
            algorithms = {
                "fifo",
                "spt",
                "priority",
                "greedy"
            };
        }
        else {
            // 알고리즘 이름 유효성 확인
            (void)scheduler::SchedulerFactory::create(
                selected,
                greedyBudget
            );

            algorithms = {selected};
        }

        // JSON 데이터는 한 번만 읽는다.
        const auto problem =
            io::ProblemJson::read(argv[1]);

        std::cerr
            << "Problem ID: "
            << problem.id << '\n'
            << "Greedy budget: "
            << greedyBudget << '\n';

        std::cout
            << std::fixed
            << std::setprecision(6);

        printHeader();

        // 동일한 문제에서 알고리즘 비교
        for (const auto algorithm : algorithms) {
            runBenchmark(
                problem,
                algorithm,
                greedyBudget
            );
        }

        return 0;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[ERROR] "
            << e.what() << '\n';

        return 1;
    }
}