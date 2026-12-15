#pragma once

#include <cstdint>

namespace oroptima::generator {

struct GenerationConfig {
    int surgeryCount{10};
    int roomCount{3};
    int surgeonCount{6};
    int nurseCount{9};

    int mobileUnitsPerType{2};
    int emergencyPercent{10};

    std::uint32_t seed{42};
};

} // namespace oroptima::generator