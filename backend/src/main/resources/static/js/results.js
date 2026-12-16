"use strict";

const $ = id => document.getElementById(id);

const state = {
    busy: false,
    experiment: null,
    result: null,
    problem: null,
    entries: [],
    trace: [],
    surgeries: new Map()
};

const NUMBER_FORMAT = new Intl.NumberFormat("ko-KR", {
    maximumFractionDigits: 2
});

const AXIS_FORMAT = new Intl.NumberFormat("en-US", {
    notation: "compact",
    maximumFractionDigits: 2
});


// ========================================
// API
// ========================================

async function getJson(url) {

    const controller = new AbortController();

    const timeout = setTimeout(
        () => controller.abort(),
        15000
    );

    try {

        const response = await fetch(url, {
            cache: "no-store",
            headers: {
                Accept: "application/json"
            },
            signal: controller.signal
        });

        const body = await response.json().catch(() => null);

        if (!response.ok) {

            throw new Error(
                body?.detail
                ?? body?.message
                ?? `HTTP ${response.status}`
            );
        }

        if (body === null) {
            throw new Error("올바른 JSON 응답이 아닙니다.");
        }

        return body;

    } finally {

        clearTimeout(timeout);
    }
}


// ========================================
// Utilities
// ========================================

function element(tag, className = "", text = "") {

    const node = document.createElement(tag);

    node.className = className;

    node.textContent = text;

    return node;
}

function setText(id, value) {

    $(id).textContent = value ?? "—";
}

function setMessage(message, type = "") {

    const target = $("status-message");

    target.textContent = message;

    target.className = type
        ? `result-message ${type}`
        : "result-message";
}

function formatNumber(value, suffix = "") {

    if (value === null || value === undefined) {

        return "—";
    }

    const number = Number(value);

    return Number.isFinite(number)
        ? `${NUMBER_FORMAT.format(number)}${suffix}`
        : "—";
}

function formatRuntime(value) {

    if (value === null || value === undefined) {

        return "—";
    }

    return value >= 1000
        ? formatNumber(value / 1000, " s")
        : formatNumber(value, " ms");
}

function formatTime(minutes) {

    if (!Number.isFinite(minutes)) {

        return "—";
    }

    const days = Math.floor(minutes / 1440);

    const hours =
        Math.floor((minutes % 1440) / 60);

    const mins = Math.floor(minutes % 60);

    const clock =
        `${String(hours).padStart(2, "0")}:` +
        `${String(mins).padStart(2, "0")}`;

    return days > 0
        ? `D+${days} ${clock}`
        : clock;
}

function priorityLabel(surgery) {

    if (surgery?.priority === "Emergency") {

        return "응급";
    }

    if (surgery?.priority === "Elective") {

        return "예약";
    }

    return "—";
}

function updateControls() {

    $("load-result").disabled = state.busy;

    $("recent-jobs").disabled = state.busy;

    $("job-id-input").disabled = state.busy;

    $("load-result").textContent = state.busy
        ? "조회 중..."
        : "결과 조회";
}


// ========================================
// Experiment selection
// ========================================

async function loadRecentJobs() {

    const data = await getJson(
        "/api/experiments?status=COMPLETED&page=0&size=20"
    );

    const select = $("recent-jobs");

    select.replaceChildren(
        new Option("실험을 선택하세요", "")
    );

    for (const experiment of data.items) {

        const name =
            `#${experiment.id} · ` +
            `${experiment.algorithm.toUpperCase()} · ` +
            `${experiment.problemId}`;

        select.append(
            new Option(
                name,
                String(experiment.id)
            )
        );
    }

    return data.items;
}

function saveJobUrl(id) {

    const url = new URL(window.location.href);

    url.searchParams.set("jobId", String(id));

    window.history.replaceState(
        null,
        "",
        url.toString()
    );
}


// ========================================
// Summary
// ========================================

