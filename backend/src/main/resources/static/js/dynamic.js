"use strict";

(() => {

    const $ = id => document.getElementById(id);

    const state = {
        busy: false,
        source: null,
        problem: null,
        revision: null,
        page: 0,
        pages: 0
    };

    const fmt = new Intl.NumberFormat("ko-KR", {
        maximumFractionDigits: 3
    });

    const valid = x =>
        typeof x === "number" && Number.isFinite(x);

    const number = x =>
        valid(x) ? fmt.format(x) : "—";

    const signed = x =>
        valid(x) ? (x > 0 ? "+" : "") + number(x) : "—";

    const value = id => $(id).valueAsNumber;

    const set = (id, text) => {
        $(id).textContent = text;
    };

    const activeProblem = () =>

        state.revision?.result.problemDocument?.problem
        ?? state.problem?.problem;

    const activeSchedule = () =>

        state.revision?.result.schedule
        ?? state.source?.result.schedule;

    const currentTime = () =>
        state.revision?.result.currentTime ?? 0;

    const types = {

        emergencyArrival: "응급 발생",

        surgeryDelay: "수술 지연"
    };

    const labels = {

        unchanged: "유지",

        frozen: "고정 유지",

        changed: "변경",

        extended: "시간 연장",

        added: "신규 배정",

        dropped: "배정 취소",

        pending: "미배정"
    };

    // ========================================
    // Utilities
    // ========================================

    function message(id, text, kind = "") {

        set(id, text);

        $(id).className =
            "lab-message" + (kind ? " " + kind : "");
    }

    async function api(
        url,
        options = {},
        timeout = 20000
    ) {

        const controller = new AbortController();

        const timer = setTimeout(
            () => controller.abort(),
            timeout
        );

        try {

            const response = await fetch(url, {

                ...options,

                cache: "no-store",

                headers: {
                    Accept: "application/json",
                    ...options.headers
                },

                signal: controller.signal
            });

            const body =
                await response.json().catch(() => null);

            if (!response.ok) {

                throw new Error(
                    body?.detail
                    ?? body?.message
                    ?? `HTTP ${response.status}`
                );
            }

            if (body === null) {

                throw new Error(
                    "올바른 JSON 응답이 아닙니다."
                );
            }

            return body;

        } catch (error) {

            if (error.name === "AbortError") {

                throw new Error("서버 응답 시간 초과");
            }

            throw error;

        } finally {

            clearTimeout(timer);
        }
    }

    function controls() {

        $("source-fields").disabled = state.busy;

        $("event-fields").disabled =
            state.busy || !state.source;

        $("reset-version").disabled =
            state.busy || !state.revision;

        $("refresh-history").disabled =
            state.busy || !state.source;

        $("previous-history").disabled =
            state.busy || state.page <= 0;

        $("next-history").disabled =
            state.busy || state.page + 1 >= state.pages;

        document.querySelectorAll("[data-open-revision]")

            .forEach(button => {

                button.disabled = state.busy;
            });
    }

    async function run(action, target) {

        if (state.busy) {
            return;
        }

        state.busy = true;

        controls();

        try {

            await action();

        } catch (error) {

            message(target, error.message, "error");

        } finally {

            state.busy = false;

            controls();
        }
    }

    function element(tag, cls = "", text = "") {

        const node = document.createElement(tag);

        node.className = cls;

        node.textContent = text;

        return node;
    }

    function row(values) {

        const tr = document.createElement("tr");

        for (const text of values) {

            tr.append(
                element("td", "", text)
            );
        }

        return tr;
    }

    function empty(id, text, cols) {

        const tr = row([text]);

        tr.firstElementChild.colSpan = cols;

        tr.firstElementChild.className = "empty";

        $(id).replaceChildren(tr);
    }

    // ========================================
    // Source schedule
    // ========================================

    function clearSource() {

        state.source = null;

        state.problem = null;

        state.revision = null;

        state.page = 0;

        state.pages = 0;

        $("source-info").hidden = true;

        $("schedule-panel").hidden = true;

        $("analysis").hidden = true;

        message("source-message", "");

        message("event-message", "");

        empty(
            "history-table",
            "실험을 먼저 불러오세요.",
            7
        );

        set("history-page", "—");

        controls();
    }

    function updateUrl() {

        const url = new URL(location.href);

        url.searchParams.set(
            "jobId",
            String(state.source.experiment.id)
        );

        if (state.revision) {

            url.searchParams.set(
                "revisionId",
                String(state.revision.revisionId)
            );

        } else {

            url.searchParams.delete("revisionId");
        }

        history.replaceState(null, "", url);
    }

    async function loadSource(
        id = $("experiment-id").value.trim()
    ) {

        if (!/^[1-9]\d{0,18}$/.test(id)) {

            throw new Error(
                "올바른 실험 ID를 입력하세요."
            );
        }

        clearSource();

        const source = await api(
            `/api/experiments/${id}`
        );

        const r = source.result;

        if (

            source.experiment?.status !== "COMPLETED"

            || r?.verified !== true

            || !["FEASIBLE", "OPTIMAL"].includes(r?.status)

            || !Array.isArray(r?.schedule?.entries)

        ) {

            throw new Error(
                "검증된 정적 일정이 있는 완료 실험만 사용할 수 있습니다."
            );
        }

        const dataset = await api(
            `/api/datasets/${source.experiment.datasetId}`
        );

        if (

            !Array.isArray(
                dataset.problemDocument?.problem?.rooms
            )

            || !Array.isArray(
                dataset.problemDocument?.problem?.surgeries
            )

        ) {

            throw new Error(
                "원본 문제 데이터가 올바르지 않습니다."
            );
        }

        state.source = source;

        state.problem = dataset.problemDocument;

        $("experiment-id").value =
            String(source.experiment.id);

        set(

            "source-name",

            `#${source.experiment.id}`

            + ` · ${source.experiment.algorithm}`

            + ` · ${source.experiment.problemId}`
        );

        $("original-link").href =
            `/results.html?jobId=${source.experiment.id}`;

        $("source-info").hidden = false;

        message(

            "source-message",

            "기준 일정을 불러왔습니다.",

            "success"
        );

        renderState();

        await loadHistory(0);
    }

    // ========================================
    // Event configuration
    // ========================================

    function newEmergencyId() {

        const used = new Set(

            activeProblem().surgeries.map(s => s.id)
        );

        let n = 1;

        while (used.has("EM-" + n)) {

            n++;
        }

        return "EM-" + n;
    }

    function updateDelayOptions() {

        const time = value("event-time");

        const select = $("delay-surgery");

        const previous = select.value;

        select.replaceChildren(
            new Option("진행 중인 수술 선택", "")
        );

        const running =

            (activeSchedule()?.entries ?? [])

                .filter(e =>

                    e.start < time && time < e.end
                );

        for (const e of running) {

            select.append(

                new Option(

                    `${e.surgeryId} · ${e.roomId}`

                    + ` · ${e.start}–${e.end}분`,

                    e.surgeryId
                )
            );
        }

        if (running.some(e => e.surgeryId === previous)) {

            select.value = previous;

        } else if (running.length) {

            select.value = running[0].surgeryId;
        }

        const chosen = running.find(

            e => e.surgeryId === select.value
        );

        const remaining = chosen

            ? activeProblem().horizonMinutes - chosen.end

            : 0;

        $("additional-minutes").max =
            String(Math.max(1, remaining));

        set(

            "delay-note",

            chosen

                ? `계획 범위상 최대 추가시간: ${remaining}분`
                    + " (자원 제약은 서버에서 검증)"

                : "이 시각에 진행 중인 수술이 없습니다."
        );

        $("apply-event").disabled =

            $("event-type").value === "surgeryDelay"

            && (!chosen || remaining < 1);
    }

    function toggleType() {

        const delay =
            $("event-type").value === "surgeryDelay";

        $("delay-fields").hidden = !delay;

        $("delay-fields").disabled = !delay;

        $("emergency-fields").hidden = delay;

        $("emergency-fields").disabled = delay;

        if (state.source) {

            updateDelayOptions();
        }
    }

    function renderState() {

        const p = activeProblem();

        const r = state.revision?.result;

        set(

            "active-version",

            state.revision

                ? `현재 기준: 버전 #${state.revision.revisionId}`

                : "현재 기준: 최초 최적화 일정"
        );

        set(

            "current-time",

            `현재 시각 ${currentTime()}분`

            + ` / 계획 범위 ${p.horizonMinutes}분`
        );

        $("event-time").min =
            String(currentTime());

        $("event-time").max =
            String(p.horizonMinutes);

        let next = currentTime();

        if (!state.revision) {

            const first = activeSchedule().entries.find(

                e => e.start + 1 < e.end
            );

            next = first ? first.start + 1 : 0;
        }

        $("event-time").value = String(next);

        $("emergency-id").value = newEmergencyId();

        toggleType();

        renderTimeline();

        $("analysis").hidden = !r;

        if (r) {

            renderAnalysis(r);
        }

        updateUrl();

        highlightHistory();

        controls();
    }

    const selected = id =>

        Array.from(
            $(id).selectedOptions,
            x => x.value
        );

    // ========================================
    // Dynamic rescheduling API
    // ========================================

    async function applyEvent() {

        if (!state.source) {
            return;
        }

        const p = activeProblem();

        const type = $("event-type").value;

        const time = value("event-time");

        if (

            !Number.isInteger(time)

            || time < currentTime()

            || time > p.horizonMinutes

        ) {

            throw new Error(
                "이벤트 시각이 현재 계획 범위를 벗어났습니다."
            );
        }

        const event = {

            schemaVersion: 1,

            type,

            occurredAt: time
        };

        if (type === "emergencyArrival") {

            const id =
                $("emergency-id").value.trim();

            const name =
                $("emergency-name").value.trim();

            if (

                !id

                || !name

                || p.surgeries.some(s => s.id === id)

            ) {

                throw new Error(
                    "중복되지 않는 응급 수술 ID와 이름을 입력하세요."
                );
            }

            event.surgery = {

                id,

                name,

                specialty: $("specialty").value,

                estimatedDuration: value("duration"),

                requiredNurses: value("nurses"),

                requiredFixedEquipment:
                    selected("fixed-equipment"),

                requiredMobileEquipment:
                    selected("mobile-equipment")
            };

        } else {

            const e = activeSchedule().entries.find(

                x => x.surgeryId === $("delay-surgery").value
            );

            const extra =
                value("additional-minutes");

            if (

                !e

                || !(e.start < time && time < e.end)

                || !Number.isInteger(extra)

                || extra < 1

                || e.end + extra > p.horizonMinutes

            ) {

                throw new Error(
                    "진행 중인 수술과 유효한 추가 소요시간을 선택하세요."
                );
            }

            event.surgeryId = e.surgeryId;

            event.additionalMinutes = extra;
        }

        const request = {

            budget: value("budget"),

            seed: value("seed"),

            stabilityWeight: value("stability-weight"),

            event
        };

        const endpoint = state.revision

            ? `/api/reschedules/${state.revision.revisionId}/events`

            : `/api/experiments/${state.source.experiment.id}/reschedules`;

        message(

            "event-message",

            "재스케줄링 실행 중입니다."
        );

        let revision;

        try {

            revision = await api(

                endpoint,

                {
                    method: "POST",

                    headers: {
                        "Content-Type": "application/json"
                    },

                    body: JSON.stringify(request)
                },

                145000
            );

        } catch (error) {

            throw new Error(

                error.message

                + " — 재시도 전 이벤트 이력을 확인하세요."
            );
        }

        selectRevision(revision);

        message(

            "event-message",

            `버전 #${revision.revisionId} 저장 완료.`,

            "success"
        );

        await loadHistory(0);
    }

    function selectRevision(revision) {

        const r = revision.result;

        if (

            String(revision.experimentId)
                !== String(state.source.experiment.id)

            || r?.verified !== true

            || r.algorithm !== "dynamic"

            || !Array.isArray(r.previousSchedule?.entries)

            || !Array.isArray(r.schedule?.entries)

            || !Array.isArray(
                r.problemDocument?.problem?.rooms
            )

            || !Array.isArray(
                r.problemDocument?.problem?.surgeries
            )

        ) {

            throw new Error(
                "유효한 동적 재스케줄링 결과가 아닙니다."
            );
        }

        state.revision = revision;

        renderState();
    }

    // ========================================
    // Schedule difference analysis
    // ========================================

    function sameResources(a, b) {

        return JSON.stringify([...(a ?? [])].sort())

            === JSON.stringify([...(b ?? [])].sort());
    }

    function differences(a, b) {

        if (!a || !b) {
            return [];
        }

        const result = [];

        const fields = [

            ["roomId", "수술실"],

            ["surgeonId", "의사"],

            ["start", "시작"],

            ["end", "종료"]
        ];

        for (const [key, label] of fields) {

            if (a[key] !== b[key]) {

                result.push(label);
            }
        }

        if (!sameResources(a.nurseIds, b.nurseIds)) {

            result.push("간호사");
        }

        if (!sameResources(a.equipmentIds, b.equipmentIds)) {

            result.push("장비");
        }

        return result;
    }

    function classify(a, b, now) {

        if (!a && !b) {
            return "pending";
        }

        if (!a) {
            return "added";
        }

        if (!b) {
            return "dropped";
        }

        const changes = differences(a, b);

        if (a.start < now) {

            return changes.length
                ? "extended"
                : "frozen";
        }

        return changes.length
            ? "changed"
            : "unchanged";
    }

    function comparison(r) {

        const before = new Map(

            r.previousSchedule.entries.map(
                e => [e.surgeryId, e]
            )
        );

        const after = new Map(

            r.schedule.entries.map(
                e => [e.surgeryId, e]
            )
        );

        const ids = new Set([

            ...before.keys(),

            ...after.keys(),

            ...(r.unassignedSurgeryIds ?? [])
        ]);

        return new Map(

            [...ids].sort().map(id => {

                const a = before.get(id);

                const b = after.get(id);

                return [

                    id,

                    {
                        a,

                        b,

                        kind: classify(
                            a,
                            b,
                            r.currentTime
                        ),

                        changes: differences(a, b)
                    }
                ];
            })
        );
    }

    // ========================================
    // Before / After Gantt chart
    // ========================================

    function renderTimeline() {

        const p = activeProblem();

        const horizon = p.horizonMinutes;

        const r = state.revision?.result;

        const compared = r

            ? comparison(r)

            : new Map();

        const chart = $("timeline");

        chart.replaceChildren();

        const ticks = Array.from(

            { length: 9 },

            (_, i) => Math.round(horizon * i / 8)
        );

        const times = [...new Set(ticks)];

        const position = t =>
            100 * t / horizon;

        chart.style.minWidth =

            Math.max(
                900,
                Math.min(2200, horizon * 1.25)
            ) + "px";

        function drawSection(title, schedule) {

            const section = element(
                "section",
                "timeline-section"
            );

            section.append(
                element("h3", "", title)
            );

            const axis = element(
                "div",
                "timeline-row"
            );

            axis.append(

                element(
                    "div",
                    "timeline-label",
                    "수술실"
                )
            );

            const scale = element(
                "div",
                "timeline-axis"
            );

            for (const [i, t] of times.entries()) {

                const tick = element(

                    "span",

                    "time-tick"

                    + (
                        i === 0
                            ? " first"
                            : i === times.length - 1
                                ? " last"
                                : ""
                    ),

                    String(t)
                );

                tick.style.left =
                    position(t) + "%";

                scale.append(tick);
            }

            axis.append(scale);

            section.append(axis);

            const rooms = new Set(

                p.rooms.map(room => room.id)
            );

            for (const e of schedule.entries) {

                rooms.add(e.roomId);
            }

            for (const roomId of rooms) {

                const line = element(
                    "div",
                    "timeline-row"
                );

                line.append(

                    element(
                        "div",
                        "timeline-label",
                        roomId
                    )
                );

                const track = element(
                    "div",
                    "timeline-track"
                );

                for (const t of times) {

                    const grid = element(
                        "div",
                        "grid-line"
                    );

                    grid.style.left =
                        position(t) + "%";

                    track.append(grid);
                }

                const roomEntries =
                    schedule.entries.filter(

                        x => x.roomId === roomId
                    );

                for (const e of roomEntries) {

                    const kind =

                        compared.get(e.surgeryId)?.kind

                        ?? "unchanged";

                    const bar = element(

                        "div",

                        "surgery-bar " + kind
                    );

                    bar.style.left =
                        position(e.start) + "%";

                    bar.style.width =
                        position(e.end - e.start) + "%";

                    bar.title =

                        `${e.surgeryId}`

                        + ` · ${e.start}–${e.end}분`

                        + ` · ${e.surgeonId}`

                        + ` · ${labels[kind]}`;

                    bar.append(

                        element(
                            "span",
                            "",
                            e.surgeryId
                        )
                    );

                    track.append(bar);
                }

                if (r) {

                    const marker = element(

                        "div",

                        "event-line"
                    );

                    marker.style.left =
                        position(r.currentTime) + "%";

                    track.append(marker);
                }

                line.append(track);

                section.append(line);
            }

            if (!rooms.size) {

                section.append(

                    element(

                        "p",

                        "muted",

                        "등록된 수술실이 없습니다."
                    )
                );
            }

            chart.append(section);
        }

        if (r) {

            drawSection(

                "이벤트 적용 전 일정",

                r.previousSchedule
            );

            drawSection(

                "이벤트 적용 후 일정",

                r.schedule
            );

        } else {

            drawSection(

                "원본 최적화 일정",

                activeSchedule()
            );
        }

        set(

            "chart-caption",

            r

                ? `동일 시간축 · 이벤트 ${r.currentTime}분`

                : "이벤트 적용 전"
        );

        $("schedule-panel").hidden = false;
    }

    // ========================================
    // Changes table
    // ========================================

    function renderChanges() {

        const r = state.revision?.result;

        if (!r) {
            return;
        }

        const rows = [];

        const period = e =>

            e

                ? `${e.roomId} · ${e.start}–${e.end}분`

                : "미배정";

        for (const [id, item] of comparison(r)) {

            const { a, b, kind, changes } = item;

            if (

                !$("show-unchanged").checked

                && ["unchanged", "frozen"].includes(kind)

            ) {

                continue;
            }

            const tr = row([

                id,

                "",

                period(a),

                period(b),

                a && b
                    ? signed(b.start - a.start) + "분"
                    : "—",

                changes.join(", ") || "—"
            ]);

            tr.children[1].append(

                element(

                    "span",

                    "change-label " + kind,

                    labels[kind]
                )
            );

            rows.push(tr);
        }

        if (rows.length) {

            $("changes-table").replaceChildren(...rows);

        } else {

            empty(

                "changes-table",

                "표시할 변경 내역이 없습니다.",

                6
            );
        }
    }

    // ========================================
    // Stability and objective
    // ========================================

    function renderAnalysis(r) {

        const s = r.stability;

        set(

            "result-caption",

            `버전 #${state.revision.revisionId}`

            + ` · ${types[r.event.type]}`

            + ` · ${r.affectedSurgeryId}`

            + ` · ${r.currentTime}분`
        );

        set(

            "stability-percent",

            valid(s.stabilityPercent)

                ? number(s.stabilityPercent) + "%"

                : "—"
        );

        set(
            "changed-count",
            number(s.changedSurgeries)
        );

        set(

            "drop-add",

            `취소 배정 ${number(s.droppedSurgeries)}건`

            + ` / 신규 배정 ${number(s.newlyAssignedSurgeries)}건`
        );

        set(

            "total-shift",

            number(s.totalStartShiftMinutes) + "분"
        );

        set(

            "frozen-count",

            `완료 ${number(s.completedSurgeries)}건`

            + ` / 진행 중 ${number(s.inProgressSurgeries)}건`
        );

        set(
            "combined",
            number(r.combinedObjective)
        );

        set(

            "stability-cost",

            `변경 비용 ${number(s.cost)}`

            + ` × 가중치 ${number(r.stabilityWeight)}`
        );

        set(

            "comparison-note",

            r.event.type === "emergencyArrival"

                ? "응급 수술 추가로 문제 규모가 달라졌으므로 목적함수 차이만으로 개선 여부를 판단할 수 없습니다."

                : "수술시간이 연장된 문제의 결과입니다. 기존 조건과 완전히 동일한 비교는 아닙니다."
        );

        const metrics = [

            [
                "운영 목적함수",
                r.baselineObjective,
                r.objective,
                ""
            ],

            ...[

                ["전체 수술", "totalSurgeries", "건"],

                ["배정 수술", "assignedSurgeries", "건"],

                ["미배정 응급", "unassignedEmergency", "건"],

                ["수술실 가동률", "utilizationPercent", "%"],

                ["초과근무", "totalOvertimeMinutes", "분"],

                ["응급 대기", "emergencyWaitingMinutes", "분"],

                ["예약 대기", "electiveWaitingMinutes", "분"]

            ].map(([label, key, unit]) => [

                label,

                r.baselineMetrics?.[key],

                r.metrics?.[key],

                unit
            ])
        ];

        $("metrics-table").replaceChildren(

            ...metrics.map(([label, a, b, unit]) =>

                row([

                    label,

                    valid(a) ? number(a) + unit : "—",

                    valid(b) ? number(b) + unit : "—",

                    valid(a) && valid(b)

                        ? signed(b - a)
                            + (unit === "%" ? "%p" : unit)

                        : "—"
                ])
            )
        );

        renderChanges();
    }

    // ========================================
    // Revision history
    // ========================================

    function highlightHistory() {

        document.querySelectorAll("[data-revision-row]")

            .forEach(tr => {

                tr.classList.toggle(

                    "history-active",

                    tr.dataset.revisionRow
                        === String(state.revision?.revisionId)
                );
            });
    }

    async function loadHistory(page) {

        if (!state.source) {
            return;
        }

        const id = state.source.experiment.id;

        const data = await api(

            `/api/experiments/${id}/reschedules?page=${page}&size=10`
        );

        state.page = data.page;

        state.pages = data.totalPages;

        set(

            "history-page",

            data.totalPages

                ? `${data.page + 1} / ${data.totalPages}`

                    + ` · 총 ${data.totalElements}건`

                : "0건"
        );

        if (!data.items.length) {

            empty(

                "history-table",

                "저장된 이벤트가 없습니다.",

                7
            );

            return;
        }

        const rows = data.items.map(item => {

            const tr = row([

                `#${item.id}`,

                item.parentRevisionId == null

                    ? "원본"

                    : `#${item.parentRevisionId}`,

                types[item.eventType] ?? item.eventType,

                number(item.currentTime),

                number(item.objective),

                number(item.changedSurgeries)
            ]);

            tr.dataset.revisionRow = String(item.id);

            const button = element(

                "button",

                "button secondary",

                "기준으로 선택"
            );

            button.type = "button";

            button.dataset.openRevision = String(item.id);

            button.addEventListener("click", () =>

                run(async () => {

                    selectRevision(

                        await api(
                            `/api/reschedules/${item.id}`
                        )
                    );

                    message(

                        "event-message",

                        `버전 #${item.id}에서 다음 이벤트를 적용할 수 있습니다.`,

                        "success"
                    );

                }, "event-message")
            );

            const td = document.createElement("td");

            td.append(button);

            tr.append(td);

            return tr;
        });

        $("history-table").replaceChildren(...rows);

        highlightHistory();

        controls();
    }

    // ========================================
    // JSON download
    // ========================================

    function download() {

        if (!state.revision) {
            return;
        }

        const url = URL.createObjectURL(

            new Blob(

                [JSON.stringify(state.revision, null, 2)],

                { type: "application/json" }
            )
        );

        const link = document.createElement("a");

        link.href = url;

        link.download =
            `dynamic-${state.revision.revisionId}.json`;

        document.body.append(link);

        link.click();

        link.remove();

        setTimeout(
            () => URL.revokeObjectURL(url),
            1000
        );
    }

    // ========================================
    // Event listeners
    // ========================================

    $("experiment-picker").addEventListener("change", () => {

        $("experiment-id").value =
            $("experiment-picker").value;

        clearSource();
    });

    $("experiment-id").addEventListener(

        "input",

        clearSource
    );

    $("source-form").addEventListener("submit", e => {

        e.preventDefault();

        run(
            () => loadSource(),
            "source-message"
        );
    });

    $("event-form").addEventListener("submit", e => {

        e.preventDefault();

        run(
            applyEvent,
            "event-message"
        );
    });

    $("event-type").addEventListener(

        "change",

        toggleType
    );

    $("event-time").addEventListener("input", () => {

        if (state.source) {

            updateDelayOptions();
        }
    });

    $("delay-surgery").addEventListener(

        "change",

        updateDelayOptions
    );

    $("show-unchanged").addEventListener(

        "change",

        renderChanges
    );

    $("reset-version").addEventListener("click", () => {

        state.revision = null;

        renderState();

        message(

            "event-message",

            "원본 일정에서 새 이벤트를 적용할 수 있습니다."
        );
    });

    $("refresh-history").addEventListener("click", () =>

        run(
            () => loadHistory(state.page),
            "event-message"
        )
    );

    $("previous-history").addEventListener("click", () =>

        run(
            () => loadHistory(state.page - 1),
            "event-message"
        )
    );

    $("next-history").addEventListener("click", () =>

        run(
            () => loadHistory(state.page + 1),
            "event-message"
        )
    );

    $("download-result").addEventListener(

        "click",

        download
    );

    // ========================================
    // Initialization
    // ========================================

    controls();

    run(async () => {

        const params =
            new URLSearchParams(location.search);

        const jobId = params.get("jobId");

        const revisionId = params.get("revisionId");

        try {

            const page = await api(

                "/api/experiments?status=COMPLETED&page=0&size=20"
            );

            $("experiment-picker").replaceChildren(

                new Option("직접 입력 또는 선택", "")
            );

            for (const e of page.items) {

                $("experiment-picker").append(

                    new Option(

                        `#${e.id} · ${e.algorithm} · ${e.problemId}`,

                        String(e.id)
                    )
                );
            }

        } catch {

            message(

                "source-message",

                "최근 실험 조회 실패. ID 직접 입력 가능.",

                "error"
            );
        }

        if (jobId && /^[1-9]\d{0,18}$/.test(jobId)) {

            $("experiment-id").value = jobId;

            await loadSource(jobId);

            if (
                revisionId
                && /^[1-9]\d{0,18}$/.test(revisionId)
            ) {

                selectRevision(

                    await api(
                        `/api/reschedules/${revisionId}`
                    )
                );
            }
        }

    }, "source-message");

})();