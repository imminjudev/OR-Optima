#include "oroptima/scheduler/DynamicRescheduler.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace oroptima::scheduler {

using namespace model;

namespace {

using SurgeryIndex =
    std::unordered_map<Id, const Surgery*>;

struct Candidate {
    DecodeResult decoded;
    EvaluationResult operational;
    StabilityResult stability;
    long double combined{};
};

struct Chromosome {
    std::vector<Id> order;
    RoomAssignments rooms;
};

// 미배정 응급/전체 수술을 먼저 비교한다.
bool better(const Candidate& a, const Candidate& b) {
    const auto& x = a.operational.metrics;
    const auto& y = b.operational.metrics;

    return std::tie(
        x.unassignedEmergency,
        x.unassignedSurgeries,
        a.combined
    ) < std::tie(
        y.unassignedEmergency,
        y.unassignedSurgeries,
        b.combined
    );
}

// 기존 일정에서 아직 배정되지 않은 수술 목록을 생성한다.
DecodeResult makeBaseline(
    const ProblemInstance& p,
    const Schedule& baseline
) {
    DecodeResult result;
    result.schedule = baseline;

    std::unordered_set<Id> assigned;

    for (const auto& entry : baseline.entries) {
        assigned.insert(entry.surgeryId);
    }

    for (const auto& s : p.surgeries) {
        if (!assigned.contains(s.id)) {
            result.unassignedSurgeryIds.push_back(s.id);
        }
    }

    return result;
}

void prioritize(
    std::vector<Id>& order,
    const SurgeryIndex& index
) {
    std::stable_sort(
        order.begin(), order.end(),
        [&](const Id& a, const Id& b) {
            const auto& x = *index.at(a);
            const auto& y = *index.at(b);

            if (x.priority != y.priority) {
                return x.priority == Priority::Emergency;
            }

            return x.releaseTime < y.releaseTime;
        }
    );
}

bool compatible(
    const OperatingRoom& room,
    const Surgery& surgery
) {
    auto available = room.fixedEquipment;
    auto required = surgery.requiredFixedEquipment;

    std::sort(available.begin(), available.end());
    std::sort(required.begin(), required.end());

    return std::includes(
        available.begin(), available.end(),
        required.begin(), required.end()
    );
}

std::size_t pick(
    std::mt19937& rng,
    std::size_t count
) {
    return std::uniform_int_distribution<std::size_t>(
        0, count - 1
    )(rng);
}

// 순서 교환, 삽입 또는 수술실 배정 변경
void mutate(
    Chromosome& c,
    const ProblemInstance& p,
    const SurgeryIndex& index,
    std::mt19937& rng
) {
    const auto n = c.order.size();
    auto move = pick(rng, 3);

    if (n < 2) {
        move = 2;
    }

    if (move == 0 || move == 1) {
        const auto i = pick(rng, n);
        auto j = pick(rng, n - 1);

        if (j >= i) {
            ++j;
        }

        if (move == 0) {
            std::swap(c.order[i], c.order[j]);
        } else {
            auto id = c.order[i];

            using Difference =
                std::vector<Id>::difference_type;

            c.order.erase(
                c.order.begin() + static_cast<Difference>(i)
            );
            c.order.insert(
                c.order.begin() + static_cast<Difference>(j),
                std::move(id)
            );
        }

        return;
    }

    const auto& id = c.order[pick(rng, n)];

    // nullopt는 수술실 자동 배정을 의미한다.
    std::vector<std::optional<Id>> choices;

    const auto current = c.rooms.find(id);

    if (current != c.rooms.end()) {
        choices.emplace_back(std::nullopt);
    }

    for (const auto& room : p.rooms) {
        if (
            compatible(room, *index.at(id)) &&
            (current == c.rooms.end() ||
             current->second != room.id)
        ) {
            choices.emplace_back(room.id);
        }
    }

    if (choices.empty()) {
        if (n > 1) {
            std::swap(c.order[0], c.order[1]);
        }
        return;
    }

    const auto& selected =
        choices[pick(rng, choices.size())];

    if (selected) {
        c.rooms[id] = *selected;
    } else {
        c.rooms.erase(id);
    }
}

} // anonymous namespace

RescheduleResult DynamicRescheduler::reschedule(
    const ProblemInstance& p,
    const Schedule& baseline,
    Minute currentTime,
    const RescheduleConfig& config
) const {
    return reschedule(
        p, baseline, baseline, currentTime, config
    );
}