function renderSummary() {

    const experiment = state.experiment;

    const result = state.result;

    const metrics = result?.metrics ?? {};

    $("summary-panel").hidden = false;

    setText(
        "summary-problem",
        experiment.problemId
    );

    setText(
        "summary-job",

        `Experiment #${experiment.id} · ` +
        `${experiment.algorithm.toUpperCase()} · ` +
        `Seed ${experiment.seed}`
    );

    const status = result?.status ?? experiment.status;

    const badge = $("summary-status");

    badge.textContent = status;

    badge.className =
        result?.hasSolution === true
            ? "badge success"

            : experiment.status === "FAILED"
                ? "badge danger"
                : "badge warning";

    setText(
        "summary-objective",
        formatNumber(
            result?.objective
            ?? experiment.objectiveValue
        )
    );

    setText(
        "summary-runtime",
        formatRuntime(experiment.runtimeMillis)
    );

    setText(
        "summary-utilization",
        formatNumber(metrics.utilizationPercent, "%")
    );

    setText(
        "summary-assigned",
        formatNumber(
            result?.assigned ?? metrics.assignedSurgeries
        )
    );

    setText(
        "summary-unassigned",
        formatNumber(
            result?.unassigned ?? metrics.unassignedSurgeries
        )
    );

    setText(
        "summary-verified",

        result?.hasSolution !== true
            ? "—"
            : result.verified === true
                ? "Verified"
                : "Not verified"
    );
}


// ========================================
// Timeline bounds
// ========================================

function getTimelineBounds() {

    let minTime = Infinity;
    let maxTime = -Infinity;

    for (const room of state.problem.rooms) {

        minTime = Math.min(
            minTime,
            room.availability.start
        );

        maxTime = Math.max(
            maxTime,
            room.availability.end
        );
    }

    for (const entry of state.entries) {

        minTime = Math.min(minTime, entry.start);

        maxTime = Math.max(maxTime, entry.end);
    }

    if (!Number.isFinite(minTime)
        || !Number.isFinite(maxTime)) {

        return null;
    }

    const span = maxTime - minTime;

    const step =
        span <= 960 ? 60
        : span <= 2880 ? 180
        : span <= 5760 ? 360
        : 720;

    const start = Math.floor(minTime / step) * step;

    const end = Math.max(
        start + step,
        Math.ceil(maxTime / step) * step
    );

    return {
        start,
        end,
        step,
        duration: end - start
    };
}

function position(minutes, bounds) {

    return (
        (minutes - bounds.start)
        / bounds.duration
    ) * 100;
}

function addRegion(track, start, end, bounds, type) {

    const left = Math.max(start, bounds.start);

    const right = Math.min(end, bounds.end);

    if (right <= left) {

        return;
    }

    const region = element(
        "div",
        `timeline-region ${type}`
    );

    region.style.left =
        `${position(left, bounds)}%`;

    region.style.width =
        `${position(right, bounds)
        - position(left, bounds)}%`;

    track.append(region);
}


// ========================================
// Gantt chart
// ========================================

