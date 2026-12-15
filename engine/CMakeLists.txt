cmake_minimum_required(VERSION 3.16)

project(
    OR_Optima
    VERSION 0.4.0
    LANGUAGES CXX
)

# C++ Standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# External Library
find_package(nlohmann_json 3.9 REQUIRED)

# Core Engine Library
add_library(oroptima_core STATIC
    src/Engine.cpp
    src/generator/SyntheticDataGenerator.cpp
    src/io/ProblemJson.cpp
    src/scheduler/ResourceCalendar.cpp
    src/scheduler/ConstraintValidator.cpp
)

# Header Directory
target_include_directories(oroptima_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# External Library Linking
target_link_libraries(oroptima_core PRIVATE
    nlohmann_json::nlohmann_json
)

# Version Information
target_compile_definitions(oroptima_core PRIVATE
    OROPTIMA_VERSION="${PROJECT_VERSION}"
)

# Compiler Warnings
if(MSVC)
    target_compile_options(oroptima_core PRIVATE
        /W4
    )
else()
    target_compile_options(oroptima_core PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()

# Main Application
add_executable(oroptima
    src/main.cpp
)

target_link_libraries(oroptima PRIVATE
    oroptima_core
)

# Data Generator Application
add_executable(oroptima_generate
    src/generate_main.cpp
)

target_link_libraries(oroptima_generate PRIVATE
    oroptima_core
)

# Testing
include(CTest)

if(BUILD_TESTING)

    # Engine Test
    add_executable(engine_test
        tests/EngineTest.cpp
    )

    target_link_libraries(engine_test PRIVATE
        oroptima_core
    )

    add_test(
        NAME EngineInitializationTest
        COMMAND engine_test
    )

    # Model Test
    add_executable(model_test
        tests/ModelTest.cpp
    )

    target_link_libraries(model_test PRIVATE
        oroptima_core
    )

    add_test(
        NAME ProblemModelTest
        COMMAND model_test
    )

    # Data Generator Test
    add_executable(data_generator_test
        tests/DataGeneratorTest.cpp
    )

    target_link_libraries(data_generator_test PRIVATE
        oroptima_core
    )

    add_test(
        NAME DataGeneratorTest
        COMMAND data_generator_test
    )

    # Scheduling Core Test
    add_executable(scheduling_core_test
        tests/SchedulingCoreTest.cpp
    )

    target_link_libraries(scheduling_core_test PRIVATE
        oroptima_core
    )

    add_test(
        NAME SchedulingCoreTest
        COMMAND scheduling_core_test
    )

endif()