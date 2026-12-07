// Load before the stylesheets so the saved appearance applies on first paint.
(() => {
    const key = "booktimer.appearance";
    const system = window.matchMedia("(prefers-color-scheme: dark)");
    const icons = { light: "☀", dark: "☾", system: "◐" };
    const choices = Object.keys(icons);
    let preference = "light";
    let accountMode = false;
    let anonymousPreference = preference;
    let controls = [];

    try {
        const saved = localStorage.getItem(key);
        if (choices.includes(saved)) preference = saved;
    } catch {
        // Browsers can block storage for local files. The current page still works.
    }
    anonymousPreference = preference;

    function apply() {
        document.documentElement.dataset.theme = preference === "system"
            ? (system.matches ? "dark" : "light")
            : preference;
    }

    function updateControls() {
        const label = preference[0].toUpperCase() + preference.slice(1);
        controls.forEach((control) => {
            const trigger = control.querySelector("[data-disclosure-trigger]");
            const themeLabel = control.querySelector("[data-theme-label]");
            const icon = control.querySelector("[data-theme-icon]");
            if (themeLabel) themeLabel.textContent = label;
            if (icon) icon.textContent = icons[preference];
            if (trigger) trigger.setAttribute("aria-label", `Appearance: ${label}`);
            control.querySelectorAll('input[type="radio"]').forEach((option) => {
                option.checked = option.value === preference;
            });
        });
    }

    window.BookTimerTheme = {
        get preference() { return preference; },
        useAccount(value) {
            accountMode = true;
            this.set(value);
        },
        clearAccount() {
            accountMode = false;
            preference = anonymousPreference;
            apply();
            updateControls();
        },
        set(value) {
            if (!choices.includes(value)) return;
            preference = value;
            try {
                if (!accountMode) {
                    anonymousPreference = value;
                    localStorage.setItem(key, value);
                }
            } catch {
                // Keep the in-memory preference for this page.
            }
            apply();
            updateControls();
        },
    };

    system.addEventListener("change", apply);
    document.addEventListener("DOMContentLoaded", () => {
        controls = document.querySelectorAll("[data-theme-control]");
        controls.forEach((control) => {
            control.querySelectorAll('input[type="radio"]').forEach((option) => {
                option.addEventListener("change", () => window.BookTimerTheme.set(option.value));
            });
        });
        updateControls();
    }, { once: true });
    apply();
})();
