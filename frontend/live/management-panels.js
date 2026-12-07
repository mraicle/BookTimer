(() => {
    const v = window.ManagementViews;
    const { esc, money, date, stamp, heading, empty, button, link, facts, list, form, field, textArea, metric, stock, status } = v;
    const dateBounds = 'min="1900-01-01" max="2099-12-31"';
    const roleLabel = (role) => role === "owner" ? "Owner" : "Provider";
    const loading = (label) => `<div class="card state-card manage-empty" role="status"><span class="spinner" aria-hidden="true"></span><h2>${esc(label)}</h2></div>`;

    function pager(pagination, action = "page", section = "") {
        const { page, pageSize, total } = pagination;
        if (page === 1 && total <= pageSize) return "";
        const max = Math.max(1, Math.ceil(total / pageSize));
        const key = `data-section="${section}"`;
        return `<nav class="button-row manage-pages" aria-label="${esc(section || "Results")} pages">${button("Previous", action, page - 1, "outline", `${key} ${page <= 1 ? "disabled" : ""}`)}<span>Page ${page} of ${max}</span>${button("Next", action, page + 1, "outline", `${key} ${page >= max ? "disabled" : ""}`)}</nav>`;
    }

    const count = (total, label) => `<p class="result-count" role="status">${total} ${label}${total === 1 ? "" : "s"}</p>`;
    const inventoryAlerts = (books) => books.length ? list(books.map((book) => `<div><strong>${esc(book.title)}</strong><p>${book.available} available</p></div>${stock(book)}`)) : '<p class="muted">No low-stock or out-of-stock active titles.</p>';
    const shortOrders = (orders) => list(orders.map((order) => `<div><strong>${esc(order.orderRef)}</strong><p>${esc(v.studentName(order))}${order.student ? " · " : ""}${money(order.totalCentavos)}</p>${status(order.status)}</div>${v.orderActions(order)}`));

    function overview({ dashboard, pending, ready, catalog, upcoming }) {
        const { current, today, manilaDate, recentOrders, inventoryAlerts: alerts } = dashboard;
        return heading("Management overview", `Book counter workspace · ${date(manilaDate)} (Manila)`, button("Add book", "add-book", 0, "primary")) +
            `<div class="metric-grid">${metric("Pending orders", current.pendingOrders, "butter")}${metric("Active orders", current.activeOrders, "lavender")}${metric("Ready for pickup", ready.pagination.total, "sage")}${metric("Completed today", today.completedOrders, "rose")}${metric("Catalog titles", catalog.pagination.total)}</div>
            <div class="manage-grid"><section class="card"><div class="manage-section-heading"><h2>Orders to review</h2>${button("Review pending", "pending-orders")}</div>${pending.data.length ? shortOrders(pending.data) : '<p class="muted">No pending orders. New submissions will appear here.</p>'}</section>
            <section class="card"><div class="manage-section-heading"><h2>Stock alerts</h2>${link("Inventory", "inventory")}</div>${inventoryAlerts(alerts)}</section>
            <section class="card"><div class="manage-section-heading"><h2>Upcoming pickups</h2>${link("Pickups", "pickups")}</div>${upcoming.data.length ? pickupRows(upcoming.data) : '<p class="muted">No pickups scheduled.</p>'}</section>
            <section class="card"><h2>Recent orders</h2>${recentOrders.length ? shortOrders(recentOrders) : '<p class="muted">Recent order activity will appear here.</p>'}</section></div>`;
    }

    function records(section, { data, pagination }, filters) {
        const filtered = Object.entries(filters).some(([key, value]) => value && !(key === "state" && value === "all"));
        if (!data.length) {
            const clear = button("Clear filters", "clear-filters");
            if (section === "inventory") return filtered ? empty("No matching titles", "Try broader filters.", clear) : empty("The catalog is empty", "Add a title to start tracking copies and reservations.", button("Add first book", "add-book", 0, "primary"));
            if (section === "students") return filtered ? empty("No matching students", "Try a different name, ID, course, or year level.", clear) : empty("No student records", "Registered students will appear here.");
            return filtered ? empty("No matching orders", "Try a different date range or status.", clear) : empty("No orders yet", "Submitted orders will appear here for review.");
        }
        const body = section === "inventory" ? v.inventoryRecords(data, pagination.total) : section === "students" ? v.studentRecords(data, pagination.total) : count(pagination.total, "order") + `<div class="card records-panel">${v.orderRows(data)}</div>`;
        return body + pager(pagination);
    }

    function pickupRows(orders) {
        return list(orders.map((order) => `<div><h3>${esc(order.orderRef)} · ${esc(v.studentName(order))}</h3>${order.pickup ? v.pickupFacts(order.pickup) : '<p class="muted">Awaiting schedule</p>'}${status(order.status)}${order.pickup?.state === "OVERDUE" ? '<p class="inline-message">Overdue · reservation retained</p>' : ""}</div>
            <div class="button-row">${v.orderActions(order)}${v.reservedStatus(order.status) ? button(order.pickup ? "Reschedule" : "Schedule", "schedule", order.id) : ""}</div>`), "pickup-list");
    }

    function pickups({ upcoming, overdue, needs, closed }) {
        return heading("Pickups", "Schedule and review collections in Manila time.") + `<div class="manage-grid">
            <section class="card"><h2>Upcoming pickups</h2>${upcoming.data.length ? pickupRows(upcoming.data) : '<p class="muted">No upcoming collections.</p>'}${pager(upcoming.pagination, "group-page", "Upcoming pickups")}</section>
            <section class="card"><h2>Needs scheduling</h2>${needs.length ? pickupRows(needs) : '<p class="muted">Reserved orders without a schedule will appear here.</p>'}</section>
            <section class="card"><h2>Overdue pickups</h2>${overdue.data.length ? pickupRows(overdue.data) : '<p class="muted">No overdue pickups.</p>'}${pager(overdue.pagination, "group-page", "Overdue pickups")}</section>
            <section class="card"><div class="manage-section-heading"><h2>Recent pickup history</h2>${link("Orders", "orders")}</div>${closed.length ? pickupRows(closed) : '<p class="muted">Recent terminal orders with pickup details will appear here.</p>'}</section></div>`;
    }

    function studentDetails(student, history) {
        return facts([["Student ID", esc(student.studentId)], ["Course", esc(student.course)], ["Year level", esc(student.yearLevel)], ["Section", esc(student.section)], ["Account", student.active ? "Active" : "Inactive"]]) +
            `<section class="detail-section"><h3>Order history</h3>${history.data.length ? v.orderRows(history.data) : '<p>No orders for this student.</p>'}${pager(history.pagination, "student-page", String(student.id))}</section>`;
    }

    function reports() {
        return heading("Reports", "Review realized sales, current order queues, and inventory needs.") + `<div class="card filter-bar report-filter">${field("reports-from", "From (Manila date)", "", dateBounds, "date")}${field("reports-to", "Through (Manila date)", "", dateBounds, "date")}</div><div id="filter-results"></div>`;
    }

    function reportResults({ range, period, current, popularBooks, popularPagination, inventoryAlerts: alerts }) {
        return `<section aria-labelledby="reports-period"><div class="manage-section-heading"><h2 id="reports-period">Activity in the selected period</h2><p class="muted">${date(range.from)} through ${date(range.to)} (Manila)</p></div>
            <div class="metric-grid reports-metrics">${metric("Realized sales", money(period.realizedRevenueCentavos), "sage")}${metric("Paid orders", period.paidOrders, "sage")}${metric("Completed orders", period.completedOrders, "sage")}${metric("New orders", period.newOrders, "butter")}${metric("Cancelled orders", period.cancelledOrders, "rose")}${metric("Rejected orders", period.rejectedOrders, "rose")}</div>
            <div class="card"><h3>Popular books</h3><p class="muted">Copies collected on completed, paid orders.</p>${popularBooks.length ? list(popularBooks.map((book) => `<strong>${esc(book.title)}${book.archived ? " · Archived" : ""}</strong><span>${book.quantitySold} ${book.quantitySold === 1 ? "copy" : "copies"}</span>`)) : '<p>No collected copies in this date range.</p>'}${pager(popularPagination)}</div></section>
            <section class="report-current" aria-labelledby="reports-current"><div class="manage-section-heading"><h2 id="reports-current">Current operations</h2><p class="muted">Live counts across the catalog and active queues</p></div><div class="manage-grid">
            <div class="card"><h3>Order and pickup queues</h3>${facts([["Pending orders", current.pendingOrders], ["Active orders", current.activeOrders], ["Upcoming pickups", current.upcomingPickups], ["Overdue pickups", current.overduePickups]])}</div>
            <div class="card"><h3>Inventory</h3>${facts([["On hand", current.stockOnHand], ["Reserved", current.reservedStock], ["Available", current.availableStock], ["Low-stock active titles", current.lowStockTitles], ["Out-of-stock active titles", current.outOfStockTitles]])}</div>
            <div class="card manage-wide"><h3>Inventory alerts</h3>${inventoryAlerts(alerts)}</div></div></section>`;
    }

    function settings(account) {
        return heading("Profile settings", "Review your account and appearance preferences.") + `<div class="manage-grid"><section class="card"><h2>Management account</h2>${facts([["Name", esc(account.fullName)], ["Role", roleLabel(account.role)], ["Email", esc(account.email)]])}<div class="button-row"><button class="button button-outline" type="button" data-dialog-open="appearance-dialog">Appearance</button>${button("Sign out", "sign-out")}</div></section>${account.role === "owner" ? `<section class="card"><h2>Staff &amp; Access Management</h2><p>Invite Providers and manage staff access.</p>${link("Manage staff access", "staff", "primary")}</section>` : ""}</div>`;
    }

    function staff({ people, invitations, audit }) {
        const activeOwners = people.filter((person) => person.role === "owner" && person.status === "ACTIVE").length;
        return heading("Staff & Access Management", "Invite Providers, manage account access, and review access history.", button("Invite staff", "invite", 0, "primary")) +
            `<section class="card"><div class="manage-section-heading"><h2>Authorized personnel</h2>${link("Profile settings", "settings")}</div>${list(people.map((person) => {
                const last = person.role === "owner" && person.status === "ACTIVE" && activeOwners === 1;
                const disable = person.status === "ACTIVE" && !last ? button("Disable account", "change-access", person.id, "outline", 'data-target="DISABLE"') : "";
                const restore = person.status === "DISABLED" ? button("Restore access", "change-access", person.id, "outline", 'data-target="RESTORE"') : "";
                const revoke = person.status !== "REVOKED" && !last ? button("Revoke access", "change-access", person.id, "danger", 'data-target="REVOKE"') : "";
                return `<div><strong>${esc(person.fullName)}</strong><p>${roleLabel(person.role)} · ${esc(person.email)}</p>${last ? '<p class="muted">Last active Owner</p>' : ""}</div>${status(person.status)}<div class="button-row">${disable}${restore}${revoke}</div>`;
            }), "staff-list")}</section>
            <section class="card staff-history"><h2>Invitations</h2>${invitations.data.length ? list(invitations.data.map((invite) => `<div><strong>${esc(invite.email)}</strong><p>Expires ${stamp(invite.expiresAt)} (Manila)</p></div>${status(invite.status)}${invite.status === "PENDING" ? button("Revoke invitation", "revoke-invite", invite.id, "danger") : ""}`), "staff-list") : '<p class="muted">No invitations have been issued.</p>'}${pager(invitations.pagination, "group-page", "Invitations")}</section>
            <section class="card staff-history"><h2>Access history</h2>${audit.data.length ? list(audit.data.map((entry) => {
                const actor = people.find((person) => person.id === entry.actorUserId);
                const target = people.find((person) => person.id === entry.accountId);
                const action = entry.action.toLowerCase().replaceAll("_", " ");
                return `<div><strong>${esc(action[0].toUpperCase() + action.slice(1))}</strong><p>${esc(actor?.fullName ?? `Account #${entry.actorUserId}`)} · ${stamp(entry.createdAt)}</p>${entry.accountId ? `<p>Account ${esc(target?.fullName ?? `#${entry.accountId}`)}</p>` : ""}${entry.invitationId ? `<p>Invitation #${entry.invitationId}</p>` : ""}${entry.reason ? `<p>${esc(entry.reason)}</p>` : ""}</div>`;
            })) : '<p class="muted">Invitation and access changes will appear here.</p>'}${pager(audit.pagination, "group-page", "Access history")}</section>`;
    }

    const inviteForm = () => form("invite", 0, `<p>BookTimer creates a one-time activation code. Share it privately with the invited Provider.</p>${field("email", "Staff email", "", 'required maxlength="254" autocomplete="off"', "email")}`, "Issue invitation");
    const accessLabels = { DISABLE: "Disable account", RESTORE: "Restore access", REVOKE: "Revoke access" };
    function accessForm(person, action) {
        const description = { DISABLE: "Existing sessions will be signed out.", RESTORE: "The account can sign in again. Older sessions remain revoked.", REVOKE: "Access is permanently revoked and existing sessions are signed out." }[action];
        return form("access", person.id, `<p>${esc(person.email)} · ${description}</p>${textArea("reason", "Reason", "", true, false)}`, accessLabels[action], action === "RESTORE" ? "primary" : "danger", `data-target="${action}"`);
    }

    const revokeInviteForm = (id) => form("revoke-invite", id, '<p>This code can no longer activate a Provider once it is revoked.</p>' + textArea("reason", "Reason", "", true, false), "Revoke invitation", "danger");
    const inviteReceipt = (invitation) => `<p>Invitation issued for <strong>${esc(invitation.email)}</strong>. It expires ${stamp(invitation.expiresAt)} (Manila).</p><p>Share this code privately with the invited Provider. It is shown only here. The recipient can enter it with their invited email on <strong>/activate</strong>.</p><p><code id="invitation-code" class="invitation-code" tabindex="0" aria-label="One-time activation code"></code></p><div class="dialog-actions"><button class="button button-primary" type="button" data-dialog-close>Done</button></div>`;

    window.ManagementPanels = { loading, overview, records, pickups, studentDetails, reports, reportResults, settings, staff, inviteForm, accessLabels, accessForm, revokeInviteForm, inviteReceipt };
})();
