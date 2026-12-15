#include "oroptima/generator/SyntheticDataGenerator.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace oroptima::generator {

using namespace model;

namespace {

struct SurgeryProfile {
    std::string name;
    Specialty specialty;

    int minDuration;
    int maxDuration;
    int requiredNurses;

    std::vector<EquipmentType> fixedEquipment;
    std::vector<EquipmentType> mobileEquipment;
};

const std::array<SurgeryProfile, 6> profiles{{
    {
        "Abdominal Surgery",
        Specialty::GeneralSurgery,
        60, 120, 2,
        {EquipmentType::Laparoscope},
        {}
    },
    {
        "Gallbladder Surgery",
        Specialty::GeneralSurgery,
        45, 90, 2,
        {EquipmentType::Laparoscope},
        {}
    },
    {
        "Knee Surgery",
        Specialty::Orthopedics,
        60, 120, 2,
        {},
        {EquipmentType::CArm}
    },
    {
        "Hip Surgery",
        Specialty::Orthopedics,
        90, 150, 2,
        {},
        {EquipmentType::CArm}
    },
    {
        "Cardiac Surgery",
        Specialty::CardiacSurgery,
        120, 240, 3,
        {EquipmentType::HeartLungMachine},
        {}
    },
    {
        "Cardiac Procedure",
        Specialty::CardiacSurgery,
        90, 180, 3,
        {},
        {EquipmentType::Ultrasound}
    }
}};

constexpr std::array<Specialty, 3> specialties{
    Specialty::GeneralSurgery,
    Specialty::Orthopedics,
    Specialty::CardiacSurgery
};

constexpr TimeWindow availability{480, 1080};
constexpr Minute regularEnd = 960;

std::string makeId(
    const std::string& prefix,
    int number
) {
    return prefix + "-" + std::to_string(number);
}

} // anonymous namespace

void SyntheticDataGenerator::validateConfig(
    const GenerationConfig& config
) const {
    if (config.surgeryCount < 1 ||
        config.surgeryCount > 100000) {
        throw std::invalid_argument(
            "Surgery count must be between 1 and 100000."
        );
    }

    if (config.roomCount < 1 ||
        config.surgeonCount < 3 ||
        config.nurseCount < 3 ||
        config.mobileUnitsPerType < 1) {
        throw std::invalid_argument(
            "Insufficient medical resources."
        );
    }

    if (config.roomCount > 100000 ||
        config.surgeonCount > 100000 ||
        config.nurseCount > 100000 ||
        config.mobileUnitsPerType > 100000) {
        throw std::invalid_argument(
            "Resource count exceeds generation limit."
        );
    }

    if (config.emergencyPercent < 0 ||
        config.emergencyPercent > 100) {
        throw std::invalid_argument(
            "Emergency percent must be between 0 and 100."
        );
    }
}

ProblemInstance SyntheticDataGenerator::generate(
    const GenerationConfig& config
) const {
    validateConfig(config);

    std::mt19937 rng(config.seed);

    ProblemInstance problem;

    problem.id =
        "SYN-" + std::to_string(config.seed) +
        "-S" + std::to_string(config.surgeryCount) +
        "-R" + std::to_string(config.roomCount) +
        "-D" + std::to_string(config.surgeonCount) +
        "-N" + std::to_string(config.nurseCount) +
        "-M" + std::to_string(config.mobileUnitsPerType) +
        "-E" + std::to_string(config.emergencyPercent);

    problem.horizonMinutes = 1440;

    // 수술실 생성
    for (int i = 0; i < config.roomCount; ++i) {
        OperatingRoom room;

        room.id = makeId("OR", i + 1);
        room.availability = availability;
        room.regularEnd = regularEnd;
        room.turnoverMinutes = 30;

        room.fixedEquipment.push_back(
            EquipmentType::Laparoscope
        );

        // 일부 수술실만 인공심폐기 보유
        if (i % 2 == 0) {
            room.fixedEquipment.push_back(
                EquipmentType::HeartLungMachine
            );
        }

        problem.rooms.push_back(room);
    }

    // 의사 생성
    for (int i = 0; i < config.surgeonCount; ++i) {
        Surgeon surgeon;

        surgeon.id = makeId("DR", i + 1);

        surgeon.specialty =
            specialties[i % specialties.size()];

        surgeon.availability = availability;
        surgeon.regularEnd = regularEnd;
        surgeon.limits = {240, 30};

        problem.surgeons.push_back(surgeon);
    }

    // 간호사 생성
    for (int i = 0; i < config.nurseCount; ++i) {
        Nurse nurse;

        nurse.id = makeId("NR", i + 1);
        nurse.availability = availability;
        nurse.regularEnd = regularEnd;
        nurse.limits = {240, 30};

        problem.nurses.push_back(nurse);
    }

    // 이동형 의료 장비 생성
    constexpr std::array<EquipmentType, 2> mobileTypes{
        EquipmentType::CArm,
        EquipmentType::Ultrasound
    };

    int equipmentNumber = 1;

    for (auto type : mobileTypes) {
        for (
            int i = 0;
            i < config.mobileUnitsPerType;
            ++i
        ) {
            Equipment equipment;

            equipment.id =
                makeId("EQ", equipmentNumber++);

            equipment.type = type;
            equipment.availability = availability;

            problem.equipment.push_back(equipment);
        }
    }

    // 응급 수술 개수 계산 (반올림)
    const int emergencyCount =
        (config.surgeryCount *
         config.emergencyPercent + 50) / 100;

    std::vector<Priority> priorities(
        config.surgeryCount,
        Priority::Elective
    );

    std::fill_n(
        priorities.begin(),
        emergencyCount,
        Priority::Emergency
    );

    // 응급 수술 위치를 무작위로 섞음
    std::shuffle(
        priorities.begin(),
        priorities.end(),
        rng
    );

    std::uniform_int_distribution<int>
        profileDistribution(
            0,
            static_cast<int>(profiles.size()) - 1
        );

    // 응급 환자 도착 범위: 08:00 ~ 16:00
    std::uniform_int_distribution<int>
        emergencyArrival(480, 960);

    // 수술 생성
    for (int i = 0; i < config.surgeryCount; ++i) {
        const auto& profile =
            profiles[profileDistribution(rng)];

        std::uniform_int_distribution<int>
            durationDistribution(
                profile.minDuration,
                profile.maxDuration
            );

        Surgery surgery;

        surgery.id = makeId("S", i + 1);
        surgery.name = profile.name;
        surgery.specialty = profile.specialty;
        surgery.priority = priorities[i];

        surgery.estimatedDuration =
            durationDistribution(rng);

        surgery.releaseTime =
            surgery.priority == Priority::Emergency
                ? emergencyArrival(rng)
                : 480;

        surgery.requiredNurses =
            profile.requiredNurses;

        surgery.requiredFixedEquipment =
            profile.fixedEquipment;

        surgery.requiredMobileEquipment =
            profile.mobileEquipment;

        problem.surgeries.push_back(surgery);
    }

    return problem;
}

} // namespace oroptima::generator