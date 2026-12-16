"use strict";

const $ = id => document.getElementById(id);

const state = {
    problemDocument: null,
    algorithms: [],
    datasetPage: 0,
    datasetTotalPages: 0,
    busy: false,
    active: false,
    monitoring: false,
    jobId: null,
    result: null
};

const POLL_INTERVAL = 2000;

const NUMBER_FORMAT = new Intl.NumberFormat("ko-KR", {
    maximumFractionDigits: 2
});

const STATUS_CLASSES = {
    PENDING: "warning",
    RUNNING: "info",
    COMPLETED: "success",
    FAILED: "danger"
};


// ========================================
// API Client
// ========================================

async function requestJson(url, options = {}) {

    const controller = new AbortController();

    const timeout = setTimeout(
        () => controller.abort(),
        15000
    );

    try {
        const response = await fetch(url, {
            ...options,

            headers: {
                Accept: "application/json",
                ...options.headers
            },

            cache: "no-store",
            signal: controller.signal
        });

        const body = await response.json().catch(() => null);

        if (!response.ok) {

            const error = new Error(
                body?.detail
                ?? body?.message
                ?? `HTTP ${response.status}`
            );

            error.httpStatus = response.status;

            throw error;
        }

        if (body === null) {
            throw new Error("서버 응답이 올바른 JSON이 아닙니다.");
        }

        return body;

    } finally {
        clearTimeout(timeout);
    }
}

function sleep(milliseconds) {
    return new Promise(resolve =>
        setTimeout(resolve, milliseconds)
    );
}


// ========================================
// UI utilities
// ========================================

function setText(id, value) {
    $(id).textContent = value ?? "—";
}

function setMessage(id, message, type = "") {

    const element = $(id);

    element.textContent = message;

    element.className =
        type ? `message ${type}` : "message";
}

function setBadge(id, label, type) {

    const element = $(id);

    element.textContent = label;

    element.className = `badge ${type}`;
}

function formatNumber(value, suffix = "") {

    if (value === null || value === undefined) {
        return "—";
    }

    const number = Number(value);

    if (!Number.isFinite(number)) {
        return "—";
    }

    return `${NUMBER_FORMAT.format(number)}${suffix}`;
}

function formatRuntime(value) {

    if (value === null || value === undefined) {
        return "—";
    }

    return Number(value) >= 1000
        ? formatNumber(Number(value) / 1000, " s")
        : formatNumber(value, " ms");
}

function updateControls() {

    const locked = state.busy || state.active;

    $("settings-fields").disabled = locked;

    $("run-button").disabled =
        locked
        || !state.problemDocument
        || !$("algorithm").value;

    $("run-button").textContent =
        state.active
            ? "최적화 진행 중..."
            : "최적화 실행";

    $("load-dataset").disabled =
        locked || !$("saved-dataset").value;

    $("previous-page").disabled =
        locked || state.datasetPage <= 0;

    $("next-page").disabled =
        locked
        || state.datasetPage + 1 >= state.datasetTotalPages;

    $("retry-status").disabled =
        !state.active || state.monitoring;

    $("download-result").disabled =
        !state.result;
}

