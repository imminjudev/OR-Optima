#include "oroptima/io/ProblemJson.hpp"
#include "oroptima/scheduler/EventDrivenScheduler.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <system_error>
#include <vector>

using namespace oroptima;
using namespace oroptima::model;
using namespace oroptima::scheduler;

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

template<class T>
T parseNumber(std::string_view text) {
    T value{};

    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);

    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::invalid_argument("Invalid numeric argument");
    }

    return value;
}

int readInt(const json& value, const char* field) {
    if (value.is_number_unsigned()) {
        const auto n = value.get<std::uint64_t>();

        if (n <= static_cast<std::uint64_t>(
                std::numeric_limits<int>::max())) {
            return static_cast<int>(n);
        }
    } else if (value.is_number_integer()) {
        const auto n = value.get<std::int64_t>();

        if (n >= std::numeric_limits<int>::min() &&
            n <= std::numeric_limits<int>::max()) {
            return static_cast<int>(n);
        }
    }

    throw std::invalid_argument(
        std::string("Invalid integer field: ") + field
    );
}

double jsonNumber(long double value) {
    const auto converted = static_cast<double>(value);

    if (!std::isfinite(converted)) {
        throw std::overflow_error("JSON numeric value overflow");
    }

    return converted;
}

json readJson(const fs::path& path) {
    std::ifstream file(path);

    if (!file) {
        throw std::runtime_error(
            "Cannot open input: " + path.string()
        );
    }

    return json::parse(file);
}

void writeJson(const fs::path& path, const json& value) {
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path());
    }

    const auto content = value.dump(4);

    std::ofstream file(path);

    if (!file) {
        throw std::runtime_error("Cannot open output");
    }

    file << content << '\n';
    file.close();

    if (!file) {
        throw std::runtime_error("Failed to write output");
    }
}

void checkVersion(const json& document) {
    const auto& version = document.at("schemaVersion");

    if (!version.is_number_integer() || version != 1) {
        throw std::invalid_argument("Unsupported schema version");
    }
}

void protectInput(
    const fs::path& input,
    const fs::path& output
) {
    if (fs::exists(input) &&
        fs::exists(output) &&
        fs::equivalent(input, output)) {
        throw std::invalid_argument(
            "Input and output paths must differ"
        );
    }
}

Schedule parseSchedule(const json& value) {
    Schedule schedule;

    schedule.instanceId =
        value.at("instanceId").get<Id>();

    const auto& entries = value.at("entries");

    if (!entries.is_array()) {
        throw std::invalid_argument("Schedule entries must be an array");
    }

    for (const auto& item : entries) {
        schedule.entries.push_back({
            item.at("surgeryId").get<Id>(),
            item.at("roomId").get<Id>(),
            item.at("surgeonId").get<Id>(),
            item.at("nurseIds").get<std::vector<Id>>(),
            item.at("equipmentIds").get<std::vector<Id>>(),
            readInt(item.at("start"), "start"),
            readInt(item.at("end"), "end")
        });
    }

    return schedule;
}

json scheduleJson(Schedule schedule) {
    std::sort(
        schedule.entries.begin(),
        schedule.entries.end(),
        [](const ScheduleEntry& a, const ScheduleEntry& b) {
            return std::tie(a.start, a.roomId, a.surgeryId) <
                   std::tie(b.start, b.roomId, b.surgeryId);
        }
    );

    json entries = json::array();

    for (const auto& e : schedule.entries) {
        entries.push_back({
            {"surgeryId", e.surgeryId},
            {"roomId", e.roomId},
            {"surgeonId", e.surgeonId},
            {"nurseIds", e.nurseIds},
            {"equipmentIds", e.equipmentIds},
            {"start", e.start},
            {"end", e.end}
        });
    }

    return {
        {"instanceId", schedule.instanceId},
        {"entries", entries}
    };
}