function renderGantt() {

    const chart = $("gantt-chart");

    chart.replaceChildren();

    const bounds = getTimelineBounds();

    if (!bounds) {

        setText(
            "gantt-message",
            "표시할 수술실이 없습니다."
        );

        return;
    }

    const tickCount =
        bounds.duration / bounds.step;

    chart.style.width =
        `${Math.max(780, 100 + tickCount * 92)}px`;

    chart.style.setProperty(
        "--tick-width",
        `${100 / tickCount}%`
    );

    // Header axis

    const header = element(
        "div",
        "timeline-header"
    );

    const axis = element(
        "div",
        "timeline-axis"
    );

    for (
        let time = bounds.start;
        time <= bounds.end;
        time += bounds.step
    ) {

        const tick = element(
            "span",
            "timeline-tick",
            formatTime(time)
        );

        if (time === bounds.start) {

            tick.classList.add("first");
        }

        if (time === bounds.end) {

            tick.classList.add("last");
        }

        tick.style.left =
            `${position(time, bounds)}%`;

        axis.append(tick);
    }

    header.append(
        element("div", "room-label", "Room"),
        axis
    );

    chart.append(header);

    // Group surgeries by room

    const roomEntries = new Map();

    for (const room of state.problem.rooms) {

        roomEntries.set(room.id, []);
    }

    for (const entry of state.entries) {

        if (!roomEntries.has(entry.roomId)) {

            throw new Error(
                `알 수 없는 수술실: ${entry.roomId}`
            );
        }

        roomEntries.get(entry.roomId).push(entry);
    }

    // Render each room, including idle rooms

    for (const room of state.problem.rooms) {

        const row = element(
            "div",
            "timeline-row"
        );

        const track = element(
            "div",
            "timeline-track"
        );

        addRegion(
            track,
            bounds.start,
            room.availability.start,
            bounds,
            "unavailable"
        );

        addRegion(
            track,
            Math.max(
                room.regularEnd,
                room.availability.start
            ),
            room.availability.end,
            bounds,
            "overtime"
        );

        addRegion(
            track,
            room.availability.end,
            bounds.end,
            bounds,
            "unavailable"
        );

        if (room.regularEnd >= bounds.start
            && room.regularEnd <= bounds.end) {

            const line = element(
                "div",
                "regular-end-line"
            );

            line.style.left =
                `${position(room.regularEnd, bounds)}%`;

            line.title =
                `정규 근무 종료: ${formatTime(room.regularEnd)}`;

            track.append(line);
        }

        const entries = roomEntries.get(room.id);

        entries.sort(
            (a, b) => a.start - b.start
        );

        for (const entry of entries) {

            const surgery = state.surgeries.get(
                entry.surgeryId
            );

            const emergency =
                surgery?.priority === "Emergency";

            const bar = element(

                "button",

                emergency
                    ? "surgery-bar emergency"
                    : "surgery-bar",

                entry.surgeryId
            );

            bar.type = "button";

            bar.style.left =
                `${position(entry.start, bounds)}%`;

            bar.style.width =
                `${position(entry.end, bounds)
                - position(entry.start, bounds)}%`;

            bar.dataset.surgeryId = entry.surgeryId;

            bar.setAttribute("aria-pressed", "false");

            bar.title =
                `${entry.surgeryId} · ${surgery?.name ?? ""}\n` +
                `${formatTime(entry.start)} - ${formatTime(entry.end)}\n` +
                `담당 의사: ${entry.surgeonId}`;

            bar.setAttribute(
                "aria-label",

                `${entry.surgeryId}, ` +
                `${priorityLabel(surgery)}, ` +
                `${room.id}, ` +
                `${formatTime(entry.start)}부터 ` +
                `${formatTime(entry.end)}까지`
            );

            bar.addEventListener(
                "click",
                () => showSurgeryDetail(entry)
            );

            track.append(bar);
        }

        row.append(
            element("div", "room-label", room.id),
            track
        );

        chart.append(row);
    }

    setText(
        "gantt-message",

        `${state.problem.rooms.length}개 수술실 · ` +
        `${state.entries.length}건 배정. ` +
        "막대는 실제 수술 시간만 표시합니다. " +
        "갈색 점선은 정규 근무 종료 시점입니다."
    );
}


// ========================================
// Selected surgery detail
// ========================================

function showSurgeryDetail(entry) {

    const surgery = state.surgeries.get(
        entry.surgeryId
    );

    const container = $("surgery-detail");

    const details = element(
        "div",
        "detail-grid"
    );

    const values = [

        ["우선순위", priorityLabel(surgery)],

        ["수술실", entry.roomId],

        ["전문과", surgery?.specialty ?? "—"],

        ["시작", formatTime(entry.start)],

        ["종료", formatTime(entry.end)],

        [
            "소요시간",
            `${entry.end - entry.start} min`
        ],

        ["담당 의사", entry.surgeonId],

        [
            "간호사",
            entry.nurseIds?.join(", ") || "없음"
        ],

        [
            "이동식 장비",
            entry.equipmentIds?.join(", ") || "없음"
        ]
    ];

    for (const [label, value] of values) {

        const field = document.createElement("div");

        field.append(
            element("span", "", label),
            element("strong", "", value)
        );

        details.append(field);
    }

    container.replaceChildren(

        element(
            "h3",
            "",
            `${entry.surgeryId} · ${surgery?.name ?? "수술"}`
        ),

        details
    );

    document.querySelectorAll(".surgery-bar")

        .forEach(bar => {

            bar.setAttribute(

                "aria-pressed",

                String(
                    bar.dataset.surgeryId === entry.surgeryId
                )
            );
        });
}


