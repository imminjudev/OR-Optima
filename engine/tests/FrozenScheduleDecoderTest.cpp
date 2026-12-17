#include "oroptima/scheduler/ScheduleDecoder.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"
#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <iostream>
#include <stdexcept>

using namespace oroptima::model;
using namespace oroptima::scheduler;

namespace {

void require(
    bool condition,
    const char* message
) {
    if (!condition) {

        throw std::runtime_error(message);
    }

    std::cout
        << "[PASS] "
        << message
        << '\n';
}

template<class F>
bool rejects(F action) {

    try {

        action();

    } catch (const std::invalid_argument&) {

        return true;
    }

    return false;
}

// 두 수술 배정이 완전히 동일한지 확인한다.

bool sameEntry(
    const ScheduleEntry& a,
    const ScheduleEntry& b
) {
    return a.surgeryId == b.surgeryId &&

           a.roomId == b.roomId &&

           a.surgeonId == b.surgeonId &&

           a.nurseIds == b.nurseIds &&

           a.equipmentIds == b.equipmentIds &&

           a.start == b.start &&

           a.end == b.end;
}


// ========================================
// Test problem
// ========================================

ProblemInstance makeProblem() {

    ProblemInstance p;

    p.id = "FROZEN-TEST";

    p.horizonMinutes = 1440;

    p.surgeries = {

        {
            "S1",
            "Surgery 1",
            Specialty::Orthopedics,
            Priority::Elective,
            60,
            480,
            1,
            {},
            {EquipmentType::CArm}
        },

        {
            "S2",
            "Surgery 2",
            Specialty::Orthopedics,
            Priority::Elective,
            60,
            480,
            1,
            {},
            {EquipmentType::CArm}
        },

        {
            "S3",
            "Surgery 3",
            Specialty::Orthopedics,
            Priority::Elective,
            60,
            480,
            1,
            {},
            {EquipmentType::CArm}
        }
    };

    p.rooms = {

        {"OR1", {}, {480, 1080}, 960, 30},

        {"OR2", {}, {480, 1080}, 960, 30}
    };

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

    p.nurses = {

        {"N1", {480, 1080}, 960, {}},

        {"N2", {480, 1080}, 960, {}}
    };

    p.equipment = {

        {"E1", EquipmentType::CArm, {480, 1080}},

        {"E2", EquipmentType::CArm, {480, 1080}}
    };

    return p;
}

} // anonymous namespace


// ========================================
// Main test
// ========================================

