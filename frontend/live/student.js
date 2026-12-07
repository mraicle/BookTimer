(() => {
    const api = window.BookTimerApi;
    const student = window.StudentPortal;
    const views = window.StudentViews;
    const ui = window.BookTimerComponents;
    const get = (id) => document.getElementById(id);
    const page = get("student-view");
    const dialog = get("student-dialog");
    const body = get("student-dialog-body");
    const drawer = get("student-navigation");
    const titles = { overview: "Overview", catalog: "Book catalog", plans: "Study plans", orders: "My orders", cart: "Cart", profile: "Student profile" };
    const defaultCatalog = { query: "", available: "all", course: "", sort: "title" };
    let section;
    let catalog = { ...defaultCatalog };
    let catalogPage = 1;
    let orders = { status: "all", from: "", to: "", page: 1 };
    let filterTimer;
    let viewRequest = 0;
    let loadingView = false;
    let dialogRequest = 0;
    let reviewedQuote;
    let checkoutKey;
    let submittingOrder = false;

    function notify(message) {
        ui.showToast(get("student-toast"), message, document.activeElement);
        ui.announce(get("student-announcement"), message);
    }

    function updateCartCount() {
        const total = student.cartQuote().items.reduce((sum, line) => sum + line.quantity, 0);
        get("cart-count").textContent = total;
        get("cart-link").setAttribute("aria-label", `Cart, ${total} ${total === 1 ? "item" : "items"}`);
    }

    function fillCatalogFilters() {
        get("book-search").value = catalog.query;
        get("availability").value = catalog.available;
        get("book-course").value = catalog.course;
        get("book-sort").value = catalog.sort;
    }

    function focusResults(container) {
        container.tabIndex = -1;
        container.focus({ preventScroll: true });
    }

    async function catalogResults(generation, target, foreground) {
        const parameters = { page: catalogPage, pageSize: student.pageSize, q: ui.trimText(catalog.query),
            availability: catalog.available, course: ui.trimText(catalog.course), sort: catalog.sort };
        const hadFocus = target.contains(document.activeElement);
        if (foreground) {
            student.data.catalogState = "loading";
            target.innerHTML = views.catalogResults(catalog);
        }
        target.setAttribute("aria-busy", "true");
        try {
            const { data, pagination } = await student.list("/api/books", parameters);
            if (generation !== viewRequest) return;
            const last = Math.max(1, Math.ceil(pagination.total / pagination.pageSize));
            if (catalogPage > last) {
                catalogPage = last;
                return await catalogResults(generation, target, foreground);
            }
            if (!foreground && (document.querySelector("dialog[open]") || target.contains(document.activeElement.closest("button,a,input,select,textarea")))) return;
            student.data.books = data;
            student.data.catalogState = "ready";
            target.innerHTML = views.catalogResults(catalog, pagination);
            const suggestions = new Set([student.data.profile.course, ...data.map((book) => book.course)].filter(Boolean));
            get("catalog-courses").replaceChildren(...[...suggestions].map((course) => new Option(course)));
            if (hadFocus) focusResults(target);
        } catch (error) {
            if (generation !== viewRequest) return;
            if (!foreground) throw error;
            student.data.catalogState = "error";
            student.data.catalogError = error.message;
            target.innerHTML = views.catalogResults(catalog);
            if (hadFocus) focusResults(target);
        } finally {
            if (generation === viewRequest) target.setAttribute("aria-busy", "false");
        }
    }

    async function orderResults(generation, target, foreground) {
        const hadFocus = target.contains(document.activeElement);
        if (foreground) target.innerHTML = views.loading("Loading orders");
        target.setAttribute("aria-busy", "true");
        try {
            const filters = { status: orders.status.toUpperCase(), page: orders.page, pageSize: student.pageSize };
            if (orders.from) filters.from = orders.from;
            if (orders.to) filters.to = orders.to;
            const { data, pagination } = await student.list("/api/orders", filters);
            if (generation !== viewRequest) return;
            const last = Math.max(1, Math.ceil(pagination.total / pagination.pageSize));
            if (orders.page > last) {
                orders.page = last;
                return await orderResults(generation, target, foreground);
            }
            if (!foreground && (document.querySelector("dialog[open]") || target.contains(document.activeElement.closest("button,a,input,select,textarea")))) return;
            target.innerHTML = views.orderResults(data, pagination, orders.status !== "all" || orders.from || orders.to);
            if (hadFocus) focusResults(target);
        } catch (error) {
            if (generation !== viewRequest) return;
            if (!foreground) throw error;
            target.innerHTML = views.empty("Orders couldn’t load", views.html(error.message), views.button("Retry orders", "retry-view"));
            if (hadFocus) focusResults(target);
        } finally {
            if (generation === viewRequest) target.setAttribute("aria-busy", "false");
        }
    }

    function focusHeading() {
        page.querySelector("h1")?.focus({ preventScroll: true });
    }

    async function refresh(foreground = true, focus = false) {
        const generation = ++viewRequest;
        const route = section;
        loadingView = true;
        try {
            if (route === "catalog") return await catalogResults(generation, get("catalog-results"), foreground);
            if (route === "orders") return await orderResults(generation, get("order-results"), foreground);
            if (foreground) {
                page.innerHTML = views.title(titles[route], "") + views.loading("Loading " + titles[route].toLowerCase());
                if (focus) focusHeading();
            }
            let content;
            if (route === "overview") {
                const snapshot = await student.dashboard();
                if (generation !== viewRequest) return;
                Object.assign(student.data, snapshot);
                content = views.dashboard();
            } else if (route === "plans") {
                const plans = await student.loadPlans();
                if (generation !== viewRequest) return;
                student.data.plans = plans;
                content = views.plans();
            } else if (route === "cart") {
                await student.refreshCart();
                content = views.cart();
            } else content = views.profile(false);
            const checkoutFocused = route === "cart" && document.activeElement?.dataset.action === "checkout";
            if (generation !== viewRequest || (!foreground && (document.querySelector("dialog[open]") ||
                (page.contains(document.activeElement.closest("button,a,input,select,textarea")) && !checkoutFocused)))) return;
            const restore = focus && (document.activeElement === document.body || page.contains(document.activeElement));
            const headingFocused = document.activeElement === page.querySelector("h1");
            page.innerHTML = content;
            if (checkoutFocused) page.querySelector('[data-action="checkout"]')?.focus();
            else if (restore || headingFocused) focusHeading();
        } catch (error) {
            if (generation !== viewRequest) return;
            if (!foreground) throw error;
            page.innerHTML = views.title(titles[route], "") + views.empty("This page couldn’t load", views.html(error.message), views.button("Retry", "retry-view"));
            if (focus) focusHeading();
        } finally {
            if (generation === viewRequest) loadingView = false;
        }
    }

    function render(focus = false) {
        clearTimeout(filterTimer);
        const hash = location.hash.slice(1);
        section = Object.hasOwn(titles, hash) ? hash : "overview";
        document.title = `${titles[section]} · BookTimer`;
        get("current-view").textContent = titles[section];
        for (const link of document.querySelectorAll(".section-nav a")) {
            if (link.hash === `#${section}`) link.setAttribute("aria-current", "page");
            else link.removeAttribute("aria-current");
        }
        if (section === "catalog") {
            page.innerHTML = views.catalog();
            fillCatalogFilters();
        } else if (section === "orders") page.innerHTML = views.orders(orders.status, orders);
        if (focus) {
            window.scrollTo(0, 0);
            if (section === "catalog" || section === "orders") focusHeading();
        }
        return refresh(true, focus);
    }

    function go(route) {
        if (location.hash === `#${route}`) render(true);
        else location.hash = route;
    }

    function open(title, content, opener) {
        get("student-dialog-title").textContent = title;
        body.innerHTML = content;
        dialog.scrollTop = 0;
        if (dialog.open) dialog.querySelector("[data-dialog-close]").focus();
        else ui.showDialog(dialog, opener);
    }

    async function loadDialog(title, opener, load) {
        const generation = ++dialogRequest;
        open(title, views.loading("Loading details"), opener);
        try {
            const result = await load();
            if (generation === dialogRequest && dialog.open) {
                result.onReady?.();
                open(result.title, result.content);
            }
        } catch (error) {
            if (generation === dialogRequest && dialog.open) {
                body.innerHTML = views.empty("This couldn’t load", views.html(error.message), '<button class="button button-outline" type="button" data-dialog-close>Close</button>');
            }
        }
    }

    function showOrder(order, opener) {
        open(`Order ${order.orderRef}`, views.orderDetails(order), opener);
    }

    function showFeedback(message, tone = "warning") {
        let feedback = get("checkout-feedback") || get("book-feedback");
        if (!feedback) {
            feedback = document.createElement("p");
            feedback.id = "book-feedback";
            feedback.setAttribute("role", "status");
            body.appendChild(feedback);
        }
        feedback.hidden = false;
        feedback.className = `inline-${tone}`;
        ui.announce(feedback, message);
    }

    const actions = {
        "retry-view": () => refresh(),
        "retry-catalog": () => refresh(),
        "clear-filters"() {
            catalog = { ...defaultCatalog };
            catalogPage = 1;
            fillCatalogFilters();
            get("book-search").focus();
            return refresh();
        },
        "catalog-page"(id) { catalogPage = id; return refresh(); },
        "orders-page"(id) { orders.page = id; return refresh(); },
        "clear-order-dates"(_id, trigger) {
            get("orders-from").value = "";
            get("orders-to").value = "";
            return forms["order-dates"](trigger.form);
        },
        "book-details"(id, trigger) {
            return loadDialog("Book details", trigger, async () => {
                const book = await api.request(`/api/books/${id}`);
                return { title: book.title, content: views.bookDetails(book) };
            });
        },
        async "add-book"(id) {
            const book = await api.request(`/api/books/${id}`);
            const item = student.cartQuote().items.find((line) => line.bookId === id);
            const error = student.changeQuantity(book, (item?.quantity || 0) + 1);
            updateCartCount();
            const message = error || "Book added to your cart.";
            if (dialog.open) showFeedback(message, error ? "warning" : "success");
            else notify(message);
        },
        "remove-book"(id) {
            const item = student.cartQuote().items.find((line) => line.bookId === id);
            if (!item) return;
            const error = student.changeQuantity(item.book, 0);
            if (error) return notify(error);
            page.innerHTML = views.cart();
            focusHeading();
            updateCartCount();
            notify("Book removed from your cart.");
        },
        checkout(_id, trigger) {
            if (submittingOrder) return;
            checkoutKey = null;
            reviewedQuote = null;
            return loadDialog("Review order", trigger, async () => {
                const pending = student.submission;
                const quote = pending ? pending.quote : await student.quoteOrder();
                return { title: "Review order", onReady: () => {
                    if (!pending) student.acceptQuote(quote);
                    reviewedQuote = quote;
                }, content: views.checkout(quote,
                    pending ? "The previous request did not return a confirmed result. Retry the same submission." : "",
                    pending ? "Retry submission" : "Confirm order") };
            });
        },
        async "place-order"(_id, trigger) {
            if (submittingOrder || !reviewedQuote) return;
            submittingOrder = true;
            trigger.setAttribute("aria-disabled", "true");
            body.setAttribute("aria-busy", "true");
            showFeedback("Submitting your order…");
            try {
                const result = await student.placeOrder(reviewedQuote, checkoutKey);
                if (result.revised) {
                    if (!dialog.open || !body.contains(trigger)) return;
                    reviewedQuote = result.revised;
                    checkoutKey = result.key;
                    body.innerHTML = views.checkout(result.revised, result.message, "Accept updated prices and order");
                    body.querySelector('[data-action="place-order"]').focus();
                    return;
                }
                updateCartCount();
                orders = { status: "all", from: "", to: "", page: 1 };
                go("orders");
                if (!dialog.open || body.contains(trigger)) showOrder(result.order, trigger);
                notify(`Order ${result.order.orderRef} received. Stock is reserved after confirmation.`);
            } catch (error) {
                if (student.submission) {
                    trigger.textContent = "Retry submission";
                    if (dialog.open && body.contains(trigger)) showFeedback(`${error.message} Retry this submission to check its result without creating a duplicate.`);
                    else notify(error.message);
                } else {
                    reviewedQuote = null;
                    trigger.disabled = true;
                    const item = student.cartQuote().items.find((line) => line.bookId === error.bookId);
                    const message = item ? `${item.title} — ${error.message}` : error.message;
                    if (dialog.open && body.contains(trigger)) showFeedback(`${message} Return to the cart to check quantities and review again.`);
                    else notify(error.message);
                }
            } finally {
                submittingOrder = false;
                body.removeAttribute("aria-busy");
                trigger.removeAttribute("aria-disabled");
                if (!dialog.open && section === "cart") refresh();
            }
        },
        "new-plan"(id, trigger) {
            return loadDialog("New study plan", trigger, async () => {
                const books = await student.allPages("/api/books");
                const content = books.length ? views.planForm({ bookId: id }, books) : views.empty("No books available for a plan", "Choose a title once the book counter adds it.");
                return { title: "New study plan", content };
            });
        },
        "edit-plan"(id, trigger) {
            return loadDialog("Edit study plan", trigger, async () => {
                const plan = await api.request(`/api/study-plans/${id}`);
                return { title: "Edit study plan", content: views.planForm(plan) };
            });
        },
        "remove-plan"(id, trigger) {
            open("Remove study plan?", `<form class="student-form" data-form="remove-plan" data-id="${id}"><p>This removes the study plan. Existing orders are retained.</p><p class="field-error" data-form-error role="status"></p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Keep plan</button><button class="button button-danger" type="submit">Remove plan</button></div></form>`, trigger);
        },
        "order-details"(id, trigger) {
            return loadDialog("Order details", trigger, async () => {
                const order = await api.request(`/api/orders/${id}`);
                return { title: `Order ${order.orderRef}`, content: views.orderDetails(order) };
            });
        },
        "confirm-cancel"(id, trigger) {
            open("Cancel this order?", `<form class="student-form" data-form="cancel" data-id="${id}"><p>The order will remain in history and no payment will be due.</p><div class="field"><label for="cancel-reason">Reason (optional)</label><input id="cancel-reason" type="text" data-text-limit="400"></div><p class="field-error" data-form-error role="status"></p><div class="dialog-actions">${views.button("Keep order", "order-details", id)}<button class="button button-danger" type="submit">Cancel order</button></div></form>`, trigger);
        },
        async "sign-out"() {
            await api.signOut();
        },
    };

    async function writeForm(form, write, done) {
        if (!form.reportValidity() || form.getAttribute("aria-busy") === "true") return;
        form.setAttribute("aria-busy", "true");
        const submit = form.querySelector('[type="submit"]');
        const feedback = form.querySelector("[data-form-error]");
        submit.disabled = true;
        ui.announce(feedback, "");
        try { done(await write()); }
        catch (error) { ui.announce(feedback, error.message); }
        finally {
            submit.disabled = false;
            form.removeAttribute("aria-busy");
        }
    }

    const forms = {
        quantity(form, id) {
            const input = form.querySelector("input");
            const item = student.cartQuote().items.find((line) => line.bookId === id);
            const error = student.changeQuantity(item.book, input.valueAsNumber);
            if (error) {
                const message = form.querySelector(".field-error");
                message.textContent = error;
                ui.setFieldError(input, message, true);
                input.focus();
                return;
            }
            page.innerHTML = views.cart();
            get(input.id)?.focus();
            updateCartCount();
            notify("Cart quantity updated.");
        },
        "order-dates"(form) {
            if (!form.reportValidity()) return;
            const from = get("orders-from").value;
            const to = get("orders-to");
            const feedback = get("order-date-error");
            const reversed = Boolean(from && to.value && from > to.value);
            feedback.textContent = reversed ? "The end date must be on or after the start date." : "";
            ui.setFieldError(to, feedback, reversed);
            if (reversed) { to.focus(); return; }
            orders.from = from;
            orders.to = to.value;
            orders.page = 1;
            get("order-date-summary").textContent = from || to.value ? " · Applied" : "";
            return refresh();
        },
        plan(form, id) {
            return writeForm(form, () => {
                const plan = { deadlineDate: get("plan-deadline").value, studyDays: get("plan-study").valueAsNumber,
                    confirmedExtensionDays: get("plan-extension").valueAsNumber, extensionNote: ui.trimText(get("plan-note").value) };
                if (!id) plan.bookId = Number(get("plan-book").value);
                return api.request(id ? `/api/study-plans/${id}` : "/api/study-plans", { method: id ? "PATCH" : "POST", body: plan });
            }, () => {
                if (form.isConnected && dialog.open) dialog.close();
                go("plans");
                notify("Study plan saved.");
            });
        },
        "remove-plan"(form, id) {
            return writeForm(form, () => api.request(`/api/study-plans/${id}`, { method: "DELETE" }), () => {
                if (form.isConnected && dialog.open) dialog.close();
                refresh(true, true);
                notify("Study plan removed.");
            });
        },
        cancel(form, id) {
            return writeForm(form, () => api.request(`/api/orders/${id}/cancel`, { method: "POST", body: { reason: ui.trimText(get("cancel-reason").value) } }), (order) => {
                if (form.isConnected && dialog.open) showOrder(order);
                refresh();
                notify("Order cancelled. Its details remain in your order history.");
            });
        },
    };

    function hideAccount() {
        ++viewRequest;
        ++dialogRequest;
        page.hidden = true;
        get("student-actions").hidden = true;
        if (dialog.open) dialog.close();
    }

    async function start() {
        page.hidden = false;
        page.innerHTML = views.loading("Checking your session");
        try {
            const session = await api.session();
            if (session.account.role !== "student") return location.replace(api.destination(session));
            api.bindAccount(session.account.id);
            displayAccount(session.account);
            student.openCart(session.account.id);
            updateCartCount();
            get("student-actions").hidden = false;
            services.start();
            await render();
        } catch (error) {
            page.innerHTML = views.empty("Your session couldn’t be checked", views.html(error.message), views.button("Retry", "retry-session"));
        }
    }

    document.addEventListener("click", (event) => {
        const trigger = event.target.closest("[data-action]");
        if (trigger && !trigger.disabled && trigger.getAttribute("aria-disabled") !== "true") {
            const action = trigger.dataset.action === "retry-session" ? start : actions[trigger.dataset.action];
            if (!action) return;
            trigger.setAttribute("aria-disabled", "true");
            Promise.resolve().then(() => action(Number(trigger.dataset.id || 0), trigger)).catch((error) => {
                if (dialog.open) showFeedback(error.message);
                else notify(error.message);
            }).finally(() => trigger.removeAttribute("aria-disabled"));
        }
        const nav = event.target.closest('a[href^="#"]');
        if (!nav || !Object.hasOwn(titles, nav.hash.slice(1)) || event.ctrlKey || event.metaKey || event.altKey || event.shiftKey || event.button !== 0) return;
        event.preventDefault();
        if (drawer.open) drawer.close();
        go(nav.hash.slice(1));
    });

    document.addEventListener("submit", (event) => {
        const form = event.target;
        if (form.id === "catalog-filters") {
            event.preventDefault();
            clearTimeout(filterTimer);
            refresh();
        } else if (form.dataset.form) {
            event.preventDefault();
            forms[form.dataset.form](form, Number(form.dataset.id || 0));
        }
    });

    function filterChanged(event) {
        if (!event.target.closest("#catalog-filters") || event.isComposing || !event.target.reportValidity()) return;
        catalog = { query: get("book-search").value, available: get("availability").value,
            course: get("book-course").value, sort: get("book-sort").value };
        catalogPage = 1;
        ++viewRequest;
        clearTimeout(filterTimer);
        filterTimer = setTimeout(() => refresh(), event.target.type === "search" ? 220 : 0);
    }

    page.addEventListener("input", (event) => {
        if (event.target.type === "search") filterChanged(event);
        if (event.target.closest(".order-date-filters")) ui.setFieldError(get("orders-to"), get("order-date-error"), false);
    });
    page.addEventListener("change", (event) => {
        if (event.target.id === "orders-status") {
            orders.status = event.target.value;
            orders.page = 1;
            refresh();
        } else if (event.target.tagName === "SELECT") filterChanged(event);
    });
    dialog.addEventListener("close", () => {
        ++dialogRequest;
        if (document.activeElement === document.body) focusHeading();
        if (section === "cart" && !submittingOrder && !page.hidden) refresh(false).catch((error) => notify(error.message));
    });
    window.matchMedia("(min-width: 64rem)").addEventListener("change", (event) => {
        if (event.matches && drawer.open) {
            drawer.close();
            document.querySelector('.sidebar [aria-current="page"]')?.focus();
        }
    });
    window.addEventListener("hashchange", () => {
        if (student.data.profile && location.hash !== "#main") render(true);
    });
    window.addEventListener("pagehide", hideAccount);
    window.addEventListener("pageshow", (event) => { if (event.persisted) start(); });
    function displayAccount(account) {
        student.data.profile = account;
        get("student-menu-name").textContent = account.fullName;
        get("student-initials").textContent = account.fullName.split(/\s+/).slice(0, 2).map((part) => Array.from(part)[0]).join("").toUpperCase();
    }
    const services = window.BookTimerPortal.connect({
        account: () => student.data.profile,
        saved(account) {
            displayAccount(account);
            if (section === "overview" || section === "profile") refresh();
        },
        appearance: get("student-theme"),
        openResource(kind, id, trigger) { actions[kind === "order" ? "order-details" : "book-details"](id, trigger); },
        refresh() {
            if (page.hidden || loadingView || submittingOrder || document.querySelector("dialog[open]")) return;
            if (["overview", "catalog", "plans", "orders"].includes(section)) return refresh(false);
        },
        clear(reason) {
            hideAccount();
            student.closeAccount(reason === "password-changed" || reason === "account-changed" || (reason === "logout" && !student.submission));
            page.replaceChildren();
            body.replaceChildren();
            get("student-menu-name").textContent = "";
        },
    });
    start();
})();
