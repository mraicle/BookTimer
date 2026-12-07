(() => {
    const live = Boolean(window.StudentPortal);
    const api = window.StudentPortal || window.StudentPreview;
    const html = (value) => String(value ?? "").replace(/[&<>"']/g, (char) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[char]));
    const pesos = new Intl.NumberFormat("en-PH", { style: "currency", currency: "PHP" });
    const money = (cents) => pesos.format(cents / 100);
    const calendar = new Intl.DateTimeFormat("en-PH", { month: "short", day: "numeric", year: "numeric", timeZone: "UTC" });
    const date = (value) => calendar.format(new Date(value));
    const local = new Intl.DateTimeFormat("en-PH", { dateStyle: "medium", timeStyle: "short", timeZone: "Asia/Manila" });
    const dateTime = (value) => value && Number.isFinite(Date.parse(value)) ? local.format(new Date(value)) : "Time unavailable";

    const states = {
        PENDING: ["Pending", "pending", "◷"], CONFIRMED: ["Confirmed", "confirmed", "✓"],
        PREPARING: ["Preparing", "preparing", "↻"], READY_FOR_PICKUP: ["Ready for pickup", "ready", "↗"],
        COMPLETED: ["Completed", "ready", "✓"], CANCELLED: ["Cancelled", "danger", "×"], REJECTED: ["Rejected", "danger", "−"],
    };
    const advice = { BUY_NOW: ["Buy now", "danger"], BUY_BY: ["Buy by", "confirmed"], WAIT_FOR_RESTOCK: ["Wait for restock", "pending"], USE_ALTERNATIVE: ["Use an alternative", "neutral"] };
    const badge = (label, tone, icon = "") => `<span class="badge badge-${tone}">${icon ? `<span aria-hidden="true">${icon}</span>` : ""}${html(label)}</span>`;
    const stock = (book) => {
        const low = live ? book.stockStatus === "low-stock" : book.available <= 5;
        return book.archived ? badge("Archived", "neutral", "−") : book.available ? badge(`${low ? "Low stock · " : ""}${book.available} available`, low ? "pending" : "ready", low ? "◐" : "●") : badge("Out of stock", "neutral", "○");
    };
    const status = (order) => badge(...states[order.status]);
    const button = (label, action, id, tone = "outline", extra = "") => `<button type="button" class="button button-${tone}" data-action="${action}" ${id ? `data-id="${id}"` : ""} ${extra}>${label}</button>`;
    const link = (label, path, tone = "outline") => `<a class="button button-${tone}" href="#${path}">${label}</a>`;
    const title = (heading, detail, actions = "") => `<header class="view-heading"><div><h1 tabindex="-1">${heading}</h1>${detail ? `<p>${detail}</p>` : ""}</div>${actions ? `<div class="button-row">${actions}</div>` : ""}</header>`;
    const empty = (heading, message, action = "") => `<div class="card state-card student-empty"><span class="state-icon" aria-hidden="true"><span class="book-mark"></span></span><h3>${heading}</h3><p class="muted">${message}</p>${action}</div>`;
    function cover(book) {
        const shown = live ? window.BookTimerComponents.isCoverUrl(book.coverUrl) : Boolean(book.coverUrl);
        const image = shown ? `<img class="book-cover" src="${html(book.coverUrl)}" alt="" loading="lazy" data-cover-image>` : "";
        return image + `<div class="book-cover cover-${html(book.cover || "rose")}" aria-hidden="true" data-cover-fallback ${shown ? "hidden" : ""}><div class="cover-book"><span>${html(book.mark || "✦")}</span></div></div>`;
    }
    const adviceLabel = (plan) => plan.action === "BUY_BY" ? `Buy by ${date(plan.latestBuy)}` : advice[plan.action][0];
    const adviceBadge = (plan) => plan.fulfillment?.hasTimelyScheduledReservation
        ? badge("Timely pickup scheduled", "ready", "✓")
        : badge(adviceLabel(plan), advice[plan.action][1]);
    const restock = (book) => book.restockDate ? `<p class="muted">Expected restock ${date(book.restockDate)}</p>` : "";
    const facts = (entries) => `<dl class="facts">${entries.map(([label, value]) => `<div><dt>${label}</dt><dd>${value}</dd></div>`).join("")}</dl>`;
    const days = (value) => `${value} ${Math.abs(value) === 1 ? "day" : "days"}`;
    const loading = (heading) => `<div class="card state-card student-empty" role="status"><span class="state-icon" aria-hidden="true"><span class="spinner"></span></span><h3>${heading}</h3><div class="skeleton" aria-hidden="true"><span></span><span></span></div></div>`;
    const pagination = (paging, action) => paging.total > paging.pageSize ? `<nav class="student-pagination button-row" aria-label="Results pages">${button("Previous", action, paging.page - 1, "outline", paging.page === 1 ? "disabled" : "")}<span>Page ${paging.page} of ${Math.ceil(paging.total / paging.pageSize)}</span>${button("Next", action, paging.page + 1, "outline", paging.page * paging.pageSize >= paging.total ? "disabled" : "")}</nav>` : "";

    function fulfillment(plan) {
        const order = plan.fulfillment;
        if (!order) return plan.latePickup ? '<p class="warning-text">Scheduled pickup is after your latest buy date.</p>' : "";
        const messages = [];
        if (order.hasTimelyScheduledReservation) messages.push(`Collect your reserved copy on ${date(order.earliestPickupDate)}. See My orders for the Manila pickup time and location.`);
        if (order.latePickup) messages.push(`Your earliest upcoming pickup is ${date(order.earliestPickupDate)}, after your latest buy date.`);
        if (order.hasUnscheduledReservation) messages.push("A copy is reserved and awaiting a pickup schedule.");
        if (order.hasOverdueReservation) messages.push("A pickup was missed. Contact the book counter about your reservation.");
        if (order.hasPendingOrder) messages.push("An order is pending confirmation. Its copies are not reserved yet.");
        if (order.completedSincePlanCount) messages.push(`You completed ${order.completedSincePlanCount} ${order.completedSincePlanCount === 1 ? "order" : "orders"} for this title since creating the plan.`);
        return messages.map((message) => `<p class="${order.hasTimelyScheduledReservation ? "muted" : "warning-text"}">${html(message)}</p>`).join("");
    }

    function dashboard() {
        const plans = api.plans().sort((a, b) => a.latestBuy.localeCompare(b.latestBuy));
        const orders = api.data.orders;
        const urgent = plans.filter((plan) => plan.slackDays <= 0 && !plan.fulfillment?.hasTimelyScheduledReservation);
        const ready = orders.filter((order) => order.status === "READY_FOR_PICKUP");
        const stats = [["Study plans", plans.length, "plans", "sage"], ["Urgent books", urgent.length, "plans", "butter"], ["Active orders", live ? api.data.counts.active : orders.filter((order) => api.active(order.status)).length, "orders", "rose"], ["Ready for pickup", live ? api.data.counts.ready : ready.length, "orders", "lavender"]];
        const today = live ? plans[0]?.referenceDate : api.today;
        return title(`Welcome, ${html(api.data.profile.fullName.trim().split(/\s+/)[0])}`, "See what to buy next and keep track of pickup.", link("Browse catalog", "catalog", "primary") + link("Study plans", "plans")) +
            `<div class="dashboard-grid"><section class="card recommendation-panel"><div class="section-heading"><h2>Buying recommendations</h2><span class="book-mark" aria-hidden="true"></span></div>
                ${plans.length ? `<ul class="plain-list action-list">${plans.slice(0, 3).map((plan) => `<li><div>${adviceBadge(plan)}<h3>${html(plan.book.title)}</h3>${plan.fulfillment?.hasTimelyScheduledReservation ? "" : `<p>${html(plan.reason)}</p>`}${fulfillment(plan)}</div>${button("Edit plan", "edit-plan", plan.id)}</li>`).join("")}</ul>${link("All study plans", "plans")}` : `<div class="quiet-state"><h3>Plan your next purchase</h3><p>Choose a catalog title to build your first study plan.</p>${link("Find a book", "catalog")}</div>`}</section>
                <section class="card deadlines-panel"><div class="section-heading"><h2>Upcoming deadlines</h2></div>${plans.some((plan) => plan.effectiveDeadline >= today) ? `<ul class="plain-list deadlines">${plans.filter((plan) => plan.effectiveDeadline >= today).sort((a, b) => a.effectiveDeadline.localeCompare(b.effectiveDeadline)).slice(0, 4).map((plan) => `<li><time datetime="${plan.effectiveDeadline}">${date(plan.effectiveDeadline)}</time><strong>${html(plan.book.title)}</strong></li>`).join("")}</ul>` : '<p class="muted">Deadlines from your study plans will appear here.</p>'}</section></div>
                <div class="student-stats" aria-label="Student activity">${stats.map(([label, number, page, tone]) => `<a href="#${page}" class="summary-card stat-${tone}"><span>${label}</span><strong>${number}</strong></a>`).join("")}</div>
                <section class="card"><div class="section-heading"><h2>Recent orders</h2>${link("My orders", "orders")}</div>${orders.length ? orderRows(orders.slice(0, 3)) : '<p class="muted">Your orders and pickup updates will appear here.</p>'}</section>`;
    }

    function catalog() {
        const courses = [...new Set(api.data.books.filter((book) => !book.archived).map((book) => book.course))];
        return title("Book catalog", "Find titles, check available copies, and plan when to buy.", link("View cart", "cart")) +
            `<form class="card catalog-filters${live ? " live-catalog-filters" : ""}" id="catalog-filters" role="search">
                <div class="field"><label for="book-search">${live ? "Search by title, author, or subject" : "Search by title or author"}</label><input id="book-search" type="search" placeholder="Search books" autocomplete="off" ${live ? 'data-text-limit="150"' : 'maxlength="150"'}></div>
                <div class="field"><label for="availability">Availability</label><select id="availability"><option value="all">Any availability</option>${live ? '<option value="in-stock">In stock</option><option value="low-stock">Low stock</option><option value="out-of-stock">Out of stock</option>' : '<option value="in">In stock</option><option value="out">Out of stock</option>'}</select></div>
                <div class="field"><label for="book-course">Course</label>${live ? '<input id="book-course" type="search" placeholder="Any course" data-text-limit="120" list="catalog-courses"><datalist id="catalog-courses"></datalist>' : `<select id="book-course"><option value="">All courses</option>${courses.map((course) => `<option>${html(course)}</option>`).join("")}</select>`}</div>
                ${live ? '<div class="field"><label for="book-sort">Sort by</label><select id="book-sort"><option value="title">Title</option><option value="newest">Newest</option><option value="price-asc">Price, low to high</option><option value="price-desc">Price, high to low</option></select></div>' : ""}
            </form><div id="catalog-results" aria-busy="false"></div>`;
    }

    function catalogResults({ query, available, course }, paging) {
        if (api.data.catalogState === "error") return empty("The catalog couldn’t load", live ? html(api.data.catalogError) : "Retry to see the current preview titles.", button("Retry catalog", "retry-catalog", null, "primary"));
        if (api.data.catalogState === "loading") return loading("Loading books");
        const listings = api.data.books.filter((book) => !book.archived);
        const filtered = live ? listings : listings.filter((book) => `${book.title} ${book.author}`.toLowerCase().includes(query.trim().toLowerCase()) &&
            (!course || book.course === course) && (available === "all" || (available === "in") === (book.available > 0)));
        if (!listings.length && (!live || !(query.trim() || course.trim() || available !== "all"))) return empty("Nothing on the shelves yet", "Books will appear when the campus book counter adds titles.");
        if (!filtered.length) return empty("No matching books", "Try a different title, author, or filter.", button("Clear filters", "clear-filters"));
        const total = paging?.total ?? filtered.length;
        return `<p class="results-count" role="status">${total} ${total === 1 ? "title" : "titles"}</p><div class="book-grid">${filtered.map((book) =>
            `<article class="card book-card">${cover(book)}<div class="book-card-body"><div>${stock(book)}</div><h2>${html(book.title)}</h2><p class="muted">${html(book.author)}</p>${restock(book)}<strong class="book-price">${money(book.priceCentavos)}</strong><div class="button-row">${button("Details", "book-details", book.id, "outline", `aria-label="Details for ${html(book.title)}"`)}${button("Add to cart", "add-book", book.id, "primary", book.available ? `aria-label="Add ${html(book.title)} to cart"` : "disabled")}</div></div></article>`).join("")}</div>${paging ? pagination(paging, "catalog-page") : ""}`;
    }

    function bookDetails(book) {
        const metadata = [["Subject", book.subject], ["Year level", book.yearLevel], ["Publisher", book.publisher], ["Edition", book.edition], ["ISBN", book.isbn]].filter(([, value]) => value);
        return `<div class="book-detail">${cover(book)}<div>${stock(book)}<p>${html(book.author)}${book.course ? ` · ${html(book.course)}` : ""}</p>${book.description ? `<p>${html(book.description)}</p>` : ""}${restock(book)}<p><strong class="book-price">${money(book.priceCentavos)}</strong></p>${live && metadata.length ? facts(metadata.map(([label, value]) => [label, html(value)])) : ""}</div></div><div class="dialog-actions">${button("Study plan", "new-plan", book.id, "outline", live && book.archived ? "disabled" : "")}${button("Add to cart", "add-book", book.id, "primary", book.available && !book.archived ? "" : "disabled")}</div>`;
    }

    const cartLineItems = (items) => `<ul class="plain-list line-items">${items.map((item) => `<li><div><strong>${html(item.titleSnapshot ?? item.title)}</strong><p>${html(item.authorSnapshot ?? item.author)} · ${item.quantity} × ${money(item.unitPriceCentavos)}</p></div><strong class="number-value">${money(item.lineTotalCentavos ?? item.quantity * item.unitPriceCentavos)}</strong></li>`).join("")}</ul>`;

    function cart() {
        const quote = api.cartQuote();
        const heading = title("Your cart", live ? "Review your order before sending it for confirmation." : "Review a sample order before sending it for confirmation.", link("Back to catalog", "catalog"));
        if (!quote.items.length) return heading + empty("Your cart is empty", live ? "Choose an available book to start an order." : "Choose an available book to start a sample order.", link("Browse catalog", "catalog", "primary"));
        const locked = live && api.submission;
        const rows = quote.items.map((item) => {
            const max = live ? Math.min(item.book.available, 100) : item.book.available;
            const warning = live && !locked && (item.book.archived || item.quantity > max);
            return `<li><div><h3>${html(item.title)}</h3><p class="muted">${html(item.author)} · ${money(item.unitPriceCentavos)} each</p></div>
                ${locked ? `<p>Quantity ${item.quantity}</p>` : `<form class="quantity-row" data-form="quantity" data-id="${item.bookId}" novalidate><div class="field"><label for="quantity-${item.bookId}">Quantity</label><input id="quantity-${item.bookId}" type="number" inputmode="numeric" min="1" max="${max}" step="1" value="${item.quantity}" required aria-describedby="quantity-error-${item.bookId}" ${live && !max ? "disabled" : ""}><p class="field-error" id="quantity-error-${item.bookId}" hidden></p></div><button class="button button-outline" type="submit" ${live && !max ? "disabled" : ""}>Update</button>${button("Remove", "remove-book", item.bookId)}</form>`}
                ${warning ? `<p class="warning-text">${max ? `Only ${max} can be ordered. Update the quantity to continue.` : "This title is unavailable. Remove it to continue."}</p>` : ""}
                <strong class="number-value">${money(item.lineTotalCentavos ?? item.unitPriceCentavos * item.quantity)}</strong></li>`;
        }).join("");
        return heading + `<div class="dashboard-grid cart-layout"><section class="card"><h2>Selected books</h2><ul class="plain-list cart-lines">${rows}</ul></section><section class="card checkout-summary"><h2>Order summary</h2>${facts([[live ? "Estimated total" : "Total", money(quote.totalCentavos)], ["Payment", "Pay upon pickup"]])}<p class="muted">Books are reserved when the provider confirms your order. All items share one pickup schedule.</p>${locked ? '<p class="inline-warning">The previous submission needs a response. Retry it before editing your cart.</p>' : ""}${button(locked ? "Review pending submission" : "Review order", "checkout", null, "primary")}</section></div>`;
    }

    function checkout(quote, error = "", label = "Confirm order") {
        if (live) return `<p id="checkout-feedback" class="inline-warning" role="status" ${error ? "" : "hidden"}>${html(error)}</p>${cartLineItems(quote.items)}${facts([["Total", money(quote.totalCentavos)], ["Payment", "Pay upon pickup"]])}<p>One pickup schedule will be assigned after confirmation. Submitting the order does not reserve stock.</p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Back to cart</button>${button(label, "place-order", null, "primary")}</div>`;
        return `<div id="checkout-feedback" class="inline-warning" role="status" ${error ? "" : "hidden"}>${html(error)}</div>${cartLineItems(quote.items)}${facts([["Total", money(quote.totalCentavos)], ["Payment", "Pay upon pickup"]])}<p>One pickup schedule will be assigned after confirmation. Submitting this sample order does not reserve stock.</p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Keep shopping</button>${button("Confirm sample order", "place-order", null, "primary")}</div><div class="checkout-test">${button("Preview a price change", "price-change")}</div>`;
    }

    function plans() {
        const rows = api.plans();
        const detail = live ? `Plan your purchase around your academic deadline.${rows[0] ? ` Calculated for ${date(rows[0].referenceDate)} in Manila.` : ""}` : `Plan your purchase around your academic deadline. Preview date: ${date(api.today)}.`;
        return title("Study plans", detail, live || api.data.books.some((book) => !book.archived) ? button("New study plan", "new-plan", null, "primary") : "") +
            (rows.length ? `<div class="plan-grid">${rows.map((plan) => `<article class="card plan-card" data-recommendation="${plan.action}"><div class="section-heading"><h2>${html(plan.book.title)}</h2>${adviceBadge(plan)}</div>
                ${fulfillment(plan)}<p class="muted">${plan.fulfillment?.hasTimelyScheduledReservation ? `<strong>New-purchase calculation:</strong> ${html(adviceLabel(plan))}. ` : ""}${html(plan.reason)}</p>
                ${facts([["Original deadline", date(plan.deadlineDate)], ["Effective deadline", date(plan.effectiveDeadline)], ["Required study time", days(plan.studyDays)], [live ? "Confirmed extension (student-reported)" : "Confirmed extension", days(plan.confirmedExtensionDays)], ["Latest buy", date(plan.latestBuy)], ["Slack", days(plan.slackDays)], ["Stock", stock(plan.book)], ...(plan.book.restockDate ? [["Estimated restock", date(plan.book.restockDate)]] : [])])}
                ${plan.slackDays < 0 ? '<p class="inline-warning">Your recommended preparation window has passed.</p>' : ""}${plan.warnings?.includes("RESTOCK_ESTIMATE") ? '<p class="inline-warning">A restock estimate does not guarantee availability.</p>' : ""}${plan.extensionNote ? `<p class="muted">Extension note: ${html(plan.extensionNote)}</p>` : ""}<div class="button-row">${button("Edit plan", "edit-plan", plan.id)}${button("Remove plan", "remove-plan", plan.id)}</div></article>`).join("")}</div>` : empty("No study plans yet", "Use a catalog book to set a deadline and see a buying recommendation.", link("Browse catalog", "catalog", "primary")));
    }

    function planForm(plan, books = api.data.books) {
        const selectedBook = plan.book || api.findBook(plan.bookId);
        const candidates = books.filter((book) => !book.archived);
        return `<form data-form="plan" data-id="${plan.id || 0}" class="student-form" novalidate>
            ${plan.id ? `<p><strong>${html(selectedBook.title)}</strong></p>` : `<div class="field"><label for="plan-book">Book</label><select id="plan-book" required><option value="">Choose a book</option>${candidates.map((book) => `<option value="${book.id}" ${book.id === plan.bookId ? "selected" : ""}>${html(book.title)}</option>`).join("")}</select></div>`}
            <div class="field"><label for="plan-deadline">Academic deadline</label><input id="plan-deadline" type="date" min="1900-01-01" max="2099-12-31" value="${html(plan.deadlineDate)}" required></div>
            <div class="field-pair"><div class="field"><label for="plan-study">Required study days</label><input id="plan-study" type="number" inputmode="numeric" min="0" max="10000" value="${plan.studyDays ?? 0}" required></div><div class="field"><label for="plan-extension">Confirmed extension days</label><input id="plan-extension" type="number" inputmode="numeric" min="0" max="10000" value="${plan.confirmedExtensionDays ?? 0}" required></div></div>
            <div class="field"><label for="plan-note">Extension note (optional)</label><input id="plan-note" type="text" ${live ? 'data-text-limit="240"' : 'maxlength="240"'} value="${html(plan.extensionNote)}"><small class="muted">${live ? "Record only extensions already confirmed outside BookTimer. " : ""}Enter 0 extension days if the deadline already includes the extension.</small></div>
            <p class="field-error" data-form-error role="status"></p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Cancel</button><button class="button button-primary" type="submit">Save plan</button></div></form>`;
    }

    function orderRows(orders) {
        return `<ul class="plain-list order-list">${orders.map((order) => `<li><div><strong>${html(order.orderRef)}</strong><p>${html(order.items.map((item) => item.titleSnapshot ?? item.title).join(", "))}</p><p class="muted">${dateTime(order.createdAt)} · ${money(order.totalCentavos)}</p></div>${status(order)}${button("View order", "order-details", order.id, "outline", `aria-label="View order ${html(order.orderRef)}"`)}</li>`).join("")}</ul>`;
    }

    function orders(filter, dates) {
        const all = api.data.orders;
        const statuses = [["all", "All orders"], ["active", "Active"], ["completed", "Completed"], ["cancelled", "Cancelled"]];
        const heading = title("My orders", "Track confirmation, pickup, and your order history.");
        if (live) return heading + `<div class="card live-order-filters">
            <div class="field order-status-filter"><label for="orders-status">Order status</label><select id="orders-status">${[...statuses, ["rejected", "Rejected"]].map(([key, label]) => `<option value="${key}" ${key === filter ? "selected" : ""}>${label}</option>`).join("")}</select></div>
            <details class="order-date-options" ${dates.from || dates.to ? "open" : ""}><summary>Date range (Manila)<span id="order-date-summary" class="muted">${dates.from || dates.to ? " · Applied" : ""}</span></summary>
                <form class="order-date-filters" data-form="order-dates"><div class="field"><label for="orders-from">From</label><input id="orders-from" type="date" min="1900-01-01" max="2099-12-31" value="${html(dates.from)}"></div><div class="field"><label for="orders-to">To</label><input id="orders-to" type="date" min="1900-01-01" max="2099-12-31" value="${html(dates.to)}" aria-describedby="order-date-error"></div><div class="button-row"><button class="button button-outline" type="submit">Apply dates</button>${button("Clear dates", "clear-order-dates")}</div><p id="order-date-error" class="field-error" role="status" hidden></p></form>
            </details></div><div id="order-results" aria-busy="false"></div>`;
        const controls = `<div class="order-filters" role="group" aria-label="Filter orders">${statuses.map(([key, label]) => `<button class="button button-${key === filter ? "secondary" : "outline"}" type="button" data-action="order-filter" data-filter="${key}" aria-pressed="${key === filter}">${label}</button>`).join("")}</div>`;
        const filtered = all.filter((order) => filter === "all" || (filter === "active" ? api.active(order.status) : order.status.toLowerCase() === filter));
        return heading + controls + (filtered.length ? `<div class="card" id="order-results">${orderRows(filtered)}</div>` : empty(all.length ? "No orders in this view" : "No orders yet", all.length ? "Try another order filter." : "Submitted sample orders will appear here.", all.length ? "" : link("Browse catalog", "catalog", "primary")));
    }

    function orderResults(orders, paging, filtered) {
        return orders.length ? `<div class="card">${orderRows(orders)}</div>${pagination(paging, "orders-page")}` :
            empty(filtered ? "No orders in this view" : "No orders yet", filtered ? "Try another status or date range." : "Your submitted orders will appear here.", filtered ? "" : link("Browse catalog", "catalog", "primary"));
    }

    function historyLabel(event) {
        if (event.eventType === "PICKUP_ASSIGNED") return "Pickup assigned";
        if (event.eventType === "PICKUP_UPDATED") return "Pickup rescheduled";
        return states[event.toStatus ?? event.status]?.[0] || "Order updated";
    }

    function orderDetails(order) {
        const amountDue = live ? order.amountDueCentavos : api.active(order.status) ? order.totalCentavos : 0;
        const payment = live ? [["Amount paid", money(order.amountPaidCentavos)], ["Payment status", { PAID: "Paid", UNPAID: "Awaiting payment at pickup", NOT_DUE: "No payment due" }[order.paymentStatus]]] : [];
        const reason = order.cancellationOrRejectionReason ?? order.reason;
        const canCancel = live ? order.canCancel : api.canCancel(order.status);
        return `<div class="order-detail-status">${status(order)}<p class="muted">Placed ${dateTime(order.createdAt)} (Manila time)</p></div>${cartLineItems(order.items)}${facts([["Original total", money(order.totalCentavos)], ...payment, ["Amount due", money(amountDue)], ["Payment method", "Pay upon pickup"]])}
            <section class="detail-section"><h3>Pickup</h3>${order.pickup ? `<p>${dateTime(order.pickup.scheduledAt)} (Manila time) · ${html(order.pickup.location)}</p><p>${html(order.pickup.instructions)}</p>${order.pickup.state === "OVERDUE" ? '<p class="inline-warning">Pickup is overdue. Contact the book counter about your reserved copies.</p>' : ""}${!api.active(order.status) ? '<p class="muted">Historical pickup schedule.</p>' : ""}` : `<p>${api.active(order.status) ? "A pickup schedule has not been assigned yet." : "No pickup was scheduled."}</p>`}</section>
            <section class="detail-section"><h3>Status history</h3><ol class="timeline">${order.history.map((event) => `<li><strong>${historyLabel(event)}</strong><span>${dateTime(event.createdAt ?? event.at)}</span>${event.pickup ? `<span>${dateTime(event.pickup.scheduledAt)} · ${html(event.pickup.location)}</span>` : ""}</li>`).join("")}</ol>${reason ? `<p><strong>Reason:</strong> ${html(reason)}</p>` : ""}</section><div class="dialog-actions">${live ? button("Refresh order", "order-details", order.id) : ""}${canCancel ? button("Cancel order", "confirm-cancel", order.id, "danger") : ""}</div>`;
    }

    function profile(edit) {
        const info = api.data.profile;
        const labels = { fullName: "Full name", studentId: "Student ID", email: "Email address", course: "Course or program", yearLevel: "Year level", section: "Section" };
        if (live) return title("Student profile", "View your registered student details.") + `<section class="card profile-card"><h2>Student details</h2>${facts(Object.keys(labels).map((key) => [labels[key], html(info[key])]))}</section>`;
        return title(edit ? "Account settings" : "Student profile", "This profile contains fictional student details.", edit ? link("View profile", "profile") : link("Account settings", "account")) + (edit ? `<form class="card profile-card student-form" data-form="profile" autocomplete="off">${Object.keys(labels).map((key) => `<div class="field"><label for="profile-${key}">${labels[key]}</label><input id="profile-${key}" type="${key === "email" ? "email" : "text"}" value="${html(info[key])}" maxlength="100" ${["studentId", "email"].includes(key) ? "readonly" : "required"}></div>`).join("")}<p class="muted">Sign-in email and student ID are read-only in this preview. Password changes and recovery are unavailable.</p><button class="button button-primary" type="submit">Save preview profile</button></form>` : `<section class="card profile-card"><h2>Student details</h2>${facts(Object.keys(labels).map((key) => [labels[key], html(info[key])]))}</section>`);
    }

    function notifications() {
        const entries = api.data.notifications;
        if (!entries.length) return `<p class="muted">You’re all caught up. Order and restock updates will appear here.</p>`;
        return `${entries.some((item) => !item.read) ? button("Mark all as read", "read-notification") : '<p class="muted">All notifications are read.</p>'}<ul class="plain-list notification-list">${entries.map((item) => `<li><strong>${html(item.title)}</strong>${item.read ? "" : badge("Unread", "confirmed")}<p>${html(item.message)}</p><div class="button-row"><a href="#${item.target}" data-notification="${item.id}">${item.target === "catalog" ? "View catalog" : "View orders"}</a>${item.read ? "" : button("Mark as read", "read-notification", item.id)}</div></li>`).join("")}</ul>`;
    }

    window.StudentViews = { html, button, title, empty, loading, dashboard, catalog, catalogResults, bookDetails, cart, checkout, plans, planForm, orders, orderResults, orderDetails, profile, notifications };
})();
