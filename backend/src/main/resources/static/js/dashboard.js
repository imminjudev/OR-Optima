"use strict";

const $ = (id) => document.getElementById(id);

const numberFormatter = new Intl.NumberFormat("ko-KR", {
    maximumFractionDigits: 2
});

const dateFormatter = new Intl.DateTimeFormat("ko-KR", {
    timeZone: "Asia/Seoul",
    year: "numeric",
    month: "2-digit",
    day: "2-digit",
    hour: "2-digit",
    minute: "2-digit",
    hour12: false
});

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


// ========================================
// API
// ========================================

async function getJson(url) {
    const controller = new AbortController();

    const timeout = setTimeout(() => {
        controller.abort();
    }, 15000);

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
            throw new Error(`HTTP ${response.status}: ${url}`);
        }

        return await response.json();

    } finally {
        clearTimeout(timeout);
    }
}


// ========================================
// Formatting
// ========================================

function formatNumber(value) {
    if (value === null || value === undefined) {
        return "—";
    }

    const number = Number(value);

    return Number.isFinite(number)
        ? numberFormatter.format(number)
        : "—";
}

function formatRuntime(value) {
    if (value === null || value === undefined) {
        return "—";
    }

    const milliseconds = Number(value);

    if (!Number.isFinite(milliseconds)) {
        return "—";
    }

    if (milliseconds >= 1000) {
        return `${formatNumber(milliseconds / 1000)} s`;
    }

    return `${formatNumber(milliseconds)} ms`;
}

function formatDate(value) {
    if (!value) {
        return "—";
    }

    const date = new Date(value);

    if (Number.isNaN(date.getTime())) {
        return "—";
    }

    return dateFormatter.format(date);
}

function createElement(tag, className, text) {
    const element = document.createElement(tag);

    if (className) {
        element.className = className;
    }

    if (text !== undefined && text !== null) {
        element.textContent = text;
    }

    return element;
}

function setBadge(id, label, type) {
    const element = $(id);

    element.textContent = label;
    element.className = `badge ${type}`;
}


// ========================================
// System health
// ========================================

function renderHealth(health) {
    if (!health) {
        setBadge("server-status", "연결 실패", "danger");
        setBadge("backend-status", "연결 실패", "danger");
        setBadge("database-status", "확인 불가", "neutral");
        setBadge("engine-status", "확인 불가", "neutral");

        $("app-version").textContent = "—";

        return;
    }

    const systemUp = health.status === "UP";

    setBadge(
        "server-status",
        systemUp ? "System Online" : "System Degraded",
        systemUp ? "success" : "warning"
    );

    setBadge("backend-status", "Connected", "success");

    setBadge(
        "database-status",
        health.databaseIntegrated ? "Connected" : "Unavailable",
        health.databaseIntegrated ? "success" : "danger"
    );

    setBadge(
        "engine-status",
        health.engineIntegrated ? "Ready" : "Not Fully Ready",
        health.engineIntegrated ? "success" : "warning"
    );

    $("app-version").textContent = health.version ?? "—";
}


// ========================================
// Algorithm list
// ========================================

function renderAlgorithms(algorithms) {
    const container = $("algorithm-list");

    container.replaceChildren();

    if (!Array.isArray(algorithms)) {
        container.append(
            createElement(
                "p",
                "empty",
                "알고리즘 목록을 불러오지 못했습니다."
            )
        );

        $("available-algorithms").textContent = "—";

        return;
    }

    const available = algorithms.filter(
        algorithm => algorithm.backendExecutable === true
    ).length;

    $("available-algorithms").textContent =
        `${available} / ${algorithms.length}`;

    for (const algorithm of algorithms) {
        const row = createElement("div", "algorithm-row");

        const code = createElement(
            "span",
            "algorithm-code",
            String(algorithm.code).toUpperCase()
        );

        const info = createElement("div", "algorithm-info");

        const category =
            CATEGORY_LABELS[algorithm.category]
            ?? algorithm.category;

        info.append(
            createElement("strong", "", algorithm.name),

            createElement(
                "small",
                "",
                `${category} · ${algorithm.language}`
            )
        );

        const badge = createElement(
            "span",
            algorithm.backendExecutable
                ? "badge success"
                : "badge danger",
            algorithm.backendExecutable
                ? "Ready"
                : "Unavailable"
        );

        row.append(code, info, badge);

        container.append(row);
    }
}


