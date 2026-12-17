"use strict";

(() => {

    const $ = id => document.getElementById(id);

    const state = {
        busy: false,
        source: null,
        simulation: null,
        page: 0,
        pages: 0
    };

    const fmt = new Intl.NumberFormat("ko-KR", {
        maximumFractionDigits: 3
    });

    const number = v =>
        typeof v === "number" && Number.isFinite(v)
            ? fmt.format(v)
            : "—";

    const percent = v =>
        typeof v === "number" && Number.isFinite(v)
            ? number(v * 100) + "%"
            : "—";

    const value = id => $(id).valueAsNumber;

    const set = (id, text) => {
        $(id).textContent = text;
    };

    // ========================================
    // Utilities
    // ========================================

    function message(id, text, kind = "") {

        set(id, text);

        $(id).className =
            "lab-message" + (kind ? " " + kind : "");
    }

    async function api(url, options = {}, timeout = 20000) {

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

    const post = (url, data, timeout) => api(url, {

        method: "POST",

        headers: {
            "Content-Type": "application/json"
        },

        body: JSON.stringify(data)

    }, timeout);

    function idOf(id) {

        const text = $(id).value.trim();

        if (!/^[1-9]\d{0,18}$/.test(text)) {

            throw new Error("올바른 ID를 입력하세요.");
        }

        return text;
    }

    function updateControls() {

        $("training-fields").disabled = state.busy;

        $("source-fields").disabled = state.busy;

        $("evaluation-fields").disabled =
            state.busy || !state.source;

        $("refresh-history").disabled =
            state.busy || !state.source;

        $("previous-history").disabled =
            state.busy || state.page <= 0;

        $("next-history").disabled =
            state.busy || state.page + 1 >= state.pages;

        document.querySelectorAll("[data-open-simulation]")

            .forEach(button => {

                button.disabled = state.busy;
            });
    }

    async function run(action, target) {

        if (state.busy) {
            return;
        }

        state.busy = true;

        updateControls();

        try {

            await action();

        } catch (error) {

            message(target, error.message, "error");

        } finally {

            state.busy = false;

            updateControls();
        }
    }

    // ========================================
    // Dataset and experiment selectors
    // ========================================

    function fillOptions(id, items, label) {

        $(id).replaceChildren(
            new Option("직접 입력 또는 선택", "")
        );

        for (const item of items) {

            $(id).append(
                new Option(label(item), String(item.id))
            );
        }
    }

    async function loadPickers() {

        const [datasets, experiments] =
            await Promise.allSettled([

                api("/api/datasets?page=0&size=20"),

                api("/api/experiments?status=COMPLETED&page=0&size=20")
            ]);

        if (datasets.status === "fulfilled") {

            fillOptions(
                "dataset-picker",
                datasets.value.items,
                x => `#${x.id} · ${x.problemId}`
            );

        } else {

            message(
                "training-message",
                "최근 데이터셋 조회 실패. ID 직접 입력 가능.",
                "error"
            );
        }

        if (experiments.status === "fulfilled") {

            fillOptions(
                "experiment-picker",
                experiments.value.items,
                x => `#${x.id} · ${x.algorithm} · ${x.problemId}`
            );

        } else {

            message(
                "source-message",
                "최근 실험 조회 실패. ID 직접 입력 가능.",
                "error"
            );
        }
    }

    // ========================================
    // Robust SA
    // ========================================

    function updateWorkload() {

        const total =
            value("budget") * value("scenario-count");

        set(
            "workload",
            `최대 시나리오 평가: ${number(total)} / 1,000,000`
        );
    }

    async function train() {

        const datasetId = idOf("dataset-id");

        const budget = value("budget");

        const robustOptions = {

            scenarioCount: value("scenario-count"),

            scenarioSeed: value("scenario-seed"),

            robustnessWeight: value("alpha"),

            tailWeight: value("beta"),

            tailFraction: value("tail"),

            generalSurgeryCv: value("train-general"),

            orthopedicsCv: value("train-ortho"),

            cardiacSurgeryCv: value("train-cardiac")
        };

        if (robustOptions.tailFraction <= 0) {

            throw new Error(
                "꼬리 비율은 0보다 커야 합니다."
            );
        }

        if (budget * robustOptions.scenarioCount > 1000000) {

            throw new Error(
                "시나리오 평가 한도를 초과했습니다."
            );
        }

        message(
            "training-message",
            "데이터셋을 확인하고 있습니다."
        );

        $("training-link").hidden = true;

        const dataset = await api(
            `/api/datasets/${datasetId}`
        );

        const request = {

            algorithm: "robust-sa",

            budget,

            seed: value("search-seed"),

            problemDocument: dataset.problemDocument,

            robustOptions
        };

        message(
            "training-message",
            "작업을 제출하고 있습니다."
        );

        let job;

        try {

            job = await post(
                "/api/scheduling/jobs",
                request
            );

        } catch (error) {

            throw new Error(
                error.message
                + " — 재시도 전 실험 이력을 확인하세요."
            );
        }

        message(
            "training-message",
            `작업 #${job.jobId} 등록 완료. 완료 후 평가 대상으로 불러오세요.`,
            "success"
        );

        $("training-link").href =
            `/scheduling.html?jobId=${encodeURIComponent(job.jobId)}`;

        $("training-link").hidden = false;

        clearSource();

        $("experiment-id").value =
            String(job.jobId);

        $("experiment-picker").value = "";
    }

    // ========================================
    // Evaluation source
    // ========================================

    function clearSource() {

        state.source = null;

        state.simulation = null;

        state.page = 0;

        state.pages = 0;

        $("source-info").hidden = true;

        $("analysis").hidden = true;

        message("source-message", "");

        message("evaluation-message", "");

        emptyHistory("실험을 먼저 불러오세요.");

        set("history-page", "—");

        updateControls();
    }

    async function loadSource() {

        const id = idOf("experiment-id");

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
                "검증된 일정이 있는 완료 실험만 평가할 수 있습니다."
            );
        }

        state.source = source;

        const info = source.experiment;

        set(
            "source-name",
            `#${info.id} · ${info.algorithm.toUpperCase()} · ${info.problemId}`
        );

        const trainingSeed =
            r.robustness?.scenarioSeed;

        set(

            "source-training",

            trainingSeed == null

                ? `계획 목적함수: ${number(r.objective)}`

                : `계획 목적함수: ${number(r.objective)}`
                    + ` / 강건 목적함수: ${number(r.robustObjective)}`
                    + ` / 학습 시드: ${trainingSeed}`
        );

        $("source-link").href =
            `/results.html?jobId=${encodeURIComponent(info.id)}`;

        $("source-info").hidden = false;

        message(
            "source-message",
            "평가 대상 일정 확인 완료.",
            "success"
        );

        const url = new URL(location.href);

        url.searchParams.set(
            "jobId",
            String(info.id)
        );

        history.replaceState(
            null,
            "",
            url
        );

        await loadHistory(0);
    }

    // ========================================
    // Monte Carlo evaluation
    // ========================================

    async function evaluate() {

        if (!state.source) {
            return;
        }

        const id = state.source.experiment.id;

        const request = {

            trials: value("trials"),

            seed: value("eval-seed"),

            generalSurgeryCv: value("eval-general"),

            orthopedicsCv: value("eval-ortho"),

            cardiacSurgeryCv: value("eval-cardiac")
        };

        if (
            request.seed
            === state.source.result.robustness?.scenarioSeed
        ) {

            throw new Error(
                "학습 시드와 다른 평가 시드를 사용하세요."
            );
        }

        message(

            "evaluation-message",

            "시뮬레이션 실행 중입니다. 서버 응답을 기다려 주세요."
        );

        let simulation;

        try {

            simulation = await post(

                `/api/experiments/${id}/simulations`,

                request,

                145000
            );

        } catch (error) {

            throw new Error(

                error.message

                + " — 재실행 전 평가 이력을 새로고침하세요."
            );
        }

        renderResult(simulation);

        message(

            "evaluation-message",

            `평가 #${simulation.simulationId} 저장 완료.`,

            "success"
        );

        await loadHistory(0);
    }

    // ========================================
    // Simulation history
    // ========================================

    function row(values) {

        const tr = document.createElement("tr");

        for (const text of values) {

            const td = document.createElement("td");

            td.textContent = text;

            tr.append(td);
        }

        return tr;
    }

    function emptyHistory(text) {

        const tr = row([text]);

        tr.firstElementChild.colSpan = 7;

        tr.firstElementChild.className = "empty";

        $("history-table").replaceChildren(tr);
    }

    async function loadHistory(page) {

        if (!state.source) {
            return;
        }

        const id = state.source.experiment.id;

        const data = await api(

            `/api/experiments/${id}/simulations?page=${page}&size=10`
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

            emptyHistory("아직 저장된 평가 결과가 없습니다.");

            return;
        }

        const rows = data.items.map(item => {

            const tr = row([

                String(item.id),

                number(item.trials),

                String(item.seed),

                number(item.meanObjective),

                number(item.p95Objective),

                percent(item.cancellationProbability)
            ]);

            const button = document.createElement("button");

            button.className = "button secondary";

            button.type = "button";

            button.textContent = "상세";

            button.dataset.openSimulation = String(item.id);

            button.addEventListener("click", () =>

                run(async () => {

                    const simulation = await api(
                        `/api/simulations/${item.id}`
                    );

                    if (
                        String(simulation.experimentId)
                        !== String(state.source.experiment.id)
                    ) {

                        throw new Error(
                            "평가의 원본 실험이 일치하지 않습니다."
                        );
                    }

                    renderResult(simulation);

                }, "evaluation-message")
            );

            const td = document.createElement("td");

            td.append(button);

            tr.append(td);

            return tr;
        });

        $("history-table").replaceChildren(...rows);

        updateControls();
    }

    // ========================================
    // Histogram
    // ========================================

    function renderHistogram(trials) {

        const values = trials

            .map(t => t.objective)

            .filter(Number.isFinite);

        $("histogram").replaceChildren();

        $("histogram-data").replaceChildren();

        if (!values.length) {

            set("axis-min", "—");

            set("axis-max", "—");

            return;
        }

        const min = Math.min(...values);

        const max = Math.max(...values);

        const bins = min === max

            ? 1

            : Math.min(
                12,
                Math.ceil(Math.sqrt(values.length))
            );

        const counts = Array(bins).fill(0);

        for (const v of values) {

            const i = bins === 1

                ? 0

                : Math.min(

                    bins - 1,

                    Math.floor(
                        (v - min) / (max - min) * bins
                    )
                );

            counts[i]++;
        }

        const peak = Math.max(...counts);

        counts.forEach((count, i) => {

            const low =
                min + (max - min) * i / bins;

            const high =
                min + (max - min) * (i + 1) / bins;

            const label = min === max

                ? number(min)

                : `[${number(low)}, ${number(high)}`
                    + `${i === bins - 1 ? "]" : ")"}`;

            const bar = document.createElement("div");

            bar.className = "histogram-bar";

            bar.title = `${label}: ${count}회`;

            const text = document.createElement("span");

            text.textContent = String(count);

            const fill = document.createElement("div");

            fill.className = "histogram-fill";

            fill.style.height =
                (count / peak * 85) + "%";

            bar.append(text, fill);

            $("histogram").append(bar);

            $("histogram-data").append(
                row([label, String(count)])
            );
        });

        set("axis-min", number(min));

        set("axis-max", number(max));
    }

    // ========================================
    // Risk visualization
    // ========================================

    function renderRisk(risk) {

        const metrics = [

            ["anyCancellationProbability", "수술 취소 발생 확률"],

            ["anyDelayProbability", "수술 지연 발생 확률"],

            ["anyOvertimeProbability", "초과근무 발생 확률"],

            ["anyUnassignedEmergencyProbability", "응급 수술 미배정 확률"],

            ["cancelledSurgeryFraction", "예정 수술 중 취소 비율"],

            ["allSurgeriesCompletedProbability", "전체 수술 완료 확률", true]
        ];

        const rows = metrics.map(([key, label, good]) => {

            const v = risk[key];

            const container = document.createElement("div");

            container.className = "risk-row";

            const header = document.createElement("div");

            header.className = "risk-label";

            const name = document.createElement("span");

            name.textContent = label;

            const amount = document.createElement("strong");

            amount.textContent = percent(v);

            header.append(name, amount);

            container.append(header);

            if (
                typeof v === "number"
                && Number.isFinite(v)
            ) {

                const track = document.createElement("div");

                track.className = "risk-track";

                const fill = document.createElement("div");

                fill.className =
                    "risk-fill" + (good ? " good" : "");

                fill.style.width =
                    Math.max(0, Math.min(100, v * 100)) + "%";

                track.append(fill);

                container.append(track);
            }

            return container;
        });

        $("risk-list").replaceChildren(...rows);
    }

    // ========================================
    // Result rendering
    // ========================================

    function renderResult(simulation) {

        const r = simulation.result;

        if (
            r?.verified !== true

            || !Array.isArray(r.trials)

            || !r.summary?.objective
        ) {

            throw new Error(
                "올바르지 않은 시뮬레이션 결과입니다."
            );
        }

        state.simulation = simulation;

        const d = r.summary.objective;

        const baseline = r.planned.objective;

        const config = r.config;

        const cv = config.uncertainty;

        set(

            "result-caption",

            `평가 #${simulation.simulationId}`

            + ` · ${r.algorithm}`

            + ` · ${r.completedTrials}회`

            + ` · Seed ${config.seed}`

            + ` · CV ${cv.generalSurgeryCv}`

            + ` / ${cv.orthopedicsCv}`

            + ` / ${cv.cardiacSurgeryCv}`
        );

        set("planned", number(baseline));

        set("mean", number(d.mean));

        set("p95", number(d.p95));

        set("std", number(d.sampleStdDev));

        set(

            "mean-delta",

            "계획 대비 차이: "
                + number(d.mean - baseline)
        );

        renderHistogram(r.trials);

        renderRisk(r.risk);

        const metrics = [

            ["objective", "목적함수"],

            ["executedSurgeries", "실행 수술 (건)"],

            ["cancelledSurgeries", "취소 수술 (건)"],

            ["unassignedSurgeries", "미배정 (건)"],

            ["unassignedEmergency", "응급 미배정 (건)"],

            ["totalStartDelayMinutes", "시작 지연 (분)"],

            ["totalFinishDelayMinutes", "종료 지연 (분)"],

            ["overtimeMinutes", "초과근무 (분)"],

            ["electiveWaitingMinutes", "예약 대기 (분)"],

            ["emergencyWaitingMinutes", "응급 대기 (분)"],

            ["makespanMinutes", "Makespan (분)"],

            ["utilizationPercent", "가동률 (%)"],

            ["completionPercent", "완료율 (%)"]
        ];

        const rows = metrics.map(([key, label]) => {

            const m = r.summary[key] ?? {};

            return row([

                label,

                number(m.mean),

                number(m.sampleStdDev),

                number(m.minimum),

                number(m.p50),

                number(m.p95),

                number(m.maximum)
            ]);
        });

        $("statistics").replaceChildren(...rows);

        $("analysis").hidden = false;
    }

    // ========================================
    // JSON download
    // ========================================

    function download() {

        if (!state.simulation) {
            return;
        }

        const blob = new Blob(

            [JSON.stringify(state.simulation, null, 2)],

            { type: "application/json" }
        );

        const url = URL.createObjectURL(blob);

        const link = document.createElement("a");

        link.href = url;

        link.download =
            `simulation-${state.simulation.simulationId}.json`;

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

    $("dataset-picker").addEventListener("change", () => {

        $("dataset-id").value =
            $("dataset-picker").value;
    });

    $("experiment-picker").addEventListener("change", () => {

        $("experiment-id").value =
            $("experiment-picker").value;

        clearSource();
    });

    $("experiment-id").addEventListener(
        "input",
        clearSource
    );

    for (const id of ["budget", "scenario-count"]) {

        $(id).addEventListener(
            "input",
            updateWorkload
        );
    }

    $("training-form").addEventListener("submit", e => {

        e.preventDefault();

        run(train, "training-message");
    });

    $("source-form").addEventListener("submit", e => {

        e.preventDefault();

        run(loadSource, "source-message");
    });

    $("evaluation-form").addEventListener("submit", e => {

        e.preventDefault();

        run(evaluate, "evaluation-message");
    });

    $("refresh-history").addEventListener("click", () =>

        run(
            () => loadHistory(state.page),
            "evaluation-message"
        )
    );

    $("previous-history").addEventListener("click", () =>

        run(
            () => loadHistory(state.page - 1),
            "evaluation-message"
        )
    );

    $("next-history").addEventListener("click", () =>

        run(
            () => loadHistory(state.page + 1),
            "evaluation-message"
        )
    );

    $("download-result").addEventListener(
        "click",
        download
    );

    // ========================================
    // Initialization
    // ========================================

    updateWorkload();

    updateControls();

    run(async () => {

        await loadPickers();

        const id = new URLSearchParams(
            location.search
        ).get("jobId");

        if (id && /^[1-9]\d{0,18}$/.test(id)) {

            $("experiment-id").value = id;

            await loadSource();
        }

    }, "source-message");

})();