RescheduleResult DynamicRescheduler::reschedule(
    const ProblemInstance& p,
    const Schedule& baseline,
    const Schedule& seedSchedule,
    Minute currentTime,
    const RescheduleConfig& config
) const {
    if (
        currentTime < 0 ||
        currentTime > p.horizonMinutes ||
        config.budget == 0 ||
        !std::isfinite(config.stabilityWeight) ||
        config.stabilityWeight < 0.0L
    ) {
        throw std::invalid_argument(
            "Invalid rescheduling configuration"
        );
    }

    ScheduleDecoder decoder;
    ObjectiveEvaluator objective;
    StabilityEvaluator stability;

    const auto evaluate = [&](DecodeResult decoded) {
        Candidate c;

        c.operational =
            objective.evaluate(p, decoded.schedule);

        c.stability = stability.evaluate(
            baseline,
            decoded.schedule,
            currentTime,
            config.stabilityWeights
        );

        c.combined =
            c.operational.objectiveValue +
            config.stabilityWeight * c.stability.cost;

        if (!std::isfinite(c.combined)) {
            throw std::overflow_error(
                "Combined objective overflow"
            );
        }

        c.decoded = std::move(decoded);

        return c;
    };

    // 실행 가능한 초기 일정을 첫 번째 후보로 사용한다.
    // 안정성은 별도로 이벤트 발생 전 baseline과 비교한다.
    auto best = evaluate(makeBaseline(p, seedSchedule));

    RescheduleResult result;

    SurgeryIndex index;

    for (const auto& s : p.surgeries) {
        index.emplace(s.id, &s);
    }

    // 이 인터페이스는 기존 수술이 유지되는 이벤트를 지원한다.
    for (const auto& entry : baseline.entries) {
        if (!index.contains(entry.surgeryId)) {
            throw std::invalid_argument(
                "Baseline surgery missing from problem: " +
                entry.surgeryId
            );
        }
    }

    std::vector<ScheduleEntry> frozen;
    std::vector<const ScheduleEntry*> future;

    for (const auto& entry : seedSchedule.entries) {
        if (entry.start < currentTime) {
            frozen.push_back(entry);
        } else {
            future.push_back(&entry);
        }
    }

    std::sort(
        future.begin(), future.end(),
        [](const auto* a, const auto* b) {
            return std::tie(a->start, a->surgeryId) <
                   std::tie(b->start, b->surgeryId);
        }
    );

    Chromosome initial;

    for (const auto* entry : future) {
        initial.order.push_back(entry->surgeryId);
        initial.rooms[entry->surgeryId] = entry->roomId;
    }

    auto missing = best.decoded.unassignedSurgeryIds;
    prioritize(missing, index);

    initial.order.insert(
        initial.order.end(), missing.begin(), missing.end()
    );

    result.frozenSurgeries = frozen.size();
    result.mutableSurgeries = initial.order.size();

    const auto record = [&] {
        ++result.candidateEvaluations;

        const auto& m = best.operational.metrics;

        result.trace.push_back({
            result.candidateEvaluations,
            m.unassignedEmergency,
            m.unassignedSurgeries,
            best.combined,
            best.operational.objectiveValue,
            best.stability.cost
        });
    };

    const auto available = [&] {
        return result.candidateEvaluations < config.budget;
    };

    const auto consider = [&](const Candidate& candidate) {
        if (better(candidate, best)) {
            best = candidate;
        }

        record();
    };

    record();

    // 초기 일정 전체를 유지하고 빈 시간에 미배정 수술만 삽입한다.
    if (available() && !missing.empty()) {
        consider(evaluate(decoder.decodeRemaining(
            p, missing, seedSchedule.entries, currentTime
        )));
    }

    // 별도의 탐색 상태를 유지해 기존 일정에 갇히지 않게 한다.
    std::optional<Candidate> searchBest;
    Chromosome searchState;

    const auto explore = [&](Chromosome chromosome) {
        auto candidate = evaluate(decoder.decodeRemaining(
            p,
            chromosome.order,
            frozen,
            currentTime,
            chromosome.rooms
        ));

        consider(candidate);

        if (!searchBest || better(candidate, *searchBest)) {
            searchBest = std::move(candidate);
            searchState = std::move(chromosome);
        }
    };

    if (available() && !initial.order.empty()) {
        // 기존 예정 순서 및 수술실 우선
        explore(initial);
    }

    if (available() && !initial.order.empty()) {
        // 응급 우선, 수술실 자동 배정
        auto urgent = initial;
        prioritize(urgent.order, index);
        urgent.rooms.clear();

        explore(std::move(urgent));
    }

    std::mt19937 rng(config.seed);

    // Hill climbing 기반의 제한된 지역 탐색
    while (available() && searchBest) {
        auto next = searchState;

        mutate(next, p, index, rng);

        // 실제 변경할 수 있는 것이 없는 경우 탐색 종료
        if (
            next.order == searchState.order &&
            next.rooms == searchState.rooms
        ) {
            break;
        }

        explore(std::move(next));
    }

    result.decoded = std::move(best.decoded);
    result.operational = best.operational;
    result.stability = best.stability;
    result.combinedObjective = best.combined;

    return result;
}

} // namespace oroptima::scheduler