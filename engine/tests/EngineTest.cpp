#include "oroptima/Engine.hpp"

#include <iostream>

int main()
{
    oroptima::Engine engine;

    if (engine.getName() != "OR-Optima") {
        std::cerr << "[FAIL] Invalid engine name.\n";
        return 1;
    }

    if (engine.getVersion().empty()) {
        std::cerr << "[FAIL] Invalid engine version. \n";
        return 1;
    }

    engine.initialize();

    std::cout << "[PASS] Engine initialization test.\n";

    return 0;
}