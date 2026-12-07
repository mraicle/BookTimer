(() => {
    const api = window.BookTimerApi;
    const v = window.ManagementViews;
    const panels = window.ManagementPanels;
    const ui = window.BookTimerComponents;
    const get = (id) => document.getElementById(id);
    const page = get("management-view");
    const dialog = get("management-dialog");
    const body = get("management-dialog-body");
    const drawer = get("management-navigation");
    const titles = { overview: "Management overview", inventory: "Inventory", orders: "Orders", pickups: "Pickups", students: "Students", reports: "Reports", settings: "Profile settings", staff: "Staff & Access Management" };
    const filterKeys = { inventory: ["query", "state", "course"], orders: ["query", "status", "from", "to"], students: ["query", "course", "yearLevel"], reports: ["from", "to"] };
    const filters = {};
    const pageNumbers = {};
    const pageSize = 20;
    const bookFields = ["title", "author", "isbn", "publisher", "edition", "subject", "course", "yearLevel", "description"];
    let account;
    let current;
    let filterTimer;
    let viewRequest = 0;
    let dialogRequest = 0;
    let readingView = false;
    let writing = false;
    let editingBook;
    let coverPreview;
    let personnel = [];

    function announce(message, toast = true) {
        ui.announce(get("announcement"), message);
        if (toast) ui.showToast(get("management-toast"), message, document.activeElement);
    }

    function url(path, query) {
        const values = Object.entries(query).filter(([, value]) => value !== "" && value !== undefined);
        return `${path}?${new URLSearchParams(values)}`;
    }

    function list(path, query = {}, number = 1) {
        return api.request(url(path, { page: number, pageSize, ...query }), { envelope: true });
    }

    async function allPages(path, query) {
        const rows = new Map();
        for (let number = 1; ; number++) {
            const result = await list(path, { ...query, pageSize: 100 }, number);
            result.data.forEach((row) => rows.set(row.id, row));
            if (!result.data.length || number * result.pagination.pageSize >= result.pagination.total) return [...rows.values()];
        }
    }

    function rememberPage(key, number) { pageNumbers[key] = number; }

    async function paged(key, request) {
        const number = pageNumbers[key] || 1;
        const result = await request(number);
        const last = Math.max(1, Math.ceil(result.pagination.total / result.pagination.pageSize));
        if (number <= last) return result;
        if (pageNumbers[key] === number) rememberPage(key, last);
        return request(last);
    }

    const readBook = (id) => api.request(`/api/books/${id}`);
    const readOrder = (id) => api.request(`/api/orders/${id}`);

    const sections = {
        async overview() {
            const [dashboard, pending, ready, catalog, upcoming] = await Promise.all([
                api.request("/api/provider/dashboard"), list("/api/provider/orders", { status: "PENDING", pageSize: 3 }),
                list("/api/provider/orders", { status: "READY_FOR_PICKUP", pageSize: 1 }),
                list("/api/books", { archived: "all", pageSize: 1 }), list("/api/provider/pickups", { pageSize: 3 }),
            ]);
            return panels.overview({ dashboard, pending, ready, catalog, upcoming });
        },
        async inventory(query) {
            const archived = { all: "all", archived: "archived" }[query.state || "all"] || "active";
            const availability = { low: "low-stock", out: "out-of-stock" }[query.state];
            const result = await paged("inventory", (number) => list("/api/books", { q: query.query, archived, availability, course: query.course }, number));
            return panels.records("inventory", result, query);
        },
        async orders(query) {
            const result = await paged("orders", (number) => list("/api/provider/orders", { q: query.query, status: query.status, from: query.from, to: query.to }, number));
            return panels.records("orders", result, query);
        },
        async students(query) {
            const result = await paged("students", (number) => list("/api/provider/students", { q: query.query, course: query.course, yearLevel: query.yearLevel }, number));
            return panels.records("students", result, query);
        },
        async pickups() {
            const [upcoming, overdue, active, ...terminal] = await Promise.all([
                paged("Upcoming pickups", (number) => list("/api/provider/pickups", { status: "upcoming" }, number)),
                paged("Overdue pickups", (number) => list("/api/provider/pickups", { status: "overdue" }, number)),
                allPages("/api/provider/orders", { status: "ACTIVE" }),
                ...["COMPLETED", "CANCELLED", "REJECTED"].map((status) => list("/api/provider/orders", { status })),
            ]);
            const closed = terminal.flatMap((result) => result.data).filter((order) => order.pickup)
                .sort((a, b) => b.updatedAt.localeCompare(a.updatedAt)).slice(0, 10);
            const needs = active.filter((order) => v.reservedStatus(order.status) && !order.pickup);
            return panels.pickups({ upcoming, overdue, needs, closed });
        },
        async reports(query) {
            const result = await paged("reports", async (number) => {
                const report = await api.request(url("/api/provider/reports", { ...query, page: number, pageSize }));
                return { report, pagination: report.popularPagination };
            });
            return panels.reportResults(result.report);
        },
        async staff() {
            const [people, invitations, audit] = await Promise.all([
                allPages("/api/owner/staff", {}),
                paged("Invitations", (number) => list("/api/owner/staff/invitations", {}, number)),
                paged("Access history", (number) => list("/api/owner/staff/audit", {}, number)),
            ]);
            personnel = people;
            return panels.staff({ people, invitations, audit });
        },
    };

    function focusHeading() { page.querySelector("h1")?.focus({ preventScroll: true }); }

    async function refresh(foreground = true, focus = false) {
        const section = current;
        const load = sections[section];
        if (!load || (section === "staff" && account.role !== "owner")) return;
        const generation = ++viewRequest;
        const target = get("filter-results") || page;
        const activeElement = document.activeElement;
        const hadFocus = focus || target.contains(activeElement);
        if (foreground) {
            target.innerHTML = (target === page ? v.heading(titles[section], "") : "") + panels.loading("Loading " + titles[section].toLowerCase());
            if (focus) focusHeading();
        }
        target.setAttribute("aria-busy", "true");
        readingView = true;
        try {
            const markup = await load({ ...filters[section] });
            if (generation !== viewRequest || (!foreground && (document.querySelector("dialog[open]") ||
                target.contains(document.activeElement.closest("button,a,input,select,textarea"))))) return;
            const headingFocused = document.activeElement === page.querySelector("h1");
            target.innerHTML = markup;
            if (!foreground && headingFocused && target === page) focusHeading();
        } catch (error) {
            if (generation !== viewRequest) return;
            if (!foreground) throw error;
            target.innerHTML = (target === page ? v.heading(titles[section], "") : "") + v.empty("This view couldn’t load", error.message, v.button("Retry", "refresh"));
        } finally {
            if (generation === viewRequest) {
                target.setAttribute("aria-busy", "false");
                readingView = false;
                if (foreground && hadFocus && !dialog.open && (document.activeElement === document.body || target.contains(document.activeElement))) {
                    if (target === page) focusHeading();
                    else {
                        target.tabIndex = -1;
                        target.focus({ preventScroll: true });
                    }
                }
            }
        }
    }

    function render(focus = false) {
        clearTimeout(filterTimer);
        ++viewRequest;
        readingView = false;
        const route = location.hash.slice(1);
        current = Object.hasOwn(titles, route) ? route : "overview";
        document.title = `${titles[current]} · BookTimer`;
        get("current-view").textContent = current === "overview" ? "Overview" : titles[current];
        for (const link of document.querySelectorAll(".section-nav a")) {
            if (link.hash === `#${current}`) link.setAttribute("aria-current", "page");
            else link.removeAttribute("aria-current");
        }
        const shell = { inventory: v.inventory, orders: v.orders, students: v.students, reports: panels.reports }[current];
        if (current === "settings") page.innerHTML = panels.settings(account);
        else if (current === "staff" && account.role !== "owner") {
            page.innerHTML = v.heading("Profile settings", "Staff access is available to Owners.", v.link("Back to profile settings", "settings"));
        } else if (shell) {
            page.innerHTML = shell();
            for (const key of filterKeys[current]) {
                const value = filters[current]?.[key];
                if (value !== undefined) get(`${current}-${key}`).value = value;
            }
        } else page.innerHTML = "";
        if (focus) { scrollTo(0, 0); focusHeading(); }
        return refresh(true, focus && !shell);
    }

    function go(route) {
        if (location.hash === `#${route}`) render(true);
        else location.hash = route;
    }

    function open(title, contents, opener) {
        releaseCoverPreview();
        get("management-dialog-title").textContent = title;
        body.innerHTML = contents;
        dialog.scrollTop = 0;
        if (dialog.open) dialog.querySelector("[data-dialog-close]").focus();
        else ui.showDialog(dialog, opener);
    }

    async function loadDialog(title, trigger, read, display) {
        const generation = ++dialogRequest;
        open(title, panels.loading("Loading details"), trigger);
        try {
            const result = await read();
            if (generation === dialogRequest && dialog.open) display(result);
        } catch (error) {
            if (generation === dialogRequest && dialog.open) body.innerHTML = v.empty("Details couldn’t load", error.message);
        }
    }

    const showBook = (book) => open(book.title, v.bookDetails(book));
    const showOrder = (order) => open(`Order ${order.orderRef}`, v.orderDetails(order));

    function studentDetails(id, number, trigger) {
        return loadDialog("Student details", trigger, () => Promise.all([
            api.request(`/api/provider/students/${id}`), list(`/api/provider/students/${id}/orders`, {}, number),
        ]), ([student, history]) => open(student.fullName, panels.studentDetails(student, history)));
    }

    const actions = {
        refresh: () => refresh(),
        "pending-orders"() { filters.orders = { status: "PENDING" }; rememberPage("orders", 1); go("orders"); },
        "clear-filters"() { filters[current] = {}; rememberPage(current, 1); return render(true); },
        page(number) { rememberPage(current, number); return refresh(); },
        "group-page"(number, trigger) { rememberPage(trigger.dataset.section, number); return refresh(); },
        "student-page"(number, trigger) { return studentDetails(Number(trigger.dataset.section), number, trigger); },
        book(id, trigger) { return loadDialog("Book details", trigger, () => readBook(id), showBook); },
        "add-book"(_id, trigger) { editingBook = null; open("Add book", v.bookForm(), trigger); },
        "edit-book"(id, trigger) {
            return loadDialog("Edit book", trigger, () => readBook(id), (book) => {
                editingBook = book;
                open("Edit book", v.bookForm(book));
            });
        },
        stock(id, trigger) { return loadDialog("Adjust stock", trigger, () => readBook(id), (book) => open("Adjust stock", v.stockForm(book))); },
        restock(id, trigger) { return loadDialog("Restock estimate", trigger, () => readBook(id), (book) => open("Restock estimate", v.restockForm(book))); },
        archive(id, trigger) {
            return loadDialog("Book availability", trigger, () => readBook(id), (book) => open(book.archived ? "Restore this title?" : "Archive this title?", v.archiveForm(book)));
        },
        order(id, trigger) { return loadDialog("Order details", trigger, () => readOrder(id), showOrder); },
        transition(id, trigger) {
            const target = trigger.dataset.target;
            return loadDialog("Order status", trigger, () => readOrder(id), (order) => {
                if (!v.moves[order.status]?.includes(target)) {
                    showOrder(order);
                    announce("This order has changed. Review its current status.", false);
                    body.insertAdjacentHTML("afterbegin", '<p class="inline-message" role="status">This order has changed. Review its current status.</p>');
                    return;
                }
                open(v.transitionLabels[target], v.transitionForm(order, target));
            });
        },
        schedule(id, trigger) {
            return loadDialog("Pickup schedule", trigger, () => readOrder(id), (order) => {
                if (v.reservedStatus(order.status)) open("Pickup schedule", v.scheduleForm(order));
                else showOrder(order);
            });
        },
        student(id, trigger) { return studentDetails(id, 1, trigger); },
        invite(_id, trigger) { if (account.role === "owner") open("Invite staff", panels.inviteForm(), trigger); },
        "revoke-invite"(id, trigger) { if (account.role === "owner") open("Revoke invitation", panels.revokeInviteForm(id), trigger); },
        "change-access"(id, trigger) {
            if (account.role !== "owner") return;
            const person = personnel.find((item) => item.id === id);
            const target = trigger.dataset.target;
            if (person && panels.accessLabels[target]) open(panels.accessLabels[target], panels.accessForm(person, target), trigger);
        },
        async "sign-out"() { await api.signOut(); hideAccount(); },
    };

    function priceCentavos(text) {
        if (!/^\d{1,7}(?:\.\d{1,2})?$/.test(text)) throw new Error("Enter a peso amount with up to two decimal places.");
        const [whole, cents = ""] = text.split(".");
        const amount = Number(whole) * 100 + Number(cents.padEnd(2, "0"));
        if (amount > 100000000) throw new Error("Enter a price of PHP 1,000,000 or less.");
        return amount;
    }

    function pickupTimestamp(date, time) {
        // The API defines all Manila scheduling inputs as UTC+08:00.
        const instant = new Date(`${date}T${time}:00+08:00`);
        if (!Number.isFinite(instant.getTime())) throw new Error("Enter a valid Manila date and time.");
        return instant.toISOString().replace(".000Z", "Z");
    }

    function bookChanges(values, id) {
        const fields = Object.fromEntries(bookFields.map((key) => [key, values[key]]));
        fields.priceCentavos = priceCentavos(values.price);
        if (!id) return { ...fields, stockOnHand: Number(values.stockOnHand), restockDate: values.restockDate || null };
        return Object.fromEntries(Object.entries(fields).filter(([key, value]) => value !== (editingBook[key] ?? "")));
    }

    function releaseCoverPreview() {
        if (coverPreview) URL.revokeObjectURL(coverPreview);
        coverPreview = undefined;
    }

    async function previewCover(input) {
        releaseCoverPreview();
        const file = input.files[0];
        const form = input.form;
        const feedback = get("cover-feedback");
        const preview = get("cover-preview");
        const remove = form.elements.removeCover;
        preview.innerHTML = v.cover(editingBook || {});
        if (remove) {
            if (file) remove.checked = false;
            remove.disabled = Boolean(file);
        }
        feedback.textContent = "";
        input.setCustomValidity("");
        if (!file) return;
        input.setCustomValidity("Checking the cover image.");
        feedback.textContent = "Checking the cover image…";
        let url;
        try {
            if (file.size > 5000000) throw new Error("Choose a PNG up to 5 MB.");
            const bytes = new Uint8Array(await file.slice(0, 24).arrayBuffer());
            if (bytes.length !== 24 || ![137, 80, 78, 71, 13, 10, 26, 10].every((byte, index) => bytes[index] === byte)) {
                throw new Error("Choose a valid PNG image.");
            }
            const header = new DataView(bytes.buffer);
            const width = header.getUint32(16);
            const height = header.getUint32(20);
            if (!width || !height || width > 2048 || height > 2048) throw new Error("Cover dimensions must be between 1 and 2048 pixels on each side.");
            url = URL.createObjectURL(file);
            const image = new Image();
            image.src = url;
            image.className = "manage-cover";
            image.alt = "Selected cover preview";
            try { await image.decode(); }
            catch { throw new Error("The PNG could not be opened."); }
            if (!input.isConnected || input.files[0] !== file) return;
            coverPreview = url;
            input.setCustomValidity("");
            feedback.textContent = "";
            preview.replaceChildren(image);
        } catch (error) {
            if (input.isConnected && input.files[0] === file) {
                input.setCustomValidity(error.message);
                feedback.textContent = error.message;
            }
        } finally {
            if (url && url !== coverPreview) URL.revokeObjectURL(url);
        }
    }

    function updated(result, message, display) {
        if (display) display(result);
        else dialog.close();
        announce(message, !display);
        refresh();
    }

    const forms = {
        async book(id, form, values) {
            const changes = bookChanges(values, id);
            const file = get("cover-file").files[0];
            let result = editingBook;
            const savedMetadata = Object.keys(changes).length > 0;
            if (savedMetadata) {
                result = await api.request(id ? `/api/provider/books/${id}` : "/api/provider/books", { method: id ? "PATCH" : "POST", body: changes });
                editingBook = result;
                form.dataset.id = result.id;
                if (!id) {
                    for (const field of ["stockOnHand", "restockDate"]) form.elements[field].closest(".field").hidden = true;
                    get("management-dialog-title").textContent = "Edit book";
                }
            }
            if (file || values.removeCover) {
                ui.announce(get("cover-feedback"), file ? "Uploading cover…" : "Removing cover…");
                try {
                    result = await api.request(`/api/provider/books/${result.id}/cover`, file
                        ? { method: "PUT", body: file.slice(0, file.size, "image/png") } : { method: "DELETE" });
                } catch (error) {
                    get("cover-feedback").textContent = "";
                    if (savedMetadata) {
                        error.message = `Book details were saved. ${error.message}`;
                        refresh();
                    }
                    throw error;
                }
            }
            if (!savedMetadata && !file && !values.removeCover) { showBook(result); return; }
            updated(result, id ? "Book updated." : "Book added.", id ? showBook : null);
            if (!id) { filters.inventory = {}; rememberPage("inventory", 1); go("inventory"); }
        },
        async stock(id, form, values) {
            const result = await api.request(`/api/provider/books/${id}/stock`, { method: "POST", body: {
                stockOnHand: Number(values.count), expectedStockOnHand: Number(form.dataset.expectedStock), reason: values.reason,
            } });
            updated(result, "Stock adjusted.", showBook);
        },
        async restock(id, _form, { date }) {
            const result = await api.request(`/api/provider/books/${id}/restock`, { method: "PATCH", body: { restockDate: date || null } });
            updated(result, "Restock estimate updated.", showBook);
        },
        async archive(id, form, { reason }) {
            const restore = form.dataset.archived === "true";
            const result = await api.request(`/api/provider/books/${id}/${restore ? "restore" : "archive"}`, { method: "POST", body: restore ? {} : { reason } });
            updated(result, restore ? "Book restored." : "Book archived.", showBook);
        },
        async transition(id, form, { reason }) {
            const { expected, target } = form.dataset;
            if (!v.moves[expected]?.includes(target)) throw new Error("Choose a permitted transition from the order details.");
            const result = await api.request(`/api/provider/orders/${id}/transition`, { method: "POST", body: { expectedStatus: expected, targetStatus: target, ...(reason ? { reason } : {}) } });
            updated(result, "Order status updated.", showOrder);
        },
        async schedule(id, form, { date, time, location, instructions }) {
            const result = await api.request(`/api/provider/orders/${id}/pickup`, { method: "PUT", body: {
                scheduledAt: pickupTimestamp(date, time), location, instructions, expectedPickupRevision: Number(form.dataset.expectedRevision),
            } });
            updated(result, "Pickup schedule saved.", showOrder);
        },
        async invite(_id, _form, { email }) {
            const result = await api.request("/api/owner/staff/invitations", { method: "POST", body: { email } });
            if (!dialog.open || page.hidden) return;
            open("One-time Provider invitation", panels.inviteReceipt(result.invitation));
            get("invitation-code").textContent = result.secret;
            get("invitation-code").focus();
            refresh();
        },
        async "revoke-invite"(id, _form, { reason }) {
            const result = await api.request(`/api/owner/staff/invitations/${id}/revoke`, { method: "POST", body: { reason } });
            updated(result, "Invitation revoked.");
        },
        async access(id, form, { reason }) {
            const result = await api.request(`/api/owner/staff/${id}/access`, { method: "POST", body: { action: form.dataset.target, reason } });
            updated(result, "Staff access updated.");
            if (result.id === account.id && result.status !== "ACTIVE") await api.session();
        },
    };

    function formError(form, error) {
        const feedback = form.querySelector("[data-form-error]");
        feedback.hidden = false;
        const ambiguous = error.status === 0 || error.status >= 500;
        const message = error.code === "INVALID_TRANSITION" ? "The order status may have changed. Review the current order before trying again." : error.message;
        ui.announce(feedback, message + (ambiguous ? " Refresh the current view before submitting again. The server may have saved the request." : ""));
        const review = { STOCK_CHANGED: ["Review current stock", "stock"], STOCK_BELOW_RESERVED: ["Review current stock", "stock"],
            INVALID_TRANSITION: ["Review current order", "order"], PICKUP_CHANGED: ["Review pickup schedule", "schedule"] }[error.code];
        if (review) feedback.insertAdjacentHTML("afterend", `<div>${v.button(review[0], review[1], Number(form.dataset.id))}</div>`);
        return Boolean(review || ambiguous);
    }

    async function submit(form) {
        const handler = forms[form.dataset.form];
        const ownerOnly = ["invite", "access", "revoke-invite"].includes(form.dataset.form);
        if (!handler || writing || (ownerOnly && account.role !== "owner") || !form.reportValidity()) return;
        const values = Object.fromEntries([...new FormData(form)].map(([key, value]) => [key, ui.trimText(String(value))]));
        const submit = form.querySelector('[type="submit"]');
        const buttons = dialog.querySelectorAll("button");
        writing = true;
        form.setAttribute("aria-busy", "true");
        buttons.forEach((button) => { button.disabled = true; });
        let requireRefresh = false;
        try { await handler(Number(form.dataset.id), form, values); }
        catch (error) { if (form.isConnected) requireRefresh = formError(form, error); }
        finally {
            writing = false;
            buttons.forEach((button) => { button.disabled = false; });
            submit.disabled = requireRefresh;
            form.removeAttribute("aria-busy");
        }
    }

    function hideAccount() {
        ++viewRequest;
        ++dialogRequest;
        page.hidden = true;
        get("management-actions").hidden = true;
        body.replaceChildren();
        if (dialog.open) dialog.close();
    }

    async function start() {
        page.hidden = false;
        page.innerHTML = panels.loading("Checking your session");
        try {
            const session = await api.session();
            if (!["provider", "owner"].includes(session.account.role)) return location.replace(api.destination(session));
            displayAccount(session.account);
            api.bindAccount(account.id);
            get("management-actions").hidden = false;
            services.start();
            await render();
        } catch (error) {
            page.innerHTML = v.empty("Your session couldn’t be checked", error.message, v.button("Retry", "retry-session"));
        }
    }

    document.addEventListener("click", (event) => {
        const trigger = event.target.closest("[data-action]");
        if (trigger && !trigger.disabled && trigger.getAttribute("aria-disabled") !== "true") {
            const action = trigger.dataset.action === "retry-session" ? start : actions[trigger.dataset.action];
            if (!action) return;
            trigger.setAttribute("aria-disabled", "true");
            Promise.resolve().then(() => action(Number(trigger.dataset.id || 0), trigger)).catch((error) => announce(error.message))
                .finally(() => trigger.removeAttribute("aria-disabled"));
        }
        const link = event.target.closest('a[href^="#"]');
        if (!link || !Object.hasOwn(titles, link.hash.slice(1)) || event.button || event.ctrlKey || event.metaKey || event.altKey || event.shiftKey) return;
        event.preventDefault();
        if (!account) return;
        if (drawer.open) drawer.close();
        go(link.hash.slice(1));
    });
    document.addEventListener("submit", (event) => {
        if (!event.target.dataset.form) return;
        event.preventDefault();
        submit(event.target);
    });
    function changeFilter(control) {
        const key = control.id.slice(current.length + 1);
        if (!control.closest(".filter-bar") || !filterKeys[current]?.includes(key)) return;
        if (!control.reportValidity()) return;
        (filters[current] ||= {})[key] = ui.trimText(control.value);
        rememberPage(current, 1);
        ++viewRequest;
        clearTimeout(filterTimer);
        filterTimer = setTimeout(() => refresh(), control.type === "search" ? 220 : 0);
    }
    page.addEventListener("input", (event) => { if (!event.isComposing && event.target.type === "search") changeFilter(event.target); });
    page.addEventListener("change", (event) => { if (event.target.type !== "search") changeFilter(event.target); });

    dialog.addEventListener("cancel", (event) => { if (writing) event.preventDefault(); });
    dialog.addEventListener("change", (event) => {
        if (event.target.id === "cover-file") previewCover(event.target);
    });
    dialog.addEventListener("close", () => {
        releaseCoverPreview();
        ++dialogRequest;
        editingBook = null;
        body.replaceChildren();
        if (document.activeElement === document.body) focusHeading();
    });
    window.addEventListener("hashchange", () => { if (account && location.hash !== "#main") render(true); });
    window.addEventListener("pagehide", hideAccount);
    window.addEventListener("pageshow", (event) => { if (event.persisted) start(); });
    window.matchMedia("(min-width: 64rem)").addEventListener("change", (event) => {
        if (event.matches && drawer.open) {
            drawer.close();
            (document.querySelector('.sidebar [aria-current="page"]') || document.querySelector(".sidebar a")).focus();
        }
    });

    function displayAccount(saved) {
        account = saved;
        get("account-name").textContent = account.fullName;
        get("account-role").textContent = account.role === "owner" ? "Owner" : "Provider";
        get("account-initials").textContent = account.fullName.split(/\s+/).slice(0, 2).map((part) => Array.from(part)[0]).join("").toUpperCase();
    }
    const services = window.BookTimerPortal.connect({
        account: () => account,
        saved(result) { displayAccount(result); if (current === "settings") render(); },
        appearance: get("management-theme"),
        openResource(kind, id, trigger) { actions[kind](id, trigger); },
        refresh() {
            if (!page.hidden && !readingView && !writing && !document.querySelector("dialog[open]")) return refresh(false);
        },
        clear() {
            hideAccount();
            account = null;
            personnel = [];
            page.replaceChildren();
            get("account-name").textContent = "";
        },
    });
    start();
})();