// ========================================
// Schedule table
// ========================================

function renderScheduleTable() {

    const table = $("schedule-table");

    table.replaceChildren();

    const entries = [...state.entries].sort(

        (a, b) =>
            a.start - b.start
            || a.roomId.localeCompare(b.roomId)
    );

    if (entries.length === 0) {

        const row = document.createElement("tr");

        const cell = element(
            "td",
            "empty",
            "배정된 수술이 없습니다."
        );

        cell.colSpan = 8;

        row.append(cell);

        table.append(row);

        return;
    }

    for (const entry of entries) {

        const surgery = state.surgeries.get(
            entry.surgeryId
        );

        const row = document.createElement("tr");

        const idCell = document.createElement("td");

        const button = element(
            "button",
            "text-button",
            entry.surgeryId
        );

        button.type = "button";

        button.addEventListener("click", () => {

            showSurgeryDetail(entry);

            $("surgery-detail").scrollIntoView({
                behavior: "smooth",
                block: "center"
            });
        });

        idCell.append(button);

        row.append(idCell);

        const values = [
            surgery?.name ?? "—",
            priorityLabel(surgery),
            entry.roomId,
            formatTime(entry.start),
            formatTime(entry.end),
            `${entry.end - entry.start} min`,
            entry.surgeonId
        ];

        for (const value of values) {

            row.append(
                element("td", "", value)
            );
        }

        table.append(row);
    }
}


// ========================================
// Unassigned surgeries
// ========================================

function renderUnassigned() {

    const container = $("unassigned-list");

    container.replaceChildren();

    const assignedIds = new Set(
        state.entries.map(entry => entry.surgeryId)
    );

    const unassigned = state.problem.surgeries.filter(

        surgery => !assignedIds.has(surgery.id)
    );

    setText(
        "unassigned-count",
        `${unassigned.length}건`
    );

    if (unassigned.length === 0) {

        container.append(

            element(
                "p",
                "muted",
                "모든 수술이 배정되었습니다."
            )
        );

        return;
    }

    for (const surgery of unassigned) {

        const row = element(
            "div",
            "unassigned-row"
        );

        row.append(

            element(
                "span",
                "",
                `${surgery.id} · ${surgery.name}`
            ),

            element(

                "span",

                surgery.priority === "Emergency"
                    ? "badge danger"
                    : "badge neutral",

                priorityLabel(surgery)
            )
        );

        container.append(row);
    }
}


// ========================================
// Convergence trace
// ========================================

function prepareTrace() {

    const rawTrace = Array.isArray(state.result.trace)
        ? state.result.trace
        : [];

    state.trace = rawTrace.filter(

        point =>
            Number.isFinite(point.evaluation)
            && Number.isFinite(point.bestObjective)

    ).sort(

        (a, b) => a.evaluation - b.evaluation
    );

    const canvas = $("convergence-chart");

    $("trace-summary").hidden =
        state.trace.length === 0;

    canvas.hidden =
        state.trace.length === 0;

    if (state.trace.length === 0) {

        setText(
            "trace-message",

            "이 실험은 탐색 수렴 기록을 제공하지 않습니다. " +
            "규칙 기반 알고리즘이나 CP-SAT에서 정상적으로 발생할 수 있습니다."
        );

        return;
    }

    const initial =
        state.trace[0].bestObjective;

    const final =
        state.trace[state.trace.length - 1].bestObjective;

    const improvement = initial > 0

        ? ((initial - final) / initial) * 100

        : null;

    setText(
        "trace-initial",
        formatNumber(initial)
    );

    setText(
        "trace-final",
        formatNumber(final)
    );

    setText(
        "trace-improvement",
        formatNumber(improvement, "%")
    );

    setText(

        "trace-message",

        `기록된 탐색 지점 ${state.trace.length}개. ` +
        "목적함수는 낮을수록 좋습니다. " +
        "개선율은 첫 기록 대비 마지막 기록을 기준으로 계산합니다."
    );

    requestAnimationFrame(drawConvergence);
}


// ========================================
// Canvas convergence chart
// ========================================

