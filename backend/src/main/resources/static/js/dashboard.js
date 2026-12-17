"use strict";

const $ = id => document.getElementById(id);

const STATUS_CLASSES = {
    COMPLETED: "success",
    RUNNING: "info",
    PENDING: "warning",
    FAILED: "danger"
};

const CATEGORY_LABELS = {
    HEURISTIC: "휴리스틱",
    METAHEURISTIC: "메타휴리스틱",
    EXACT: "정확해법"
};

const NUMBER_FORMAT = new Intl.NumberFormat("ko-KR", {
    maximumFractionDigits: 2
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


// ========================================
// API Client
// ========================================

async function getJson(url) {

    const controller = new AbortController();

    const timeout = setTimeout(
        () => controller.abort(),
        15000
    );

    try {

        const response = await fetch(url, {

            method: "GET",

            headers: {
                Accept: "application/json"
            },

            cache: "no-store",

            signal: controller.signal
        });

        if (!response.ok) {

            throw new Error(
                `HTTP ${response.status}: ${url}`
            );
        }

        return await response.json();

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

function setBadge(id, label, type) {

    const node = $(id);

    node.textContent = label;

    node.className = `badge ${type}`;
}

function formatNumber(value) {

    if (value === null || value === undefined) {

        return "—";
    }

    const numeric = Number(value);

    return Number.isFinite(numeric)

        ? NUMBER_FORMAT.format(numeric)

        : "—";
}

function formatRuntime(value) {

    if (value === null || value === undefined) {

        return "—";
    }

    if (!Number.isFinite(Number(value))) {

        return "—";
    }

    if (Number(value) >= 1000) {

        return `${formatNumber(Number(value) / 1000)} s`;
    }

    return `${formatNumber(value)} ms`;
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


// ========================================
// System health
// ========================================

function renderHealth(health) {

    if (!health) {

        setBadge(
            "server-status",
            "연결 실패",
            "danger"
        );

        setBadge(
            "backend-status",
            "연결 실패",
            "danger"
        );

        setBadge(
            "database-status",
            "확인 불가",
            "neutral"
        );

        setBadge(
            "engine-status",
            "확인 불가",
            "neutral"
        );

        setText("app-version", "—");

        return;
    }

    const up = health.status === "UP";

    setBadge(

        "server-status",

        up ? "System Online" : "System Degraded",

        up ? "success" : "warning"
    );

    setBadge(
        "backend-status",
        "Connected",
        "success"
    );

    setBadge(

        "database-status",

        health.databaseIntegrated
            ? "Connected"
            : "Unavailable",

        health.databaseIntegrated
            ? "success"
            : "danger"
    );

    setBadge(

        "engine-status",

        health.engineIntegrated
            ? "Ready"
            : "Not Fully Ready",

        health.engineIntegrated
            ? "success"
            : "warning"
    );

    setText(
        "app-version",
        health.version
    );
}


// ========================================
// Algorithm list
// ========================================

function renderAlgorithms(algorithms) {

    const container = $("algorithm-list");

    container.replaceChildren();

    if (!Array.isArray(algorithms)) {

        container.append(

            element(
                "p",
                "empty",
                "알고리즘 목록을 불러오지 못했습니다."
            )
        );

        setText("available-algorithms", "—");

        return;
    }

    const available = algorithms.filter(

        item => item.backendExecutable === true

    ).length;

    setText(

        "available-algorithms",

        `${available} / ${algorithms.length}`
    );

    if (algorithms.length === 0) {

        container.append(
            element("p", "empty", "알고리즘 없음")
        );

        return;
    }

    for (const algorithm of algorithms) {

        const row = element(
            "div",
            "algorithm-row"
        );

        const code = element(

            "span",

            "algorithm-code",

            algorithm.code.toUpperCase()
        );

        const info = element(
            "div",
            "algorithm-info"
        );

        const category =
            CATEGORY_LABELS[algorithm.category]
            ?? algorithm.category;

        info.append(

            element(
                "strong",
                "",
                algorithm.name
            ),

            element(
                "small",
                "",
                `${category} · ${algorithm.language}`
            )
        );

        const badge = element(

            "span",

            algorithm.backendExecutable
                ? "badge success"
                : "badge danger",

            algorithm.backendExecutable
                ? "Ready"
                : "Unavailable"
        );

        row.append(
            code,
            info,
            badge
        );

        container.append(row);
    }
}


// ========================================
// Experiment table
// ========================================

function appendCell(row, value) {

    row.append(

        element(
            "td",
            "",
            value ?? "—"
        )
    );
}

function renderEmptyTable(message) {

    const row = document.createElement("tr");

    const cell = element(
        "td",
        "empty",
        message
    );

    cell.colSpan = 7;

    row.append(cell);

    $("experiment-table").replaceChildren(row);
}

function renderExperiments(page) {

    if (!page || !Array.isArray(page.items)) {

        renderEmptyTable(
            "실험 이력을 불러오지 못했습니다."
        );

        return;
    }

    if (page.items.length === 0) {

        renderEmptyTable(
            "저장된 실험이 없습니다."
        );

        return;
    }

    const table = $("experiment-table");

    table.replaceChildren();

    for (const experiment of page.items) {

        const row = document.createElement("tr");

        // Experiment result link

        const idCell =
            document.createElement("td");

        const link = element(

            "a",

            "badge info",

            `#${experiment.id}`
        );

        link.href =

            `/results.html?jobId=${encodeURIComponent(experiment.id)}`;

        link.setAttribute(

            "aria-label",

            `실험 ${experiment.id} 상세 결과 보기`
        );

        idCell.append(link);

        row.append(idCell);

        appendCell(
            row,
            experiment.problemId
        );

        appendCell(

            row,

            String(
                experiment.algorithm ?? "—"
            ).toUpperCase()
        );

        // Status

        const statusCell =
            document.createElement("td");

        const statusClass =
            STATUS_CLASSES[experiment.status]
            ?? "neutral";

        statusCell.append(

            element(

                "span",

                `badge ${statusClass}`,

                experiment.status ?? "UNKNOWN"
            )
        );

        row.append(statusCell);

        appendCell(

            row,

            formatNumber(
                experiment.objectiveValue
            )
        );

        appendCell(

            row,

            formatRuntime(
                experiment.runtimeMillis
            )
        );

        appendCell(

            row,

            formatDate(
                experiment.createdAt
            )
        );

        table.append(row);
    }
}


// ========================================
// Dashboard data loading
// ========================================

function getValue(result) {

    if (result.status === "fulfilled") {

        return result.value;
    }

    console.error(result.reason);

    return null;
}

async function loadDashboard() {

    const button = $("refresh-button");

    if (button.disabled) {

        return;
    }

    button.disabled = true;

    button.textContent = "조회 중...";

    setText(

        "last-updated",

        "서버에서 데이터를 불러오는 중입니다."
    );

    try {

        const results = await Promise.allSettled([

            getJson("/api/system/health"),

            getJson("/api/system/algorithms"),

            getJson("/api/experiments?page=0&size=5"),

            getJson(
                "/api/experiments?status=COMPLETED&page=0&size=1"
            ),

            getJson("/api/datasets?page=0&size=1")
        ]);

        const [
            health,
            algorithms,
            experiments,
            completed,
            datasets
        ] = results.map(getValue);

        renderHealth(health);

        renderAlgorithms(algorithms);

        renderExperiments(experiments);

        setText(

            "total-experiments",

            formatNumber(
                experiments?.totalElements
            )
        );

        setText(

            "completed-experiments",

            formatNumber(
                completed?.totalElements
            )
        );

        setText(

            "total-datasets",

            formatNumber(
                datasets?.totalElements
            )
        );

        const failures = results.filter(

            result => result.status === "rejected"

        ).length;

        if (failures === 0) {

            setText(

                "last-updated",

                `마지막 업데이트: ${formatDate(new Date())}`
            );

        } else {

            setText(

                "last-updated",

                `일부 API 조회 실패 (${failures}건). ` +
                "서버 상태를 확인하고 다시 시도하세요."
            );
        }

    } catch (error) {

        console.error(error);

        setText(

            "last-updated",

            "대시보드를 불러오는 중 오류가 발생했습니다."
        );

    } finally {

        button.disabled = false;

        button.textContent = "새로고침";
    }
}


// ========================================
// Initialization
// ========================================

$("refresh-button").addEventListener(

    "click",

    loadDashboard
);

loadDashboard();