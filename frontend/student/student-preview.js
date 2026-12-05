// Offline fixtures and simulated responses. Replace this adapter at API integration.
(() => {
    const today = "2026-12-05";
    const profile = { fullName: "Jamie Sample", studentId: "DEMO-1042", email: "student@example.test", course: "Information Technology", yearLevel: "2", section: "A" };
    const books = [
        { id: 1, title: "Calculus in Practice", author: "Mara Reyes", course: "Mathematics", priceCentavos: 45000, available: 8, cover: "rose", mark: "∫", description: "Worked examples for limits, derivatives, and integrals." },
        { id: 2, title: "Reading Philippine Literature", author: "Alma Santos", course: "General Education", priceCentavos: 32000, available: 3, cover: "butter", mark: "Aa", description: "A collection of readings and discussion guides for literature courses." },
        { id: 3, title: "Statistics Field Notes", author: "Paolo Cruz", course: "Mathematics", priceCentavos: 38000, available: 0, restockDate: "2026-12-08", cover: "sage", mark: "σ", description: "An introduction to probability, sampling, and interpreting data." },
        { id: 4, title: "The Research Handbook", author: "Lina Mercado", course: "General Education", priceCentavos: 29500, available: 0, cover: "lavender", mark: "R", description: "A guide to framing questions, evaluating sources, and organizing research." },
    ];
    const day = 86_400_000;
    const dateAt = (date, offset) => new Date(Date.parse(date) + offset * day).toISOString().slice(0, 10);
    const active = (status) => ["PENDING", "CONFIRMED", "PREPARING", "READY_FOR_PICKUP"].includes(status);
    const canCancel = (status) => ["PENDING", "CONFIRMED"].includes(status);
    let data;
    let nextPlanId;
    let nextOrderId;
    let nextNotificationId;

    function reset(scenario = "empty") {
        data = { scenario, catalogState: "ready", profile: { ...profile }, books: [], plans: [], orders: [], cart: [], notifications: [] };
        nextPlanId = 1;
        nextOrderId = 108;
        nextNotificationId = 1;
        if (scenario !== "samples") return;

        data.books = structuredClone(books);
        const deadlines = ["2026-12-09", "2026-12-16", "2026-12-15", "2026-12-13"];
        data.plans = books.map((book, index) => ({ id: nextPlanId++, bookId: book.id, deadlineDate: deadlines[index], studyDays: [6, 4, 5, 3][index], confirmedExtensionDays: index === 2 ? 1 : 0, extensionNote: "" }));
        const fixtureStatuses = ["READY_FOR_PICKUP", "CONFIRMED", "PENDING", "PREPARING", "COMPLETED", "CANCELLED", "REJECTED"];
        data.orders = fixtureStatuses.map((status, index) => {
            const pickup = ["READY_FOR_PICKUP", "COMPLETED"].includes(status)
                ? { scheduledAt: status === "COMPLETED" ? "2026-12-04T02:00:00Z" : "2026-12-07T02:30:00Z", location: "Campus book counter", instructions: "Bring the order reference when you collect your books." }
                : null;
            const history = [{ status: "PENDING", at: "2026-12-03T01:00:00Z" }];
            const isFulfillment = ["CONFIRMED", "PREPARING", "READY_FOR_PICKUP", "COMPLETED"].includes(status);
            if (isFulfillment) history.push({ status: "CONFIRMED", at: "2026-12-03T04:00:00Z" });
            if (status === "COMPLETED") history.push({ status: "READY_FOR_PICKUP", at: "2026-12-04T01:00:00Z" });
            if (!["PENDING", "CONFIRMED"].includes(status)) history.push({ status, at: "2026-12-04T02:15:00Z" });
            const reason = status === "REJECTED" ? "The requested title could not be supplied." : status === "CANCELLED" ? "Cancelled by student." : "";
            return order(107 - index, status, [line(books[index % 2], 1)], { history, pickup, reason });
        });
        notify("Restock estimate", "Statistics Field Notes is expected on December 8.", "catalog");
        notify("Order confirmed", "Order BT-106 has been confirmed.", "orders");
        notify("Pickup scheduled", "Order BT-107 is scheduled for December 7 at 10:30 AM.", "orders");
        notify("Ready for pickup", "Order BT-107 is ready at the campus book counter.", "orders");
    }

    const findBook = (id) => data.books.find((book) => book.id === id);
    const line = (book, quantity) => ({ bookId: book.id, title: book.title, author: book.author, unitPriceCentavos: book.priceCentavos, quantity });
    const total = (items) => items.reduce((sum, item) => sum + item.unitPriceCentavos * item.quantity, 0);
    const timestamp = () => `${today}T03:00:00Z`;

    function order(id, status, items, { history, pickup = null, reason = "" }) {
        return { id, orderRef: `BT-${id}`, status, items, totalCentavos: total(items), createdAt: history[0].at, history, pickup, reason };
    }

    function notify(title, message, target) {
        data.notifications.unshift({ id: nextNotificationId++, title, message, target, read: false });
    }

    function recommendation(plan) {
        const book = findBook(plan.bookId);
        const effectiveDeadline = dateAt(plan.deadlineDate, plan.confirmedExtensionDays);
        const latestBuy = dateAt(effectiveDeadline, -plan.studyDays);
        const slackDays = (Date.parse(latestBuy) - Date.parse(today)) / day;
        let action = "USE_ALTERNATIVE";
        let reason = "No timely restock is listed. Consider borrowing a copy.";
        if (book.archived) reason = "This title is archived. Consider borrowing a copy.";
        else if (book.available > 0) {
            action = slackDays <= 0 ? "BUY_NOW" : "BUY_BY";
            reason = slackDays <= 0 ? "Copies are available and your purchase window is due." : "Copies are available. Allow enough time for pickup and study.";
        } else if (book.restockDate && today <= book.restockDate && book.restockDate <= latestBuy) {
            action = "WAIT_FOR_RESTOCK";
            reason = "The estimated restock fits your study window. Check availability again on that date.";
        }
        // This mock warns for any scheduled active order containing the title.
        const latePickup = data.orders.some((entry) => active(entry.status) && entry.pickup &&
            entry.items.some((item) => item.bookId === book.id) && dateAt(entry.pickup.scheduledAt, 8 / 24) > latestBuy);
        return { ...plan, book, effectiveDeadline, latestBuy, slackDays, action, reason, latePickup };
    }

    function cartQuote() {
        const items = data.cart.map(({ bookId, quantity }) => ({ ...line(findBook(bookId), quantity), book: findBook(bookId) }));
        return { items, totalCentavos: total(items) };
    }

    function setQuantity(id, quantity) {
        const book = findBook(id);
        if (!book || book.archived || !Number.isSafeInteger(quantity) || quantity < 0 || quantity > book.available) {
            return { error: book?.available ? `Choose between 1 and ${book.available} available copies.` : "This book is unavailable." };
        }
        const index = data.cart.findIndex((item) => item.bookId === id);
        if (index >= 0 && quantity === 0) data.cart.splice(index, 1);
        else if (index >= 0) data.cart[index].quantity = quantity;
        else if (quantity > 0) data.cart.push({ bookId: id, quantity });
        return { quantity };
    }

    function placeOrder(expectedItems) {
        const current = cartQuote();
        if (!current.items.length || current.items.some((item) => item.book.archived || item.quantity > item.book.available)) {
            return { error: "Availability changed. Update your cart before submitting." };
        }
        if (JSON.stringify(expectedItems) !== JSON.stringify(current.items.map(({ book, ...item }) => item))) {
            return { error: "Prices changed. Review the updated quote before confirming again.", quote: current };
        }
        const id = nextOrderId++;
        data.orders.unshift(order(id, "PENDING", expectedItems, { history: [{ status: "PENDING", at: timestamp() }] }));
        data.cart = [];
        notify("Order submitted", `Sample order BT-${id} is pending confirmation.`, "orders");
        return { id };
    }

    reset();
    window.StudentPreview = {
        today, active, canCancel, reset, findBook, cartQuote, setQuantity, placeOrder,
        get data() { return data; },
        plans: () => data.plans.map(recommendation),
        savePlan(plan) {
            if (!findBook(plan.bookId) || data.plans.some((entry) => entry.bookId === plan.bookId && entry.id !== plan.id)) {
                return "This book already has a study plan. Edit that plan to change its dates.";
            }
            if (plan.id) data.plans = data.plans.map((entry) => entry.id === plan.id ? plan : entry);
            else data.plans.push({ ...plan, id: nextPlanId++ });
            return "";
        },
        removePlan(id) { data.plans = data.plans.filter((plan) => plan.id !== id); },
        cancel(id, reason) {
            const entry = data.orders.find((item) => item.id === id);
            if (!entry || !canCancel(entry.status)) return false;
            entry.status = "CANCELLED";
            entry.reason = reason || "Cancelled by student.";
            entry.history.push({ status: "CANCELLED", at: timestamp() });
            notify("Order cancelled", `${entry.orderRef} was moved to your order history.`, "orders");
            return true;
        },
        previewPriceChange() {
            const item = data.cart[0];
            if (item) findBook(item.bookId).priceCentavos += 2500;
        },
        readNotification(id) {
            data.notifications.forEach((item) => { if (item.id === id || id === 0) item.read = true; });
        },
        saveProfile(values) { Object.assign(data.profile, values); },
    };
})();