function drawConvergence() {

    const canvas = $("convergence-chart");

    if (canvas.hidden || state.trace.length === 0) {

        return;
    }

    const width = canvas.clientWidth;

    const height = canvas.clientHeight;

    if (width < 100 || height < 100) {

        return;
    }

    const dpr = window.devicePixelRatio || 1;

    canvas.width = Math.round(width * dpr);

    canvas.height = Math.round(height * dpr);

    const ctx = canvas.getContext("2d");

    if (!ctx) {

        setText(
            "trace-message",
            "Canvas 렌더링을 사용할 수 없습니다."
        );

        return;
    }

    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

    ctx.clearRect(0, 0, width, height);

    const padding = {
        left: 64,
        right: 20,
        top: 22,
        bottom: 48
    };

    const plotWidth =
        width - padding.left - padding.right;

    const plotHeight =
        height - padding.top - padding.bottom;

    let xMin = state.trace[0].evaluation;

    let xMax =
        state.trace[state.trace.length - 1].evaluation;

    let yMin = Infinity;

    let yMax = -Infinity;

    for (const point of state.trace) {

        yMin = Math.min(yMin, point.bestObjective);

        yMax = Math.max(yMax, point.bestObjective);
    }

    if (xMax === xMin) {

        xMax += 1;
    }

    const yPadding = yMax === yMin

        ? Math.max(1, Math.abs(yMin) * 0.05)

        : (yMax - yMin) * 0.08;

    yMin -= yPadding;

    yMax += yPadding;

    const x = evaluation =>

        padding.left
        + ((evaluation - xMin) / (xMax - xMin))
        * plotWidth;

    const y = objective =>

        padding.top
        + ((yMax - objective) / (yMax - yMin))
        * plotHeight;

    ctx.font = "11px sans-serif";

    // Horizontal grid and objective labels

    for (let i = 0; i <= 5; i++) {

        const value =
            yMax - ((yMax - yMin) / 5) * i;

        const py = y(value);

        ctx.strokeStyle = "#e2e8f0";

        ctx.lineWidth = 1;

        ctx.beginPath();

        ctx.moveTo(padding.left, py);

        ctx.lineTo(width - padding.right, py);

        ctx.stroke();

        ctx.fillStyle = "#64748b";

        ctx.textAlign = "right";

        ctx.fillText(
            AXIS_FORMAT.format(value),
            padding.left - 9,
            py + 4
        );
    }

    // Evaluation labels

    const tickTotal =
        Math.min(5, Math.max(1, xMax - xMin));

    for (let i = 0; i <= tickTotal; i++) {

        const value =
            Math.round(
                xMin + ((xMax - xMin) / tickTotal) * i
            );

        ctx.fillStyle = "#64748b";

        ctx.textAlign = "center";

        ctx.fillText(
            AXIS_FORMAT.format(value),
            x(value),
            height - padding.bottom + 20
        );
    }

    // Axis titles

    ctx.fillStyle = "#334155";

    ctx.textAlign = "left";

    ctx.fillText("Best Objective", 8, 12);

    ctx.textAlign = "center";

    ctx.fillText(
        "Candidate Evaluations",
        padding.left + plotWidth / 2,
        height - 5
    );

    // Best-so-far step line

    ctx.strokeStyle = "#0f766e";

    ctx.lineWidth = 2.5;

    ctx.lineJoin = "round";

    ctx.beginPath();

    const first = state.trace[0];

    ctx.moveTo(
        x(first.evaluation),
        y(first.bestObjective)
    );

    for (let i = 1; i < state.trace.length; i++) {

        const previous = state.trace[i - 1];

        const current = state.trace[i];

        ctx.lineTo(
            x(current.evaluation),
            y(previous.bestObjective)
        );

        ctx.lineTo(
            x(current.evaluation),
            y(current.bestObjective)
        );
    }

    ctx.stroke();

    // First and last recorded points

    const last =
        state.trace[state.trace.length - 1];

    ctx.fillStyle = "#0f766e";

    for (const point of [first, last]) {

        ctx.beginPath();

        ctx.arc(
            x(point.evaluation),
            y(point.bestObjective),
            4,
            0,
            Math.PI * 2
        );

        ctx.fill();
    }

    canvas.setAttribute(
        "aria-label",

        `수렴 그래프. 첫 기록 목적함수 ${first.bestObjective}, ` +
        `마지막 기록 목적함수 ${last.bestObjective}`
    );
}


