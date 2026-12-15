#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/ScheduleDecoder.hpp"
#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <exception>
#include <iomanip>
#include <iostream>
#include <vector>

using namespace oroptima;

int main(int argc, char* argv[])
{
    if (argc != 2) {
        std::cerr
            << "Usage: oroptima_evaluate "
            << "<problem.json>\n";

        return 1;
    }

    try {

        // =========================
        // 1. 문제 데이터 읽기
        // =========================

        const auto problem =
            io::ProblemJson::read(argv[1]);

        // =========================
        // 2. 수술 순열 생성
        // =========================

        std::vector<model::Id> order;

        for (const auto& surgery : problem.surgeries) {
            order.push_back(surgery.id);
        }

        // =========================
        // 3. 일정 생성
        // =========================

        scheduler::ScheduleDecoder decoder;

        const auto decoded =
            decoder.decode(
                problem,
                order
            );

        // =========================
        // 4. 일정 성능 평가
        // =========================

        scheduler::ObjectiveEvaluator evaluator;

        const auto result =
            evaluator.evaluate(
                problem,
                decoded.schedule
            );

        const auto& m = result.metrics;

        std::cout
            << std::fixed
            << std::setprecision(2);

        // =========================
        // 5. 평가 결과 출력
        // =========================

        std::cout
            << "====================================\n"
            << " OR-Optima Schedule Evaluation\n"
            << "====================================\n";

        std::cout
            << "Problem ID: "
            << problem.id << "\n\n";

        // 수술 배정 현황
        std::cout
            << "[Assignment]\n"
            << "Total Surgeries     : "
            << m.totalSurgeries << '\n'

            << "Assigned            : "
            << m.assignedSurgeries << '\n'

            << "Unassigned          : "
            << m.unassignedSurgeries << '\n'

            << "Assigned Elective   : "
            << m.assignedElective << '\n'

            << "Assigned Emergency  : "
            << m.assignedEmergency << '\n'

            << "Unassigned Emergency: "
            << m.unassignedEmergency << '\n'

            << "Completion Rate     : "
            << m.completionPercent()
            << "%\n\n";

        // 수술실 운영 현황
        std::cout
            << "[Operating Room]\n"
            << "Total Surgery Time  : "
            << m.surgeryMinutes << " min\n"

            << "Regular Capacity    : "
            << m.regularCapacityMinutes << " min\n"

            << "Regular Surgery Time: "
            << m.regularSurgeryMinutes << " min\n"

            << "Utilization         : "
            << m.utilizationPercent() << "%\n"

            << "Idle Time           : "
            << m.idleMinutes << " min\n"

            << "Turnover Time       : "
            << m.turnoverMinutes << " min\n"

            << "Makespan            : "
            << m.makespanMinutes << " min\n\n";

        // 초과근무 현황
        std::cout
            << "[Overtime]\n"
            << "Room Overtime       : "
            << m.roomOvertimeMinutes << " min\n"

            << "Surgeon Overtime    : "
            << m.surgeonOvertimeMinutes << " min\n"

            << "Nurse Overtime      : "
            << m.nurseOvertimeMinutes << " min\n"

            << "Total Overtime      : "
            << m.totalOvertimeMinutes()
            << " resource-min\n\n";

        // 환자 대기시간
        std::cout
            << "[Waiting Time]\n"
            << "Elective Waiting    : "
            << m.electiveWaitingMinutes
            << " min\n"

            << "Emergency Waiting   : "
            << m.emergencyWaitingMinutes
            << " min\n\n";

        // 목적함수 평가 결과
        std::cout
            << "[Objective Function]\n"
            << "Weighted Cost       : "
            << result.weightedCost << '\n'

            << "Penalty Per Surgery : "
            << result.penaltyPerUnassigned << '\n'

            << "Unassigned Penalty  : "
            << result.unassignedPenalty << '\n'

            << "Objective Value     : "
            << result.objectiveValue << '\n';

        // 미배정 수술 목록
        if (!decoded.isComplete()) {

            std::cout
                << "\n[Unassigned Surgeries]\n";

            for (
                const auto& id :
                decoded.unassignedSurgeryIds
            ) {
                std::cout
                    << id << '\n';
            }
        }

        std::cout
            << "====================================\n";

        std::cout
            << (
                decoded.isComplete()
                    ? "[COMPLETE]\n"
                    : "[PARTIAL]\n"
            );

        return decoded.isComplete() ? 0 : 2;
    }
    catch (const std::exception& e) {

        std::cerr
            << "[ERROR] "
            << e.what()
            << '\n';

        return 1;
    }
}