// ========================================
// Experiment table
// ========================================

function appendCell(row, value) {
    const cell = createElement(
        "td",
        "",
        value ?? "—"
    );

    row.append(cell);
}

function renderEmptyTable(message) {
    const table = $("experiment-table");

    const row = document.createElement("tr");

    const cell = createElement("td", "empty", message);

    cell.colSpan = 7;

    row.append(cell);

    table.replaceChildren(row);
}

function renderExperiments(page) {
    const table = $("experiment-table");

    if (!page || !Array.isArray(page.items)) {
        renderEmptyTable("실험 이력을 불러오지 못했습니다.");
        return;
    }

    if (page.items.length === 0) {
        renderEmptyTable("저장된 실험이 없습니다.");
        return;
    }

    table.replaceChildren();

    for (const experiment of page.items) {
        const row = document.createElement("tr");

        appendCell(row, `#${experiment.id}`);

        appendCell(row, experiment.problemId);

        appendCell(
            row,
            String(experiment.algorithm ?? "—").toUpperCase()
        );

        const statusCell = document.createElement("td");

        const statusClass =
            STATUS_CLASSES[experiment.status] ?? "neutral";

        statusCell.append(
            createElement(
                "span",
                `badge ${statusClass}`,
                experiment.status ?? "UNKNOWN"
            )
        );

        row.append(statusCell);

        appendCell(
            row,
            formatNumber(experiment.objectiveValue)
        );

        appendCell(
            row,
            formatRuntime(experiment.runtimeMillis)
        );

        appendCell(
            row,
            formatDate(experiment.createdAt)
        );

        table.append(row);
    }
}


// ========================================
// Dashboard
// ========================================

function getValue(result) {
    if (result.status === "fulfilled") {
        return result.value;
    }

    console.error(result.reason);

    return null;
}

async function loadDashboard() {
    const refreshButton = $("refresh-button");

    if (refreshButton.disabled) {
        return;
    }

    refreshButton.disabled = true;
    refreshButton.textContent = "조회 중...";

    $("last-updated").textContent =
        "서버에서 데이터를 불러오는 중입니다.";

    try {
        const results = await Promise.allSettled([
            getJson("/api/system/health"),

            getJson("/api/system/algorithms"),

            getJson("/api/experiments?page=0&size=5"),

            getJson("/api/experiments?status=COMPLETED&page=0&size=1"),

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

        $("total-experiments").textContent =
            formatNumber(experiments?.totalElements);

        $("completed-experiments").textContent =
            formatNumber(completed?.totalElements);

        $("total-datasets").textContent =
            formatNumber(datasets?.totalElements);

        const failedCount = results.filter(
            result => result.status === "rejected"
        ).length;

        if (failedCount === 0) {
            $("last-updated").textContent =
                `마지막 업데이트: ${formatDate(new Date())}`;

        } else {
            $("last-updated").textContent =
                `일부 API 조회 실패 (${failedCount}건). ` +
                "서버 상태를 확인하고 다시 시도하세요.";
        }

    } catch (error) {
        console.error(error);

        $("last-updated").textContent =
            "대시보드를 불러오는 중 오류가 발생했습니다.";

    } finally {
        refreshButton.disabled = false;
        refreshButton.textContent = "새로고침";
    }
}


// ========================================
// Initialization
// ========================================

$("refresh-button").addEventListener(
    "click",
    loadDashboard
);

document.querySelectorAll(".navigation a")
    .forEach(link => {
        link.addEventListener("click", () => {
            document.querySelectorAll(".navigation a")
                .forEach(item => {
                    item.classList.remove("active");
                });

            link.classList.add("active");
        });
    });

loadDashboard();