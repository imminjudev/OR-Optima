import math
from collections import Counter
from time import perf_counter

import ortools
from ortools.sat.python import cp_model


class ExactSolver:

    def __init__(self, problem):

        self.p = problem

        self.surgeries = problem["surgeries"]
        self.rooms = problem["rooms"]
        self.surgeons = problem["surgeons"]
        self.nurses = problem["nurses"]
        self.equipment = problem["equipment"]

        self.horizon = problem["horizonMinutes"]
        self.n = len(self.surgeries)

        self._validate_input()

        self.model = cp_model.CpModel()

        self.start = {}
        self.end = {}
        self.assigned = {}

        self.room_vars = {}
        self.surgeon_vars = {}
        self.nurse_vars = {}
        self.equipment_vars = {}

        self.idle_terms = []
        self.overtime_terms = []

        self.penalty = self._calculate_penalty()

        self._build_model()

    # ========================================
    # 입력 데이터 검증
    # ========================================

    def _validate_input(self):

        if not isinstance(self.horizon, int):
            raise ValueError("Horizon must be an integer")

        if self.horizon <= 0:
            raise ValueError("Invalid horizon")

        # 초기 정확해법의 문제 규모 제한
        if self.n > 20:
            raise ValueError(
                "Exact solver supports at most 20 surgeries"
            )

        for items in [
            self.surgeries,
            self.rooms,
            self.surgeons,
            self.nurses,
            self.equipment
        ]:

            ids = [item["id"] for item in items]

            if any(not value for value in ids):
                raise ValueError("Empty ID")

            if len(ids) != len(set(ids)):
                raise ValueError("Duplicate ID")

        self.weights = {}

        for key in [
            "idle",
            "overtime",
            "electiveWaiting",
            "emergencyWaiting"
        ]:

            value = self.p["weights"][key]

            if (
                not math.isfinite(value)
                or value < 0
                or value != int(value)
            ):
                raise ValueError(
                    "Only nonnegative integer weights "
                    "are supported"
                )

            self.weights[key] = int(value)

        for surgery in self.surgeries:

            if surgery["estimatedDuration"] <= 0:
                raise ValueError("Invalid surgery duration")

            if not (
                0 <= surgery["releaseTime"] <= self.horizon
            ):
                raise ValueError("Invalid release time")

            if surgery["requiredNurses"] < 0:
                raise ValueError("Invalid nurse count")

            if surgery["priority"] not in [
                "Elective",
                "Emergency"
            ]:
                raise ValueError("Invalid priority")

        for resources in [
            self.rooms,
            self.surgeons,
            self.nurses,
            self.equipment
        ]:

            for resource in resources:

                availability = resource["availability"]

                if not (
                    0 <= availability["start"]
                    < availability["end"]
                    <= self.horizon
                ):
                    raise ValueError("Invalid availability")

                if "regularEnd" in resource:

                    if not (
                        availability["start"]
                        <= resource["regularEnd"]
                        <= availability["end"]
                    ):
                        raise ValueError("Invalid regular end")

        for room in self.rooms:

            if room["turnoverMinutes"] < 0:
                raise ValueError("Invalid turnover")

        for staff in self.surgeons + self.nurses:

            limits = staff["limits"]

            if (
                limits["maxContinuousMinutes"] <= 0
                or limits["minBreakMinutes"] <= 0
            ):
                raise ValueError("Invalid work limits")

    # ========================================
    # 미배정 페널티 계산
    # ========================================

    def _calculate_penalty(self):

        h = self.horizon

        room_count = len(self.rooms)

        staff_count = (
            len(self.surgeons)
            + len(self.nurses)
        )

        upper = h * (
            self.weights["idle"] * room_count
            + self.weights["overtime"]
            * (room_count + staff_count)
        )

        for surgery in self.surgeries:

            key = (
                "emergencyWaiting"
                if surgery["priority"] == "Emergency"
                else "electiveWaiting"
            )

            upper += h * self.weights[key]

        penalty = upper + 1

        if upper + penalty * self.n >= 10**15:
            raise OverflowError("Objective range too large")

        return penalty

    # ========================================
    # 수술 시간 변수 생성
    # ========================================

    def _create_surgery_variables(self):

        for i, surgery in enumerate(self.surgeries):

            self.assigned[i] = self.model.new_bool_var(
                f"assigned_{i}"
            )

            self.start[i] = self.model.new_int_var(
                0,
                self.horizon,
                f"start_{i}"
            )

            self.end[i] = self.model.new_int_var(
                0,
                self.horizon,
                f"end_{i}"
            )

            a = self.assigned[i]
            s = self.start[i]
            e = self.end[i]

            duration = surgery["estimatedDuration"]
            release = surgery["releaseTime"]

            # 배정된 수술의 시간 제약
            self.model.add(
                e == s + duration
            ).only_enforce_if(a)

            self.model.add(
                s >= release
            ).only_enforce_if(a)

            # 미배정 수술의 시간은 0
            self.model.add(
                s == 0
            ).only_enforce_if(a.Not())

            self.model.add(
                e == 0
            ).only_enforce_if(a.Not())

    # ========================================
    # 자원별 초과근무 계산
    # ========================================

    def _add_overtime(
        self,
        i,
        presence,
        regular_end,
        label
    ):

        late_start = self.model.new_int_var(
            0,
            self.horizon,
            f"{label}_late_start"
        )

        late_end = self.model.new_int_var(
            0,
            self.horizon,
            f"{label}_late_end"
        )

        self.model.add_max_equality(
            late_start,
            [0, self.start[i] - regular_end]
        )

        self.model.add_max_equality(
            late_end,
            [0, self.end[i] - regular_end]
        )

        overtime = self.model.new_int_var(
            0,
            self.horizon,
            f"{label}_overtime"
        )

        self.model.add(
            overtime == late_end - late_start
        ).only_enforce_if(presence)

        self.model.add(
            overtime == 0
        ).only_enforce_if(presence.Not())

        self.overtime_terms.append(overtime)

    # ========================================
    # 공통 자원 배정 변수 생성
    # ========================================

    def _create_resource_variable(
        self,
        i,
        j,
        resource,
        kind,
        storage,
        turnover=0
    ):

        label = f"{kind}_{i}_{j}"

        presence = self.model.new_bool_var(
            f"{label}_assigned"
        )

        storage[i, j] = presence

        availability = resource["availability"]

        self.model.add(
            self.start[i] >= availability["start"]
        ).only_enforce_if(presence)

        self.model.add(
            self.end[i] <= availability["end"]
        ).only_enforce_if(presence)

        self.model.add_implication(
            presence,
            self.assigned[i]
        )

        duration = self.surgeries[i]["estimatedDuration"]

        # 수술실에는 청소시간까지 포함한다.
        interval = (
            self.model.new_optional_fixed_size_interval_var(
                self.start[i],
                duration + turnover,
                presence,
                f"{label}_interval"
            )
        )

        # 장비에는 초과근무 비용을 부과하지 않는다.
        if kind != "equipment":

            self._add_overtime(
                i,
                presence,
                resource["regularEnd"],
                label
            )

        return interval

    # ========================================
    # 수술실 내부 유휴시간 계산
    # ========================================

    def _add_room_idle(
        self,
        room_index,
        room,
        candidates
    ):

        if not candidates:
            return

        starts = []
        ends = []
        presences = []
        durations = []

        for i, presence in candidates:

            first = self.model.new_int_var(
                0,
                self.horizon,
                f"room_{room_index}_{i}_first"
            )

            last = self.model.new_int_var(
                0,
                self.horizon,
                f"room_{room_index}_{i}_last"
            )

            # 배정된 수술만 최소 시작시간 계산에 포함
            self.model.add(
                first == self.start[i]
            ).only_enforce_if(presence)

            self.model.add(
                first == self.horizon
            ).only_enforce_if(presence.Not())

            # 배정된 수술만 최대 종료시간 계산에 포함
            self.model.add(
                last == self.end[i]
            ).only_enforce_if(presence)

            self.model.add(
                last == 0
            ).only_enforce_if(presence.Not())

            starts.append(first)
            ends.append(last)
            presences.append(presence)

            durations.append(
                self.surgeries[i]["estimatedDuration"]
                * presence
            )

        first_start = self.model.new_int_var(
            0,
            self.horizon,
            f"room_{room_index}_first_start"
        )

        last_end = self.model.new_int_var(
            0,
            self.horizon,
            f"room_{room_index}_last_end"
        )

        self.model.add_min_equality(
            first_start,
            starts
        )

        self.model.add_max_equality(
            last_end,
            ends
        )

        used = self.model.new_bool_var(
            f"room_{room_index}_used"
        )

        count = sum(presences)

        self.model.add(
            count >= 1
        ).only_enforce_if(used)

        self.model.add(
            count == 0
        ).only_enforce_if(used.Not())

        idle = self.model.new_int_var(
            0,
            self.horizon,
            f"room_{room_index}_idle"
        )

        turnover = room["turnoverMinutes"]

        self.model.add(
            idle ==
            last_end - first_start
            - sum(durations)
            - turnover * (count - 1)
        ).only_enforce_if(used)

        self.model.add(
            idle == 0
        ).only_enforce_if(used.Not())

        self.idle_terms.append(idle)

    # ========================================
    # 수술실 제약조건
    # ========================================

    def _add_room_constraints(self):

        for j, room in enumerate(self.rooms):

            intervals = []
            candidates = []

            available = Counter(
                room["fixedEquipment"]
            )

            for i, surgery in enumerate(self.surgeries):

                required = Counter(
                    surgery["requiredFixedEquipment"]
                )

                # 고정 장비 종류와 수량 검사
                if any(
                    available[key] < count
                    for key, count in required.items()
                ):
                    continue

                interval = self._create_resource_variable(
                    i,
                    j,
                    room,
                    "room",
                    self.room_vars,
                    room["turnoverMinutes"]
                )

                intervals.append(interval)

                candidates.append(
                    (i, self.room_vars[i, j])
                )

            if intervals:
                self.model.add_no_overlap(intervals)

            self._add_room_idle(
                j,
                room,
                candidates
            )

        # 배정된 수술에는 수술실 하나 필요
        for i in range(self.n):

            choices = [
                value
                for (k, j), value in self.room_vars.items()
                if k == i
            ]

            self.model.add(
                sum(choices) == self.assigned[i]
            )

    # ========================================
    # 의료진 연속 근무 제약조건
    # ========================================

    def _add_work_limits(
        self,
        staff,
        candidates,
        label
    ):

        if not candidates:
            return

        limits = staff["limits"]

        max_work = limits["maxContinuousMinutes"]
        min_break = limits["minBreakMinutes"]

        arcs = []
        block_start = {}

        empty = self.model.new_bool_var(
            f"{label}_empty"
        )

        presence_sum = sum(
            presence
            for _, presence in candidates
        )

        self.model.add(
            presence_sum == 0
        ).only_enforce_if(empty)

        self.model.add(
            presence_sum >= 1
        ).only_enforce_if(empty.Not())

        # 노드 0은 가상의 시작 및 종료 노드
        arcs.append((0, 0, empty))

        nodes = {
            i: node
            for node, (i, _) in enumerate(
                candidates,
                start=1
            )
        }

        for i, presence in candidates:

            node = nodes[i]

            block_start[i] = self.model.new_int_var(
                0,
                self.horizon,
                f"{label}_block_{i}"
            )

            # 미배정 수술은 자기 자신으로 연결
            arcs.append(
                (node, node, presence.Not())
            )

            first = self.model.new_bool_var(
                f"{label}_first_{i}"
            )

            last = self.model.new_bool_var(
                f"{label}_last_{i}"
            )

            arcs.append((0, node, first))
            arcs.append((node, 0, last))

            self.model.add_implication(
                first,
                presence
            )

            self.model.add_implication(
                last,
                presence
            )

            # 첫 수술에서 근무 구간 시작
            self.model.add(
                block_start[i] == self.start[i]
            ).only_enforce_if(first)

            self.model.add(
                block_start[i] <= self.start[i]
            ).only_enforce_if(presence)

            self.model.add(
                self.end[i] - block_start[i]
                <= max_work
            ).only_enforce_if(presence)

        # 수술 간 선후관계 생성
        for i, presence_i in candidates:

            for j, presence_j in candidates:

                if i == j:
                    continue

                follows = self.model.new_bool_var(
                    f"{label}_arc_{i}_{j}"
                )

                arcs.append(
                    (nodes[i], nodes[j], follows)
                )

                self.model.add_implication(
                    follows,
                    presence_i
                )

                self.model.add_implication(
                    follows,
                    presence_j
                )

                gap = self.start[j] - self.end[i]

                self.model.add(
                    gap >= 0
                ).only_enforce_if(follows)

                rested = self.model.new_bool_var(
                    f"{label}_rest_{i}_{j}"
                )

                # 충분한 휴식시간
                self.model.add(
                    gap >= min_break
                ).only_enforce_if([follows, rested])

                self.model.add(
                    block_start[j] == self.start[j]
                ).only_enforce_if([follows, rested])

                # 불충분한 휴식시간
                self.model.add(
                    gap <= min_break - 1
                ).only_enforce_if(
                    [follows, rested.Not()]
                )

                self.model.add(
                    block_start[j] == block_start[i]
                ).only_enforce_if(
                    [follows, rested.Not()]
                )

        self.model.add_circuit(arcs)

    # ========================================
    # 의사 및 간호사 제약조건
    # ========================================

    def _add_staff_constraints(
        self,
        resources,
        kind,
        storage
    ):

        for j, staff in enumerate(resources):

            intervals = []
            candidates = []

            for i, surgery in enumerate(self.surgeries):

                if kind == "surgeon":

                    if (
                        staff["specialty"]
                        != surgery["specialty"]
                    ):
                        continue

                if (
                    kind == "nurse"
                    and surgery["requiredNurses"] == 0
                ):
                    continue

                interval = self._create_resource_variable(
                    i,
                    j,
                    staff,
                    kind,
                    storage
                )

                intervals.append(interval)

                candidates.append(
                    (i, storage[i, j])
                )

            if intervals:
                self.model.add_no_overlap(intervals)

            self._add_work_limits(
                staff,
                candidates,
                f"{kind}_{j}"
            )

        for i, surgery in enumerate(self.surgeries):

            choices = [
                value
                for (k, j), value in storage.items()
                if k == i
            ]

            required = (
                1
                if kind == "surgeon"
                else surgery["requiredNurses"]
            )

            self.model.add(
                sum(choices)
                == required * self.assigned[i]
            )

    # ========================================
    # 이동형 의료 장비 제약조건
    # ========================================

    def _add_equipment_constraints(self):

        for j, equipment in enumerate(self.equipment):

            intervals = []

            for i, surgery in enumerate(self.surgeries):

                if (
                    equipment["type"]
                    not in surgery["requiredMobileEquipment"]
                ):
                    continue

                interval = self._create_resource_variable(
                    i,
                    j,
                    equipment,
                    "equipment",
                    self.equipment_vars
                )

                intervals.append(interval)

            if intervals:
                self.model.add_no_overlap(intervals)

        for i, surgery in enumerate(self.surgeries):

            required = Counter(
                surgery["requiredMobileEquipment"]
            )

            for equipment_type, count in required.items():

                choices = [
                    value
                    for (k, j), value
                    in self.equipment_vars.items()
                    if (
                        k == i
                        and self.equipment[j]["type"]
                        == equipment_type
                    )
                ]

                self.model.add(
                    sum(choices)
                    == count * self.assigned[i]
                )

    # ========================================
    # 목적함수 설정
    # ========================================

    def _add_objective(self):

        waiting_terms = []

        for i, surgery in enumerate(self.surgeries):

            waiting = (
                self.start[i]
                - surgery["releaseTime"] * self.assigned[i]
            )

            key = (
                "emergencyWaiting"
                if surgery["priority"] == "Emergency"
                else "electiveWaiting"
            )

            waiting_terms.append(
                self.weights[key] * waiting
            )

        unassigned = (
            self.n - sum(self.assigned.values())
        )

        self.objective = (
            self.weights["idle"]
            * sum(self.idle_terms)

            + self.weights["overtime"]
            * sum(self.overtime_terms)

            + sum(waiting_terms)

            + self.penalty * unassigned
        )

        self.model.minimize(self.objective)

    # ========================================
    # 전체 CP-SAT 모델 생성
    # ========================================

    def _build_model(self):

        self._create_surgery_variables()

        self._add_room_constraints()

        self._add_staff_constraints(
            self.surgeons,
            "surgeon",
            self.surgeon_vars
        )

        self._add_staff_constraints(
            self.nurses,
            "nurse",
            self.nurse_vars
        )

        self._add_equipment_constraints()

        self._add_objective()

    # ========================================
    # 배정된 자원 ID 반환
    # ========================================

    def _selected_ids(
        self,
        solver,
        surgery_index,
        storage,
        resources
    ):

        return [
            resources[j]["id"]
            for (i, j), variable in storage.items()
            if (
                i == surgery_index
                and solver.value(variable)
            )
        ]

    # ========================================
    # CP-SAT 실행
    # ========================================

    def solve(
        self,
        time_limit=60.0,
        workers=1,
        seed=42
    ):

        if (
            not math.isfinite(time_limit)
            or time_limit <= 0
        ):
            raise ValueError("Invalid time limit")

        if workers < 1:
            raise ValueError("Invalid worker count")

        validation_error = self.model.validate()

        if validation_error:
            raise ValueError(validation_error)

        solver = cp_model.CpSolver()

        solver.parameters.max_time_in_seconds = time_limit
        solver.parameters.num_search_workers = workers
        solver.parameters.random_seed = seed

        started = perf_counter()

        status = solver.solve(self.model)

        elapsed = (
            perf_counter() - started
        ) * 1000.0

        has_solution = status in [
            cp_model.OPTIMAL,
            cp_model.FEASIBLE
        ]

        result = {
            "schemaVersion": 1,
            "problemId": self.p["id"],
            "algorithm": "CP-SAT",
            "ortoolsVersion": ortools.__version__,
            "status": solver.status_name(status),
            "provenOptimal": status == cp_model.OPTIMAL,
            "objective": None,
            "bestBound": None,
            "penaltyPerUnassigned": self.penalty,
            "assigned": None,
            "unassigned": None,
            "unassignedSurgeryIds": None,
            "elapsedMs": elapsed,
            "timeLimitSeconds": time_limit,
            "workers": workers,
            "seed": seed,
            "schedule": None
        }

        if not has_solution:
            return result

        entries = []
        unassigned_ids = []

        for i, surgery in enumerate(self.surgeries):

            if not solver.value(self.assigned[i]):

                unassigned_ids.append(surgery["id"])

                continue

            rooms = self._selected_ids(
                solver,
                i,
                self.room_vars,
                self.rooms
            )

            surgeons = self._selected_ids(
                solver,
                i,
                self.surgeon_vars,
                self.surgeons
            )

            nurses = self._selected_ids(
                solver,
                i,
                self.nurse_vars,
                self.nurses
            )

            equipment = self._selected_ids(
                solver,
                i,
                self.equipment_vars,
                self.equipment
            )

            entries.append({
                "surgeryId": surgery["id"],
                "roomId": rooms[0],
                "surgeonId": surgeons[0],
                "nurseIds": nurses,
                "equipmentIds": equipment,
                "start": solver.value(self.start[i]),
                "end": solver.value(self.end[i])
            })

        entries.sort(
            key=lambda e: (
                e["start"],
                e["roomId"],
                e["surgeryId"]
            )
        )

        result["objective"] = solver.value(
            self.objective
        )

        result["bestBound"] = solver.best_objective_bound

        result["assigned"] = len(entries)

        result["unassigned"] = len(unassigned_ids)

        result["unassignedSurgeryIds"] = unassigned_ids

        result["schedule"] = {
            "instanceId": self.p["id"],
            "entries": entries
        }

        return result