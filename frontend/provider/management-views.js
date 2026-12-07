(() => {
    const api = window.ManagementPreview;
    const live = Boolean(window.BookTimerApi);
    const esc = (value) => String(value ?? "").replace(/[&<>"']/g, (char) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[char]));
    const pesos = new Intl.NumberFormat("en-PH", { style: "currency", currency: "PHP" });
    const money = (cents) => pesos.format(cents / 100);
    const dateOnly = new Intl.DateTimeFormat("en-PH", { dateStyle: "medium", timeZone: "UTC" });
    const date = (value) => dateOnly.format(new Date(value));
    const dateAndTime = new Intl.DateTimeFormat("en-PH", { dateStyle: "medium", timeStyle: "short", timeZone: "Asia/Manila" });
    const manilaTime = new Intl.DateTimeFormat("en-GB", { hour: "2-digit", minute: "2-digit", hourCycle: "h23", timeZone: "Asia/Manila" });
    const stamp = (value) => value && Number.isFinite(Date.parse(value)) ? dateAndTime.format(new Date(value)) : "Time unavailable";
    const states = {
        PENDING: ["Pending", "pending", "◷"], CONFIRMED: ["Confirmed", "confirmed", "✓"], PREPARING: ["Preparing", "preparing", "↻"],
        READY_FOR_PICKUP: ["Ready for pickup", "ready", "↗"], COMPLETED: ["Completed", "ready", "✓"], CANCELLED: ["Cancelled", "danger", "×"], REJECTED: ["Rejected", "danger", "−"],
        ACTIVE: ["Active", "ready", "✓"], INVITED: ["Invitation recorded", "pending", "◷"], DISABLED: ["Disabled", "neutral", "−"], REVOKED: ["Revoked", "danger", "×"],
        ACCEPTED: ["Accepted", "ready", "✓"], EXPIRED: ["Expired", "neutral", "−"],
    };
    const moves = api?.moves || {
        PENDING: ["CONFIRMED", "REJECTED", "CANCELLED"], CONFIRMED: ["PREPARING", "READY_FOR_PICKUP", "CANCELLED"],
        PREPARING: ["READY_FOR_PICKUP", "CANCELLED"], READY_FOR_PICKUP: ["COMPLETED", "CANCELLED"],
    };
    const reservedStatus = (status) => ["CONFIRMED", "PREPARING", "READY_FOR_PICKUP"].includes(status);
    const active = (status) => status === "PENDING" || reservedStatus(status);
    const available = (book) => live ? book.available : api.available(book);
    const transitionLabels = {
        CONFIRMED: "Confirm order", PREPARING: "Start preparing", READY_FOR_PICKUP: "Mark ready", COMPLETED: "Record collection & payment", CANCELLED: "Cancel order", REJECTED: "Reject order",
    };
    const badge = (label, tone, icon = "") => `<span class="badge badge-${tone}">${icon ? `<span aria-hidden="true">${icon}</span>` : ""}${esc(label)}</span>`;
    const status = (value) => badge(...states[value]);
    const button = (label, action, id = 0, style = "outline", attrs = "") => `<button class="button button-${style}" type="button" data-action="${action}" data-id="${id}" ${attrs}>${esc(label)}</button>`;
    const link = (label, route, style = "outline") => `<a href="#${route}" class="button button-${style}">${esc(label)}</a>`;
    const heading = (title, description, action = "") => `<header class="manage-heading"><div><h1 tabindex="-1">${esc(title)}</h1>${description ? `<p>${esc(description)}</p>` : ""}</div>${action}</header>`;
    const empty = (title, text, action = "") => `<div class="card state-card manage-empty"><span class="state-icon" aria-hidden="true"><span class="book-mark"></span></span><h2>${esc(title)}</h2><p class="muted">${esc(text)}</p>${action}</div>`;
    const facts = (items) => `<dl class="manage-facts">${items.map(([label, value]) => `<div><dt>${esc(label)}</dt><dd>${value}</dd></div>`).join("")}</dl>`;
    const stock = (book) => book.archived ? badge("Archived", "neutral", "−") : available(book) === 0 ? badge("Out of stock", "danger", "○") : (live ? book.stockStatus === "low-stock" : available(book) <= 5) ? badge("Low stock", "pending", "◐") : badge("In stock", "ready", "●");
    const metric = (label, value, tone = "neutral") => `<div class="summary-card metric metric-${tone}"><p>${esc(label)}</p><strong>${esc(value)}</strong></div>`;
    const list = (rows, style = "") => `<ul class="manage-list ${style}">${rows.map((row) => `<li>${row}</li>`).join("")}</ul>`;
    function field(id, label, value = "", attrs = "", type = "text") {
        const limits = live && type !== "email" && id !== "price" ? attrs.replace("maxlength=", "data-text-limit=") : attrs;
        return `<div class="field"><label for="${id}">${esc(label)}</label><input id="${id}" name="${id}" type="${type}" value="${esc(value)}" ${limits}></div>`;
    }
    const textArea = (id, label, value = "", required = false, multiline = true) => `<div class="field"><label for="${id}">${esc(label)}</label><textarea id="${id}" name="${id}" rows="3" ${live ? `data-text-limit="400" ${multiline ? "data-multiline" : ""}` : 'maxlength="400"'} ${required ? "required" : ""}>${esc(value)}</textarea></div>`;
    const option = ([value, label]) => `<option value="${esc(value)}">${esc(label)}</option>`;
    const select = (id, label, options) => `<div class="field"><label for="${id}">${esc(label)}</label><select id="${id}">${options.map(option).join("")}</select></div>`;
    const form = (name, id, fields, label, tone = "primary", attrs = "") => `<form class="manage-form" data-form="${name}" data-id="${id}" ${attrs}>${fields}<p class="field-error" data-form-error role="status" hidden></p><div class="dialog-actions"><button type="button" class="button button-outline" data-dialog-close>Back</button><button type="submit" class="button button-${tone}">${esc(label)}</button></div></form>`;
    function cover(book) {
        const shown = live ? window.BookTimerComponents.isCoverUrl(book.coverUrl) : Boolean(book.coverUrl);
        const image = shown ? `<img class="manage-cover" src="${esc(book.coverUrl)}" alt="" data-cover-image>` : "";
        return image + `<span class="manage-cover cover-fallback" aria-hidden="true" data-cover-fallback ${shown ? "hidden" : ""}><span class="book-mark"></span></span>`;
    }
    const orderActions = (order) => button("View order", "order", order.id, "outline", `aria-label="View order ${esc(order.orderRef)}"`);
    const studentFor = (order) => order.student || api?.studentById(order.studentId) || {};
    const studentName = (order) => studentFor(order).fullName ?? studentFor(order).name ?? "";

    function activityRows(entries) {
        return entries.length ? list(entries.map((entry) => `<div><strong>${esc(entry.title)}</strong><p>${esc(entry.detail)}</p><small class="muted">${stamp(entry.at)}</small></div>`)) : '<p class="muted">Book, order, and pickup updates will appear here.</p>';
    }

    function inventoryAlerts({ low, out }) {
        return low.length || out.length ? list([...out, ...low].map((book) => `<div><strong>${esc(book.title)}</strong><p>${api.available(book)} available</p></div>${stock(book)}`)) : '<p class="muted">No low-stock or out-of-stock active titles.</p>';
    }

    function overview() {
        const { low, out } = api.report();
        const pending = api.orders.filter((order) => order.status === "PENDING");
        const ready = api.orders.filter((order) => order.status === "READY_FOR_PICKUP");
        const preparing = api.orders.filter((order) => ["CONFIRMED", "PREPARING"].includes(order.status));
        const upcoming = scheduledOrders(true).slice(0, 3);
        return heading("Management overview", `Book counter workspace · ${date(api.today)} (Manila)`, button("Add book", "add-book", 0, "primary")) +
            `<div class="metric-grid">${metric("Pending orders", pending.length, "butter")}${metric("Confirmed / preparing", preparing.length, "lavender")}${metric("Ready for pickup", ready.length, "sage")}${metric("Completed today", api.report(api.today, api.today).completed, "rose")}${metric("Catalog titles", api.books.length)}</div>
            <div class="manage-grid"><section class="card"><div class="manage-section-heading"><h2>Orders to review</h2>${button("Review pending", "pending-orders")}</div>${pending.length ? list(pending.slice(0, 3).map((order) => `<div><strong>${esc(order.orderRef)}</strong><p>${esc(studentName(order))} · ${money(order.totalCentavos)}</p></div>${orderActions(order)}`)) : '<p class="muted">No pending orders. New submissions will appear here.</p>'}</section>
            <section class="card"><div class="manage-section-heading"><h2>Stock alerts</h2>${link("Inventory", "inventory")}</div>${inventoryAlerts({ low, out })}</section>
            <section class="card"><div class="manage-section-heading"><h2>Upcoming pickups</h2>${link("Pickups", "pickups")}</div>${upcoming.length ? list(upcoming.map((order) => `<div><strong>${esc(order.orderRef)} · ${esc(studentName(order))}</strong><p>${stamp(order.pickup.scheduledAt)}</p></div>${orderActions(order)}`)) : '<p class="muted">No pickups scheduled.</p>'}</section>
            <section class="card"><h2>Recent activity</h2>${activityRows(api.activity.slice(0, 4))}</section></div>`;
    }

    function inventory() {
        const courses = live ? [] : [...new Set(api.books.map((book) => book.course).filter(Boolean))].sort();
        return heading("Inventory", "Manage titles, reservations, and restock estimates.", button("Add book", "add-book", 0, "primary")) +
            `<div class="card filter-bar">${field("inventory-query", "Search by title, author, or subject", "", 'autocomplete="off" maxlength="150"', "search")}${select("inventory-state", "Availability", [["all", "All titles"], ["active", "Active"], ["low", "Low stock"], ["out", "Out of stock"], ["archived", "Archived"]])}${live ? field("inventory-course", "Course", "", 'placeholder="All courses" maxlength="120"', "search") : select("inventory-course", "Course", [["", "All courses"], ...courses.map((course) => [course, course])])}</div><div id="filter-results"></div>`;
    }

    function inventoryRows({ query = "", state = "all", course = "" }) {
        const books = api.books.filter((book) => {
            const match = [book.title, book.author, book.subject].some((value) => value?.toLowerCase().includes(query.trim().toLowerCase()));
            const availability = state === "all" || (state === "archived" ? book.archived : !book.archived && (state === "active" || (state === "out" ? api.available(book) === 0 : api.available(book) > 0 && api.available(book) <= 5)));
            return match && availability && (!course || book.course === course);
        });
        if (!books.length) return empty(api.books.length ? "No matching titles" : "The catalog is empty", api.books.length ? "Try broader filters." : "Add a title to start tracking copies and reservations.", api.books.length ? button("Clear filters", "clear-filters") : button("Add first book", "add-book", 0, "primary"));
        return inventoryRecords(books);
    }

    function inventoryRecords(books, total = books.length) {
        return `<p class="result-count" role="status">${total} ${total === 1 ? "title" : "titles"}</p><div class="card records-panel">${list(books.map((book) => `<div class="book-identity">${cover(book)}<div><h2>${esc(book.title)}</h2><p>${esc(book.author)} · ${money(book.priceCentavos)}</p>${stock(book)}</div></div>${facts([["On hand", book.stockOnHand], ["Reserved", book.reservedStock], ["Available", available(book)]])}<div class="button-row">${button("Details", "book", book.id, "outline", `aria-label="Details for ${esc(book.title)}"`)}${button("Adjust stock", "stock", book.id)}</div>`), "inventory-list")}</div>`;
    }

    function bookDetails(book) {
        return `<div class="book-identity">${cover(book)}<div><p>${esc(book.author)}</p>${stock(book)}</div></div>${facts([["Price", money(book.priceCentavos)], ["On hand", book.stockOnHand], ["Reserved", book.reservedStock], ["Available", available(book)], ["Expected restock", book.restockDate ? date(book.restockDate) : "Unscheduled"], ...Object.entries(metadata).filter(([key]) => key !== "description" && book[key]).map(([key, label]) => [label, esc(book[key])])])}${book.description ? `<p>${esc(book.description)}</p>` : ""}<div class="dialog-actions">${button("Edit book", "edit-book", book.id)}${button("Adjust stock", "stock", book.id)}${button("Restock estimate", "restock", book.id)}${button(book.archived ? "Restore book" : "Archive book", "archive", book.id, book.archived ? "outline" : "danger")}</div>`;
    }

    const metadata = { isbn: "ISBN", publisher: "Publisher", edition: "Edition", subject: "Subject", course: "Course or program", yearLevel: "Year level", description: "Description" };
    function bookForm(book = {}) {
        const required = `<div class="manage-pair">${field("title", "Title", book.title, 'required maxlength="150"')}${field("author", "Author", book.author, 'required maxlength="120"')}${field("price", "Price (PHP)", book.id ? (book.priceCentavos / 100).toFixed(2) : "", 'required inputmode="decimal" maxlength="10"')}${book.id ? "" : field("stockOnHand", "Physical stock", 0, 'required min="0" max="1000000" step="1"', "number")}</div>`;
        const optional = `<details class="optional-fields" ${Object.keys(metadata).some((key) => book[key]) ? "open" : ""}><summary>Optional book details</summary><div class="manage-pair">${Object.entries(metadata).filter(([key]) => key !== "description").map(([key, label]) => field(key, label, book[key], 'maxlength="120"')).join("")}</div>${textArea("description", "Description", book.description)}</details>`;
        const image = `<fieldset class="cover-field"><legend>Cover (optional)</legend><div id="cover-preview">${cover(book)}</div><div class="field"><label for="cover-file">${live ? "Choose a PNG cover" : "Choose a local cover image"}</label><input type="file" id="cover-file" accept="${live ? "image/png,.png" : "image/png,image/jpeg,image/webp"}" aria-describedby="cover-hint cover-feedback"><small id="cover-hint">${live ? "Up to 5 MB and 2048 × 2048 pixels." : "PNG, JPEG, or WebP up to 2 MB. Kept in this page only."}</small><p class="field-error" id="cover-feedback" role="status"></p></div>${book.coverUrl ? '<label class="checkbox"><input type="checkbox" name="removeCover">Remove existing cover</label>' : ""}</fieldset>`;
        const restock = live && book.id ? "" : field("restockDate", "Expected restock date (optional)", book.restockDate, 'min="1900-01-01" max="2099-12-31"', "date");
        return form("book", book.id || 0, required + restock + optional + image, "Save book");
    }

    function stockForm(book) {
        return form("stock", book.id, facts([["Current on hand", book.stockOnHand], ["Reserved", book.reservedStock], ["Available", available(book)]]) + field("count", "New on-hand stock", book.stockOnHand, `required min="${book.reservedStock}" max="1000000" step="1"`, "number") + textArea("reason", "Adjustment reason", "", true), "Save stock count", "primary", `data-expected-stock="${book.stockOnHand}"`);
    }

    function restockForm(book) {
        return form("restock", book.id, `<p>Leave the date blank to clear the estimate. Updating this date leaves physical stock as-is.</p>${field("date", "Expected restock date", book.restockDate, 'min="1900-01-01" max="2099-12-31"', "date")}`, "Save restock estimate");
    }

    function archiveForm(book) {
        return form("archive", book.id, book.archived ? '<p>Restore this title to the active catalog.</p>' : '<p>Archiving hides the listing and blocks new reservations. Existing reservations and order history are kept.</p>' + textArea("reason", "Archive reason", "", true), book.archived ? "Restore book" : "Archive book", book.archived ? "primary" : "danger", `data-archived="${book.archived}"`);
    }

    function orders() {
        return heading("Orders", "Review requests, reserve copies, and track fulfillment.", live ? button("Refresh orders", "refresh") : "") +
            `<div class="card filter-bar dates-filter">${field("orders-query", "Search reference, student, or book", "", 'autocomplete="off" maxlength="150"', "search")}${select("orders-status", "Status", [["", "All statuses"], ...(live ? [["ACTIVE", "Active orders"]] : []), ...Object.entries(states).slice(0, 7).map(([key, [label]]) => [key, label])])}${field("orders-from", "Placed from", "", 'min="1900-01-01" max="2099-12-31"', "date")}${field("orders-to", "Placed through", "", 'min="1900-01-01" max="2099-12-31"', "date")}</div><div id="filter-results"></div>`;
    }

    function orderRows(rows) {
        return list(rows.map((order) => `<div><h2>${esc(order.orderRef)}</h2>${studentFor(order).studentId ? `<p>${esc(studentName(order))} · ${esc(studentFor(order).studentId)}</p>` : ""}<p class="muted">${stamp(order.createdAt)}</p></div><div>${status(order.status)}<strong class="row-amount">${money(order.totalCentavos)}</strong></div>${orderActions(order)}`), "order-list");
    }

    function filteredOrders({ query = "", status = "", from = "", to = "" }) {
        if (from && to && from > to) return '<p class="inline-message" role="status">Choose an end date on or after the start date.</p>';
        const matching = api.orders.filter((order) => {
            const student = api.studentById(order.studentId);
            const placed = api.manilaDay(order.createdAt);
            const text = [order.orderRef, student.name, student.studentId, ...order.items.map((item) => item.titleSnapshot)].join(" ").toLowerCase();
            return text.includes(query.trim().toLowerCase()) && (!status || status === order.status) && (!from || placed >= from) && (!to || placed <= to);
        });
        return matching.length ? `<p class="result-count" role="status">${matching.length} ${matching.length === 1 ? "order" : "orders"}</p><div class="card records-panel">${orderRows(matching)}</div>` : empty(api.orders.length ? "No matching orders" : "No orders yet", api.orders.length ? "Try another date range or status." : "Submitted orders will appear here for review.", api.orders.length ? button("Clear filters", "clear-filters") : "");
    }

    function pickupFacts(pickup) {
        const when = live && pickup.localDate && pickup.localTime ? `${date(pickup.localDate)} · ${pickup.localTime.slice(0, 5)}` : stamp(pickup.scheduledAt);
        return facts([["Manila time", when], ["Location", esc(pickup.location)], ["Collection instructions", esc(pickup.instructions || "None added")]]);
    }

    function orderDetails(order) {
        const student = studentFor(order);
        const actions = (moves[order.status] || []).map((target) => button(transitionLabels[target], "transition", order.id, ["CANCELLED", "REJECTED"].includes(target) ? "danger" : "outline", `data-target="${target}"`)).join("");
        const amountDue = live ? order.amountDueCentavos : active(order.status) ? order.totalCentavos : 0;
        const payment = live ? [["Amount paid", money(order.amountPaidCentavos)], ["Payment status", { PAID: "Paid", UNPAID: "Awaiting payment at pickup", NOT_DUE: "No payment due" }[order.paymentStatus]]] : [];
        const reason = order.cancellationOrRejectionReason ?? order.reason;
        return `<div class="order-detail-summary">${status(order.status)}${facts([["Student", esc(studentName(order))], ["Student ID", esc(student.studentId)], ["Placed", stamp(order.createdAt)]])}</div><section class="detail-section"><h3>Order items</h3>${list(order.items.map((item) => {
            const archived = api?.bookById(item.bookId)?.archived;
            return `<div><strong>${esc(item.titleSnapshot)}</strong><p>${esc(item.authorSnapshot)}${archived ? " · Archived title" : ""}</p><p>${item.quantity} × ${money(item.unitPriceCentavos)}</p></div><strong>${money(item.quantity * item.unitPriceCentavos)}</strong>`;
        }))}${facts([["Original total", money(order.totalCentavos)], ...payment, ["Amount due", money(amountDue)], ["Payment", "Pay upon pickup"], ...(order.paidAt ? [["Collected and paid", stamp(order.paidAt)]] : [])])}</section>
        <section class="detail-section"><h3>Pickup</h3>${order.pickup ? pickupFacts(order.pickup) + (!active(order.status) ? '<p>Historical schedule.</p>' : "") : '<p>No pickup schedule assigned.</p>'}${order.pickup?.state === "OVERDUE" ? '<p class="inline-message">Pickup is overdue. The reservation is still active.</p>' : ""}${reservedStatus(order.status) ? button(order.pickup ? "Reschedule pickup" : "Schedule pickup", "schedule", order.id) : ""}</section>
        <section class="detail-section"><h3>Status history</h3><ol class="management-timeline">${order.history.map((event) => {
            const status = event.toStatus ?? event.status;
            const previous = event.previousPickup ?? event.beforePickup;
            const label = { PICKUP_ASSIGNED: "Pickup assigned", PICKUP_UPDATED: "Pickup rescheduled" }[event.eventType] || states[status]?.[0] || "Pickup update";
            const actor = event.actorUserId ? `Account #${event.actorUserId}` : event.actor;
            return `<li><strong>${label}</strong><p>${stamp(event.createdAt ?? event.at)}${actor ? ` · ${esc(actor)}` : ""}</p>${event.reason || event.detail ? `<p>${esc(event.reason ?? event.detail)}</p>` : ""}${event.pickup ? pickupFacts(event.pickup) : ""}${previous ? `<p>Previous pickup</p>${pickupFacts(previous)}` : ""}</li>`;
        }).join("")}</ol>${reason ? `<p><strong>Reason:</strong> ${esc(reason)}</p>` : ""}</section>${actions ? `<div class="dialog-actions">${actions}</div>` : ""}`;
    }

    function transitionForm(order, target) {
        const exceptional = ["CANCELLED", "REJECTED"].includes(target);
        const hints = { CONFIRMED: "Confirming reserves all copies in this order if every item has stock.", READY_FOR_PICKUP: "The order needs a pickup date, time, and location before you can mark it ready.", COMPLETED: "Confirm that all items were collected and any amount due was paid at pickup.", REJECTED: "The order remains in history with zero amount due.", CANCELLED: "The order remains in history. Any reservations are released and the amount due becomes zero." };
        return form("transition", order.id, `<p>${esc(hints[target] || "Move this confirmed order into preparation.")}</p>${exceptional ? textArea("reason", "Reason", "", true) : ""}`, transitionLabels[target], exceptional ? "danger" : "primary", `data-target="${target}" data-expected="${order.status}"`);
    }

    function scheduleForm(order) {
        const pickup = order.pickup;
        const localDate = live ? pickup?.localDate : pickup ? api.manilaDay(pickup.scheduledAt) : "";
        const localTime = live ? pickup?.localTime?.slice(0, 5) : pickup ? manilaTime.format(new Date(pickup.scheduledAt)) : "";
        return form("schedule", order.id, `<p>Use Manila time. This schedule applies to every item in the order.</p><div class="manage-pair">${field("date", "Pickup date", localDate, 'required min="1900-01-01" max="2099-12-31"', "date")}${field("time", "Pickup time", localTime, "required", "time")}</div>${field("location", "Pickup location", pickup?.location, 'required maxlength="160"')}${textArea("instructions", "Collection instructions (optional)", pickup?.instructions)}`, "Save pickup schedule", "primary", live ? `data-expected-revision="${order.pickupRevision}"` : "");
    }

    function scheduledOrders(upcoming) {
        return api.orders.filter((order) => order.pickup && (upcoming ? api.active(order.status) && api.manilaDay(order.pickup.scheduledAt) >= api.today : !api.active(order.status)))
            .sort((a, b) => a.pickup.scheduledAt.localeCompare(b.pickup.scheduledAt));
    }

    function pickups() {
        const upcoming = scheduledOrders(true);
        const past = api.orders.filter((order) => order.pickup && api.active(order.status) && api.manilaDay(order.pickup.scheduledAt) < api.today);
        const needs = api.orders.filter((order) => !order.pickup && api.reservedStatus(order.status));
        const closed = scheduledOrders(false);
        const rows = (orders) => list(orders.map((order) => `<div><h3>${esc(order.orderRef)} · ${esc(studentName(order))}</h3>${order.pickup ? pickupFacts(order.pickup) : '<p class="muted">Awaiting schedule</p>'}${status(order.status)}</div><div class="button-row">${orderActions(order)}${api.reservedStatus(order.status) ? button(order.pickup ? "Reschedule" : "Schedule", "schedule", order.id) : ""}</div>`), "pickup-list");
        return heading("Pickups", "Schedule and review collections in Manila time.") + `<div class="manage-grid"><section class="card"><h2>Upcoming pickups</h2>${upcoming.length ? rows(upcoming) : '<p class="muted">No upcoming collections.</p>'}</section><section class="card"><h2>Needs scheduling</h2>${needs.length ? rows(needs) : '<p class="muted">Confirmed or preparing orders without a schedule will appear here.</p>'}</section>${past.length ? `<section class="card"><h2>Past schedules to review</h2>${rows(past)}</section>` : ""}<section class="card manage-wide"><h2>Pickup history</h2>${closed.length ? rows(closed) : '<p class="muted">Completed and cancelled pickups will appear here.</p>'}</section></div>`;
    }

    function students() {
        return heading("Students", "Look up fulfillment details and order history.") + `<div class="card filter-bar ${live ? "" : "single-filter"}">${field("students-query", "Search by student name or ID", "", 'autocomplete="off" maxlength="150"', "search")}${live ? field("students-course", "Course", "", 'maxlength="120"', "search") + field("students-yearLevel", "Year level", "", 'maxlength="32"', "search") : ""}</div><div id="filter-results"></div>`;
    }

    function studentRows({ query = "" }) {
        const matching = api.students.filter((student) => `${student.name} ${student.studentId}`.toLowerCase().includes(query.trim().toLowerCase()));
        return matching.length ? studentRecords(matching) : empty(api.students.length ? "No matching students" : "No student records", api.students.length ? "Try a different name or student ID." : "Load fictional records through Preview controls to review student lookup.");
    }

    function studentRecords(students, total = students.length) {
        return `<p class="result-count" role="status">${total} ${total === 1 ? "student" : "students"}</p><div class="card records-panel">${list(students.map((student) => `<div><h2>${esc(student.fullName ?? student.name)}</h2><p>${esc(student.studentId)} · ${esc(student.course)}</p><p class="muted">${live ? esc(student.yearLevel) : `Year ${esc(student.yearLevel)}`} · Section ${esc(student.section)}</p></div>${button("View student", "student", student.id)}`))}</div>`;
    }

    function studentDetails(student) {
        const orders = api.orders.filter((order) => order.studentId === student.id);
        return facts([["Student ID", esc(student.studentId)], ["Course", esc(student.course)], ["Year level", esc(student.yearLevel)], ["Section", esc(student.section)]]) + `<section class="detail-section"><h3>Order history</h3>${orders.length ? orderRows(orders) : '<p>No orders for this student.</p>'}</section>`;
    }

    function reports() {
        return heading("Reports", "Review realized sales, current order counts, and inventory needs.") + `<div class="card filter-bar report-filter">${field("reports-from", "From (Manila date)", "", "", "date")}${field("reports-to", "Through (Manila date)", "", "", "date")}</div><div id="filter-results"></div>`;
    }

    function reportRows({ from = "", to = "" }) {
        if (from && to && from > to) return '<p class="inline-message" role="status">Choose an end date on or after the start date.</p>';
        const report = api.report(from, to);
        return `<p class="result-count" role="status">${from || to ? `${from ? date(from) : "Earliest available"} through ${to ? date(to) : "latest available"}` : "All recorded dates"}</p><div class="metric-grid reports-metrics">${metric("Realized sales", money(report.revenue), "sage")}${metric("Completed orders", report.completed, "sage")}${metric("Pending orders", report.pending, "butter")}${metric("Active orders", report.active, "lavender")}${metric("Cancelled orders", report.cancelled, "rose")}${metric("Rejected orders", report.rejected, "rose")}</div><div class="manage-grid"><section class="card"><h2>Popular books</h2><p class="muted">Copies collected on completed, paid orders.</p>${report.popular.length ? list(report.popular.map((book) => `<strong>${esc(book.title)}</strong><span>${book.quantity} ${book.quantity === 1 ? "copy" : "copies"}</span>`)) : '<p>No collected copies in this date range.</p>'}</section><section class="card"><h2>Inventory alerts</h2><p class="muted">Current stock across active titles.</p>${inventoryAlerts(report)}</section></div>`;
    }

    function settings() {
        const person = api.identity();
        return heading("Profile settings", "Review the fictional management account and appearance preferences.") + `<div class="manage-grid"><section class="card"><h2>Preview account</h2>${facts([["Name", esc(person.name)], ["Role", esc(person.role)], ["Email", esc(person.email)]])}<div class="button-row"><button class="button button-outline" type="button" data-dialog-open="appearance-dialog">Appearance</button><a class="button button-outline" href="../auth/login.html">Sign out of preview</a></div></section>${api.canManageStaff() ? `<section class="card"><h2>Staff &amp; Access Management</h2><p>Review personnel, record fictional invitations, and manage preview access.</p>${link("Manage staff access", "staff", "primary")}</section>` : ""}</div>`;
    }

    function staffPage() {
        const staff = api.staff();
        const history = api.accessHistory();
        return heading("Staff & Access Management", "Owner preview · Email authorization requires separate activation and sign-in.", button("Invite staff", "invite", 0, "primary")) + `<section class="card"><div class="manage-section-heading"><h2>Authorized personnel</h2>${link("Profile settings", "settings")}</div>${staff.length === 1 ? '<p class="muted">Only the signed-in fictional Owner is in this workspace.</p>' : ""}${list(staff.map((person) => {
            const lastOwner = person.role === "Owner" && staff.filter((entry) => entry.role === "Owner" && entry.status === "ACTIVE").length === 1;
            const disable = person.status === "ACTIVE" && !lastOwner ? button("Disable account", "change-access", person.id, "outline", 'data-target="DISABLED"') : "";
            const revoke = person.role === "Provider" && person.status !== "REVOKED" ? button(person.status === "INVITED" ? "Revoke invitation" : "Revoke access", "change-access", person.id, "danger", 'data-target="REVOKED"') : "";
            return `<div><strong>${esc(person.name || person.email)}</strong><p>${esc(person.role)}${person.name ? ` · ${esc(person.email)}` : ""}</p>${lastOwner ? '<p class="muted">Last active Owner</p>' : ""}</div>${status(person.status)}<div class="button-row">${disable}${revoke}</div>`;
        }), "staff-list")}</section><section class="card staff-history"><h2>Access history</h2>${history.length ? list(history.map((entry) => `<div><strong>${esc(entry.action)}</strong><p>${esc(entry.actor)} · ${stamp(entry.at)}</p></div>`)) : '<p class="muted">Invitation and access changes will be recorded here.</p>'}</section>`;
    }

    const inviteForm = () => form("invite", 0, `<p>Use a fictional email. The preview records an invitation without sending email or activating an account.</p>${field("email", "Staff email", "", 'required maxlength="150" autocomplete="off"', "email")}`, "Record invitation");
    function accessForm(person, target) {
        const label = target === "DISABLED" ? "Disable account" : "Revoke access";
        return form("access", person.id, `<p>${esc(label)} for <strong>${esc(person.email)}</strong> in this preview. Access history is kept.</p>${textArea("reason", "Reason", "", true)}`, label, "danger", `data-target="${target}"`);
    }

    function notifications() {
        return api.activity.length ? `<div class="notify-actions">${api.activity.some((entry) => !entry.read) ? button("Mark all as read", "read-activity") : '<p class="muted">All updates are read.</p>'}</div>${list(api.activity.slice(0, 8).map((entry) => `<div><strong>${esc(entry.title)}</strong>${entry.read ? "" : badge("Unread", "confirmed")}<p>${esc(entry.detail)}</p><a href="#${entry.route}">View ${esc(entry.route)}</a></div>`))}` : '<p class="muted">No notifications yet. Order and inventory updates will appear here.</p>';
    }

    window.ManagementViews = { overview, inventory, inventoryRows, bookDetails, bookForm, stockForm, restockForm, archiveForm, orders, filteredOrders,
        orderDetails, transitionForm, pickups, scheduleForm, students, studentRows, studentDetails, reports, reportRows, settings, staffPage, inviteForm, accessForm, notifications,
        esc, money, date, stamp, heading, empty, button, link, facts, list, form, field, select, textArea, metric, stock, status, moves, transitionLabels,
        reservedStatus, orderActions, orderRows, pickupFacts, studentName, inventoryRecords, studentRecords, cover };
})();
