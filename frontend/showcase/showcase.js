(() => {
    const ui = window.BookTimerComponents;
    const byId = (id) => document.getElementById(id);
    const announcement = byId("announcement");
    const toast = byId("toast");

    function notify(message, opener) {
        ui.showToast(toast, message, opener);
        ui.announce(announcement, message);
    }

    byId("profile-appearance").addEventListener("click", () => {
        ui.showDisclosure(document.querySelector("[data-theme-control]"));
    });

    const drawer = byId("mobile-navigation");
    const navLinks = document.querySelectorAll(".section-nav a");

    function updateCurrentSection() {
        const current = location.hash || "#overview";
        navLinks.forEach((link) => {
            if (link.hash === current) link.setAttribute("aria-current", "location");
            else link.removeAttribute("aria-current");
        });
    }

    drawer.addEventListener("click", (event) => {
        const link = event.target.closest("[data-drawer-links] a");
        if (link) drawer.close();
    });
    const desktop = window.matchMedia("(min-width: 64rem)");
    desktop.addEventListener("change", (event) => {
        if (event.matches && drawer.open) {
            drawer.close();
            const nav = document.querySelector(".sidebar .section-nav");
            (nav.querySelector("[aria-current]") || nav.querySelector("a")).focus();
        }
    });
    window.addEventListener("hashchange", updateCurrentSection);
    updateCurrentSection();

    const preview = byId("preview-dialog");
    const previewTitle = byId("preview-title");
    const previewDescription = byId("preview-description");
    const initialPreview = { title: previewTitle.textContent, description: previewDescription.textContent };
    const orders = {
        "BT-001": "The Study Companion · ₱350.00 · Ready for pickup",
        "BT-002": "Notes on Modern Literature · ₱240.00 · Pending",
    };

    function setPreview(title, description) {
        previewTitle.textContent = title;
        previewDescription.textContent = description;
    }

    document.querySelector('[data-dialog-open="preview-dialog"]').addEventListener("click", () => {
        setPreview(initialPreview.title, initialPreview.description);
    });
    document.querySelectorAll("[data-order-preview]").forEach((button) => {
        button.addEventListener("click", () => {
            const reference = button.dataset.orderPreview;
            setPreview(`Sample order ${reference}`, orders[reference]);
            ui.showDialog(preview, button);
        });
    });

    const bookmark = byId("bookmark");
    const archiveTrigger = byId("archive-trigger");
    const archiveDialog = byId("archive-dialog");
    const archiveConfirm = byId("confirm-archive");
    let archived = false;

    bookmark.addEventListener("click", () => {
        const next = bookmark.getAttribute("aria-pressed") !== "true";
        bookmark.setAttribute("aria-pressed", String(next));
        notify(next ? "Sample bookmarked." : "Bookmark removed.", bookmark);
    });

    archiveConfirm.addEventListener("click", () => {
        archived = !archived;
        const badge = byId("sample-card-status");
        badge.textContent = archived ? "Archived" : "Active";
        badge.classList.toggle("badge-neutral", archived);
        badge.classList.toggle("badge-ready", !archived);
        byId("sample-card-note").textContent = archived
            ? "This sample is archived. Restore it to make it active again."
            : "Try bookmarking or archiving this card.";

        const nextAction = archived ? "Restore sample" : "Archive sample";
        archiveTrigger.textContent = nextAction;
        archiveConfirm.textContent = nextAction;
        byId("archive-title").textContent = archived ? "Restore this sample?" : "Archive this sample?";
        byId("archive-description").textContent = archived
            ? "This sets the sample card back to Active."
            : "This changes the label on the sample card. You can restore it from the showcase.";

        archiveDialog.close();
        notify(archived ? "Sample archived." : "Sample restored.", archiveTrigger);
    });

    byId("show-toast").addEventListener("click", (event) => {
        notify("This is a sample notification.", event.currentTarget);
    });

    const form = byId("example-form");
    const titleField = byId("sample-title");
    const passwordField = byId("sample-password");
    const fields = [
        { input: titleField, message: byId("title-error"), invalid: () => !titleField.value.trim() },
        {
            input: passwordField,
            message: byId("password-error"),
            invalid: () => passwordField.value.length > 0 && passwordField.value.length < 8,
        },
    ];

    fields.forEach(({ input, message, invalid }) => {
        input.addEventListener("input", () => {
            if (input.hasAttribute("aria-invalid")) ui.setFieldError(input, message, invalid());
        });
    });
    form.addEventListener("submit", (event) => {
        event.preventDefault();
        const invalid = fields.filter((field) => {
            const hasError = field.invalid();
            ui.setFieldError(field.input, field.message, hasError);
            return hasError;
        });
        if (invalid.length) {
            ui.announce(announcement, "Review the highlighted fields.");
            invalid[0].input.focus();
            return;
        }
        notify("The example passes validation.", event.submitter);
    });
    byId("include-note").addEventListener("change", (event) => {
        byId("note-field").hidden = !event.currentTarget.checked;
    });

    const loadingExample = byId("loading-demo");
    const retry = byId("retry");

    function loadSample() {
        if (loadingExample.getAttribute("aria-busy") === "true") return;
        loadingExample.setAttribute("aria-busy", "true");
        retry.setAttribute("aria-disabled", "true");
        retry.textContent = "Loading…";
        byId("retry-state").hidden = true;
        byId("loaded-state").hidden = true;
        byId("loading-state").hidden = false;
        ui.announce(announcement, "Loading preview.");

        setTimeout(() => {
            byId("loading-state").hidden = true;
            byId("loaded-state").hidden = false;
            loadingExample.setAttribute("aria-busy", "false");
            retry.removeAttribute("aria-disabled");
            retry.textContent = "Replay loading";
            ui.announce(announcement, "Preview loaded.");
        }, 1200);
    }

    retry.addEventListener("click", loadSample);
    byId("load-preview").addEventListener("click", () => {
        retry.focus();
        loadSample();
    });
})();
