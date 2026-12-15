#include "oroptima/generator/SyntheticDataGenerator.hpp"
#include "oroptima/io/ProblemJson.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace oroptima;

namespace {

template <typename T>
T parseNumber(std::string_view text)
{
    T value{};

    const auto* begin = text.data();
    const auto* end = begin + text.size();

    const auto result =
        std::from_chars(begin, end, value);

    if (result.ec != std::errc{} ||
        result.ptr != end) {
        throw std::invalid_argument(
            "Invalid numeric argument."
        );
    }

    return value;
}

void printUsage()
{
    std::cout
        << "Usage:\n"
        << "  oroptima_generate "
        << "<output> <surgeries> <seed>\n\n"
        << "Optional resource settings:\n"
        << "  oroptima_generate "
        << "<output> <surgeries> <seed> "
        << "<rooms> <surgeons> <nurses> "
        << "<mobile_per_type> <emergency_percent>\n";
}

} // anonymous namespace

int main(int argc, char* argv[])
{
    if (argc != 4 && argc != 9) {
        printUsage();
        return 1;
    }

    try {
        generator::GenerationConfig config;

        config.surgeryCount =
            parseNumber<int>(argv[2]);

        config.seed =
            parseNumber<std::uint32_t>(argv[3]);

        if (argc == 9) {
            config.roomCount =
                parseNumber<int>(argv[4]);

            config.surgeonCount =
                parseNumber<int>(argv[5]);

            config.nurseCount =
                parseNumber<int>(argv[6]);

            config.mobileUnitsPerType =
                parseNumber<int>(argv[7]);

            config.emergencyPercent =
                parseNumber<int>(argv[8]);
        }

        generator::SyntheticDataGenerator generator;

        const auto problem =
            generator.generate(config);

        const auto emergencyCount =
            std::count_if(
                problem.surgeries.begin(),
                problem.surgeries.end(),
                [](const model::Surgery& surgery) {
                    return surgery.priority ==
                        model::Priority::Emergency;
                }
            );

        io::ProblemJson::write(
            problem,
            argv[1]
        );

        std::cout
            << "================================\n"
            << " OR-Optima Data Generator\n"
            << "================================\n";

        std::cout
            << "Problem ID : " << problem.id << '\n'
            << "Seed       : " << config.seed << '\n'
            << "Surgeries  : "
            << problem.surgeries.size() << '\n'
            << "Emergency  : " << emergencyCount << '\n'
            << "Elective   : "
            << problem.surgeries.size() - emergencyCount
            << '\n'
            << "Rooms      : "
            << problem.rooms.size() << '\n'
            << "Surgeons   : "
            << problem.surgeons.size() << '\n'
            << "Nurses     : "
            << problem.nurses.size() << '\n'
            << "Equipment  : "
            << problem.equipment.size() << '\n'
            << "Output     : " << argv[1] << '\n';

        std::cout << "[SUCCESS] Dataset generated.\n";

        return 0;
    }
    catch (const std::exception& e) {
        std::cerr
            << "[ERROR] " << e.what() << '\n';

        return 1;
    }
}