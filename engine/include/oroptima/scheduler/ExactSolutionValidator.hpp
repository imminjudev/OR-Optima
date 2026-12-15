#pragma once

#include "oroptima/scheduler/ObjectiveEvaluator.hpp"

#include <string>
#include <string_view>

namespace oroptima::scheduler {

struct ExactVerificationResult {

    // CP-SAT에서 생성한 일정
    model::Schedule schedule;

    // C++ 엔진의 평가 결과
    EvaluationResult evaluation;

    // CP-SAT 솔버 상태
    std::string status;

    // CP-SAT 목적함수
    long double reportedObjective{};

    // CP-SAT 목적함수 하한
    double bestBound{};

    // CP-SAT의 최적성 증명 여부
    bool provenOptimal{};
};

class ExactSolutionValidator {
public:
    [[nodiscard]]
    ExactVerificationResult verify(
        const model::ProblemInstance& problem,
        std::string_view document
    ) const;
};

} // namespace oroptima::scheduler