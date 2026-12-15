#include "oroptima/scheduler/ExactSolutionValidator.hpp"
#include "oroptima/scheduler/ConstraintValidator.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

namespace oroptima::scheduler {

using namespace model;
using json = nlohmann::json;

namespace {

// 검증 조건 검사
void require(
    bool condition,
    const std::string& message
) {
    if (!condition) {
        throw std::invalid_argument(message);
    }
}

// JSON 정수 읽기
long long readInteger(const json& value)
{
    require(
        value.is_number_integer(),
        "Expected integer JSON value"
    );

    const double number = value.get<double>();

    require(
        number >= -1.0e15 &&
        number <= 1.0e15,
        "Integer outside supported range"
    );

    return static_cast<long long>(number);
}

// 시간 데이터 읽기
Minute readMinute(const json& value)
{
    const auto number = readInteger(value);

    require(
        number >= 0 &&
        number <= std::numeric_limits<Minute>::max(),
        "Invalid minute value"
    );

    return static_cast<Minute>(number);
}

// JSON을 C++ Schedule 객체로 변환
Schedule parseSchedule(const json& document)
{
    Schedule schedule;

    schedule.instanceId =
        document.at("instanceId").get<Id>();

    const auto& entries =
        document.at("entries");

    require(
        entries.is_array(),
        "Schedule entries must be an array"
    );

    for (const auto& item : entries) {

        ScheduleEntry entry;

        entry.surgeryId =
            item.at("surgeryId").get<Id>();

        entry.roomId =
            item.at("roomId").get<Id>();

        entry.surgeonId =
            item.at("surgeonId").get<Id>();

        entry.nurseIds =
            item.at("nurseIds")
                .get<std::vector<Id>>();

        entry.equipmentIds =
            item.at("equipmentIds")
                .get<std::vector<Id>>();

        entry.start =
            readMinute(item.at("start"));

        entry.end =
            readMinute(item.at("end"));

        schedule.entries.push_back(
            std::move(entry)
        );
    }

    return schedule;
}

} // anonymous namespace

ExactVerificationResult ExactSolutionValidator::verify(
    const ProblemInstance& problem,
    std::string_view document
) const {
    // ========================================
    // 1. JSON 파싱
    // ========================================

    const auto root = json::parse(
        document.begin(),
        document.end()
    );

    require(
        readInteger(root.at("schemaVersion")) == 1,
        "Unsupported schema version"
    );

    require(
        root.at("algorithm").get<std::string>()
            == "CP-SAT",
        "Unexpected algorithm"
    );

    require(
        root.at("problemId").get<Id>() == problem.id,
        "Problem ID mismatch"
    );

    // CP-SAT은 정수 가중치만 지원한다.
    const auto& weights = problem.weights;

    for (double value : {
        weights.idle,
        weights.overtime,
        weights.electiveWaiting,
        weights.emergencyWaiting
    }) {
        require(
            std::isfinite(value) &&
            value >= 0 &&
            std::floor(value) == value,
            "CP-SAT requires nonnegative integer weights"
        );
    }

    // ========================================
    // 2. CP-SAT 실행 상태 검증
    // ========================================

    ExactVerificationResult result;

    result.status =
        root.at("status").get<std::string>();

    require(
        result.status == "OPTIMAL" ||
        result.status == "FEASIBLE",
        "CP-SAT did not return a usable solution"
    );

    result.provenOptimal =
        root.at("provenOptimal").get<bool>();

    require(
        result.provenOptimal ==
            (result.status == "OPTIMAL"),
        "Inconsistent optimality status"
    );

    // ========================================
    // 3. 일정 객체 변환
    // ========================================

    result.schedule =
        parseSchedule(root.at("schedule"));

    // ========================================
    // 4. C++ 제약조건 검증
    // ========================================

    ConstraintValidator validator;

    const auto checked =
        validator.validate(
            problem,
            result.schedule,
            false
        );

    if (!checked.isValid()) {

        throw std::invalid_argument(
            "CP-SAT schedule violates C++ constraints: " +
            checked.violations.front()
        );
    }

    // ========================================
    // 5. C++ 목적함수 계산
    // ========================================

    ObjectiveEvaluator evaluator;

    result.evaluation =
        evaluator.evaluate(
            problem,
            result.schedule
        );

    const auto& m =
        result.evaluation.metrics;

    // ========================================
    // 6. 배정 건수 검증
    // ========================================

    require(
        readInteger(root.at("assigned")) ==
            static_cast<long long>(m.assignedSurgeries),
        "Assigned surgery count mismatch"
    );

    require(
        readInteger(root.at("unassigned")) ==
            static_cast<long long>(m.unassignedSurgeries),
        "Unassigned surgery count mismatch"
    );

    // ========================================
    // 7. 미배정 수술 목록 검증
    // ========================================

    std::unordered_set<Id> assigned;

    for (const auto& entry : result.schedule.entries) {
        assigned.insert(entry.surgeryId);
    }

    std::unordered_set<Id> expectedUnassigned;

    for (const auto& surgery : problem.surgeries) {

        if (!assigned.contains(surgery.id)) {
            expectedUnassigned.insert(surgery.id);
        }
    }

    const auto reported =
        root.at("unassignedSurgeryIds")
            .get<std::vector<Id>>();

    const std::unordered_set<Id> reportedUnassigned(
        reported.begin(),
        reported.end()
    );

    require(
        reported.size() == reportedUnassigned.size(),
        "Duplicate unassigned surgery ID"
    );

    require(
        expectedUnassigned == reportedUnassigned,
        "Unassigned surgery ID mismatch"
    );

    // ========================================
    // 8. 미배정 페널티 검증
    // ========================================

    const auto penalty =
        readInteger(root.at("penaltyPerUnassigned"));

    require(
        static_cast<long double>(penalty) ==
            result.evaluation.penaltyPerUnassigned,
        "Unassigned penalty mismatch"
    );

    // ========================================
    // 9. Python과 C++ 목적함수 비교
    // ========================================

    result.reportedObjective =
        readInteger(root.at("objective"));

    require(
        result.reportedObjective ==
            result.evaluation.objectiveValue,
        "Python and C++ objective mismatch"
    );

    // ========================================
    // 10. 목적함수 하한 검증
    // ========================================

    result.bestBound =
        root.at("bestBound").get<double>();

    require(
        std::isfinite(result.bestBound),
        "Nonfinite objective bound"
    );

    constexpr long double tolerance = 1e-6L;

    require(
        static_cast<long double>(result.bestBound)
            <= result.reportedObjective + tolerance,
        "Best bound exceeds objective"
    );

    if (result.provenOptimal) {

        require(
            std::abs(
                result.reportedObjective -
                result.bestBound
            ) <= tolerance,
            "Optimal solution has inconsistent bound"
        );
    }

    return result;
}

} // namespace oroptima::scheduler