Specialty parseSpecialty(const std::string& name) {
    if (name == "GeneralSurgery") {
        return Specialty::GeneralSurgery;
    }

    if (name == "Orthopedics") {
        return Specialty::Orthopedics;
    }

    if (name == "CardiacSurgery") {
        return Specialty::CardiacSurgery;
    }

    throw std::invalid_argument("Unknown specialty: " + name);
}

EquipmentType parseEquipment(const std::string& name) {
    if (name == "CArm") {
        return EquipmentType::CArm;
    }

    if (name == "Ultrasound") {
        return EquipmentType::Ultrasound;
    }

    if (name == "Laparoscope") {
        return EquipmentType::Laparoscope;
    }

    if (name == "HeartLungMachine") {
        return EquipmentType::HeartLungMachine;
    }

    throw std::invalid_argument("Unknown equipment: " + name);
}

std::vector<EquipmentType> parseEquipmentList(const json& value) {
    if (!value.is_array()) {
        throw std::invalid_argument("Equipment must be an array");
    }

    std::vector<EquipmentType> result;

    for (const auto& item : value) {
        result.push_back(
            parseEquipment(item.get<std::string>())
        );
    }

    return result;
}

DynamicEvent parseEvent(const json& document) {
    checkVersion(document);

    const auto type = document.at("type").get<std::string>();
    const auto now = readInt(document.at("occurredAt"), "occurredAt");

    if (type == "surgeryDelay") {
        return SurgeryDelayEvent{
            now,
            document.at("surgeryId").get<Id>(),
            readInt(document.at("additionalMinutes"), "additionalMinutes")
        };
    }

    if (type == "emergencyArrival") {
        const auto& item = document.at("surgery");

        Surgery s;

        s.id = item.at("id").get<Id>();
        s.name = item.at("name").get<std::string>();

        s.specialty = parseSpecialty(
            item.at("specialty").get<std::string>()
        );

        s.priority = Priority::Emergency;
        s.releaseTime = now;

        s.estimatedDuration = readInt(
            item.at("estimatedDuration"), "estimatedDuration"
        );

        s.requiredNurses = readInt(
            item.at("requiredNurses"), "requiredNurses"
        );

        s.requiredFixedEquipment = parseEquipmentList(
            item.at("requiredFixedEquipment")
        );

        s.requiredMobileEquipment = parseEquipmentList(
            item.at("requiredMobileEquipment")
        );

        return EmergencyArrivalEvent{now, s};
    }

    throw std::invalid_argument("Unknown event type: " + type);
}

EventDrivenState loadState(
    bool continuing,
    const fs::path& problemPath,
    const json& document
) {
    checkVersion(document);

    EventDrivenState state;

    if (continuing) {
        state.problem = io::ProblemJson::deserialize(
            document.at("problemDocument").dump()
        );

        state.currentTime = readInt(
            document.at("currentTime"), "currentTime"
        );
    } else {
        if (document.contains("problemDocument")) {
            throw std::invalid_argument(
                "Use --continue for a previous dynamic result"
            );
        }

        state.problem = io::ProblemJson::read(problemPath);
        state.currentTime = 0;
    }

    state.schedule = parseSchedule(document.at("schedule"));

    if (document.at("problemId").get<Id>() != state.problem.id ||
        state.schedule.instanceId != state.problem.id) {
        throw std::invalid_argument("Problem ID mismatch");
    }

    return state;
}

