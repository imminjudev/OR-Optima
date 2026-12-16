"use strict";

const $ = id => document.getElementById(id);

const state = {

    busy: false,

    page: 0,

    totalPages: 0,

    totalElements: 0,

    items: [],

    filters: {
        problemId: "",
        algorithm: "",
        status: "COMPLETED"
    },

    selected: new Map(),

    comparison: null
};

const PAGE_SIZE = 20;

const MAX_SELECTION = 20;

const STATUS_CLASSES = {
    COMPLETED: "success",
    RUNNING: "info",
    PENDING: "warning",
    FAILED: "danger"
};

const NUMBER_FORMAT = new Intl.NumberFormat("ko-KR", {
    maximumFractionDigits: 4
});

const DATE_FORMAT = new Intl.DateTimeFormat("ko-KR", {
    timeZone: "Asia/Seoul",
    year: "numeric",
    month: "2-digit",
    day: "2-digit",
    hour: "2-digit",
    minute: "2-digit",
    hour12: false
});

const METRICS = {

    objective: {
        label: "Objective",
        suffix: "",
        minimize: true,
        get: row => row.objectiveValue
    },

    runtime: {
        label: "Runtime",
        suffix: " ms",
        minimize: true,
        get: row => row.runtimeMillis
    },

    utilization: {
        label: "Utilization",
        suffix: "%",
        minimize: false,
        get: row => row.metrics?.utilizationPercent
    },

    overtime: {
        label: "Overtime",
        suffix: " min",
        minimize: true,
        get: row => row.metrics?.totalOvertimeMinutes
    },

    emergencyWait: {
        label: "Emergency Waiting",
        suffix: " min",
        minimize: true,
        get: row => row.metrics?.emergencyWaitingMinutes
    },

    electiveWait: {
        label: "Elective Waiting",
        suffix: " min",
        minimize: true,
        get: row => row.metrics?.electiveWaitingMinutes
    }
};


// ========================================
// API Client
// ========================================

