(() => {
    const api = window.BookTimerApi;
    const ui = window.BookTimerComponents;
    const theme = window.BookTimerTheme;
    const escape = (value) => String(value ?? "").replace(/[&<>"']/g, (char) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[char]));
    const interval = 15000;

    function refreshLoop(update) {
        let timer;
        let running = false;
        let active = false;
        let failures = 0;
        let retryAt = 0;
        let lastRun = 0;
        let pending = false;

        function schedule(delay) {
            clearTimeout(timer);
            if (!active || running || document.hidden) return;
            timer = setTimeout(run, Math.max(delay, retryAt - Date.now()));
        }

        async function run() {
            if (!active || document.hidden || running) return;
            pending = false;
            running = true;
            lastRun = Date.now();
            try {
                await update();
                failures = 0;
                retryAt = 0;
            } catch (error) {
                if (!error.status || error.status >= 500 || error.status === 429) {
                    failures = Math.min(3, failures + 1);
                    retryAt = Date.now() + interval * 2 ** failures;
                }
            } finally {
                running = false;
                schedule(pending ? 200 : interval);
            }
        }

        function wake(force = false) {
            if (!active || document.hidden || (!force && Date.now() - lastRun < 1000)) return;
            pending = true;
            schedule(200);
        }

        document.addEventListener("visibilitychange", () => {
            if (document.hidden) clearTimeout(timer);
            else wake(true);
        });
        window.addEventListener("focus", () => wake());
        window.addEventListener("booktimer:mutation", () => wake(true));
        return {
            start() { active = true; schedule(0); },
            stop() { active = false; pending = false; clearTimeout(timer); },
        };
    }

    function accountSettings(account, saved) {
        document.body.insertAdjacentHTML("beforeend", `<dialog class="dialog account-settings-dialog" id="account-settings-dialog" aria-labelledby="account-settings-title">
            <div class="dialog-heading"><h2 id="account-settings-title">Account settings</h2><button type="button" class="button button-icon" data-dialog-close aria-label="Close account settings" autofocus>×</button></div>
            <div class="account-settings-body"></div></dialog>`);
        const dialog = document.getElementById("account-settings-dialog");
        const body = dialog.querySelector(".account-settings-body");
        const editable = { fullName: ["Full name", 120], course: ["Course or program", 120], yearLevel: ["Year level", 32], section: ["Section", 64] };
        let generation = 0;

        const field = (name, label, attrs) => `<div class="field"><label for="settings-${name}">${label}</label><input id="settings-${name}" name="${name}" ${attrs}></div>`;
        const form = (kind, title, content, button) => `<form class="account-form" data-settings="${kind}"><h3>${title}</h3>${content}<p class="field-error" role="status" hidden></p><button class="button button-primary" type="submit">${button}</button></form>`;

        async function open() {
            const version = ++generation;
            const person = account();
            const student = person.role === "student";
            const keys = student ? Object.keys(editable) : ["fullName"];
            body.innerHTML = form("profile", "Profile", keys.map((key) => field(key, editable[key][0], `required data-text-limit="${editable[key][1]}" value="${escape(person[key])}"`)).join("") +
                field("email", "Email address", `readonly value="${escape(person.email)}"`) +
                (student ? field("studentId", "Student ID", `readonly value="${escape(person.studentId)}"`) : ""), "Save profile") +
                form("password", "Change password", '<p class="muted">Use 15 to 256 characters. A successful change signs you out on all devices.</p>' +
                    field("currentPassword", "Current password", 'required type="password" autocomplete="current-password"') +
                    field("newPassword", "New password", 'required type="password" autocomplete="new-password"') +
                    field("confirmPassword", "Confirm new password", 'required type="password" autocomplete="new-password"'), "Change password") +
                '<section class="account-notice-preferences" aria-label="Notification preferences"><p role="status">Loading notification preferences…</p></section>';
            const prefs = body.querySelector(".account-notice-preferences");
            try {
                const data = await api.request("/api/profile/notification-preferences");
                if (version !== generation || !dialog.open) return;
                const key = student ? "restockAlerts" : "inventoryAlerts";
                const label = student ? "Restock alerts for my study plans" : "Low-stock and out-of-stock alerts";
                prefs.innerHTML = form("preferences", "Notification preferences", `<label class="checkbox"><input type="checkbox" name="${key}" ${data[key] ? "checked" : ""}>${label}</label><p class="muted">Essential order, pickup, and security notices stay on.</p>`, "Save preferences");
            } catch (error) {
                if (version === generation && dialog.open) prefs.textContent = `${error.message} Close and reopen settings to retry.`;
            }
        }

        document.addEventListener("click", (event) => {
            if (event.target.closest('[data-dialog-open="account-settings-dialog"]') && account() && dialog.open) open();
        });

        dialog.addEventListener("submit", async (event) => {
            event.preventDefault();
            event.stopPropagation();
            const form = event.target;
            if (dialog.querySelector('[aria-busy="true"]')) return;
            const kind = form.dataset.settings;
            const feedback = form.querySelector("[role=status]");
            const controls = [...form.querySelectorAll("input, button")];
            const values = Object.fromEntries(new FormData(form));
            form.setAttribute("aria-busy", "true");
            controls.forEach((control) => { control.disabled = true; });
            feedback.hidden = false;
            feedback.className = "muted";
            ui.announce(feedback, "Saving…");
            try {
                if (kind === "profile") {
                    const patch = Object.fromEntries(Object.keys(editable).filter((key) => key in values).map((key) => [key, ui.trimText(values[key])]));
                    const result = await api.request("/api/profile", { method: "PATCH", body: patch });
                    saved(result.account);
                } else if (kind === "password") {
                    const { currentPassword, newPassword, confirmPassword } = values;
                    if (newPassword !== confirmPassword) throw new Error("Enter the same new password in both fields.");
                    const size = Array.from(newPassword).length;
                    if (size < 15 || size > 256 || ui.invalidText(newPassword)) throw new Error("Use 15 to 256 characters without control characters.");
                    await api.changePassword({ currentPassword, newPassword });
                } else {
                    const checkbox = form.querySelector('[type="checkbox"]');
                    await api.request("/api/profile/notification-preferences", { method: "PATCH", body: { [checkbox.name]: checkbox.checked } });
                }
                if (form.isConnected) ui.announce(feedback, kind === "preferences" ? "Notification preferences saved." : "Profile saved.");
            } catch (error) {
                if (form.isConnected) {
                    feedback.className = "field-error";
                    ui.announce(feedback, error.message);
                }
            } finally {
                if (kind === "password") form.querySelectorAll('[type="password"]').forEach((input) => { input.value = ""; });
                form.removeAttribute("aria-busy");
                controls.forEach((control) => { control.disabled = false; });
            }
        });

        function clear() { ++generation; body.replaceChildren(); }
        dialog.addEventListener("close", clear);
        return () => { clear(); if (dialog.open) dialog.close(); };
    }

    function notifications(openResource) {
        const bell = document.getElementById("notification-trigger");
        const dot = document.getElementById("unread-dot");
        const panel = document.getElementById("notifications");
        const content = document.getElementById("notification-content");
        const stamp = new Intl.DateTimeFormat("en-PH", { dateStyle: "medium", timeStyle: "short", timeZone: "Asia/Manila" });
        let enabled = false;
        let page = 1;
        let version = 0;
        let queue = Promise.resolve();
        const button = (label, action, id = 0) => `<button class="button button-outline" type="button" data-notice="${action}" data-id="${id}">${label}</button>`;

        function serial(work) {
            const result = queue.then(work);
            queue = result.catch(() => {});
            return result;
        }

        function render(result) {
            const { data, pagination, unreadCount } = result;
            if (!data.length) return '<p class="muted">You’re all caught up. Order, pickup, and account updates will appear here.</p>';
            const rows = data.map((notice) => {
                const { id, orderId, bookId, read } = notice;
                const current = notice.createdAt ? stamp.format(new Date(notice.createdAt)) : "";
                return `<li><strong>${escape(notice.title)}</strong>${read ? "" : '<span class="badge badge-confirmed">Unread</span>'}
                    <p>${escape(notice.message)}</p><small class="muted">${escape(current)} (Manila)</small>
                    <div class="button-row">${orderId ? button("View order", "order", orderId) : bookId ? button("View book", "book", bookId) : ""}${read ? "" : button("Mark as read", "read", id)}</div></li>`;
            }).join("");
            const pages = Math.ceil(pagination.total / pagination.pageSize);
            return `${unreadCount ? button("Mark all as read", "all") : '<p class="muted">All notifications are read.</p>'}<ul class="plain-list notification-list">${rows}</ul>
                ${pages > 1 ? `<nav class="button-row notice-pages" aria-label="Notification pages">${page > 1 ? button("Previous", "page", page - 1) : ""}<span class="muted">Page ${page} of ${pages}</span>${page < pages ? button("Next", "page", page + 1) : ""}</nav>` : ""}`;
        }

        async function read(ticket, manual) {
            if (!enabled || ticket !== version) return;
            const expanded = !panel.hidden;
            try {
                const result = expanded ? await api.request(`/api/notifications?page=${page}&pageSize=10`, { envelope: true }) : await api.request("/api/notifications/unread-count");
                if (!enabled || ticket !== version) return;
                const count = result.unreadCount;
                dot.hidden = count === 0;
                dot.textContent = count > 99 ? "99+" : count;
                bell.setAttribute("aria-label", count ? `Notifications, ${count} unread` : "Notifications");
                if (!expanded || panel.hidden || (!manual && content.contains(document.activeElement))) return;
                content.innerHTML = render(result);
            } catch (error) {
                if (enabled && ticket === version && !panel.hidden && (manual || !content.contains(document.activeElement))) {
                    content.innerHTML = `<p class="field-error" role="status">${escape(error.message)}</p>${button("Retry", "retry")}`;
                }
                throw error;
            }
        }

        bell.addEventListener("click", () => {
            if (panel.hidden || !enabled) return;
            if (!content.textContent.trim()) content.innerHTML = '<p role="status">Loading notifications…</p>';
            const ticket = ++version;
            serial(() => read(ticket, true)).catch(() => {});
        });

        content.addEventListener("click", (event) => {
            const trigger = event.target.closest("[data-notice]");
            if (!trigger || trigger.disabled || !enabled) return;
            const action = trigger.dataset.notice;
            const id = Number(trigger.dataset.id);
            if (action === "order" || action === "book") {
                bell.click();
                openResource(action, id, bell);
                return;
            }
            const ticket = ++version;
            const buttons = [...content.querySelectorAll("button")];
            buttons.forEach((control) => { control.disabled = true; });
            serial(async () => {
                if (!enabled) return;
                if (action === "page") page = id;
                if (action === "read" || action === "all") {
                    await api.request(action === "all" ? "/api/notifications/read-all" : `/api/notifications/${id}/read`, { method: "POST" });
                }
                await read(ticket, true);
                if (enabled && ticket === version && !panel.hidden && document.activeElement === document.body) {
                    const next = content.querySelector('.notice-pages button');
                    (action === "page" && next ? next : content.querySelector("button") || bell).focus();
                }
            }).catch((error) => {
                if (!enabled || ticket !== version) return;
                let feedback = content.querySelector(".notice-error");
                if (!feedback) {
                    feedback = document.createElement("p");
                    feedback.className = "field-error notice-error";
                    feedback.setAttribute("role", "status");
                    content.prepend(feedback);
                }
                ui.announce(feedback, error.message);
            }).finally(() => buttons.forEach((control) => { control.disabled = false; }));
        });

        return {
            start() { enabled = true; },
            stop() {
                enabled = false;
                ++version;
                page = 1;
                if (!panel.hidden) bell.click();
                content.replaceChildren();
                dot.hidden = true;
                bell.setAttribute("aria-label", "Notifications");
            },
            update() { return serial(() => read(version, false)); },
        };
    }

    function connect({ account, saved, appearance, openResource, refresh, clear }) {
        const clearSettings = accountSettings(account, saved);
        const notices = notifications(openResource);
        const loop = refreshLoop(async () => {
            await notices.update();
            if (!document.hidden) await refresh();
        });
        let active = false;
        appearance.addEventListener("change", async (event) => {
            const value = event.target.value;
            appearance.parentElement.querySelector(".appearance-error")?.remove();
            appearance.disabled = true;
            try {
                const result = await api.request("/api/profile/appearance", { method: "PATCH", body: { appearance: value } });
                if (active) { account().appearance = result.appearance; theme.useAccount(result.appearance); }
            } catch (error) {
                if (active) {
                    theme.useAccount(account().appearance);
                    let feedback = appearance.parentElement.querySelector(".appearance-error");
                    if (!feedback) {
                        feedback = document.createElement("p");
                        feedback.className = "field-error appearance-error";
                        feedback.setAttribute("role", "status");
                        appearance.after(feedback);
                    }
                    ui.announce(feedback, error.message);
                }
            } finally { appearance.disabled = false; }
        });
        function stop() {
            active = false;
            loop.stop();
            notices.stop();
            clearSettings();
            theme.clearAccount();
        }
        window.addEventListener("pagehide", stop);
        window.addEventListener("booktimer:session-ended", (event) => { stop(); clear(event.detail); });
        return { start() { active = true; theme.useAccount(account().appearance); notices.start(); loop.start(); } };
    }

    window.BookTimerPortal = { connect };
})();
