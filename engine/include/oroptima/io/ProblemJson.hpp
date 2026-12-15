#pragma once

#include "oroptima/model/ProblemInstance.hpp"

#include <filesystem>
#include <string>

namespace oroptima::io {

class ProblemJson {
public:
    [[nodiscard]]
    static std::string serialize(
        const model::ProblemInstance& problem
    );

    [[nodiscard]]
    static model::ProblemInstance deserialize(
        const std::string& content
    );

    static void write(
        const model::ProblemInstance& problem,
        const std::filesystem::path& path
    );

    [[nodiscard]]
    static model::ProblemInstance read(
        const std::filesystem::path& path
    );
};

} // namespace oroptima::io