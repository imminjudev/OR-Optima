#include "oroptima/io/ProblemJson.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

using nlohmann::json;

namespace oroptima::model {

namespace {

constexpr std::array<std::string_view, 2>
    priorityNames{
        "Elective",
        "Emergency"
    };

constexpr std::array<std::string_view, 3>
    specialtyNames{
        "GeneralSurgery",
        "Orthopedics",
        "CardiacSurgery"
    };

constexpr std::array<std::string_view, 4>
    equipmentNames{
        "CArm",
        "Ultrasound",
        "Laparoscope",
        "HeartLungMachine"
    };

template <typename Enum, std::size_t N>
void writeEnum(
    json& j,
    Enum value,
    const std::array<std::string_view, N>& names
) {
    const auto index =
        static_cast<std::size_t>(value);

    if (index >= names.size()) {
        throw std::invalid_argument(
            "Invalid enum value."
        );
    }

    j = std::string(names[index]);
}

template <typename Enum, std::size_t N>
void readEnum(
    const json& j,
    Enum& value,
    const std::array<std::string_view, N>& names
) {
    const auto name = j.get<std::string>();

    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == name) {
            value = static_cast<Enum>(i);
            return;
        }
    }

    throw std::invalid_argument(
        "Unknown enum value: " + name
    );
}

} // anonymous namespace

// Priority 변환
void to_json(json& j, const Priority& value)
{
    writeEnum(j, value, priorityNames);
}

void from_json(const json& j, Priority& value)
{
    readEnum(j, value, priorityNames);
}

// Specialty 변환
void to_json(json& j, const Specialty& value)
{
    writeEnum(j, value, specialtyNames);
}

void from_json(const json& j, Specialty& value)
{
    readEnum(j, value, specialtyNames);
}

// EquipmentType 변환
void to_json(json& j, const EquipmentType& value)
{
    writeEnum(j, value, equipmentNames);
}

void from_json(const json& j, EquipmentType& value)
{
    readEnum(j, value, equipmentNames);
}

// TimeWindow
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    TimeWindow,
    start,
    end
)

// WorkLimits
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    WorkLimits,
    maxContinuousMinutes,
    minBreakMinutes
)

// Surgery
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    Surgery,
    id,
    name,
    specialty,
    priority,
    estimatedDuration,
    releaseTime,
    requiredNurses,
    requiredFixedEquipment,
    requiredMobileEquipment
)

// OperatingRoom
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    OperatingRoom,
    id,
    fixedEquipment,
    availability,
    regularEnd,
    turnoverMinutes
)

// Surgeon
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    Surgeon,
    id,
    specialty,
    availability,
    regularEnd,
    limits
)

// Nurse
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    Nurse,
    id,
    availability,
    regularEnd,
    limits
)

// Equipment
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    Equipment,
    id,
    type,
    availability
)

// ObjectiveWeights
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    ObjectiveWeights,
    idle,
    overtime,
    electiveWaiting,
    emergencyWaiting
)

// ProblemInstance
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(
    ProblemInstance,
    id,
    horizonMinutes,
    surgeries,
    rooms,
    surgeons,
    nurses,
    equipment,
    weights
)

} // namespace oroptima::model

namespace oroptima::io {

std::string ProblemJson::serialize(
    const model::ProblemInstance& problem
) {
    json document;

    document["schemaVersion"] = 1;
    document["problem"] = problem;

    return document.dump(4);
}

model::ProblemInstance ProblemJson::deserialize(
    const std::string& content
) {
    const auto document = json::parse(content);

    const auto& version =
        document.at("schemaVersion");

    if (!version.is_number_integer() ||
        version != 1) {
        throw std::runtime_error(
            "Unsupported JSON schema version."
        );
    }

    return document.at("problem")
        .get<model::ProblemInstance>();
}

void ProblemJson::write(
    const model::ProblemInstance& problem,
    const std::filesystem::path& path
) {
    const auto content = serialize(problem);

    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(
            path.parent_path()
        );
    }

    std::ofstream output(path);

    if (!output.is_open()) {
        throw std::runtime_error(
            "Cannot open output file: " +
            path.string()
        );
    }

    output << content << '\n';
    output.close();

    if (!output) {
        throw std::runtime_error(
            "Failed to write JSON file."
        );
    }
}

model::ProblemInstance ProblemJson::read(
    const std::filesystem::path& path
) {
    std::ifstream input(path);

    if (!input.is_open()) {
        throw std::runtime_error(
            "Cannot open input file: " +
            path.string()
        );
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();

    if (input.bad() || buffer.bad()) {
        throw std::runtime_error(
            "Failed to read JSON file."
        );
    }

    return deserialize(buffer.str());
}

} // namespace oroptima::io