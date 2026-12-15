#include "oroptima/scheduler/ScheduleDecoder.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <iostream>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

// 테스트 결과 검사
void require(bool ok, const char* message)
{
    if (!ok) {
        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message
        << '\n';
}

// 잘못된 입력 거부 여부 검사
template<class F>
bool rejects(F f)
{
    try {
        f();
    }
    catch (const std::invalid_argument&) {
        return true;
    }

    return false;
}

// 테스트용 문제 생성
ProblemInstance makeProblem()
{
    ProblemInstance p;

    p.id = "DECODER-TEST";

    // 수술 목록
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

    // 수술실 목록
    p.rooms = {
        {
            "OR1",
            {EquipmentType::Laparoscope},
            {480, 1080},
            960,
            30
        },
        {
            "OR2",
            {},
            {480, 1080},
            960,
            30
        }
    };

    // 의사 목록
    p.surgeons = {
        {
            "D1",
            Specialty::Orthopedics,
            {480, 1080},
            960,
            {}
        },
        {
            "D2",
            Specialty::Orthopedics,
            {480, 1080},
            960,
            {}
        }
    };

    // 간호사 목록
    p.nurses = {
        {"N1", {480, 1080}, 960, {}},
        {"N2", {480, 1080}, 960, {}},
        {"N3", {480, 1080}, 960, {}},
        {"N4", {480, 1080}, 960, {}}
    };

    // 이동형 의료 장비
    p.equipment = {
        {
            "E1",
            EquipmentType::CArm,
            {480, 1080}
        },
        {
            "E2",
            EquipmentType::CArm,
            {480, 1080}
        }
    };

    return p;
}

} // anonymous namespace

int main()
{
    try {
        const auto p = makeProblem();

        const std::vector<Id> order{
            "S1",
            "S2"
        };

        ScheduleDecoder decoder;
        ConstraintValidator validator;

        // =========================
        // Test 01: 전체 수술 배정
        // =========================

        const auto parallel =
            decoder.decode(p, order);

        require(
            parallel.isComplete() &&
            parallel.schedule.entries.size() == 2,
            "Complete schedule"
        );

        // =========================
        // Test 02: 일정 유효성
        // =========================

        require(
            validator.validate(
                p,
                parallel.schedule
            ).isValid(),
            "Valid schedule"
        );

        // =========================
        // Test 03: 수술실 동시 사용
        // =========================

        require(
            parallel.schedule.entries[0].start == 480 &&
            parallel.schedule.entries[1].start == 480 &&

            parallel.schedule.entries[0].roomId !=
                parallel.schedule.entries[1].roomId,

            "Parallel operating rooms"
        );

        // =========================
        // Test 04: 담당 의사 중복 방지
        // =========================

        require(
            parallel.schedule.entries[0].surgeonId !=
                parallel.schedule.entries[1].surgeonId,

            "Distinct surgeons"
        );

        // =========================
        // Test 05: 수술실 지정 및 청소시간
        // =========================

        const RoomAssignments sameRoom{
            {"S1", "OR1"},
            {"S2", "OR1"}
        };

        auto result =
            decoder.decode(p, order, sameRoom);

        require(
            result.isComplete() &&
            result.schedule.entries[1].start == 600 &&
            result.schedule.entries[1].roomId == "OR1",

            "Fixed room and turnover"
        );

        // =========================
        // Test 06: 공유 의료 장비
        // =========================

        auto changed = p;

        changed.equipment.pop_back();

        result = decoder.decode(changed, order);

        require(
            result.isComplete() &&
            result.schedule.entries[1].start == 570,

            "Shared mobile equipment"
        );

        // =========================
        // Test 07: 공유 간호사
        // =========================

        changed = p;

        changed.nurses.resize(2);

        result = decoder.decode(changed, order);

        require(
            result.isComplete() &&
            result.schedule.entries[1].start == 570,

            "Shared nurses"
        );

        // =========================
        // Test 08: 의료진 연속 근무 제한
        // =========================

        changed = p;

        changed.surgeons.resize(1);
        changed.surgeons[0].limits = {90, 30};

        result = decoder.decode(changed, order);

        require(
            result.isComplete() &&
            result.schedule.entries[1].start == 600,

            "Continuous work and break"
        );

        // =========================
        // Test 09: 앞쪽 빈 시간 활용
        // =========================

        changed = p;

        changed.surgeries[0].releaseTime = 720;
        changed.surgeries[0].priority =
            Priority::Emergency;

        result = decoder.decode(
            changed,
            order,
            sameRoom
        );

        require(
            result.isComplete() &&
            result.schedule.entries[0].start == 720 &&
            result.schedule.entries[1].start == 480,

            "Insert into earlier free interval"
        );

        // =========================
        // Test 10: 부분 일정
        // =========================

        changed = p;

        changed.surgeries[1].releaseTime = 1050;

        result = decoder.decode(changed, order);

        require(
            !result.isComplete() &&

            result.unassignedSurgeryIds ==
                std::vector<Id>{"S2"} &&

            validator.validate(
                changed,
                result.schedule,
                false
            ).isValid(),

            "Partial schedule"
        );

        // =========================
        // Test 11: 부적합한 지정 수술실
        // =========================

        changed = p;

        changed.surgeries[0].requiredFixedEquipment = {
            EquipmentType::Laparoscope
        };

        result = decoder.decode(
            changed,
            order,
            {{"S1", "OR2"}}
        );

        require(
            !result.isComplete() &&

            result.unassignedSurgeryIds ==
                std::vector<Id>{"S1"},

            "Incompatible fixed room"
        );

        // =========================
        // Test 12: 동일 종류 장비 여러 개
        // =========================

        changed = p;

        changed.surgeries[0].requiredMobileEquipment = {
            EquipmentType::CArm,
            EquipmentType::CArm
        };

        result = decoder.decode(changed, order);

        require(
            result.isComplete() &&
            result.schedule.entries[0]
                .equipmentIds.size() == 2 &&
            result.schedule.entries[1].start == 570,

            "Multiple units of one equipment type"
        );

        // =========================
        // Test 13: 중복 수술 순열
        // =========================

        require(
            rejects([&]() {
                (void)decoder.decode(
                    p,
                    {"S1", "S1"}
                );
            }),

            "Duplicate surgery rejected"
        );

        // =========================
        // Test 14: 불완전한 수술 순열
        // =========================

        require(
            rejects([&]() {
                (void)decoder.decode(
                    p,
                    {"S1"}
                );
            }),

            "Incomplete order rejected"
        );

        // =========================
        // Test 15: 존재하지 않는 수술실
        // =========================

        require(
            rejects([&]() {
                (void)decoder.decode(
                    p,
                    order,
                    {{"S1", "OR9"}}
                );
            }),

            "Unknown room rejected"
        );

        std::cout
            << "[SUCCESS] Schedule decoder checks passed.\n";

        return 0;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}