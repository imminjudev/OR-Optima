#include "oroptima/generator/SyntheticDataGenerator.hpp"
#include "oroptima/io/ProblemJson.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace oroptima;

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }

    std::cout << "[PASS] " << message << '\n';
}

template <typename Function>
bool throwsException(Function function)
{
    try {
        function();
    }
    catch (const std::exception&) {
        return true;
    }

    return false;
}

} // anonymous namespace

int main()
{
    try {
        generator::GenerationConfig config;

        config.surgeryCount = 100;
        config.roomCount = 5;
        config.surgeonCount = 12;
        config.nurseCount = 20;
        config.mobileUnitsPerType = 3;
        config.emergencyPercent = 20;
        config.seed = 42;

        generator::SyntheticDataGenerator generator;

        const auto problem =
            generator.generate(config);

        // Test 01: 수술 개수
        require(
            problem.surgeries.size() == 100,
            "Surgery count"
        );

        // Test 02: 수술실 개수
        require(
            problem.rooms.size() == 5,
            "Operating room count"
        );

        // Test 03: 의사 수
        require(
            problem.surgeons.size() == 12,
            "Surgeon count"
        );

        // Test 04: 간호사 수
        require(
            problem.nurses.size() == 20,
            "Nurse count"
        );

        // Test 05: 장비 개수
        require(
            problem.equipment.size() == 6,
            "Equipment count"
        );

        // Test 06: 응급 수술 비율
        const auto emergencies =
            std::count_if(
                problem.surgeries.begin(),
                problem.surgeries.end(),
                [](const model::Surgery& surgery) {
                    return surgery.priority ==
                        model::Priority::Emergency;
                }
            );

        require(
            emergencies == 20,
            "Emergency surgery count"
        );

        // Test 07: 수술 데이터 범위
        const bool validSurgeries =
            std::all_of(
                problem.surgeries.begin(),
                problem.surgeries.end(),
                [](const model::Surgery& surgery) {
                    return
                        surgery.estimatedDuration >= 45 &&
                        surgery.estimatedDuration <= 240 &&
                        surgery.releaseTime >= 480 &&
                        surgery.releaseTime <= 960 &&
                        surgery.requiredNurses >= 2 &&
                        surgery.requiredNurses <= 3;
                }
            );

        require(
            validSurgeries,
            "Generated surgery ranges"
        );

        // Test 08: 동일 Seed 재현성
        const auto reproduced =
            generator.generate(config);

        const auto originalJson =
            io::ProblemJson::serialize(problem);

        require(
            originalJson ==
                io::ProblemJson::serialize(reproduced),
            "Random seed reproducibility"
        );

        // Test 09: JSON 문자열 변환
        const auto restored =
            io::ProblemJson::deserialize(originalJson);

        require(
            originalJson ==
                io::ProblemJson::serialize(restored),
            "JSON serialization round trip"
        );

        // Test 10: JSON 파일 입출력
        const std::filesystem::path path =
            "phase03-roundtrip.json";

        io::ProblemJson::write(problem, path);

        const auto loaded =
            io::ProblemJson::read(path);

        std::filesystem::remove(path);

        require(
            originalJson ==
                io::ProblemJson::serialize(loaded),
            "JSON file round trip"
        );

        // Test 11: 잘못된 생성 설정
        auto invalidConfig = config;
        invalidConfig.surgeryCount = -1;

        require(
            throwsException([&]() {
                (void)generator.generate(invalidConfig);
            }),
            "Invalid configuration rejection"
        );

        // Test 12: 잘못된 JSON
        require(
            throwsException([]() {
                (void)io::ProblemJson::deserialize(
                    "invalid-json"
                );
            }),
            "Invalid JSON rejection"
        );

        // Test 13: 지원하지 않는 Schema 버전
        require(
            throwsException([]() {
                (void)io::ProblemJson::deserialize(
                    R"({"schemaVersion":999})"
                );
            }),
            "Unsupported schema rejection"
        );

        // Test 14: 잘못된 열거형 문자열
        auto invalidEnumJson = originalJson;

        const auto position =
            invalidEnumJson.find("\"Elective\"");

        require(
            position != std::string::npos,
            "Elective record exists"
        );

        invalidEnumJson.replace(
            position,
            std::string("\"Elective\"").size(),
            "\"UnknownPriority\""
        );

        require(
            throwsException([&]() {
                (void)io::ProblemJson::deserialize(
                    invalidEnumJson
                );
            }),
            "Invalid enum rejection"
        );

        std::cout
            << "[SUCCESS] All data generator checks passed.\n";

        return 0;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[FAIL] " << e.what() << '\n';

        return 1;
    }
}