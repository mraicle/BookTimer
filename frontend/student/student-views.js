(() => {
    const api = window.StudentPreview;
    const html = (value) => String(value ?? "").replace(/[&<>"']/g, (char) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[char]));
    const pesos = new Intl.NumberFormat("en-PH", { style: "currency", currency: "PHP" });
    const money = (cents) => pesos.format(cents / 100);
    const calendar = new Intl.DateTimeFormat("en-PH", { month: "short", day: "numeric", year: "numeric", timeZone: "UTC" });
    const date = (value) => calendar.format(new Date(value));
    const local = new Intl.DateTimeFormat("en-PH", { dateStyle: "medium", timeStyle: "short", timeZone: "Asia/Manila" });
    const dateTime = (value) => local.format(new Date(value));

    const states = {
        PENDING: ["Pending", "pending", "◷"], CONFIRMED: ["Confirmed", "confirmed", "✓"],
        PREPARING: ["Preparing", "preparing", "↻"], READY_FOR_PICKUP: ["Ready for pickup", "ready", "↗"],
        COMPLETED: ["Completed", "ready", "✓"], CANCELLED: ["Cancelled", "danger", "×"], REJECTED: ["Rejected", "danger", "−"],
    };
    const advice = { BUY_NOW: ["Buy now", "danger"], BUY_BY: ["Buy by", "confirmed"], WAIT_FOR_RESTOCK: ["Wait for restock", "pending"], USE_ALTERNATIVE: ["Use an alternative", "neutral"] };
    const badge = (label, tone, icon = "") => `<span class="badge badge-${tone}">${icon ? `<span aria-hidden="true">${icon}</span>` : ""}${html(label)}</span>`;
    const stock = (book) => book.archived ? badge("Archived", "neutral", "−") : book.available ? badge(`${book.available <= 5 ? "Low stock · " : ""}${book.available} available`, book.available <= 5 ? "pending" : "ready", book.available <= 5 ? "◐" : "●") : badge("Out of stock", "neutral", "○");
    const status = (order) => badge(...states[order.status]);
    const button = (label, action, id, tone = "outline", extra = "") => `<button type="button" class="button button-${tone}" data-action="${action}" ${id ? `data-id="${id}"` : ""} ${extra}>${label}</button>`;
    const link = (label, path, tone = "outline") => `<a class="button button-${tone}" href="#${path}">${label}</a>`;
    const title = (heading, detail, actions = "") => `<header class="view-heading"><div><h1 tabindex="-1">${heading}</h1><p>${detail}</p></div>${actions ? `<div class="button-row">${actions}</div>` : ""}</header>`;
    const empty = (heading, message, action = "") => `<div class="card state-card student-empty"><span class="state-icon" aria-hidden="true"><span class="book-mark"></span></span><h3>${heading}</h3><p class="muted">${message}</p>${action}</div>`;
    const cover = (book) => book.coverUrl
        ? `<img class="book-cover" src="${html(book.coverUrl)}" alt="" loading="lazy">`
        : `<div class="book-cover cover-${html(book.cover)}" aria-hidden="true"><div class="cover-book"><span>${html(book.mark)}</span></div></div>`;
    const adviceBadge = (plan) => badge(plan.action === "BUY_BY" ? `Buy by ${date(plan.latestBuy)}` : advice[plan.action][0], advice[plan.action][1]);
    const restock = (book) => book.restockDate ? `<p class="muted">Expected restock ${date(book.restockDate)}</p>` : "";
    const facts = (entries) => `<dl class="facts">${entries.map(([label, value]) => `<div><dt>${label}</dt><dd>${value}</dd></div>`).join("")}</dl>`;

    function dashboard() {
        const plans = api.plans().sort((a, b) => a.latestBuy.localeCompare(b.latestBuy));
        const orders = api.data.orders;
        const urgent = plans.filter((plan) => plan.slackDays <= 0);
        const ready = orders.filter((order) => order.status === "READY_FOR_PICKUP");
        const stats = [["Study plans", plans.length, "plans", "sage"], ["Urgent books", urgent.length, "plans", "butter"], ["Active orders", orders.filter((order) => api.active(order.status)).length, "orders", "rose"], ["Ready for pickup", ready.length, "orders", "lavender"]];
        return title(`Welcome, ${html(api.data.profile.fullName.trim().split(/\s+/)[0])}`, "See what to buy next and keep track of pickup.", link("Browse catalog", "catalog", "primary") + link("Study plans", "plans")) +
            `<div class="dashboard-grid"><section class="card recommendation-panel"><div class="section-heading"><h2>Buying recommendations</h2><span class="book-mark" aria-hidden="true"></span></div>
                ${plans.length ? `<ul class="plain-list action-list">${plans.slice(0, 3).map((plan) => `<li><div>${adviceBadge(plan)}<h3>${html(plan.book.title)}</h3><p>${html(plan.reason)}</p>${plan.latePickup ? '<p class="warning-text">Scheduled pickup is after your latest buy date.</p>' : ""}</div>${button("Edit plan", "edit-plan", plan.id)}</li>`).join("")}</ul>${link("All study plans", "plans")}` : `<div class="quiet-state"><h3>Plan your next purchase</h3><p>Choose a catalog title to build your first study plan.</p>${link("Find a book", "catalog")}</div>`}</section>
                <section class="card deadlines-panel"><div class="section-heading"><h2>Upcoming deadlines</h2></div>${plans.some((plan) => plan.effectiveDeadline >= api.today) ? `<ul class="plain-list deadlines">${plans.filter((plan) => plan.effectiveDeadline >= api.today).sort((a, b) => a.effectiveDeadline.localeCompare(b.effectiveDeadline)).slice(0, 4).map((plan) => `<li><time datetime="${plan.effectiveDeadline}">${date(plan.effectiveDeadline)}</time><strong>${html(plan.book.title)}</strong></li>`).join("")}</ul>` : '<p class="muted">Deadlines from your study plans will appear here.</p>'}</section></div>
                <div class="student-stats" aria-label="Student activity">${stats.map(([label, number, page, tone]) => `<a href="#${page}" class="summary-card stat-${tone}"><span>${label}</span><strong>${number}</strong></a>`).join("")}</div>
                <section class="card"><div class="section-heading"><h2>Recent orders</h2>${link("My orders", "orders")}</div>${orders.length ? orderRows(orders.slice(0, 3)) : '<p class="muted">Your orders and pickup updates will appear here.</p>'}</section>`;
    }

    function catalog() {
        const courses = [...new Set(api.data.books.filter((book) => !book.archived).map((book) => book.course))];
        return title("Book catalog", "Find titles, check available copies, and plan when to buy.", link("View cart", "cart")) +
            `<form class="card catalog-filters" id="catalog-filters" role="search">
                <div class="field"><label for="book-search">Search by title or author</label><input id="book-search" type="search" placeholder="Search books" autocomplete="off"></div>
                <div class="field"><label for="availability">Availability</label><select id="availability"><option value="all">Any availability</option><option value="in">In stock</option><option value="out">Out of stock</option></select></div>
                <div class="field"><label for="book-course">Course</label><select id="book-course"><option value="">All courses</option>${courses.map((course) => `<option>${html(course)}</option>`).join("")}</select></div>
            </form><div id="catalog-results" aria-busy="false"></div>`;
    }

    function catalogResults({ query, available, course }) {
        if (api.data.catalogState === "error") return empty("The catalog couldn’t load", "Retry to see the current preview titles.", button("Retry catalog", "retry-catalog", null, "primary"));
        if (api.data.catalogState === "loading") return `<div class="card state-card student-empty" role="status"><span class="state-icon" aria-hidden="true"><span class="spinner"></span></span><h3>Loading books</h3><div class="skeleton" aria-hidden="true"><span></span><span></span></div></div>`;
        const listings = api.data.books.filter((book) => !book.archived);
        const filtered = listings.filter((book) => `${book.title} ${book.author}`.toLowerCase().includes(query.trim().toLowerCase()) &&
            (!course || book.course === course) && (available === "all" || (available === "in") === (book.available > 0)));
        if (!listings.length) return empty("Nothing on the shelves yet", "Books will appear when the campus book counter adds titles.");
        if (!filtered.length) return empty("No matching books", "Try a different title, author, or filter.", button("Clear filters", "clear-filters"));
        return `<p class="results-count" role="status">${filtered.length} ${filtered.length === 1 ? "title" : "titles"}</p><div class="book-grid">${filtered.map((book) =>
            `<article class="card book-card">${cover(book)}<div class="book-card-body"><div>${stock(book)}</div><h2>${html(book.title)}</h2><p class="muted">${html(book.author)}</p>${restock(book)}<strong class="book-price">${money(book.priceCentavos)}</strong><div class="button-row">${button("Details", "book-details", book.id, "outline", `aria-label="Details for ${html(book.title)}"`)}${button("Add to cart", "add-book", book.id, "primary", book.available ? `aria-label="Add ${html(book.title)} to cart"` : "disabled")}</div></div></article>`).join("")}</div>`;
    }

    function bookDetails(book) {
        return `<div class="book-detail">${cover(book)}<div>${stock(book)}<p>${html(book.author)} · ${html(book.course)}</p><p>${html(book.description)}</p>${restock(book)}<p><strong class="book-price">${money(book.priceCentavos)}</strong></p></div></div><div class="dialog-actions">${button("Study plan", "new-plan", book.id)}${button("Add to cart", "add-book", book.id, "primary", book.available && !book.archived ? "" : "disabled")}</div>`;
    }

    const cartLineItems = (items) => `<ul class="plain-list line-items">${items.map((item) => `<li><div><strong>${html(item.title)}</strong><p>${html(item.author)} · ${item.quantity} × ${money(item.unitPriceCentavos)}</p></div><strong class="number-value">${money(item.quantity * item.unitPriceCentavos)}</strong></li>`).join("")}</ul>`;

    function cart() {
        const quote = api.cartQuote();
        return title("Your cart", "Review a sample order before sending it for confirmation.", link("Back to catalog", "catalog")) +
            (quote.items.length ? `<div class="dashboard-grid cart-layout"><section class="card"><h2>Selected books</h2><ul class="plain-list cart-lines">${quote.items.map((item) => `<li><div><h3>${html(item.title)}</h3><p class="muted">${html(item.author)} · ${money(item.unitPriceCentavos)} each</p></div><form class="quantity-row" data-form="quantity" data-id="${item.bookId}" novalidate><div class="field"><label for="quantity-${item.bookId}">Quantity</label><input id="quantity-${item.bookId}" type="number" inputmode="numeric" min="1" max="${item.book.available}" step="1" value="${item.quantity}" required aria-describedby="quantity-error-${item.bookId}"><p class="field-error" id="quantity-error-${item.bookId}" hidden></p></div><button class="button button-outline" type="submit">Update</button>${button("Remove", "remove-book", item.bookId)}</form><strong class="number-value">${money(item.unitPriceCentavos * item.quantity)}</strong></li>`).join("")}</ul></section><section class="card checkout-summary"><h2>Order summary</h2>${facts([["Total", money(quote.totalCentavos)], ["Payment", "Pay upon pickup"]])}<p class="muted">Books are reserved when the provider confirms your order. All items share one pickup schedule.</p>${button("Review order", "checkout", null, "primary")}</section></div>` : empty("Your cart is empty", "Choose an available book to start a sample order.", link("Browse catalog", "catalog", "primary")));
    }

    function checkout(quote, error = "") {
        return `<div id="checkout-feedback" class="inline-warning" role="status" ${error ? "" : "hidden"}>${html(error)}</div>${cartLineItems(quote.items)}${facts([["Total", money(quote.totalCentavos)], ["Payment", "Pay upon pickup"]])}<p>One pickup schedule will be assigned after confirmation. Submitting this sample order does not reserve stock.</p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Keep shopping</button>${button("Confirm sample order", "place-order", null, "primary")}</div><div class="checkout-test">${button("Preview a price change", "price-change")}</div>`;
    }

    function plans() {
        const rows = api.plans();
        return title("Study plans", `Plan your purchase around your academic deadline. Preview date: ${date(api.today)}.`, api.data.books.some((book) => !book.archived) ? button("New study plan", "new-plan", null, "primary") : "") +
            (rows.length ? `<div class="plan-grid">${rows.map((plan) => `<article class="card plan-card"><div class="section-heading"><h2>${html(plan.book.title)}</h2>${adviceBadge(plan)}</div><p class="muted">${html(plan.reason)}</p>${facts([["Original deadline", date(plan.deadlineDate)], ["Effective deadline", date(plan.effectiveDeadline)], ["Required study days", plan.studyDays], ["Confirmed extension", `${plan.confirmedExtensionDays} days`], ["Latest buy", date(plan.latestBuy)], ["Slack", `${plan.slackDays} days`], ["Stock", stock(plan.book)], ...(plan.book.restockDate ? [["Estimated restock", date(plan.book.restockDate)]] : [])])}${plan.slackDays < 0 ? '<p class="inline-warning">Your recommended preparation window has passed.</p>' : ""}${plan.latePickup ? '<p class="inline-warning">A scheduled pickup for this book is after your latest buy date.</p>' : ""}${plan.extensionNote ? `<p class="muted">Extension note: ${html(plan.extensionNote)}</p>` : ""}<div class="button-row">${button("Edit plan", "edit-plan", plan.id)}${button("Remove plan", "remove-plan", plan.id)}</div></article>`).join("")}</div>` : empty("No study plans yet", "Use a catalog book to set a deadline and see a buying recommendation.", link("Browse catalog", "catalog", "primary")));
    }

    function planForm(plan) {
        const selectedBook = api.findBook(plan.bookId);
        const candidates = api.data.books.filter((book) => !book.archived);
        return `<form data-form="plan" data-id="${plan.id || 0}" class="student-form" novalidate>
            ${plan.id ? `<p><strong>${html(selectedBook.title)}</strong></p>` : `<div class="field"><label for="plan-book">Book</label><select id="plan-book" required><option value="">Choose a book</option>${candidates.map((book) => `<option value="${book.id}" ${book.id === plan.bookId ? "selected" : ""}>${html(book.title)}</option>`).join("")}</select></div>`}
            <div class="field"><label for="plan-deadline">Academic deadline</label><input id="plan-deadline" type="date" min="1900-01-01" max="2099-12-31" value="${html(plan.deadlineDate)}" required></div>
            <div class="field-pair"><div class="field"><label for="plan-study">Required study days</label><input id="plan-study" type="number" inputmode="numeric" min="0" max="10000" value="${plan.studyDays ?? 0}" required></div><div class="field"><label for="plan-extension">Confirmed extension days</label><input id="plan-extension" type="number" inputmode="numeric" min="0" max="10000" value="${plan.confirmedExtensionDays ?? 0}" required></div></div>
            <div class="field"><label for="plan-note">Extension note (optional)</label><input id="plan-note" type="text" maxlength="240" value="${html(plan.extensionNote)}"><small class="muted">Enter 0 extension days if the deadline already includes the extension.</small></div>
            <p class="field-error" data-form-error role="status"></p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Cancel</button><button class="button button-primary" type="submit">Save plan</button></div></form>`;
    }

    function orderRows(orders) {
        return `<ul class="plain-list order-list">${orders.map((order) => `<li><div><strong>${html(order.orderRef)}</strong><p>${html(order.items.map((item) => item.title).join(", "))}</p><p class="muted">${dateTime(order.createdAt)} · ${money(order.totalCentavos)}</p></div>${status(order)}${button("View order", "order-details", order.id, "outline", `aria-label="View order ${html(order.orderRef)}"`)}</li>`).join("")}</ul>`;
    }

    function orders(filter) {
        const all = api.data.orders;
        const filtered = all.filter((order) => filter === "all" || (filter === "active" ? api.active(order.status) : order.status.toLowerCase() === filter));
        return title("My orders", "Track confirmation, pickup, and your order history.") +
            `<div class="order-filters" role="group" aria-label="Filter orders">${[["all", "All orders"], ["active", "Active"], ["completed", "Completed"], ["cancelled", "Cancelled"]].map(([key, label]) => `<button class="button button-${key === filter ? "secondary" : "outline"}" type="button" data-action="order-filter" data-filter="${key}" aria-pressed="${key === filter}">${label}</button>`).join("")}</div>${filtered.length ? `<div class="card" id="order-results">${orderRows(filtered)}</div>` : empty(all.length ? "No orders in this view" : "No orders yet", all.length ? "Try another order filter." : "Submitted sample orders will appear here.", all.length ? "" : link("Browse catalog", "catalog", "primary"))}`;
    }

    function orderDetails(order) {
        const amountDue = api.active(order.status) ? money(order.totalCentavos) : money(0);
        return `<div class="order-detail-status">${status(order)}<p class="muted">Placed ${dateTime(order.createdAt)} (Manila time)</p></div>${cartLineItems(order.items)}${facts([["Original total", money(order.totalCentavos)], ["Amount due", amountDue], ["Payment method", "Pay upon pickup"]])}
            <section class="detail-section"><h3>Pickup</h3>${order.pickup ? `<p>${dateTime(order.pickup.scheduledAt)} (Manila time) · ${html(order.pickup.location)}</p><p>${html(order.pickup.instructions)}</p>${!api.active(order.status) ? '<p class="muted">Historical pickup schedule.</p>' : ""}` : `<p>${api.active(order.status) ? "A pickup schedule has not been assigned yet." : "No pickup was scheduled."}</p>`}</section>
            <section class="detail-section"><h3>Status history</h3><ol class="timeline">${order.history.map((event) => `<li><strong>${states[event.status][0]}</strong><span>${dateTime(event.at)}</span></li>`).join("")}</ol>${order.reason ? `<p><strong>Reason:</strong> ${html(order.reason)}</p>` : ""}</section>${api.canCancel(order.status) ? `<div class="dialog-actions">${button("Cancel order", "confirm-cancel", order.id, "danger")}</div>` : ""}`;
    }

    function profile(edit) {
        const info = api.data.profile;
        const labels = { fullName: "Full name", studentId: "Student ID", email: "Email address", course: "Course or program", yearLevel: "Year level", section: "Section" };
        return title(edit ? "Account settings" : "Student profile", "This profile contains fictional student details.", edit ? link("View profile", "profile") : link("Account settings", "account")) + (edit ? `<form class="card profile-card student-form" data-form="profile" autocomplete="off">${Object.keys(labels).map((key) => `<div class="field"><label for="profile-${key}">${labels[key]}</label><input id="profile-${key}" type="${key === "email" ? "email" : "text"}" value="${html(info[key])}" maxlength="100" ${["studentId", "email"].includes(key) ? "readonly" : "required"}></div>`).join("")}<p class="muted">Sign-in email and student ID are read-only in this preview. Password changes and recovery are unavailable.</p><button class="button button-primary" type="submit">Save preview profile</button></form>` : `<section class="card profile-card"><h2>Student details</h2>${facts(Object.keys(labels).map((key) => [labels[key], html(info[key])]))}</section>`);
    }

    function notifications() {
        const entries = api.data.notifications;
        if (!entries.length) return `<p class="muted">You’re all caught up. Order and restock updates will appear here.</p>`;
        return `${entries.some((item) => !item.read) ? button("Mark all as read", "read-notification") : '<p class="muted">All notifications are read.</p>'}<ul class="plain-list notification-list">${entries.map((item) => `<li><strong>${html(item.title)}</strong>${item.read ? "" : badge("Unread", "confirmed")}<p>${html(item.message)}</p><div class="button-row"><a href="#${item.target}" data-notification="${item.id}">${item.target === "catalog" ? "View catalog" : "View orders"}</a>${item.read ? "" : button("Mark as read", "read-notification", item.id)}</div></li>`).join("")}</ul>`;
    }

    window.StudentViews = { html, button, dashboard, catalog, catalogResults, bookDetails, cart, checkout, plans, planForm, orders, orderDetails, profile, notifications };
})();
