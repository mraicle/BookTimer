(() => {
    const api = window.BookTimerApi;
    const data = { profile: null, books: [], plans: [], orders: [], catalogState: "loading", counts: {} };
    const active = (status) => ["PENDING", "CONFIRMED", "PREPARING", "READY_FOR_PICKUP"].includes(status);
    const pageSize = 20;
    const maxLines = 50;
    const maxQuantity = 100;
    let storageKey;
    let cart = [];
    let submission = null;

    function list(path, parameters) {
        return api.request(`${path}?${new URLSearchParams(parameters)}`, { envelope: true });
    }

    async function allPages(path) {
        const entries = new Map();
        for (let page = 1; ; page++) {
            const response = await list(path, { page, pageSize });
            for (const entry of response.data) entries.set(entry.id, entry);
            if (!response.data.length || page * pageSize >= response.pagination.total) return [...entries.values()];
        }
    }

    const planView = (plan) => ({ ...plan, ...plan.recommendation, book: { ...plan.book, restockDate: plan.recommendation.restockDate } });
    const plans = async () => (await allPages("/api/study-plans")).map(planView);

    async function dashboard() {
        const [studyPlans, recent, activeOrders, ready] = await Promise.all([
            plans(), list("/api/orders", { pageSize: 3 }),
            list("/api/orders", { status: "ACTIVE", pageSize: 1 }), list("/api/orders", { status: "READY_FOR_PICKUP", pageSize: 1 }),
        ]);
        return { plans: studyPlans, orders: recent.data, counts: { active: activeOrders.pagination.total, ready: ready.pagination.total } };
    }

    function remember() {
        try { sessionStorage.setItem(storageKey, JSON.stringify({ cart, submission })); }
        catch { /* The cart and pending submission remain available in the current page. */ }
    }

    function openCart(accountId) {
        const accountKey = `booktimer.student.cart.${accountId}`;
        if (accountKey === storageKey) return;
        storageKey = accountKey;
        cart = [];
        submission = null;
        try {
            const saved = JSON.parse(sessionStorage.getItem(storageKey));
            if (Array.isArray(saved?.cart)) cart = saved.cart;
            if (saved?.submission?.body?.idempotencyKey) submission = saved.submission;
        } catch { /* Start with an empty cart if the tab has no readable cart. */ }
    }

    function clearCart() {
        cart = [];
        submission = null;
        try { sessionStorage.removeItem(storageKey); } catch { /* The cart is also cleared in memory. */ }
    }

    function closeAccount(discard) {
        if (discard) clearCart();
        storageKey = undefined;
        cart = [];
        submission = null;
        Object.assign(data, { profile: null, books: [], plans: [], orders: [], counts: {} });
    }

    function cartQuote() {
        const items = cart.map(({ book, quantity }) => ({
            book, bookId: book.id, title: book.title, author: book.author, quantity,
            unitPriceCentavos: book.priceCentavos, lineTotalCentavos: book.priceCentavos * quantity,
        }));
        return { items, totalCentavos: items.reduce((total, line) => total + line.lineTotalCentavos, 0) };
    }

    function changeQuantity(book, quantity) {
        if (submission) return "Resolve the previous submission before editing your cart.";
        const exists = cart.some((line) => line.book.id === book.id);
        if (quantity === 0) cart = cart.filter((line) => line.book.id !== book.id);
        else {
            if (!Number.isInteger(quantity) || quantity < 1 || quantity > Math.min(book.available, maxQuantity) || book.archived) {
                return "Choose a whole quantity within the available stock, up to 100 copies.";
            }
            if (!exists && cart.length >= maxLines) return "An order can contain up to 50 different titles.";
            if (exists) cart = cart.map((line) => line.book.id === book.id ? { book, quantity } : line);
            else cart.push({ book, quantity });
        }
        remember();
        return "";
    }

    async function refreshCart() {
        if (submission || !cart.length) return;
        // Refresh the latest limits without discarding anyone's selection.
        const books = await Promise.all(cart.map(async ({ book }) => {
            try { return await api.request(`/api/books/${book.id}`); }
            catch (error) {
                if (error.status === 404) return { ...book, available: 0, archived: true };
                throw error;
            }
        }));
        if (submission) return;
        const byId = new Map(books.map((book) => [book.id, book]));
        cart = cart.map((line) => ({ ...line, book: byId.get(line.book.id) || line.book }));
        remember();
    }

    function acceptQuote(quote) {
        const byId = new Map(quote.items.map((line) => [line.bookId, line]));
        cart = cart.map(({ book, quantity }) => {
            const line = byId.get(book.id);
            return line ? { book: { ...book, priceCentavos: line.unitPriceCentavos, available: line.available }, quantity } : { book, quantity };
        });
        remember();
    }

    function quoteOrder() {
        return api.request("/api/orders/quote", { method: "POST", body: {
            items: cart.map(({ book, quantity }) => ({ bookId: book.id, quantity })),
        } });
    }

    async function placeOrder(quote, key) {
        if (!submission) {
            const items = quote.items.map(({ bookId, quantity, unitPriceCentavos }) => ({
                bookId, quantity, expectedUnitPriceCentavos: unitPriceCentavos,
            }));
            submission = { quote, body: { items, idempotencyKey: key || crypto.randomUUID() } };
            remember();
        }
        try {
            const order = await api.request("/api/orders", { method: "POST", body: submission.body });
            if (!Number.isInteger(order?.id) || !order.orderRef || !Array.isArray(order.history)) {
                throw new Error("BookTimer did not return an order confirmation.");
            }
            clearCart();
            return { order };
        } catch (error) {
            if (error.code === "PRICE_CHANGED" && error.quote) {
                const { idempotencyKey } = submission.body;
                submission = null;
                acceptQuote(error.quote);
                return { revised: error.quote, key: idempotencyKey, message: error.message };
            }
            if (["OUT_OF_STOCK", "BOOK_ARCHIVED", "BOOK_NOT_FOUND", "VALIDATION_ERROR"].includes(error.code)) {
                submission = null;
                remember();
            }
            throw error;
        }
    }

    window.StudentPortal = {
        data, list, allPages, pageSize, dashboard, loadPlans: plans, active, openCart, closeAccount,
        plans: () => data.plans.slice(), findBook: (id) => data.books.find((book) => book.id === id),
        cartQuote, changeQuantity, refreshCart, acceptQuote, quoteOrder, placeOrder,
        get submission() { return submission; },
    };
})();
