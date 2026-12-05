// Offline data and operations for the management preview. The C++ API will replace this adapter.
(() => {
    const today = "2026-12-06";
    const now = `${today}T04:00:00Z`;
    const identities = {
        provider: { id: 2, name: "Morgan Rivera", email: "provider@example.test", initials: "MR", role: "Provider" },
        owner: { id: 1, name: "Avery Santos", email: "owner@example.test", initials: "AS", role: "Owner" },
    };
    const reservedStatus = (status) => ["CONFIRMED", "PREPARING", "READY_FOR_PICKUP"].includes(status);
    const active = (status) => status === "PENDING" || reservedStatus(status);
    const moves = {
        PENDING: ["CONFIRMED", "REJECTED", "CANCELLED"],
        CONFIRMED: ["PREPARING", "READY_FOR_PICKUP", "CANCELLED"],
        PREPARING: ["READY_FOR_PICKUP", "CANCELLED"],
        READY_FOR_PICKUP: ["COMPLETED", "CANCELLED"],
    };
    const available = (book) => book.stockOnHand - book.reservedStock;
    const manilaDay = (timestamp) => new Date(Date.parse(timestamp) + 8 * 60 * 60 * 1000).toISOString().slice(0, 10);
    const validDate = (value) => /^\d{4}-\d{2}-\d{2}$/.test(value) && Number.isFinite(Date.parse(value)) && new Date(value).toISOString().startsWith(value);
    const total = (items) => items.reduce((sum, item) => sum + item.quantity * item.unitPriceCentavos, 0);
    const priceCents = (value) => {
        const text = String(value).trim();
        if (!/^\d{1,7}(?:\.\d{1,2})?$/.test(text)) return NaN;
        const [pesos, cents = ""] = text.split(".");
        return Number(pesos) * 100 + Number(cents.padEnd(2, "0"));
    };
    let role = new URLSearchParams(location.search).get("preview") === "owner" ? "owner" : "provider";
    let data;
    let nextBook;
    let nextStaff;
    const identity = () => identities[role];
    const canOperate = () => data.staff.some((person) => person.id === identity().id && person.status === "ACTIVE");
    const canManageStaff = () => role === "owner" && canOperate();
    const bookById = (id) => data.books.find((book) => book.id === id);
    const studentById = (id) => data.students.find((student) => student.id === id);
    const orderById = (id) => data.orders.find((order) => order.id === id);
    const staffById = (id) => canManageStaff() ? data.staff.find((person) => person.id === id) : undefined;
    const snapshot = (id, quantity) => {
        const book = bookById(id);
        return { bookId: id, quantity, titleSnapshot: book.title, authorSnapshot: book.author, unitPriceCentavos: book.priceCentavos };
    };

    function activity(title, detail, route, at = now) {
        data.activity.unshift({ id: data.activity.length + 1, title, detail, route, at, read: false });
    }

    function reset(scenario = "empty") {
        for (const book of data?.books || []) if (book.coverUrl) URL.revokeObjectURL(book.coverUrl);
        data = { scenario, books: [], students: [], orders: [], activity: [], staff: [], accessHistory: [] };
        nextBook = 1;
        nextStaff = 5;
        data.staff.push({ ...identities[role], status: "ACTIVE" });
        if (scenario !== "samples") return;

        data.staff = [
            { ...identities.owner, status: "ACTIVE" }, { ...identities.provider, status: "ACTIVE" },
            { id: 3, name: "Taylor Cruz", role: "Provider", email: "taylor@example.test", status: "DISABLED" },
            { id: 4, role: "Provider", email: "staff-candidate@example.test", status: "INVITED" },
        ];
        data.accessHistory = [{ action: "Invitation recorded · staff-candidate@example.test", actor: identities.owner.name, at: "2026-12-05T02:00:00Z" }];
        const titles = [
            ["Calculus in Practice", "Mara Reyes", 45000, 12, "Mathematics"],
            ["Reading Philippine Literature", "Alma Santos", 32000, 3, "General Education"],
            ["Statistics Field Notes", "Paolo Cruz", 38000, 0, "Mathematics"],
            ["The Research Handbook", "Lina Mercado", 29500, 0, "General Education"],
            ["Campus Writing Guide", "Nina Flores", 21000, 4, "General Education"],
        ];
        data.books = titles.map(([title, author, priceCentavos, stockOnHand, course], index) => ({ id: nextBook++, title, author, priceCentavos, stockOnHand, course, reservedStock: 0, archived: index === 4, restockDate: index === 2 ? "2026-12-08" : "", coverUrl: "", description: "Fictional title for the management preview." }));
        data.students = [
            { id: 1, name: "Jamie Sample", studentId: "DEMO-1042", course: "Information Technology", yearLevel: "2", section: "A" },
            { id: 2, name: "Riley Dizon", studentId: "DEMO-1043", course: "General Education", yearLevel: "1", section: "B" },
            { id: 3, name: "Sam Bautista", studentId: "DEMO-1044", course: "Information Technology", yearLevel: "3", section: "A" },
        ];
        function fixture(id, studentId, status, items, pickupDate, reason = "") {
            const createdAt = "2026-12-04T01:10:00Z";
            const pickup = pickupDate ? { scheduledAt: `${pickupDate}T02:30:00Z`, location: "Campus book counter", instructions: "Bring the order reference." } : null;
            const history = [{ status: "PENDING", detail: "Order submitted", at: createdAt, actor: studentById(studentId).name }];
            const append = (at, state, detail = "") => history.push({ status: state, detail, at, actor: identities.provider.name });
            if (reservedStatus(status) || status === "COMPLETED" || pickup) append("2026-12-04T04:00:00Z", "CONFIRMED");
            if (pickup) append("2026-12-05T01:30:00Z", "", `Pickup assigned at ${pickup.location}`);
            if (["READY_FOR_PICKUP", "COMPLETED"].includes(status)) append("2026-12-05T02:00:00Z", "READY_FOR_PICKUP");
            if (["PREPARING", "CANCELLED", "REJECTED", "COMPLETED"].includes(status)) append(now, status, reason);
            const order = { id, orderRef: `BT-${id}`, studentId, status, createdAt, items, totalCentavos: total(items), pickup, reason, history, paidAt: status === "COMPLETED" ? now : null };
            if (reservedStatus(status)) for (const item of items) bookById(item.bookId).reservedStock += item.quantity;
            return order;
        }
        data.orders = [
            fixture(207, 1, "PENDING", [snapshot(1, 2), snapshot(2, 1)]),
            fixture(206, 2, "PENDING", [snapshot(1, 1), snapshot(3, 1)]),
            fixture(205, 3, "CONFIRMED", [snapshot(1, 1)]),
            fixture(204, 2, "PREPARING", [snapshot(2, 1)]),
            fixture(203, 1, "READY_FOR_PICKUP", [snapshot(1, 1)], "2026-12-07"),
            fixture(202, 2, "COMPLETED", [snapshot(1, 1), snapshot(5, 1)], today),
            fixture(201, 3, "CANCELLED", [snapshot(2, 1)], "2026-12-08", "Student requested cancellation."),
            fixture(200, 1, "REJECTED", [snapshot(3, 1)], null, "The requested copy was unavailable."),
        ];
        activity("Inventory alert", "Statistics Field Notes has no available copies.", "inventory");
        activity("Pickup ready", "BT-203 is ready for the scheduled collection.", "pickups");
        activity("Orders to review", "Two fictional orders are awaiting confirmation.", "orders");
    }

    function setRole(value) {
        if (!Object.hasOwn(identities, value)) return;
        role = value;
        // The development control supplies a fictional actor in an otherwise empty workspace.
        if (!data.staff.some((person) => person.id === identity().id)) data.staff.push({ ...identity(), status: "ACTIVE" });
    }

    function saveBook(id, values, cover) {
        const previous = bookById(id);
        const { title, author, priceCentavos } = values;
        if (!title || !author || !Number.isSafeInteger(priceCentavos) || priceCentavos < 0 || priceCentavos > 100_000_000) return "Enter a title, author, and a price between ₱0 and ₱1,000,000 (up to two decimal places).";
        if (!previous && (!Number.isSafeInteger(values.stockOnHand) || values.stockOnHand < 0 || values.stockOnHand > 1_000_000)) return "Enter a whole on-hand quantity between 0 and 1,000,000.";
        if (values.restockDate && !validDate(values.restockDate)) return "Enter a valid restock date.";
        if (previous && cover !== undefined && previous.coverUrl) URL.revokeObjectURL(previous.coverUrl);
        const coverUrl = cover ?? previous?.coverUrl ?? "";
        if (previous) Object.assign(previous, values, { stockOnHand: previous.stockOnHand, coverUrl });
        else data.books.unshift({ ...values, id: nextBook++, coverUrl, reservedStock: 0, archived: false });
        activity(previous ? "Book updated" : "Book added", title, "inventory");
        return "";
    }

    function adjustStock(id, count, reason) {
        const book = bookById(id);
        if (!reason) return "Enter a reason for the adjustment.";
        if (!Number.isSafeInteger(count) || count < book.reservedStock || count > 1_000_000) return `Enter a whole quantity from ${book.reservedStock} to 1,000,000. On-hand stock cannot fall below reservations.`;
        const oldCount = book.stockOnHand;
        book.stockOnHand = count;
        activity("Stock adjusted", `${book.title}: ${oldCount} → ${count}. ${reason}`, "inventory");
        return "";
    }

    function setRestock(id, date) {
        if (date && !validDate(date)) return "Enter a valid restock date or leave the date empty to clear it.";
        const book = bookById(id);
        book.restockDate = date;
        activity(date ? "Restock estimate updated" : "Restock estimate cleared", book.title, "inventory");
        return "";
    }

    function setArchive(id, archived, reason) {
        if (archived && !reason) return "Enter a reason for archiving this title.";
        const book = bookById(id);
        book.archived = archived;
        activity(archived ? "Book archived" : "Book restored", archived ? `${book.title}. ${reason}` : book.title, "inventory");
        return "";
    }

    function transition(id, expected, target, reason) {
        const order = orderById(id);
        if (!order || order.status !== expected || !moves[expected]?.includes(target)) return "This transition is unavailable for the current order status.";
        if (["CANCELLED", "REJECTED"].includes(target) && !reason) return "Enter a reason to continue.";
        if (target === "READY_FOR_PICKUP" && !order.pickup) return "Assign a pickup date, time, and location before marking this order ready.";
        if (target === "CONFIRMED") {
            const blocked = order.items.find((item) => {
                const book = bookById(item.bookId);
                return !book || book.archived || item.quantity > available(book);
            });
            if (blocked) return `Cannot reserve ${blocked.titleSnapshot}. Check its available stock or archive status. No copies were reserved.`;
            for (const item of order.items) bookById(item.bookId).reservedStock += item.quantity;
        }
        if ((target === "CANCELLED" && reservedStatus(expected)) || target === "COMPLETED") {
            for (const item of order.items) {
                const book = bookById(item.bookId);
                book.reservedStock -= item.quantity;
                if (target === "COMPLETED") book.stockOnHand -= item.quantity;
            }
        }
        if (target === "COMPLETED") order.paidAt = now;
        order.status = target;
        order.reason = reason;
        order.history.push({ status: target, at: now, actor: identity().name, detail: reason });
        activity("Order updated", order.orderRef, "orders");
        return "";
    }

    function schedulePickup(id, date, time, location, instructions) {
        const order = orderById(id);
        if (!order || !reservedStatus(order.status)) return "Pickup can be scheduled for confirmed, preparing, or ready orders.";
        if (!validDate(date) || !/^(?:[01]\d|2[0-3]):[0-5]\d$/.test(time) || !location) return "Enter a valid pickup date, time, and location.";
        const verb = order.pickup ? "Pickup rescheduled" : "Pickup assigned";
        const previous = order.pickup;
        order.pickup = { scheduledAt: new Date(`${date}T${time}:00+08:00`).toISOString(), location, instructions };
        order.history.push({ status: "", detail: `${verb} to ${date} ${time} (Manila) at ${location}.`, beforePickup: previous, pickup: order.pickup, at: now, actor: identity().name });
        activity(verb, order.orderRef, "pickups");
        return "";
    }

    function accessEvent(action, person) {
        data.accessHistory.unshift({ action: `${action} · ${person.email}`, actor: identity().name, at: now });
    }

    function invite(email) {
        if (!canManageStaff()) return "Only the Owner preview can manage staff.";
        if (!/^[^\s@]+@[^\s@]+$/.test(email)) return "Enter a valid fictional email address.";
        if (data.staff.some((person) => person.email === email)) return "This email already has a staff record.";
        const person = { id: nextStaff++, email, role: "Provider", status: "INVITED" };
        data.staff.push(person);
        accessEvent("Invitation recorded", person);
        return "";
    }

    function changeAccess(id, target, reason) {
        const person = staffById(id);
        if (!person) return "Only the Owner preview can manage staff.";
        if (person.role === "Owner" && person.status === "ACTIVE" && data.staff.filter((entry) => entry.role === "Owner" && entry.status === "ACTIVE").length <= 1) return "The last active Owner cannot be disabled or removed.";
        const allowed = target === "DISABLED" ? person.status === "ACTIVE" : target === "REVOKED" && person.role === "Provider" && ["ACTIVE", "DISABLED", "INVITED"].includes(person.status);
        if (!allowed) return "This access change is unavailable for the current status.";
        if (!reason) return "Enter a reason for this access change.";
        person.status = target;
        accessEvent(`${target === "DISABLED" ? "Account disabled" : "Access revoked"} (${reason})`, person);
        return "";
    }

    function report(from = "", to = "") {
        const counts = { completed: 0, pending: 0, active: 0, cancelled: 0, rejected: 0 };
        const popular = new Map();
        let revenue = 0;
        for (const order of data.orders) {
            const eventDate = manilaDay(order.paidAt || (active(order.status) ? order.createdAt : order.history.at(-1).at));
            if ((from && eventDate < from) || (to && eventDate > to)) continue;
            if (active(order.status)) counts.active++;
            if (order.status === "PENDING") counts.pending++;
            if (order.status === "CANCELLED") counts.cancelled++;
            if (order.status === "REJECTED") counts.rejected++;
            if (order.status !== "COMPLETED" || !order.paidAt) continue;
            counts.completed++;
            revenue += order.totalCentavos;
            for (const item of order.items) {
                const existing = popular.get(item.bookId) || { title: item.titleSnapshot, quantity: 0 };
                existing.quantity += item.quantity;
                popular.set(item.bookId, existing);
            }
        }
        const current = data.books.filter((book) => !book.archived);
        return { ...counts, revenue, popular: [...popular.values()].sort((a, b) => b.quantity - a.quantity || a.title.localeCompare(b.title)),
            low: current.filter((book) => available(book) > 0 && available(book) <= 5), out: current.filter((book) => available(book) === 0) };
    }

    reset();
    window.ManagementPreview = { today, active, reservedStatus, moves, available, manilaDay, identity, canOperate, canManageStaff,
        get scenario() { return data.scenario; }, get books() { return data.books; }, get orders() { return data.orders; },
        get students() { return data.students; }, get activity() { return data.activity; },
        staff: () => canManageStaff() ? data.staff : [], accessHistory: () => canManageStaff() ? data.accessHistory : [],
        bookById, studentById, orderById, staffById, reset, setRole, priceCents, saveBook, adjustStock, setRestock, setArchive,
        transition, schedulePickup, invite, changeAccess, report,
        markActivityRead() { data.activity.forEach((entry) => { entry.read = true; }); },
    };
})();
