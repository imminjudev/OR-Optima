#pragma once

#include "oroptima/model/Schedule.hpp"

#include <string>
#include <vector>

namespace oroptima::scheduler {

struct ValidationResult {
    std::vector<std::string> violations;

    [[nodiscard]]
    bool isValid() const noexcept {
        return violations.empty();
    }
};

class ConstraintValidator {
public:
    [[nodiscard]]
    ValidationResult validate(
        const model::ProblemInstance& problem,
        const model::Schedule& schedule,
        bool requireAll = true
    ) const;
};

} // namespace oroptima::scheduler