json metricsJson(const ScheduleMetrics& m) {
    return {
        {"totalSurgeries", m.totalSurgeries},
        {"assignedSurgeries", m.assignedSurgeries},
        {"unassignedSurgeries", m.unassignedSurgeries},
        {"assignedElective", m.assignedElective},
        {"assignedEmergency", m.assignedEmergency},
        {"unassignedEmergency", m.unassignedEmergency},
        {"surgeryMinutes", m.surgeryMinutes},
        {"regularCapacityMinutes", m.regularCapacityMinutes},
        {"regularSurgeryMinutes", m.regularSurgeryMinutes},
        {"completionPercent", m.completionPercent()},
        {"utilizationPercent", m.utilizationPercent()},
        {"idleMinutes", m.idleMinutes},
        {"turnoverMinutes", m.turnoverMinutes},
        {"roomOvertimeMinutes", m.roomOvertimeMinutes},
        {"surgeonOvertimeMinutes", m.surgeonOvertimeMinutes},
        {"nurseOvertimeMinutes", m.nurseOvertimeMinutes},
        {"totalOvertimeMinutes", m.totalOvertimeMinutes()},
        {"electiveWaitingMinutes", m.electiveWaitingMinutes},
        {"emergencyWaitingMinutes", m.emergencyWaitingMinutes},
        {"makespanMinutes", m.makespanMinutes}
    };
}

json optionalNumber(const std::optional<double>& value) {
    return value ? json(*value) : json(nullptr);
}

json stabilityJson(const StabilityResult& result) {
    const auto& m = result.metrics;

    return {
        {"cost", jsonNumber(result.cost)},
        {"completedSurgeries", m.completedSurgeries},
        {"inProgressSurgeries", m.inProgressSurgeries},
        {"inProgressEndChanges", m.inProgressEndChanges},
        {"baselineFutureSurgeries", m.baselineFutureSurgeries},
        {"retainedSurgeries", m.retainedSurgeries},
        {"changedSurgeries", m.changedSurgeries},
        {"unchangedSurgeries", m.unchangedSurgeries},
        {"droppedSurgeries", m.droppedSurgeries},
        {"newlyAssignedSurgeries", m.newlyAssignedSurgeries},
        {"startTimeChanges", m.startTimeChanges},
        {"earlierStarts", m.earlierStarts},
        {"laterStarts", m.laterStarts},
        {"roomChanges", m.roomChanges},
        {"surgeonChanges", m.surgeonChanges},
        {"nurseChanges", m.nurseChanges},
        {"equipmentChanges", m.equipmentChanges},
        {"futureDurationChanges", m.futureDurationChanges},
        {"totalStartShiftMinutes", m.totalStartShiftMinutes},
        {"maxStartShiftMinutes", m.maxStartShiftMinutes},
        {"stabilityPercent", optionalNumber(m.stabilityPercent())},
        {"meanStartShiftMinutes", optionalNumber(m.meanStartShiftMinutes())}
    };
}

json makeOutput(
    const EventDrivenResult& result,
    const EvaluationResult& before,
    const EvaluationResult& seed,
    const RescheduleConfig& config,
    const json& eventDocument,
    double elapsedMs
) {
    const auto& a = result.application;
    const auto& r = result.rescheduled;
    const auto& m = r.operational.metrics;

    json trace = json::array();

    for (const auto& point : r.trace) {
        trace.push_back({
            {"evaluation", point.evaluation},
            {"unassignedEmergency", point.unassignedEmergency},
            {"unassignedSurgeries", point.unassignedSurgeries},
            {"bestObjective", jsonNumber(point.bestObjective)},
            {"operationalObjective", jsonNumber(point.operationalObjective)},
            {"stabilityCost", jsonNumber(point.stabilityCost)}
        });
    }

    return {
        {"schemaVersion", 1},
        {"problemId", a.problem.id},
        {"algorithm", "dynamic"},
        {"status", "FEASIBLE"},
        {"verified", true},
        {"hasSolution", true},
        {"provenOptimal", false},
        {"bestBound", nullptr},

        {"currentTime", a.currentTime},
        {"event", eventDocument},
        {"affectedSurgeryId", a.affectedSurgeryId},
        {"displacedSurgeryIds", a.displacedSurgeryIds},
        {"seedUnassignedSurgeryIds", a.unassignedSurgeryIds},

        {"assigned", m.assignedSurgeries},
        {"unassigned", m.unassignedSurgeries},
        {"unassignedSurgeryIds", r.decoded.unassignedSurgeryIds},

        {"baselineObjective", jsonNumber(before.objectiveValue)},
        {"seedObjective", jsonNumber(seed.objectiveValue)},
        {"objective", jsonNumber(r.operational.objectiveValue)},
        {"combinedObjective", jsonNumber(r.combinedObjective)},
        {"stabilityWeight", jsonNumber(config.stabilityWeight)},

        {"budget", config.budget},
        {"seed", config.seed},
        {"candidateEvaluations", r.candidateEvaluations},
        {"elapsedMs", elapsedMs},
        {"frozenSurgeries", r.frozenSurgeries},
        {"mutableSurgeries", r.mutableSurgeries},

        {"baselineMetrics", metricsJson(before.metrics)},
        {"seedMetrics", metricsJson(seed.metrics)},
        {"metrics", metricsJson(m)},
        {"stability", stabilityJson(r.stability)},

        {"previousSchedule", scheduleJson(a.previousSchedule)},
        {"seedSchedule", scheduleJson(a.seedSchedule)},
        {"schedule", scheduleJson(r.decoded.schedule)},

        {"problemDocument", json::parse(
            io::ProblemJson::serialize(a.problem)
        )},

        {"traceObjective", "combined"},
        {"trace", trace}
    };
}

} // anonymous namespace

