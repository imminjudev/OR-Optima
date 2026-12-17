cmake_minimum_required(VERSION 3.16)

project(
    OR_Optima
    VERSION 0.8.0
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
    src/scheduler/ScheduleDecoder.cpp
    src/scheduler/ObjectiveEvaluator.cpp
    src/scheduler/RobustObjectiveEvaluator.cpp
    src/scheduler/BaselineSchedulers.cpp
    src/scheduler/ExactSolutionValidator.cpp
    src/scheduler/SimulatedAnnealingScheduler.cpp
    src/scheduler/RobustSimulatedAnnealingScheduler.cpp
    src/scheduler/GeneticAlgorithmScheduler.cpp
    src/scheduler/StabilityEvaluator.cpp
    src/scheduler/DynamicRescheduler.cpp
    src/scheduler/EventProcessor.cpp
    src/scheduler/EventDrivenScheduler.cpp
    src/simulation/DurationSampler.cpp
    src/simulation/ScheduleExecutionSimulator.cpp
    src/simulation/MonteCarloSimulator.cpp
)

target_include_directories(oroptima_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(oroptima_core PRIVATE
    nlohmann_json::nlohmann_json
)

target_compile_definitions(oroptima_core PRIVATE
    OROPTIMA_VERSION="${PROJECT_VERSION}"
)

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

# Common Application Registration

function(add_oroptima_app target source)

    add_executable(${target}
        ${source}
    )

    target_link_libraries(${target} PRIVATE
        oroptima_core
    )

endfunction()

# Applications

add_oroptima_app(
    oroptima
    src/main.cpp
)

add_oroptima_app(
    oroptima_generate
    src/generate_main.cpp
)

add_oroptima_app(
    oroptima_decode
    src/decode_main.cpp
)

add_oroptima_app(
    oroptima_evaluate
    src/evaluate_main.cpp
)

add_oroptima_app(
    oroptima_benchmark
    src/benchmark_main.cpp
)

add_oroptima_app(
    oroptima_verify_exact
    src/verify_exact_main.cpp
)

target_link_libraries(
    oroptima_verify_exact PRIVATE
    nlohmann_json::nlohmann_json
)

# Simulated Annealing

add_oroptima_app(
    oroptima_sa
    src/sa_main.cpp
)

# Genetic Algorithm

add_oroptima_app(
    oroptima_ga
    src/ga_main.cpp
)

# Unified Scheduling Application

add_oroptima_app(
    oroptima_solve
    src/solve_main.cpp
)

target_link_libraries(
    oroptima_solve PRIVATE
    nlohmann_json::nlohmann_json
)

# Dynamic Scheduling Application

add_oroptima_app(
    oroptima_reschedule
    src/reschedule_main.cpp
)

target_link_libraries(
    oroptima_reschedule PRIVATE
    nlohmann_json::nlohmann_json
)

# Monte Carlo Application

add_oroptima_app(
    oroptima_simulate
    src/simulate_main.cpp
)

target_link_libraries(
    oroptima_simulate PRIVATE
    nlohmann_json::nlohmann_json
)

# Testing

include(CTest)

if(BUILD_TESTING)

    function(add_oroptima_test target source test_name)

        add_oroptima_app(
            ${target}
            ${source}
        )

        add_test(
            NAME ${test_name}
            COMMAND ${target}
        )

    endfunction()

    add_oroptima_test(
        engine_test
        tests/EngineTest.cpp
        EngineInitializationTest
    )

    add_oroptima_test(
        model_test
        tests/ModelTest.cpp
        ProblemModelTest
    )

    add_oroptima_test(
        data_generator_test
        tests/DataGeneratorTest.cpp
        DataGeneratorTest
    )

    add_oroptima_test(
        scheduling_core_test
        tests/SchedulingCoreTest.cpp
        SchedulingCoreTest
    )

    add_oroptima_test(
        schedule_decoder_test
        tests/ScheduleDecoderTest.cpp
        ScheduleDecoderTest
    )

    add_oroptima_test(
        objective_evaluator_test
        tests/ObjectiveEvaluatorTest.cpp
        ObjectiveEvaluatorTest
    )

    add_oroptima_test(
        baseline_scheduler_test
        tests/BaselineSchedulerTest.cpp
        BaselineSchedulerTest
    )

    add_oroptima_test(
        exact_solution_validator_test
        tests/ExactSolutionValidatorTest.cpp
        ExactSolutionValidatorTest
    )

    target_link_libraries(
        exact_solution_validator_test PRIVATE
        nlohmann_json::nlohmann_json
    )

    add_oroptima_test(
        simulated_annealing_test
        tests/SimulatedAnnealingTest.cpp
        SimulatedAnnealingTest
    )

    add_oroptima_test(
        genetic_algorithm_test
        tests/GeneticAlgorithmTest.cpp
        GeneticAlgorithmTest
    )

    # Frozen Schedule Decoder Test

    add_oroptima_test(
        frozen_schedule_decoder_test
        tests/FrozenScheduleDecoderTest.cpp
        FrozenScheduleDecoderTest
    )

    # Stability Evaluator Test

    add_oroptima_test(
        stability_evaluator_test
        tests/StabilityEvaluatorTest.cpp
        StabilityEvaluatorTest
    )

    # Dynamic Rescheduler Test

    add_oroptima_test(
        dynamic_rescheduler_test
        tests/DynamicReschedulerTest.cpp
        DynamicReschedulerTest
    )

    # Event Processor Test

    add_oroptima_test(
        event_processor_test
        tests/EventProcessorTest.cpp
        EventProcessorTest
    )

    # Event-driven Scheduler Test

    add_oroptima_test(
        event_driven_scheduler_test
        tests/EventDrivenSchedulerTest.cpp
        EventDrivenSchedulerTest
    )

    # Duration Sampler Test

    add_oroptima_test(
        duration_sampler_test
        tests/DurationSamplerTest.cpp
        DurationSamplerTest
    )

    # Schedule Execution Simulator Test

    add_oroptima_test(
        schedule_execution_simulator_test
        tests/ScheduleExecutionSimulatorTest.cpp
        ScheduleExecutionSimulatorTest
    )

    # Monte Carlo Simulator Test

    add_oroptima_test(
        monte_carlo_simulator_test
        tests/MonteCarloSimulatorTest.cpp
        MonteCarloSimulatorTest
    )

    # Robust Objective Evaluator Test

    add_oroptima_test(
        robust_objective_evaluator_test
        tests/RobustObjectiveEvaluatorTest.cpp
        RobustObjectiveEvaluatorTest
    )

    # Robust Simulated Annealing Test

    add_oroptima_test(
        robust_simulated_annealing_test
        tests/RobustSimulatedAnnealingTest.cpp
        RobustSimulatedAnnealingTest
    )

    # CLI Integration Tests

    find_package(Python3 COMPONENTS Interpreter QUIET)

    if(Python3_Interpreter_FOUND)

        add_test(
            NAME DynamicCliTest
            COMMAND
                ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/test_dynamic_cli.py"
                "$<TARGET_FILE:oroptima_reschedule>"
        )

        add_test(
            NAME SimulationCliTest
            COMMAND
                ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/test_simulation_cli.py"
                "$<TARGET_FILE:oroptima_simulate>"
        )

        add_test(
            NAME RobustCliTest
            COMMAND
                ${Python3_EXECUTABLE}
                "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/test_robust_cli.py"
                "$<TARGET_FILE:oroptima_solve>"
                "$<TARGET_FILE:oroptima_simulate>"
        )

    endif()

endif()