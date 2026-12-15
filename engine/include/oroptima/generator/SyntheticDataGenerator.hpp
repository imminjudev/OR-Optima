#pragma once

#include "oroptima/generator/GenerationConfig.hpp"
#include "oroptima/model/ProblemInstance.hpp"

namespace oroptima::generator {

class SyntheticDataGenerator {
public:
    [[nodiscard]]
    model::ProblemInstance generate(
        const GenerationConfig& config
    ) const;

private:
    void validateConfig(
        const GenerationConfig& config
    ) const;
};

} // namespace oroptima::generator