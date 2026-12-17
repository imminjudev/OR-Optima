"use strict";

(() => {

    const page = document.body.dataset.page;

    const pages = [

        {
            key: "dashboard",
            label: "Dashboard",
            url: "/"
        },

        {
            key: "scheduling",
            label: "Scheduling",
            url: "/scheduling.html"
        },

        {
            key: "results",
            label: "Results",
            url: "/results.html"
        },

        {
            key: "experiments",
            label: "Experiments",
            url: "/experiments.html"
        },

        {
            key: "robustness",
            label: "Robustness",
            url: "/robustness.html"
        },

        {
            key: "dynamic",
            label: "Dynamic Rescheduling",
            url: "/dynamic.html"
        },

        {
            key: "algorithms",
            label: "Algorithms",
            url: "/#algorithms"
        },

        {
            key: "system",
            label: "System Status",
            url: "/#system"
        }
    ];

    const $ = id => document.getElementById(id);

    function createElement(
        tag,
        className = "",
        text = ""
    ) {

        const element = document.createElement(tag);

        element.className = className;

        element.textContent = text;

        return element;
    }

    // Common sidebar

    function renderSidebar() {

        const sidebar = $("app-sidebar");

        const brand = createElement("a", "brand");

        brand.href = "/";

        const brandText = document.createElement("div");

        brandText.append(

            createElement("strong", "", "OR-Optima"),

            createElement(
                "small",
                "",
                "Operating Room Optimization"
            )
        );

        brand.append(

            createElement("span", "brand-icon", "OR"),

            brandText
        );

        const navigation = createElement(

            "nav",

            "navigation"
        );

        navigation.setAttribute(

            "aria-label",

            "주 메뉴"
        );

        navigation.append(

            createElement(

                "span",

                "nav-label",

                "WORKSPACE"
            )
        );

        for (const item of pages) {

            const link = createElement(

                "a",

                "",

                item.label
            );

            link.href = item.url;

            link.dataset.page = item.key;

            navigation.append(link);
        }

        const footer = createElement(

            "div",

            "sidebar-footer"
        );

        footer.append(

            createElement(

                "span",

                "",

                "Research Edition"
            )
        );

        if (page === "dashboard") {

            const version = createElement(

                "small",

                "",

                "—"
            );

            version.id = "app-version";

            footer.append(version);
        }

        sidebar.replaceChildren(

            brand,

            navigation,

            footer
        );

        updateActiveMenu();
    }

    // Active page

    function updateActiveMenu() {

        let activePage = page;

        if (page === "dashboard") {

            const hash = window.location.hash;

            if (hash === "#algorithms") {

                activePage = "algorithms";

            } else if (hash === "#system") {

                activePage = "system";
            }
        }

        document.querySelectorAll(".navigation a")

            .forEach(link => {

                const active =
                    link.dataset.page === activePage;

                link.classList.toggle(

                    "active",

                    active
                );

                if (active) {

                    link.setAttribute(

                        "aria-current",

                        activePage === "algorithms"

                            || activePage === "system"

                            ? "location"

                            : "page"
                    );

                } else {

                    link.removeAttribute(
                        "aria-current"
                    );
                }
            });
    }

    // Common topbar

    function renderTopbar() {

        const topbar = $("app-topbar");

        const breadcrumb = createElement(

            "div",

            "breadcrumb"
        );

        const current = pages.find(

            item => item.key === page
        );

        breadcrumb.append(

            document.createTextNode("OR-Optima"),

            createElement("span", "", "/"),

            document.createTextNode(
                current?.label ?? "Workspace"
            )
        );

        topbar.replaceChildren(breadcrumb);

        if (page === "dashboard") {

            const status = createElement(

                "span",

                "badge neutral",

                "연결 확인 중"
            );

            status.id = "server-status";

            topbar.append(status);
        }
    }

    // Common footer

    function renderFooter() {

        $("app-footer").textContent =
            "OR-Optima · Synthetic Data Research System";
    }

    // Scheduling result navigation

    function initializeResultLink() {

        const link = $("view-job-result");

        const jobStatus = $("job-status");

        const jobId = $("job-id");

        if (!link || !jobStatus || !jobId) {

            return;
        }

        function updateLink() {

            const id = new URLSearchParams(

                window.location.search

            ).get("jobId");

            const status =
                jobStatus.textContent.trim();

            const finished =

                status === "COMPLETED"

                || status === "FAILED";

            const validId =
                id && /^[1-9]\d*$/.test(id);

            if (finished && validId) {

                link.href =
                    `/results.html?jobId=${encodeURIComponent(id)}`;

                link.hidden = false;

            } else {

                link.hidden = true;
            }
        }

        const observer = new MutationObserver(
            updateLink
        );

        const options = {

            childList: true,

            subtree: true,

            characterData: true
        };

        observer.observe(jobStatus, options);

        observer.observe(jobId, options);

        updateLink();
    }

    // Initialization

    renderSidebar();

    renderTopbar();

    renderFooter();

    initializeResultLink();

    window.addEventListener(

        "hashchange",

        updateActiveMenu
    );

    window.addEventListener(

        "pageshow",

        updateActiveMenu
    );

})();