#include "oroptima/Engine.hpp"

#include <iostream>

namespace oroptima {

std::string_view Engine::getName() const noexcept
{
    return "OR-Optima";
}

std::string_view Engine::getVersion() const noexcept
{
    return OROPTIMA_VERSION;
}

void Engine::initialize() const
{
    std::cout << "================================\n";
    std::cout << " " << getName() << "\n";
    std::cout << " Version: " << getVersion() << "\n";
    std::cout << " Operating Room Optimization\n";
    std::cout << "================================\n";

    std::cout << "[INFO] Engine initialized.\n";
}

} // namespace oroptima