async function requestJson(url, options = {}) {

    const controller = new AbortController();

    const timeout = setTimeout(
        () => controller.abort(),
        20000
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

function setMessage(id, message, type = "") {

    const target = $(id);

    target.textContent = message;

    target.className = type
        ? `experiment-message ${type}`
        : "experiment-message";
}

function numericValue(value) {

    if (value === null || value === undefined) {

        return null;
    }

    const numeric = Number(value);

    return Number.isFinite(numeric)
        ? numeric
        : null;
}

function formatNumber(value, suffix = "") {

    const numeric = numericValue(value);

    return numeric === null

        ? "—"

        : `${NUMBER_FORMAT.format(numeric)}${suffix}`;
}

function formatDate(value) {

    if (!value) {

        return "—";
    }

    const date = new Date(value);

    return Number.isNaN(date.getTime())

        ? "—"

        : DATE_FORMAT.format(date);
}

function appendCell(row, value, className = "") {

    row.append(
        element("td", className, value ?? "—")
    );
}

function createResultLink(id, label = "상세 보기") {

    const link = element(
        "a",
        "result-link",
        label
    );

    link.href =
        `/results.html?jobId=${encodeURIComponent(id)}`;

    return link;
}

function createBadge(label, type) {

    return element(
        "span",
        `badge ${type}`,
        label
    );
}


// ========================================
// Controls
// ========================================

function updateControls() {

    $("search-button").disabled = state.busy;

    $("reset-button").disabled = state.busy;

    $("problem-filter").disabled = state.busy;

    $("algorithm-filter").disabled = state.busy;

    $("status-filter").disabled = state.busy;

    $("previous-page").disabled =
        state.busy || state.page <= 0;

    $("next-page").disabled =

        state.busy

        || state.page + 1 >= state.totalPages;

    $("compare-button").disabled =

        state.busy

        || state.selected.size < 2;

    $("clear-selection").disabled =

        state.busy

        || state.selected.size === 0;

    $("download-csv").disabled =

        state.busy

        || !state.comparison;

    $("metric-select").disabled =
        state.busy || !state.comparison;

    document.querySelectorAll(
        "#history-table input[type='checkbox']"
    ).forEach(checkbox => {

        checkbox.disabled =

            state.busy

            || checkbox.dataset.eligible !== "true";
    });

    document.querySelectorAll(
        ".remove-chip"
    ).forEach(button => {

        button.disabled = state.busy;
    });
}


// ========================================
// Experiment history
// ========================================

function buildHistoryUrl(page) {

    const params = new URLSearchParams({

        page: String(page),

        size: String(PAGE_SIZE)
    });

    for (const [key, value] of Object.entries(
        state.filters
    )) {

        if (value) {

            params.set(key, value);
        }
    }

    return `/api/experiments?${params.toString()}`;
}

function renderHistory() {

    const table = $("history-table");

    table.replaceChildren();

    setText(
        "history-total",
        `전체 ${formatNumber(state.totalElements)}건`
    );

    setText(
        "page-indicator",

        state.totalPages === 0

            ? "0 / 0"

            : `${state.page + 1} / ${state.totalPages}`
    );

    if (state.items.length === 0) {

        const row = document.createElement("tr");

        const cell = element(
            "td",
            "empty",
            "조회된 실험이 없습니다."
        );

        cell.colSpan = 10;

        row.append(cell);

        table.append(row);

        updateControls();

        return;
    }

    for (const experiment of state.items) {

        const row = document.createElement("tr");

        // Selection checkbox

        const selectionCell =
            document.createElement("td");

        const checkbox =
            document.createElement("input");

        checkbox.type = "checkbox";

        checkbox.checked =
            state.selected.has(experiment.id);

        const eligible =
            experiment.status === "COMPLETED"

            && Number.isSafeInteger(experiment.id)

            && experiment.id > 0;

        checkbox.dataset.eligible =
            String(eligible);

        checkbox.setAttribute(

            "aria-label",

            `실험 ${experiment.id} 선택`
        );

        checkbox.addEventListener(
            "change",

            () => toggleExperiment(
                experiment,
                checkbox
            )
        );

        selectionCell.append(checkbox);

        row.append(selectionCell);

        appendCell(row, `#${experiment.id}`);

        appendCell(row, experiment.problemId);

        appendCell(
            row,
            experiment.algorithm.toUpperCase()
        );

        // Status badge

        const statusCell =
            document.createElement("td");

        statusCell.append(

            createBadge(

                experiment.status,

                STATUS_CLASSES[experiment.status]
                    ?? "neutral"
            )
        );

        row.append(statusCell);

        appendCell(row, experiment.seed);

        appendCell(
            row,
            formatNumber(experiment.objectiveValue)
        );

        appendCell(
            row,
            formatNumber(experiment.runtimeMillis, " ms")
        );

        appendCell(
            row,
            formatDate(experiment.createdAt)
        );

        const resultCell =
            document.createElement("td");

        resultCell.append(
            createResultLink(experiment.id)
        );

        row.append(resultCell);

        table.append(row);
    }

    updateControls();
}

async function loadHistory(page = 0) {

    if (state.busy) {

        return;
    }

    state.busy = true;

    updateControls();

    setMessage(
        "history-message",
        "실험 이력을 조회하고 있습니다."
    );

    try {

        const response = await requestJson(
            buildHistoryUrl(page)
        );

        state.page = response.page;

        state.totalPages = response.totalPages;

        state.totalElements = response.totalElements;

        state.items = response.items;

        renderHistory();

        setMessage("history-message", "");

    } catch (error) {

        state.page = 0;

        state.totalPages = 0;

        state.totalElements = 0;

        state.items = [];

        renderHistory();

        setMessage(
            "history-message",
            error.message,
            "error"
        );

        console.error(error);

    } finally {

        state.busy = false;

        updateControls();
    }
}


// ========================================
// Experiment selection
// ========================================

function invalidateComparison() {

    state.comparison = null;

    $("comparison-panel").hidden = true;

    setMessage("compare-message", "");
}

function renderSelection() {

    const container = $("selected-jobs");

    container.replaceChildren();

    setText(

        "selection-count",

        `${state.selected.size} / ${MAX_SELECTION}`
    );

    if (state.selected.size === 0) {

        container.append(

            element(
                "span",
                "muted",
                "선택된 실험 없음"
            )
        );
    }

    for (const experiment of state.selected.values()) {

        const chip = element(
            "span",
            "selected-chip"
        );

        chip.title = experiment.problemId;

        chip.append(

            element(

                "span",

                "",

                `#${experiment.id} · ` +
                experiment.algorithm.toUpperCase()
            )
        );

        const remove = element(
            "button",
            "remove-chip",
            "×"
        );

        remove.type = "button";

        remove.setAttribute(

            "aria-label",

            `실험 ${experiment.id} 선택 해제`
        );

        remove.addEventListener("click", () => {

            state.selected.delete(experiment.id);

            invalidateComparison();

            renderSelection();

            renderHistory();
        });

        chip.append(remove);

        container.append(chip);
    }

    const problemIds = new Set(

        Array.from(state.selected.values())

            .map(experiment => experiment.problemId)
    );

    setText(

        "selection-message",

        problemIds.size > 1

            ? "서로 다른 Problem ID가 포함되어 있습니다. " +
              "동일한 입력 데이터의 실험만 비교할 수 있습니다."

            : "동일 데이터의 완료된 실험을 2~20개 선택하세요. " +
              "페이지를 이동해도 선택이 유지됩니다."
    );

    updateControls();
}

function toggleExperiment(experiment, checkbox) {

    if (checkbox.checked) {

        if (state.selected.size >= MAX_SELECTION) {

            checkbox.checked = false;

            setMessage(
                "compare-message",
                "최대 20개 실험까지 비교할 수 있습니다.",
                "error"
            );

            return;
        }

        state.selected.set(
            experiment.id,
            experiment
        );

    } else {

        state.selected.delete(experiment.id);
    }

    invalidateComparison();

    renderSelection();
}


// ========================================
// Comparison table
// ========================================

function configurationLabel(row) {

    const params = row.parameters ?? {};

    if (row.algorithm === "cp-sat") {

        return `Limit ${formatNumber(params.timeLimitSeconds, "s")}`

            + ` / Workers ${formatNumber(params.workers)}`;
    }

    return `Budget ${formatNumber(params.budget)}`;
}

function isBestObjective(row) {

    const best = numericValue(
        state.comparison?.bestObservedObjective
    );

    const objective =
        numericValue(row.objectiveValue);

    return best !== null

        && objective !== null

        && best === objective;
}

function renderComparisonTable() {

    const table = $("comparison-table");

    table.replaceChildren();

    for (const row of state.comparison.rows) {

        const tr = document.createElement("tr");

        const metrics = row.metrics ?? {};

        const jobCell =
            document.createElement("td");

        jobCell.append(

            createResultLink(
                row.jobId,
                `#${row.jobId}`
            )
        );

        tr.append(jobCell);

        appendCell(
            tr,
            row.algorithm.toUpperCase()
        );

        appendCell(tr, row.seed);

        appendCell(
            tr,
            configurationLabel(row)
        );

        appendCell(tr, row.solverStatus);

        appendCell(

            tr,

            row.hasSolution ? "Yes" : "No"
        );

        appendCell(

            tr,

            row.verified ? "Yes" : "No"
        );

        appendCell(

            tr,

            row.provenOptimal ? "Yes" : "No"
        );

        appendCell(

            tr,

            formatNumber(row.objectiveValue),

            isBestObjective(row)
                ? "best-objective"
                : ""
        );

        appendCell(
            tr,
            formatNumber(row.runtimeMillis)
        );

        appendCell(
            tr,
            formatNumber(metrics.utilizationPercent)
        );

        appendCell(
            tr,
            formatNumber(metrics.completionPercent)
        );

        appendCell(
            tr,
            formatNumber(metrics.unassignedSurgeries)
        );

        appendCell(
            tr,
            formatNumber(metrics.totalOvertimeMinutes)
        );

        appendCell(
            tr,
            formatNumber(metrics.emergencyWaitingMinutes)
        );

        appendCell(
            tr,
            formatNumber(metrics.electiveWaitingMinutes)
        );

        appendCell(
            tr,
            formatNumber(row.gapToBestPercent)
        );

        appendCell(
            tr,
            formatNumber(row.optimalityGapPercent)
        );

        table.append(tr);
    }
}


// ========================================
// Comparison chart
// ========================================

function renderComparisonChart() {

    if (!state.comparison) {

        return;
    }

    const metric =
        METRICS[$("metric-select").value];

    const container = $("comparison-chart");

    container.replaceChildren();

    const chartRows = state.comparison.rows.map(

        row => ({

            row,

            value: numericValue(metric.get(row))
        })
    );

    const validValues = chartRows

        .map(item => item.value)

        .filter(value => value !== null && value >= 0);

    const max = validValues.length > 0

        ? Math.max(...validValues)

        : 0;

    const best = validValues.length > 0

        ? metric.minimize

            ? Math.min(...validValues)

            : Math.max(...validValues)

        : null;

    setText(

        "chart-description",

        `${metric.label} · ` +

        (metric.minimize
            ? "낮을수록 좋음"
            : "높을수록 좋음")

        + " · 해당 지표의 최선값을 청록색으로 표시합니다."
    );

    for (const item of chartRows) {

        const chartRow = element(
            "div",
            "chart-row"
        );

        const label = element(

            "div",

            "chart-label",

            item.row.algorithm.toUpperCase()
        );

        label.append(

            element(
                "small",
                "",
                `Job #${item.row.jobId}`
            )
        );

        const track = element(
            "div",
            "chart-track"
        );

        const value = item.value;

        if (value !== null && value >= 0) {

            const bar = element(

                "div",

                value === best
                    ? "chart-bar best"
                    : "chart-bar"
            );

            const width = max > 0

                ? (value / max) * 100

                : 0;

            bar.style.width = `${width}%`;

            track.append(bar);
        }

        track.setAttribute(
            "aria-hidden",
            "true"
        );

        const valueLabel = element(

            "span",

            "chart-value",

            formatNumber(value, metric.suffix)
        );

        chartRow.append(
            label,
            track,
            valueLabel
        );

        container.append(chartRow);
    }
}


// ========================================
// Comparison summary
// ========================================

function renderComparison() {

    const data = state.comparison;

    setText(
        "comparison-problem",
        data.problemId
    );

    setText(
        "comparison-count",
        `${data.rows.length}건`
    );

    setText(

        "best-observed",

        formatNumber(
            data.bestObservedObjective
        )
    );

    setText(

        "proven-optimal",

        data.provenOptimalObjective === null

            ? "미증명"

            : formatNumber(data.provenOptimalObjective)
    );

    $("comparison-panel").hidden = false;

    renderComparisonTable();

    renderComparisonChart();
}


// ========================================
// Submit comparison
// ========================================

async function compareExperiments() {

    if (state.busy || state.selected.size < 2) {

        return;
    }

    state.busy = true;

    invalidateComparison();

    updateControls();

    setMessage(
        "compare-message",
        "선택한 실험을 비교하고 있습니다."
    );

    try {

        const response = await requestJson(

            "/api/experiments/compare",

            {
                method: "POST",

                headers: {
                    "Content-Type": "application/json"
                },

                body: JSON.stringify({

                    jobIds: Array.from(
                        state.selected.keys()
                    )
                })
            }
        );

        state.comparison = response;

        renderComparison();

        setMessage(

            "compare-message",

            `${response.rows.length}개 실험 비교 완료`,

            "success"
        );

    } catch (error) {

        state.comparison = null;

        $("comparison-panel").hidden = true;

        setMessage(
            "compare-message",
            error.message,
            "error"
        );

        console.error(error);

    } finally {

        state.busy = false;

        updateControls();
    }
}


// ========================================
// CSV export
// ========================================

function csvCell(value) {

    if (value === null || value === undefined) {

        return "";
    }

    let text = String(value);

    // Spreadsheet formula injection prevention

    if (typeof value === "string"

        && /^\s*[=+\-@\t\r]/.test(text)) {

        text = "'" + text;
    }

    return `"${text.replace(/"/g, '""')}"`;
}

function downloadCsv() {

    if (!state.comparison) {

        return;
    }

    const headers = [

        "problemId",
        "jobId",
        "datasetId",
        "algorithm",
        "seed",
        "budget",
        "timeLimitSeconds",
        "workers",
        "solverStatus",
        "hasSolution",
        "verified",
        "provenOptimal",
        "objective",
        "runtimeMillis",
        "utilizationPercent",
        "completionPercent",
        "assignedSurgeries",
        "unassignedSurgeries",
        "unassignedEmergency",
        "idleMinutes",
        "totalOvertimeMinutes",
        "emergencyWaitingMinutes",
        "electiveWaitingMinutes",
        "gapToBestPercent",
        "optimalityGapPercent",
        "bestObservedObjective",
        "provenOptimalObjective"
    ];

    const lines = [

        headers.map(csvCell).join(",")
    ];

    for (const row of state.comparison.rows) {

        const metrics = row.metrics ?? {};

        const params = row.parameters ?? {};

        const values = [

            state.comparison.problemId,

            row.jobId,

            row.datasetId,

            row.algorithm,

            row.seed,

            params.budget,

            params.timeLimitSeconds,

            params.workers,

            row.solverStatus,

            row.hasSolution,

            row.verified,

            row.provenOptimal,

            row.objectiveValue,

            row.runtimeMillis,

            metrics.utilizationPercent,

            metrics.completionPercent,

            metrics.assignedSurgeries,

            metrics.unassignedSurgeries,

            metrics.unassignedEmergency,

            metrics.idleMinutes,

            metrics.totalOvertimeMinutes,

            metrics.emergencyWaitingMinutes,

            metrics.electiveWaitingMinutes,

            row.gapToBestPercent,

            row.optimalityGapPercent,

            state.comparison.bestObservedObjective,

            state.comparison.provenOptimalObjective
        ];

        lines.push(
            values.map(csvCell).join(",")
        );
    }

    // UTF-8 BOM for Excel compatibility

    const content = "\uFEFF" + lines.join("\r\n");

    const blob = new Blob(

        [content],

        {
            type: "text/csv;charset=utf-8;"
        }
    );

    const url = URL.createObjectURL(blob);

    const link = document.createElement("a");

    link.href = url;

    link.download =
        `oroptima-comparison-${Date.now()}.csv`;

    document.body.append(link);

    link.click();

    link.remove();

    setTimeout(

        () => URL.revokeObjectURL(url),

        1000
    );
}


// ========================================
// Events
// ========================================

$("filter-form").addEventListener(

    "submit",

    event => {

        event.preventDefault();

        state.filters = {

            problemId:
                $("problem-filter").value.trim(),

            algorithm:
                $("algorithm-filter").value,

            status:
                $("status-filter").value
        };

        loadHistory(0);
    }
);

$("reset-button").addEventListener(

    "click",

    () => {

        $("problem-filter").value = "";

        $("algorithm-filter").value = "";

        $("status-filter").value = "";

        state.filters = {

            problemId: "",

            algorithm: "",

            status: ""
        };

        loadHistory(0);
    }
);

$("previous-page").addEventListener(

    "click",

    () => loadHistory(state.page - 1)
);

$("next-page").addEventListener(

    "click",

    () => loadHistory(state.page + 1)
);

$("clear-selection").addEventListener(

    "click",

    () => {

        state.selected.clear();

        invalidateComparison();

        renderSelection();

        renderHistory();
    }
);

$("compare-button").addEventListener(

    "click",

    compareExperiments
);

$("metric-select").addEventListener(

    "change",

    renderComparisonChart
);

$("download-csv").addEventListener(

    "click",

    downloadCsv
);


// ========================================
// Initialization
// ========================================

renderSelection();

loadHistory(0);