async function withBusy(action, messageId) {

    if (state.busy || state.active) {
        return;
    }

    state.busy = true;

    updateControls();

    try {
        await action();

    } catch (error) {

        setMessage(
            messageId,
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
// Dataset
// ========================================

function validateDocument(document) {

    if (!document || document.schemaVersion !== 1) {
        throw new Error(
            "schemaVersion이 1인 JSON 데이터셋이 필요합니다."
        );
    }

    const problem = document.problem;

    if (!problem || typeof problem.id !== "string"
        || !problem.id.trim()) {

        throw new Error("problem.id가 누락되었습니다.");
    }

    const arrays = [
        "surgeries",
        "rooms",
        "surgeons",
        "nurses",
        "equipment"
    ];

    for (const key of arrays) {

        if (!Array.isArray(problem[key])) {

            throw new Error(
                `problem.${key} 배열이 필요합니다.`
            );
        }
    }

    if (problem.surgeries.length < 1
        || problem.surgeries.length > 500) {

        throw new Error(
            "수술 건수는 1~500건이어야 합니다."
        );
    }

    if (problem.surgeries.some(
        surgery => !surgery || typeof surgery !== "object"
    )) {
        throw new Error("올바르지 않은 수술 정보가 있습니다.");
    }

    // 상세 제약 검증은 백엔드 ProblemValidator가 수행
}

function renderDataset(document, source = "—") {

    const problem = document?.problem;

    setText(
        "problem-id",
        problem?.id ?? "선택된 데이터셋 없음"
    );

    setText("dataset-source", source);

    setText(
        "surgery-count",
        problem?.surgeries.length ?? "—"
    );

    setText(
        "emergency-count",
        problem?.surgeries.filter(
            surgery => surgery.priority === "Emergency"
        ).length ?? "—"
    );

    setText(
        "room-count",
        problem?.rooms.length ?? "—"
    );

    setText(
        "surgeon-count",
        problem?.surgeons.length ?? "—"
    );

    setText(
        "nurse-count",
        problem?.nurses.length ?? "—"
    );

    setText(
        "equipment-count",
        problem?.equipment.length ?? "—"
    );
}

function clearDataset() {

    state.problemDocument = null;

    renderDataset(null);

    updateControls();
}

function useDataset(document, source) {

    validateDocument(document);

    state.problemDocument = document;

    renderDataset(document, source);

    setMessage(
        "dataset-message",
        "데이터셋을 불러왔습니다.",
        "success"
    );

    setMessage("form-message", "");

    updateControls();
}


// ========================================
// Local JSON file
// ========================================

async function loadLocalFile() {

    await withBusy(async () => {

        clearDataset();

        const file = $("dataset-file").files[0];

        if (!file) {
            throw new Error("JSON 파일을 선택하세요.");
        }

        if (file.size > 8 * 1024 * 1024) {

            throw new Error(
                "8MB 이하의 JSON 파일을 선택하세요."
            );
        }

        const content = await file.text();

        let document;

        try {

            document = JSON.parse(
                content.replace(/^\uFEFF/, "")
            );

        } catch {

            throw new Error(
                "올바른 JSON 파일이 아닙니다."
            );
        }

        useDataset(
            document,
            `Local file: ${file.name}`
        );

    }, "dataset-message");
}


// ========================================
// Saved datasets
// ========================================

async function loadDatasetPage(page = 0) {

    const data = await requestJson(
        `/api/datasets?page=${page}&size=20`
    );

    state.datasetPage = data.page;

    state.datasetTotalPages = data.totalPages;

    const select = $("saved-dataset");

    select.replaceChildren();

    const placeholder = new Option(
        "데이터셋을 선택하세요",
        ""
    );

    select.append(placeholder);

    for (const dataset of data.items) {

        select.append(
            new Option(
                `#${dataset.id} · ${dataset.problemId}`,
                String(dataset.id)
            )
        );
    }

    if (data.items.length === 0) {

        placeholder.textContent =
            "저장된 데이터셋 없음";
    }

    setText(
        "dataset-page",
        data.totalPages === 0
            ? "0 / 0"
            : `${data.page + 1} / ${data.totalPages}`
    );

    updateControls();
}

async function loadSavedDataset() {

    await withBusy(async () => {

        clearDataset();

        const id = $("saved-dataset").value;

        if (!id) {

            throw new Error(
                "저장된 데이터셋을 선택하세요."
            );
        }

        const dataset = await requestJson(
            `/api/datasets/${encodeURIComponent(id)}`
        );

        useDataset(
            dataset.problemDocument,
            `MySQL dataset #${id}`
        );

    }, "dataset-message");
}


// ========================================
// Algorithms
// ========================================

async function loadAlgorithms() {

    const algorithms = await requestJson(
        "/api/system/algorithms"
    );

    state.algorithms = algorithms;

    const select = $("algorithm");

    select.replaceChildren(
        new Option("알고리즘을 선택하세요", "")
    );

    for (const algorithm of algorithms) {

        const option = new Option(
            `${algorithm.code.toUpperCase()} — ${algorithm.name}`,
            algorithm.code
        );

        option.disabled =
            !algorithm.backendExecutable;

        if (option.disabled) {

            option.textContent += " (Unavailable)";
        }

        select.append(option);
    }

    const preferred = algorithms.find(
        item => item.code === "sa"
            && item.backendExecutable
    );

    const firstAvailable = algorithms.find(
        item => item.backendExecutable
    );

    select.value =
        preferred?.code
        ?? firstAvailable?.code
        ?? "";

    updateAlgorithmSettings();
}

function updateAlgorithmSettings() {

    const code = $("algorithm").value;

    const algorithm = state.algorithms.find(
        item => item.code === code
    );

    const exact = code === "cp-sat";

    $("budget").disabled = exact;

    $("time-limit").disabled = !exact;

    $("workers").disabled = !exact;

    setText(
        "algorithm-description",

        algorithm
            ? `${algorithm.category} · ${algorithm.language}`
            : "실행 가능한 알고리즘을 선택하세요."
    );

    if (exact) {

        setText(
            "solver-note",
            "CP-SAT 정확해법: 수술 최대 20건, 자원 최대 100개. " +
            "Time Limit과 Workers를 사용합니다."
        );

    } else {

        setText(
            "solver-note",
            "C++ 솔버: Budget과 Seed를 전달합니다. " +
            "탐색 예산의 실제 사용 여부는 알고리즘에 따라 다릅니다."
        );
    }

    updateControls();
}


// ========================================
// Job URL
// ========================================

function saveJobUrl(id) {

    const url = new URL(window.location.href);

    if (id === null) {
        url.searchParams.delete("jobId");

    } else {
        url.searchParams.set("jobId", String(id));
    }

    window.history.replaceState(
        null,
        "",
        url.toString()
    );
}


// ========================================
// Results
// ========================================

function renderResult(result, job) {

    state.result = result ?? null;

    const hasSolution =
        result?.hasSolution === true;

    $("result-panel").hidden = !hasSolution;

    if (!hasSolution) {

        updateControls();

        return;
    }

    const metrics = result.metrics ?? {};

    setText(
        "result-objective",
        formatNumber(
            result.objective ?? job.objectiveValue
        )
    );

    setText(
        "result-utilization",
        formatNumber(
            metrics.utilizationPercent,
            "%"
        )
    );

    const assigned =
        result.assigned ?? metrics.assignedSurgeries;

    const total =
        metrics.totalSurgeries
        ?? (
            Number.isFinite(result.assigned)
            && Number.isFinite(result.unassigned)
                ? result.assigned + result.unassigned
                : null
        );

    setText(
        "result-assigned",
        `${formatNumber(assigned)} / ${formatNumber(total)}`
    );

    setText(
        "result-overtime",
        formatNumber(
            metrics.totalOvertimeMinutes,
            " min"
        )
    );

    setText(
        "result-emergency-wait",
        formatNumber(
            metrics.emergencyWaitingMinutes,
            " min"
        )
    );

    setText(
        "result-elective-wait",
        formatNumber(
            metrics.electiveWaitingMinutes,
            " min"
        )
    );

    setText(
        "result-idle",
        formatNumber(
            metrics.idleMinutes,
            " min"
        )
    );

    setText(
        "result-completion",
        formatNumber(
            metrics.completionPercent,
            "%"
        )
    );

    setBadge(
        "verified-status",

        result.verified === true
            ? "Verified"
            : "Not verified",

        result.verified === true
            ? "success"
            : "warning"
    );

    updateControls();
}


// ========================================
// Job monitor
// ========================================

function renderJob(job) {

    state.jobId = job.jobId;

    setText("job-id", `#${job.jobId}`);

    setText(
        "job-algorithm",
        String(job.algorithm ?? "—").toUpperCase()
    );

    setText(
        "job-runtime",
        formatRuntime(job.runtimeMillis)
    );

    setText(
        "solver-status",
        job.result?.status ?? "—"
    );

    setBadge(
        "job-status",
        job.status,
        STATUS_CLASSES[job.status] ?? "neutral"
    );

    switch (job.status) {

        case "PENDING":

            state.active = true;

            setMessage(
                "job-message",
                "작업이 대기열에 등록되었습니다."
            );

            break;

        case "RUNNING":

            state.active = true;

            setMessage(
                "job-message",
                "최적화 알고리즘을 실행하고 있습니다."
            );

            break;

        case "COMPLETED":

            state.active = false;

            renderResult(job.result, job);

            if (job.result?.hasSolution === true) {

                setMessage(
                    "job-message",

                    job.result.provenOptimal === true
                        ? "최적해를 찾았으며 최적성이 증명되었습니다."
                        : "실행 가능한 해를 찾았습니다. 최적성은 미증명 상태입니다.",

                    "success"
                );

            } else {

                setMessage(
                    "job-message",
                    `실행이 종료되었으나 해가 반환되지 않았습니다. ` +
                    `Solver status: ${job.result?.status ?? "UNKNOWN"}`
                );
            }

            break;

        case "FAILED":

            state.active = false;

            setMessage(
                "job-message",
                job.errorMessage ?? "최적화 실행 실패",
                "error"
            );

            break;

        default:

            throw new Error(
                `알 수 없는 작업 상태: ${job.status}`
            );
    }

    $("job-progress").hidden = !state.active;

    updateControls();
}


// ========================================
// Polling
// ========================================

async function monitorJob() {

    if (!state.jobId
        || !state.active
        || state.monitoring) {

        return;
    }

    state.monitoring = true;

    updateControls();

    let consecutiveErrors = 0;

    try {

        while (state.active) {

            try {

                const job = await requestJson(
                    `/api/scheduling/jobs/${state.jobId}`
                );

                renderJob(job);

                consecutiveErrors = 0;

            } catch (error) {

                console.error(error);

                if (error.httpStatus === 404) {

                    state.active = false;

                    state.jobId = null;

                    saveJobUrl(null);

                    setBadge(
                        "job-status",
                        "NOT FOUND",
                        "danger"
                    );

                    setMessage(
                        "job-message",
                        "해당 작업이 존재하지 않습니다.",
                        "error"
                    );

                    break;
                }

                consecutiveErrors++;

                setMessage(
                    "job-message",

                    consecutiveErrors >= 3

                        ? "상태 조회에 실패했습니다. " +
                          "상태 다시 조회 버튼을 누르세요."

                        : "연결이 일시적으로 끊어졌습니다. " +
                          "다시 조회하고 있습니다.",

                    "error"
                );

                if (consecutiveErrors >= 3) {
                    break;
                }
            }

            if (state.active) {

                await sleep(POLL_INTERVAL);
            }
        }

    } finally {

        state.monitoring = false;

        $("job-progress").hidden =
            !state.active || consecutiveErrors >= 3;

        updateControls();
    }
}


// ========================================
// Submit scheduling job
// ========================================

async function submitJob(event) {

    event.preventDefault();

    if (state.active || state.busy) {
        return;
    }

    if (!state.problemDocument) {

        setMessage(
            "form-message",
            "먼저 데이터셋을 불러오세요.",
            "error"
        );

        return;
    }

    if (!$("scheduling-form").reportValidity()) {
        return;
    }

    const algorithm = $("algorithm").value;

    const exact = algorithm === "cp-sat";

    const problem = state.problemDocument.problem;

    if (exact) {

        const resourceCount =
            problem.rooms.length
            + problem.surgeons.length
            + problem.nurses.length
            + problem.equipment.length;

        if (problem.surgeries.length > 20
            || resourceCount > 100) {

            setMessage(
                "form-message",
                "CP-SAT은 수술 20건, 자원 100개 이하만 지원합니다.",
                "error"
            );

            return;
        }
    }

    const request = {

        algorithm,

        budget: exact
            ? 200
            : Number($("budget").value),

        seed: Number($("seed").value),

        timeLimitSeconds: exact
            ? Number($("time-limit").value)
            : 30,

        workers: exact
            ? Number($("workers").value)
            : 1,

        problemDocument: state.problemDocument
    };

    state.busy = true;

    state.result = null;

    state.jobId = null;

    saveJobUrl(null);

    $("result-panel").hidden = true;

    setText("job-id", "—");

    setText("job-algorithm", algorithm.toUpperCase());

    setText("solver-status", "—");

    setText("job-runtime", "—");

    setBadge("job-status", "SUBMITTING", "info");

    setMessage(
        "form-message",
        "최적화 작업을 제출하고 있습니다."
    );

    setMessage(
        "job-message",
        "서버 응답을 기다리고 있습니다."
    );

    updateControls();

    try {

        const job = await requestJson(
            "/api/scheduling/jobs",

            {
                method: "POST",

                headers: {
                    "Content-Type": "application/json"
                },

                body: JSON.stringify(request)
            }
        );

        state.jobId = job.jobId;

        saveJobUrl(job.jobId);

        renderJob(job);

        setMessage(
            "form-message",
            `작업 #${job.jobId} 등록 완료`,
            "success"
        );

    } catch (error) {

        const uncertain =
            !error.httpStatus || error.httpStatus >= 500;

        setBadge(
            "job-status",
            uncertain ? "UNKNOWN" : "FAILED",
            uncertain ? "warning" : "danger"
        );

        setMessage(
            "form-message",

            uncertain
                ? `${error.message} — 등록 여부를 Dashboard에서 확인한 후 재실행하세요.`
                : error.message,

            "error"
        );

        setMessage(
            "job-message",
            uncertain
                ? "서버의 작업 등록 여부를 확인하지 못했습니다."
                : "작업 제출 요청이 거부되었습니다.",
            "error"
        );

        console.error(error);

    } finally {

        state.busy = false;

        updateControls();
    }

    if (state.active) {

        await monitorJob();
    }
}


// ========================================
// JSON download
// ========================================

function downloadResult() {

    if (!state.result) {
        return;
    }

    const content = JSON.stringify(
        state.result,
        null,
        2
    );

    const blob = new Blob(
        [content],
        { type: "application/json" }
    );

    const url = URL.createObjectURL(blob);

    const link = document.createElement("a");

    link.href = url;

    link.download =
        `job-${state.jobId}-result.json`;

    document.body.append(link);

    link.click();

    link.remove();

    setTimeout(
        () => URL.revokeObjectURL(url),
        1000
    );
}


// ========================================
// Initialization
// ========================================

async function initialize() {

    state.busy = true;

    const savedJobId = new URLSearchParams(
        window.location.search
    ).get("jobId");

    if (savedJobId && /^[1-9]\d*$/.test(savedJobId)) {

        state.jobId = savedJobId;

        state.active = true;

        setText("job-id", `#${savedJobId}`);

        setMessage(
            "job-message",
            "기존 작업의 실행 상태를 조회하고 있습니다."
        );
    }

    updateControls();

    const results = await Promise.allSettled([

        loadAlgorithms(),

        loadDatasetPage(0)
    ]);

    if (results[0].status === "rejected") {

        setMessage(
            "form-message",
            "알고리즘 목록을 불러오지 못했습니다.",
            "error"
        );
    }

    if (results[1].status === "rejected") {

        setMessage(
            "dataset-message",
            "저장된 데이터셋을 조회하지 못했습니다.",
            "error"
        );
    }

    state.busy = false;

    updateControls();

    if (state.active) {

        await monitorJob();
    }
}


// ========================================
// Event listeners
// ========================================

$("load-file").addEventListener(
    "click",
    loadLocalFile
);

$("load-dataset").addEventListener(
    "click",
    loadSavedDataset
);

$("saved-dataset").addEventListener(
    "change",
    updateControls
);

$("previous-page").addEventListener(
    "click",
    () => withBusy(
        () => loadDatasetPage(state.datasetPage - 1),
        "dataset-message"
    )
);

$("next-page").addEventListener(
    "click",
    () => withBusy(
        () => loadDatasetPage(state.datasetPage + 1),
        "dataset-message"
    )
);

$("algorithm").addEventListener(
    "change",
    updateAlgorithmSettings
);

$("scheduling-form").addEventListener(
    "submit",
    submitJob
);

$("retry-status").addEventListener(
    "click",
    monitorJob
);

$("download-result").addEventListener(
    "click",
    downloadResult
);

initialize();