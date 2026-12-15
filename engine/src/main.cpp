#include "oroptima/Engine.hpp"

#include <iostream>

int main()
{
    oroptima::Engine engine;

    engine.initialize();

    std::cout << "[INFO] System ready. \n";
    std::cout << "[INFO] Scheduling module not loaded.\n";

    return 0;
}