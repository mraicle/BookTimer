(() => {
    const api = window.ManagementPreview;
    const views = window.ManagementViews;
    const ui = window.BookTimerComponents;
    const get = (id) => document.getElementById(id);
    const page = get("management-view");
    const dialog = get("management-dialog");
    const body = get("management-dialog-body");
    const drawer = get("management-navigation");
    const titles = { overview: "Overview", orders: "Orders", inventory: "Inventory", pickups: "Pickups", students: "Students", reports: "Reports", settings: "Profile settings", staff: "Staff & Access Management" };
    const filterViews = { inventory: views.inventoryRows, orders: views.filteredOrders, students: views.studentRows, reports: views.reportRows };
    const filterKeys = { inventory: { query: "query", state: "state", course: "course" }, orders: { query: "query", status: "status", from: "from", to: "to" }, students: { query: "query" }, reports: { from: "from", to: "to" } };
    let filters = {};
    let current;
    let draftCover = "";

    function announce(message, toast = true) {
        ui.announce(get("announcement"), message);
        if (toast) ui.showToast(get("management-toast"), message, document.activeElement === document.body ? page.querySelector("h1") : document.activeElement);
    }

    function updateHeader() {
        const person = api.identity();
        get("account-name").textContent = person.name;
        get("account-role").textContent = `${person.role} preview`;
        get("preview-label").textContent = `${person.role} preview`;
        get("preview-description").textContent = api.scenario === "samples" ? "Fictional scenario loaded. All activity is simulated." : "All activity is simulated. Preview data stays in this page.";
        document.querySelector(".avatar").textContent = person.initials;
        document.querySelector(`input[name="preview-role"][value="${person.role.toLowerCase()}"]`).checked = true;
        const unread = api.canOperate() ? api.activity.filter((entry) => !entry.read).length : 0;
        get("unread-dot").hidden = !unread;
        get("notification-trigger").setAttribute("aria-label", unread ? `Notifications, ${unread} unread` : "Notifications");
        get("notification-content").innerHTML = api.canOperate() ? views.notifications() : '<p class="muted">Notifications are unavailable for this preview account.</p>';
    }

    function filterResults() {
        get("filter-results").innerHTML = filterViews[current](filters[current] || {});
    }

    function render(focus = false) {
        const route = location.hash.slice(1);
        current = Object.hasOwn(titles, route) ? route : "overview";
        get("current-view").textContent = titles[current];
        document.title = `${titles[current]} · BookTimer management preview`;
        for (const link of document.querySelectorAll(".section-nav a")) {
            if (link.hash === `#${current}`) link.setAttribute("aria-current", "page");
            else link.removeAttribute("aria-current");
        }
        const allowed = api.canOperate();
        if (!allowed) page.innerHTML = '<header class="manage-heading"><div><h1 tabindex="-1">Preview account inactive</h1><p>Switch to the Owner or reset the workspace in Preview controls.</p></div></header>';
        else if (current === "staff" && !api.canManageStaff()) page.innerHTML = '<header class="manage-heading"><div><h1 tabindex="-1">Profile settings</h1><p>Staff access requires the Owner preview.</p></div><a class="button button-outline" href="#settings">Back to profile settings</a></header>';
        else page.innerHTML = current === "staff" ? views.staffPage() : views[current]();
        if (allowed && Object.hasOwn(filterViews, current)) {
            for (const key of Object.keys(filterKeys[current])) {
                const control = get(`${current}-${key}`);
                const value = filters[current]?.[key];
                if (value !== undefined) control.value = value;
                if (control.tagName === "SELECT" && control.selectedIndex === -1) {
                    control.selectedIndex = 0;
                    filters[current][key] = control.value;
                }
            }
            filterResults();
        }
        updateHeader();
        if (focus) {
            scrollTo(0, 0);
            page.querySelector("h1").focus({ preventScroll: true });
        }
    }

    function go(route) {
        if (location.hash === `#${route}`) render(true);
        else location.hash = route;
    }

    function releaseDraft() {
        if (draftCover) URL.revokeObjectURL(draftCover);
        draftCover = "";
    }

    function openDialog(title, html, opener) {
        releaseDraft();
        get("management-dialog-title").textContent = title;
        body.innerHTML = html;
        dialog.scrollTop = 0;
        if (dialog.open) dialog.querySelector("[data-dialog-close]").focus();
        else ui.showDialog(dialog, opener);
    }

    function showBook(id, trigger) {
        const book = api.bookById(id);
        openDialog(book.title, views.bookDetails(book), trigger);
    }

    function showOrder(id, trigger) {
        const order = api.orderById(id);
        openDialog(`Order ${order.orderRef}`, views.orderDetails(order), trigger);
    }

    function scenario(kind) {
        api.reset(kind);
        filters = {};
        get("scenario-dialog").close();
        render();
        announce(kind === "samples" ? "Fictional scenario loaded." : "Workspace reset.");
    }

    const actions = {
        samples() { scenario("samples"); }, reset() { scenario("empty"); },
        "pending-orders"() { filters.orders = { status: "PENDING" }; go("orders"); },
        "clear-filters"() { filters[current] = {}; render(); page.querySelector(".filter-bar input")?.focus(); },
        book: showBook,
        "add-book"(_id, trigger) { openDialog("Add book", views.bookForm(), trigger); },
        "edit-book"(id, trigger) { openDialog("Edit book", views.bookForm(api.bookById(id)), trigger); },
        stock(id, trigger) { openDialog("Adjust stock", views.stockForm(api.bookById(id)), trigger); },
        restock(id, trigger) { openDialog("Restock estimate", views.restockForm(api.bookById(id)), trigger); },
        archive(id, trigger) {
            const book = api.bookById(id);
            openDialog(book.archived ? "Restore this title?" : "Archive this title?", views.archiveForm(book), trigger);
        },
        order: showOrder,
        transition(id, trigger) { openDialog(trigger.textContent, views.transitionForm(api.orderById(id), trigger.dataset.target), trigger); },
        schedule(id, trigger) { openDialog("Pickup schedule", views.scheduleForm(api.orderById(id)), trigger); },
        student(id, trigger) {
            const student = api.studentById(id);
            openDialog(student.name, views.studentDetails(student), trigger);
        },
        invite(_id, trigger) {
            if (api.canManageStaff()) openDialog("Invite staff", views.inviteForm(), trigger);
        },
        "change-access"(id, trigger) {
            const person = api.staffById(id);
            if (person) openDialog(trigger.textContent, views.accessForm(person, trigger.dataset.target), trigger);
        },
        "read-activity"() {
            api.markActivityRead();
            updateHeader();
            get("notification-content").querySelector("a")?.focus();
        },
    };

    function formError(form, message) {
        const feedback = form.querySelector("[data-form-error]");
        feedback.hidden = false;
        ui.announce(feedback, message);
    }

    function completed(error, form, message, showDetails) {
        if (error) { formError(form, error); return; }
        render();
        if (showDetails) showDetails();
        else dialog.close();
        announce(message, !showDetails);
    }

    const forms = {
        book(id, form, values) {
            const coverFile = get("cover-file");
            if (coverFile.files.length && !draftCover) return formError(form, "Choose a valid cover image or clear the selected file.");
            const { price, removeCover, stockOnHand, ...metadata } = values;
            const image = draftCover || (removeCover ? "" : undefined);
            const error = api.saveBook(id, { ...metadata, priceCentavos: api.priceCents(price), stockOnHand: Number(stockOnHand) }, image);
            if (!error) draftCover = "";
            completed(error, form, id ? "Book updated." : "Book added.", id ? () => showBook(id) : null);
            if (!error && !id) go("inventory");
        },
        stock(id, form, { count, reason }) { completed(api.adjustStock(id, Number(count), reason), form, "Stock adjusted.", () => showBook(id)); },
        restock(id, form, { date }) { completed(api.setRestock(id, date), form, "Restock estimate updated.", () => showBook(id)); },
        archive(id, form, { reason = "" }) {
            const archived = !api.bookById(id).archived;
            completed(api.setArchive(id, archived, reason), form, archived ? "Book archived." : "Book restored.", () => showBook(id));
        },
        transition(id, form, { reason = "" }) { completed(api.transition(id, form.dataset.expected, form.dataset.target, reason), form, "Order status updated.", () => showOrder(id)); },
        schedule(id, form, { date, time, location, instructions }) { completed(api.schedulePickup(id, date, time, location, instructions), form, "Pickup schedule saved.", () => showOrder(id)); },
        invite(_id, form, { email }) { completed(api.invite(email.toLowerCase()), form, "Fictional invitation recorded."); },
        access(id, form, { reason }) { completed(api.changeAccess(id, form.dataset.target, reason), form, "Preview access updated."); },
    };

    async function previewCover(input) {
        releaseDraft();
        const preview = get("cover-preview");
        const form = input.form;
        const file = input.files[0];
        const feedback = form.querySelector("[data-form-error]");
        const oldBook = api.bookById(Number(form.dataset.id));
        if (oldBook?.coverUrl) {
            const old = new Image();
            old.className = "manage-cover";
            old.alt = "Current cover preview";
            old.src = oldBook.coverUrl;
            preview.replaceChildren(old);
        } else preview.textContent = "No cover selected";
        feedback.hidden = true;
        if (!file) return;
        if (!new Set(["image/jpeg", "image/png", "image/webp"]).has(file.type) || file.size > 2_000_000) return formError(form, "Choose a PNG, JPEG, or WebP image up to 2 MB.");
        const url = URL.createObjectURL(file);
        const image = new Image();
        image.src = url;
        image.className = "manage-cover";
        image.alt = "Selected cover preview";
        try {
            await image.decode();
            if (!dialog.open || !input.isConnected || input.files[0] !== file) {
                URL.revokeObjectURL(url);
                return;
            }
            draftCover = url;
            preview.replaceChildren(image);
        } catch {
            URL.revokeObjectURL(url);
            if (dialog.open && input.isConnected && input.files[0] === file) formError(form, "The image could not be opened.");
        }
    }

    function updateFilter(control) {
        const key = control.id.slice(current.length + 1);
        if (!control.closest(".filter-bar") || !Object.hasOwn(filterKeys[current] || {}, key)) return;
        (filters[current] ||= {})[key] = control.value;
        filterResults();
    }

    document.addEventListener("click", (event) => {
        const trigger = event.target.closest("[data-action]");
        if (trigger && (api.canOperate() || trigger.closest("#scenario-dialog"))) actions[trigger.dataset.action]?.(Number(trigger.dataset.id || 0), trigger);
        const link = event.target.closest('a[href^="#"]');
        if (!link || !Object.hasOwn(titles, link.hash.slice(1)) || event.button || event.ctrlKey || event.metaKey || event.altKey || event.shiftKey) return;
        event.preventDefault();
        if (drawer.open) drawer.close();
        go(link.hash.slice(1));
    });
    document.addEventListener("submit", (event) => {
        event.preventDefault();
        if (!api.canOperate()) return;
        const form = event.target;
        const values = Object.fromEntries([...new FormData(form)].map(([key, value]) => [key, String(value).trim()]));
        forms[form.dataset.form]?.(Number(form.dataset.id), form, values);
    });
    document.addEventListener("input", (event) => { if (event.target.type === "search") updateFilter(event.target); });
    document.addEventListener("change", (event) => {
        const control = event.target;
        if (control.name === "management-theme") window.BookTimerTheme.set(control.value);
        else if (control.name === "preview-role") { api.setRole(control.value); render(); }
        else if (control.id === "cover-file") void previewCover(control);
        else updateFilter(control);
    });
    dialog.addEventListener("close", () => {
        releaseDraft();
        if (document.activeElement === document.body) page.querySelector("h1").focus({ preventScroll: true });
    });
    window.matchMedia("(min-width: 64rem)").addEventListener("change", (event) => {
        if (event.matches && drawer.open) {
            drawer.close();
            (document.querySelector('.sidebar [aria-current="page"]') || document.querySelector(".sidebar a")).focus();
        }
    });
    window.addEventListener("hashchange", () => { if (location.hash !== "#main") render(true); });
    get("appearance-dialog").querySelector(`input[value="${window.BookTimerTheme.preference}"]`).checked = true;
    render();
})();
