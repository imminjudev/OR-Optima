cmake_minimum_required(VERSION 3.16)

project(
    OR_Optima
    VERSION 0.2.0
    LANGUAGES CXX
)

# C++ Standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core Engine Library
add_library(oroptima_core STATIC
    src/Engine.cpp
)

# Header Directory
target_include_directories(oroptima_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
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

# Testing
include(CTest)

if(BUILD_TESTING)

    # Engine Initialization Test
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

    # Problem Model Test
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

endif()