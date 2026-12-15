#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/ScheduleDecoder.hpp"

#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace oroptima;

// 분 단위 시간을 HH:MM 형식으로 변환
std::string formatTime(model::Minute minute)
{
    std::ostringstream out;

    out << std::setfill('0')
        << std::setw(2)
        << minute / 60
        << ':'
        << std::setw(2)
        << minute % 60;

    return out.str();
}

int main(int argc, char* argv[])
{
    if (argc != 2) {
        std::cerr
            << "Usage: oroptima_decode <problem.json>\n";

        return 1;
    }

    try {
        // JSON 파일 읽기
        const auto problem =
            io::ProblemJson::read(argv[1]);

        // 수술 순열 생성
        std::vector<model::Id> order;

        for (const auto& surgery : problem.surgeries) {
            order.push_back(surgery.id);
        }

        // 디코더 생성
        scheduler::ScheduleDecoder decoder;

        // 수술 일정 생성
        const auto result =
            decoder.decode(problem, order);

        // 수술 일정 출력
        for (const auto& entry : result.schedule.entries) {
            std::cout
                << entry.surgeryId << " | "
                << entry.roomId << " | "
                << entry.surgeonId << " | "
                << formatTime(entry.start) << " - "
                << formatTime(entry.end) << '\n';
        }

        // 배정 결과 출력
        std::cout
            << "Assigned   : "
            << result.schedule.entries.size() << '\n'
            << "Unassigned : "
            << result.unassignedSurgeryIds.size() << '\n';

        // 미배정 수술 목록 출력
        for (const auto& id : result.unassignedSurgeryIds) {
            std::cout
                << "[UNASSIGNED] "
                << id << '\n';
        }

        std::cout
            << (
                result.isComplete()
                    ? "[COMPLETE]\n"
                    : "[PARTIAL]\n"
            );

        return result.isComplete() ? 0 : 2;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[ERROR] "
            << e.what()
            << '\n';

        return 1;
    }
}