int main(int argc, char* argv[]) {
    if (argc != 8) {
        std::cerr
            << "Usage:\n"
            << "  oroptima_reschedule <problem.json> <baseline.json> "
            << "<event.json> <output.json> <budget> <seed> <weight>\n"
            << "  oroptima_reschedule --continue <previous-result.json> "
            << "<event.json> <output.json> <budget> <seed> <weight>\n";

        return 1;
    }

    try {
        const bool continuing =
            std::string_view(argv[1]) == "--continue";

        const fs::path problemPath(argv[1]);
        const fs::path baselinePath(argv[2]);
        const fs::path eventPath(argv[3]);
        const fs::path outputPath(argv[4]);

        protectInput(baselinePath, outputPath);
        protectInput(eventPath, outputPath);

        if (!continuing) {
            protectInput(problemPath, outputPath);
        }

        RescheduleConfig config;
        config.budget = parseNumber<std::size_t>(argv[5]);
        config.seed = parseNumber<std::uint32_t>(argv[6]);
        config.stabilityWeight = parseNumber<double>(argv[7]);

        if (config.budget == 0 ||
            !std::isfinite(config.stabilityWeight) ||
            config.stabilityWeight < 0.0L) {
            throw std::invalid_argument("Invalid reschedule config");
        }

        const auto baselineDocument = readJson(baselinePath);
        const auto eventDocument = readJson(eventPath);

        const auto state = loadState(
            continuing, problemPath, baselineDocument
        );

        const auto event = parseEvent(eventDocument);

        const auto before = ObjectiveEvaluator{}.evaluate(
            state.problem, state.schedule
        );

        const auto started = std::chrono::steady_clock::now();

        const auto result = EventDrivenScheduler{}.apply(
            state, event, config
        );

        const double elapsedMs =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started
            ).count();

        const auto seed = ObjectiveEvaluator{}.evaluate(
            result.application.problem,
            result.application.seedSchedule
        );

        const auto output = makeOutput(
            result, before, seed, config, eventDocument, elapsedMs
        );

        writeJson(outputPath, output);

        std::cout
            << "[SUCCESS] Dynamic rescheduling completed\n"
            << "Problem : " << result.application.problem.id << '\n'
            << "Time    : " << result.application.currentTime << '\n'
            << "Assigned: " << result.rescheduled.operational.metrics.assignedSurgeries << '\n'
            << "Pending : " << result.rescheduled.operational.metrics.unassignedSurgeries << '\n'
            << "Cost    : " << result.rescheduled.combinedObjective << '\n'
            << "Output  : " << outputPath.string() << '\n';

        return 0;

    } catch (const std::exception& e) {
        std::cerr
            << "[ERROR] "
            << e.what()
            << '\n';

        return 1;
    }
}