int main() {

    try {

        ScheduleDecoder decoder;

        ConstraintValidator validator;

        const auto p = makeProblem();

        const ScheduleEntry completed{
            "S1",
            "OR1",
            "D1",
            {"N1"},
            {"E1"},
            480,
            540
        };

        const ScheduleEntry running{
            "S2",
            "OR1",
            "D1",
            {"N1"},
            {"E1"},
            570,
            630
        };

        // =========================
        // Test 01
        // 완료 및 진행 중 수술 고정
        // =========================

        const auto replanned =
            decoder.decodeRemaining(
                p,
                {"S3"},
                {completed, running},
                600,
                {{"S3", "OR1"}}
            );

        require(

            replanned.isComplete() &&

            replanned.schedule.entries.size() == 3 &&

            sameEntry(
                replanned.schedule.entries[0],
                completed
            ) &&

            sameEntry(
                replanned.schedule.entries[1],
                running
            ),

            "Completed and ongoing surgeries remain unchanged"
        );

        require(

            replanned.schedule.entries[2].start == 660,

            "Frozen room reservation and turnover are respected"
        );

        require(

            validator.validate(
                p,
                replanned.schedule
            ).isValid(),

            "Replanned schedule passes constraint validation"
        );

        // =========================
        // Test 02
        // 현재 시각 이전 배정 방지
        // =========================

        auto single = p;

        single.surgeries.resize(1);

        const auto later =
            decoder.decodeRemaining(
                single,
                {"S1"},
                {},
                700
            );

        require(

            later.isComplete() &&

            later.schedule.entries[0].start == 700,

            "New surgery starts no earlier than current time"
        );

        const auto evaluation =
            ObjectiveEvaluator{}.evaluate(
                single,
                later.schedule
            );

        require(

            evaluation.metrics.electiveWaitingMinutes == 220,

            "Waiting time uses original patient release time"
        );

        // 이후 테스트에서는 S1, S2만 사용한다.

        auto pair = p;

        pair.surgeries.resize(2);

        // =========================
        // Test 03
        // 의료진 연속 근무시간 유지
        // =========================

        auto limited = pair;

        limited.surgeons.resize(1);

        limited.surgeons[0].limits = {
            90,
            30
        };

        const auto breakResult =
            decoder.decodeRemaining(
                limited,
                {"S2"},
                {completed},
                540,
                {{"S2", "OR2"}}
            );

        require(

            breakResult.isComplete() &&

            breakResult.schedule.entries[1].start == 570,

            "Completed surgery history preserves surgeon break"
        );

        // =========================
        // Test 04
        // 자원 중복 방지
        // =========================

        auto sharedDoctor = pair;

        sharedDoctor.surgeons.resize(1);

        const auto doctorResult =
            decoder.decodeRemaining(
                sharedDoctor,
                {"S2"},
                {completed},
                510,
                {{"S2", "OR2"}}
            );

        require(

            doctorResult.isComplete() &&

            doctorResult.schedule.entries[1].start == 540,

            "Frozen surgeon reservation is respected"
        );

        auto sharedNurse = pair;

        sharedNurse.nurses.resize(1);

        const auto nurseResult =
            decoder.decodeRemaining(
                sharedNurse,
                {"S2"},
                {completed},
                510,
                {{"S2", "OR2"}}
            );

        require(

            nurseResult.isComplete() &&

            nurseResult.schedule.entries[1].start == 540,

            "Frozen nurse reservation is respected"
        );

        auto sharedEquipment = pair;

        sharedEquipment.equipment.resize(1);

        const auto equipmentResult =
            decoder.decodeRemaining(
                sharedEquipment,
                {"S2"},
                {completed},
                510,
                {{"S2", "OR2"}}
            );

        require(

            equipmentResult.isComplete() &&

            equipmentResult.schedule.entries[1].start == 540,

            "Frozen mobile equipment reservation is respected"
        );

        // =========================
        // Test 05
        // 고정된 미래 수술 앞의 빈 시간 활용
        // =========================

        auto future = completed;

        future.start = 600;

        future.end = 660;

        const auto earlier =
            decoder.decodeRemaining(
                pair,
                {"S2"},
                {future},
                480,
                {{"S2", "OR1"}}
            );

        require(

            earlier.isComplete() &&

            sameEntry(
                earlier.schedule.entries[0],
                future
            ) &&

            earlier.schedule.entries[1].start == 480,

            "Free time before a frozen future surgery is usable"
        );

        // =========================
        // Test 06
        // 모든 수술이 고정된 경우
        // =========================

        const auto allFrozen =
            decoder.decodeRemaining(
                pair,
                {},
                {completed, running},
                630
            );

        require(

            allFrozen.isComplete() &&

            allFrozen.schedule.entries.size() == 2 &&

            sameEntry(
                allFrozen.schedule.entries[0],
                completed
            ) &&

            sameEntry(
                allFrozen.schedule.entries[1],
                running
            ),

            "All-frozen schedule is preserved"
        );

        // =========================
        // Test 07
        // 배정 불가능한 수술
        // =========================

        const auto partial =
            decoder.decodeRemaining(
                pair,
                {"S2"},
                {completed},
                1060
            );

        require(

            !partial.isComplete() &&

            partial.schedule.entries.size() == 1 &&

            sameEntry(
                partial.schedule.entries[0],
                completed
            ) &&

            partial.unassignedSurgeryIds ==
                std::vector<Id>{"S2"} &&

            validator.validate(
                pair,
                partial.schedule,
                false
            ).isValid(),

            "Infeasible remaining surgery becomes unassigned"
        );

        // =========================
        // Test 08
        // 잘못된 입력 거부
        // =========================

        require(

            rejects([&] {

                (void)decoder.decodeRemaining(
                    pair,
                    {"S2"},
                    {completed},
                    -1
                );

            }),

            "Invalid current time rejected"
        );

        require(

            rejects([&] {

                (void)decoder.decodeRemaining(
                    pair,
                    {"S1", "S2"},
                    {completed},
                    540
                );

            }),

            "Frozen surgery cannot also appear in remaining order"
        );

        require(

            rejects([&] {

                (void)decoder.decodeRemaining(
                    pair,
                    {},
                    {completed},
                    540
                );

            }),

            "Missing remaining surgery rejected"
        );

        require(

            rejects([&] {

                (void)decoder.decodeRemaining(
                    pair,
                    {"S2"},
                    {completed},
                    540,
                    {{"S1", "OR2"}}
                );

            }),

            "Frozen surgery cannot be reassigned to another room"
        );

        auto overlapping = running;

        overlapping.start = 510;

        overlapping.end = 570;

        require(

            rejects([&] {

                (void)decoder.decodeRemaining(
                    pair,
                    {},
                    {completed, overlapping},
                    550
                );

            }),

            "Conflicting frozen reservations rejected"
        );

        require(

            rejects([&] {

                (void)decoder.decodeRemaining(
                    pair,
                    {"UNKNOWN"},
                    {completed},
                    540
                );

            }),

            "Unknown surgery rejected"
        );

        // =========================
        // Test 09
        // 기존 정적 디코더 호환성
        // =========================

        const std::vector<Id> order{
            "S1",
            "S2",
            "S3"
        };

        const auto original =
            decoder.decode(p, order);

        const auto emptyFrozen =
            decoder.decodeRemaining(
                p,
                order,
                {},
                0
            );

        bool identical =

            original.schedule.entries.size() ==
                emptyFrozen.schedule.entries.size() &&

            original.unassignedSurgeryIds ==
                emptyFrozen.unassignedSurgeryIds;

        if (identical) {

            for (
                std::size_t i = 0;
                i < original.schedule.entries.size();
                ++i
            ) {

                identical = identical && sameEntry(

                    original.schedule.entries[i],

                    emptyFrozen.schedule.entries[i]
                );
            }
        }

        require(

            identical,

            "Static decoding remains compatible"
        );

        std::cout
            << "[SUCCESS] Frozen schedule decoder checks passed.\n";

        return 0;

    } catch (const std::exception& e) {

        std::cerr
            << "[FAIL] "
            << e.what()
            << '\n';

        return 1;
    }
}