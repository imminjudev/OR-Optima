#include "oroptima/model/ProblemInstance.hpp"
#include "oroptima/model/Schedule.hpp"

#include <iostream>

using namespace oroptima::model;

int main()
{
    ProblemInstance problem;

    problem.id = "TEST-001";

    // 수술 생성
    problem.surgeries.push_back({
        "S001",
        "Knee surgery",
        Specialty::Orthopedics,
        Priority::Elective,
        90,
        480,
        2,
        {},
        {EquipmentType::CArm}
    });

    // 수술실 생성
    problem.rooms.push_back({
        "OR-01",
        {},
        {480, 1080},
        960,
        30
    });

    // 의사 생성
    problem.surgeons.push_back({
        "DR-01",
        Specialty::Orthopedics,
        {480, 1080},
        960,
        {}
    });

    // 간호사 생성
    problem.nurses.push_back({
        "NR-01",
        {480, 1080},
        960,
        {}
    });

    problem.nurses.push_back({
        "NR-02",
        {480, 1080},
        960,
        {}
    });

    // 의료 장비 생성
    problem.equipment.push_back({
        "EQ-01",
        EquipmentType::CArm,
        {480, 1080}
    });

    // 수술 일정 생성
    Schedule schedule{problem.id, {}};

    schedule.entries.push_back({
        "S001",
        "OR-01",
        "DR-01",
        {"NR-01", "NR-02"},
        {"EQ-01"},
        480,
        570
    });

    // 데이터 확인
    const auto& surgery = problem.surgeries.front();
    const auto& entry = schedule.entries.front();

    if (
        entry.duration() != surgery.estimatedDuration ||
        entry.surgeryId != surgery.id ||
        entry.nurseIds.size() !=
            static_cast<std::size_t>(surgery.requiredNurses) ||
        schedule.instanceId != problem.id ||
        entry.equipmentIds.front() != problem.equipment.front().id
    ) {
        std::cerr << "[FAIL] Model data mismatch.\n";
        return 1;
    }

    std::cout
        << "[PASS] Problem and schedule model test.\n";

    return 0;
}