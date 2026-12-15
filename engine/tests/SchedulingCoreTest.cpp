#include "oroptima/scheduler/ResourceCalendar.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <iostream>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

void require(bool ok, const char* message)
{
    if (!ok) {
        throw std::runtime_error(message);
    }

    std::cout << "[PASS] " << message << '\n';
}

int main()
{
    try {

        // =========================
        // ResourceCalendar Test
        // =========================

        ResourceCalendar calendar;

        require(
            calendar.reserve({480, 570}),
            "First reservation"
        );

        require(
            !calendar.canReserve({540, 600}),
            "Overlap rejected"
        );

        require(
            calendar.canReserve({570, 600}),
            "Adjacent intervals"
        );

        require(
            !calendar.canReserve({570, 600}, 30),
            "Turnover enforced"
        );

        require(
            calendar.reserve({600, 690}, 30),
            "Required gap accepted"
        );

        require(
            calendar.respectsWorkLimits({90, 30}),
            "Rest resets work block"
        );

        ResourceCalendar continuous;

        require(
            continuous.reserve({580, 700}) &&
            continuous.reserve({480, 570}),
            "Out-of-order reservations"
        );

        require(
            !continuous.respectsWorkLimits({180, 30}),
            "Continuous work limit"
        );

        // =========================
        // 테스트 데이터 생성
        // =========================

        ProblemInstance p;

        p.id = "TEST-CORE";

        p.surgeries = {
            {
                "S1",
                "Knee",
                Specialty::Orthopedics,
                Priority::Elective,
                90,
                480,
                2,
                {},
                {EquipmentType::CArm}
            },
            {
                "S2",
                "Hip",
                Specialty::Orthopedics,
                Priority::Elective,
                90,
                480,
                2,
                {},
                {EquipmentType::CArm}
            }
        };

        p.rooms = {
            {"OR1", {}, {480, 1080}, 960, 30}
        };

        p.surgeons = {
            {
                "DR1",
                Specialty::Orthopedics,
                {480, 1080},
                960,
                {}
            }
        };

        p.nurses = {
            {"N1", {480, 1080}, 960, {}},
            {"N2", {480, 1080}, 960, {}}
        };

        p.equipment = {
            {
                "EQ1",
                EquipmentType::CArm,
                {480, 1080}
            }
        };

        const Schedule good{
            p.id,
            {
                {
                    "S1",
                    "OR1",
                    "DR1",
                    {"N1", "N2"},
                    {"EQ1"},
                    480,
                    570
                },
                {
                    "S2",
                    "OR1",
                    "DR1",
                    {"N1", "N2"},
                    {"EQ1"},
                    600,
                    690
                }
            }
        };

        ConstraintValidator validator;

        // Test: 정상 일정
        require(
            validator.validate(p, good).isValid(),
            "Valid schedule"
        );

        // Test: 청소시간 위반
        auto bad = good;

        bad.entries[1].start = 570;
        bad.entries[1].end = 660;

        require(
            !validator.validate(p, bad).isValid(),
            "Room turnover violation"
        );

        // Test: 간호사 중복
        bad = good;

        bad.entries[1].nurseIds = {"N1", "N1"};

        require(
            !validator.validate(p, bad).isValid(),
            "Duplicate nurse violation"
        );

        // Test: 장비 누락
        bad = good;

        bad.entries[1].equipmentIds.clear();

        require(
            !validator.validate(p, bad).isValid(),
            "Missing equipment violation"
        );

        // Test: 미배정 수술
        bad = good;

        bad.entries.pop_back();

        require(
            !validator.validate(p, bad).isValid(),
            "Missing surgery violation"
        );

        // Test: 부분 일정 허용
        require(
            validator.validate(p, bad, false).isValid(),
            "Partial schedule accepted"
        );

        // Test: 전문과 불일치
        auto wrong = p;

        wrong.surgeons[0].specialty =
            Specialty::CardiacSurgery;

        require(
            !validator.validate(wrong, good).isValid(),
            "Specialty violation"
        );

        // Test: 환자 도착 이전 수술
        wrong = p;

        wrong.surgeries[0].releaseTime = 500;

        require(
            !validator.validate(wrong, good).isValid(),
            "Release time violation"
        );

        // Test: 간호사 연속 근무시간 제한
        wrong = p;

        wrong.nurses[0].limits.maxContinuousMinutes = 60;

        require(
            !validator.validate(wrong, good).isValid(),
            "Nurse work limit violation"
        );

        // Test: 고정 장비 누락
        wrong = p;

        wrong.surgeries[0].requiredFixedEquipment = {
            EquipmentType::Laparoscope
        };

        require(
            !validator.validate(wrong, good).isValid(),
            "Fixed equipment violation"
        );

        // Test: 자원 가용시간 위반
        bad = good;

        bad.entries[1].start = 1000;
        bad.entries[1].end = 1090;

        require(
            !validator.validate(p, bad).isValid(),
            "Availability violation"
        );

        std::cout
            << "[SUCCESS] Scheduling core checks passed.\n";

        return 0;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[FAIL] " << e.what() << '\n';

        return 1;
    }
}