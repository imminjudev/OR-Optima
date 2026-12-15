#ifndef OROPTIMA_ENGINE_HPP
#define OROPTIMA_ENGINE_HPP

#include <string_view>

namespace oroptima {

class Engine {
public:
    Engine() = default;

    [[nodiscard]]
    std::string_view getName() const noexcept;

    [[nodiscard]]
    std::string_view getVersion() const noexcept;

    void initialize() const;
};

} // namespace oroptima

#endif