// ========================================
// Load experiment result
// ========================================

async function loadResult(id) {

    if (state.busy) {

        return;
    }

    if (!/^[1-9]\d*$/.test(String(id))) {

        setMessage(
            "올바른 실험 ID를 입력하세요.",
            "error"
        );

        return;
    }

    state.busy = true;

    state.result = null;

    state.problem = null;

    state.trace = [];

    state.entries = [];

    state.surgeries.clear();

    $("summary-panel").hidden = true;

    $("visualizations").hidden = true;

    setText(
        "surgery-detail",
        "수술을 선택하면 상세 자원이 표시됩니다."
    );

    setMessage("실험 결과를 조회하고 있습니다.");

    updateControls();

    try {

        const detail = await getJson(
            `/api/experiments/${encodeURIComponent(id)}`
        );

        state.experiment = detail.experiment;

        state.result = detail.result;

        saveJobUrl(id);

        $("job-id-input").value = String(id);

        renderSummary();

        if (state.experiment.status !== "COMPLETED") {

            setMessage(
                detail.errorMessage
                ?? `작업 상태: ${state.experiment.status}`
            );

            return;
        }

        if (state.result?.hasSolution !== true) {

            setMessage(

                "실행 가능한 해가 반환되지 않아 " +
                "간트차트를 표시할 수 없습니다. " +
                `Solver status: ${state.result?.status ?? "UNKNOWN"}`
            );

            return;
        }

        // Read the exact dataset snapshot used by this experiment

        const dataset = await getJson(

            `/api/datasets/${state.experiment.datasetId}`
        );

        state.problem =
            dataset.problemDocument?.problem;

        if (!state.problem
            || !Array.isArray(state.problem.rooms)
            || !Array.isArray(state.problem.surgeries)) {

            throw new Error(
                "실험의 원본 데이터셋이 올바르지 않습니다."
            );
        }

        if (!Array.isArray(state.result.schedule?.entries)) {

            throw new Error(
                "수술 배정 데이터가 없습니다."
            );
        }

        state.entries =
            state.result.schedule.entries;

        for (const surgery of state.problem.surgeries) {

            state.surgeries.set(
                surgery.id,
                surgery
            );
        }

        $("visualizations").hidden = false;

        renderGantt();

        renderScheduleTable();

        renderUnassigned();

        prepareTrace();

        if (state.result.verified === true) {

            setMessage(

                `실험 #${id} 결과 조회 완료`,

                "success"
            );

        } else {

            setMessage(

                `실험 #${id} 결과를 조회했습니다. ` +
                "제약 검증이 확인되지 않은 결과입니다."
            );
        }

    } catch (error) {

        $("visualizations").hidden = true;

        setMessage(error.message, "error");

        console.error(error);

    } finally {

        state.busy = false;

        updateControls();
    }
}


// ========================================
// Initialization
// ========================================

async function initialize() {

    const jobId = new URLSearchParams(
        window.location.search
    ).get("jobId");

    let recent = [];

    state.busy = true;

    updateControls();

    try {

        recent = await loadRecentJobs();

    } catch (error) {

        $("recent-jobs").replaceChildren(

            new Option(
                "실험 목록을 불러오지 못했습니다.",
                ""
            )
        );

        setMessage(error.message, "error");

    } finally {

        state.busy = false;

        updateControls();
    }

    if (jobId) {

        $("job-id-input").value = jobId;

        await loadResult(jobId);

    } else if (recent.length > 0) {

        const latestId = String(recent[0].id);

        $("recent-jobs").value = latestId;

        $("job-id-input").value = latestId;

        await loadResult(latestId);
    }
}


// ========================================
// Events
// ========================================

$("result-form").addEventListener(

    "submit",

    event => {

        event.preventDefault();

        loadResult(
            $("job-id-input").value.trim()
        );
    }
);

$("recent-jobs").addEventListener(

    "change",

    () => {

        $("job-id-input").value =
            $("recent-jobs").value;
    }
);

window.addEventListener(

    "resize",

    () => requestAnimationFrame(drawConvergence)
);

initialize();