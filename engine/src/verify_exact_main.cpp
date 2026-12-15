#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/ExactSolutionValidator.hpp"

#include <nlohmann/json.hpp>

#include <exception>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace oroptima;
using json = nlohmann::json;

int main(int argc, char* argv[])
{
    if (argc != 3) {

        std::cerr
            << "Usage: oroptima_verify_exact "
            << "<problem.json> <exact_result.json>\n";

        return 1;
    }

    try {

        // 1. 원본 문제 읽기
        const auto problem =
            io::ProblemJson::read(argv[1]);

        // 2. CP-SAT 결과 읽기
        std::ifstream file(argv[2]);

        if (!file) {
            throw std::runtime_error(
                "Cannot open exact result file"
            );
        }

        std::ostringstream buffer;

        buffer << file.rdbuf();

        // 3. C++ 교차 검증 실행
        scheduler::ExactSolutionValidator validator;

        const auto result =
            validator.verify(
                problem,
                buffer.str()
            );

        const auto& m =
            result.evaluation.metrics;

        // 4. 검증 결과 JSON 생성
        const json output = {

            {"verified", true},

            {"problem_id", problem.id},

            {"algorithm", "CP-SAT"},

            {"status", result.status},

            {"proven_optimal", result.provenOptimal},

            {"objective",
                static_cast<double>(
                    result.evaluation.objectiveValue
                )},

            {"reported_objective",
                static_cast<double>(
                    result.reportedObjective
                )},

            {"best_bound", result.bestBound},

            {"assigned", m.assignedSurgeries},

            {"unassigned", m.unassignedSurgeries},

            {"unassigned_emergency",
                m.unassignedEmergency},

            {"completion_pct",
                m.completionPercent()},

            {"utilization_pct",
                m.utilizationPercent()},

            {"idle_min", m.idleMinutes},

            {"overtime_resource_min",
                m.totalOvertimeMinutes()},

            {"elective_wait_min",
                m.electiveWaitingMinutes},

            {"emergency_wait_min",
                m.emergencyWaitingMinutes}
        };

        // 표준 출력: 자동화 프로그램용 JSON
        std::cout
            << output.dump(4)
            << '\n';

        // 표준 오류: 사용자 확인 메시지
        std::cerr
            << "[SUCCESS] Exact solution verified.\n"
            << "[SUCCESS] Python and C++ objectives match.\n";

        return 0;
    }
    catch (const std::exception& e) {

        std::cerr
            << "[ERROR] "
            << e.what()
            << '\n';

        return 1;
    }
}