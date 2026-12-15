#pragma once

#include <string>
#include <vector>

namespace oroptima::model {

using Minute = int;
using Id = std::string;

// 수술 우선순위
enum class Priority {
    Elective,
    Emergency
};

// 의료진 전문과
enum class Specialty {
    GeneralSurgery,
    Orthopedics,
    CardiacSurgery
};

// 의료 장비 종류
enum class EquipmentType {
    CArm,
    Ultrasound,
    Laparoscope,
    HeartLungMachine
};

// 자원 가용시간
struct TimeWindow {
    Minute start{};
    Minute end{};
};

// 의료진 연속 근무 제한
struct WorkLimits {
    Minute maxContinuousMinutes{240};
    Minute minBreakMinutes{30};
};

// 수술 정보
struct Surgery {
    Id id;
    std::string name;

    Specialty specialty{Specialty::GeneralSurgery};
    Priority priority{Priority::Elective};

    Minute estimatedDuration{};
    Minute releaseTime{};

    int requiredNurses{1};

    std::vector<EquipmentType> requiredFixedEquipment;
    std::vector<EquipmentType> requiredMobileEquipment;
};

// 수술실 정보
struct OperatingRoom {
    Id id;

    std::vector<EquipmentType> fixedEquipment;

    TimeWindow availability;
    Minute regularEnd{};
    Minute turnoverMinutes{30};
};

// 의사 정보
struct Surgeon {
    Id id;

    Specialty specialty{Specialty::GeneralSurgery};

    TimeWindow availability;
    Minute regularEnd{};

    WorkLimits limits;
};

// 간호사 정보
struct Nurse {
    Id id;

    TimeWindow availability;
    Minute regularEnd{};

    WorkLimits limits;
};

// 이동 가능한 의료 장비
struct Equipment {
    Id id;

    EquipmentType type{EquipmentType::CArm};

    TimeWindow availability;
};

// 목적함수 가중치
struct ObjectiveWeights {
    double idle{1.0};
    double overtime{3.0};
    double electiveWaiting{2.0};
    double emergencyWaiting{10.0};
};

// 전체 스케줄링 문제
struct ProblemInstance {
    Id id;

    Minute horizonMinutes{1440};

    std::vector<Surgery> surgeries;
    std::vector<OperatingRoom> rooms;
    std::vector<Surgeon> surgeons;
    std::vector<Nurse> nurses;
    std::vector<Equipment> equipment;

    ObjectiveWeights weights;
};

} // namespace oroptima::model