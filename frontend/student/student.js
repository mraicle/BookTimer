(() => {
    const api = window.StudentPreview;
    const views = window.StudentViews;
    const ui = window.BookTimerComponents;
    const get = (id) => document.getElementById(id);
    const page = get("student-view");
    const dialog = get("student-dialog");
    const drawer = get("student-navigation");
    const dialogBody = get("student-dialog-body");
    const titles = { overview: "Overview", catalog: "Book catalog", plans: "Study plans", orders: "My orders", cart: "Cart", profile: "Student profile", account: "Account settings" };
    let current;
    let orderFilter = "all";
    let filters = { query: "", available: "all", course: "" };
    let expectedItems;
    let priceChangeUsed;

    function notify(message) {
        const opener = document.activeElement === document.body ? page.querySelector("h1") : document.activeElement;
        ui.showToast(get("student-toast"), message, opener);
        ui.announce(get("student-announcement"), message);
    }

    function updateHeader() {
        const count = api.cartQuote().items.reduce((sum, line) => sum + line.quantity, 0);
        get("cart-count").textContent = count;
        get("cart-link").setAttribute("aria-label", `Cart, ${count} ${count === 1 ? "item" : "items"}`);
        const unread = api.data.notifications.filter((item) => !item.read).length;
        get("unread-dot").hidden = unread === 0;
        get("notification-trigger").setAttribute("aria-label", unread ? `Notifications, ${unread} unread` : "Notifications");
        get("notification-content").innerHTML = views.notifications();
        get("student-menu-name").textContent = api.data.profile.fullName;
        document.querySelector(".avatar").textContent = api.data.profile.fullName.split(/\s+/).slice(0, 2).map((part) => Array.from(part)[0]).join("").toUpperCase();
        get("scenario-label").textContent = api.data.scenario === "samples" ? "Fictional samples loaded. All activity is simulated." : "Empty by default. All activity is simulated.";
    }

    function catalogResults() {
        const results = get("catalog-results");
        if (!results) return;
        results.innerHTML = views.catalogResults(filters);
        results.setAttribute("aria-busy", String(api.data.catalogState === "loading"));
    }

    function render(focus = false) {
        const route = location.hash.slice(1);
        current = Object.hasOwn(titles, route) ? route : "overview";
        document.title = `${titles[current]} · BookTimer student preview`;
        get("current-view").textContent = titles[current];
        for (const link of document.querySelectorAll(".section-nav a")) {
            if (link.hash === `#${current}`) link.setAttribute("aria-current", "page");
            else link.removeAttribute("aria-current");
        }
        const view = { overview: views.dashboard, catalog: views.catalog, plans: views.plans,
            orders: () => views.orders(orderFilter), cart: views.cart, profile: () => views.profile(false), account: () => views.profile(true) };
        page.innerHTML = view[current]();
        if (current === "catalog") {
            get("book-search").value = filters.query;
            get("availability").value = filters.available;
            get("book-course").value = filters.course;
            catalogResults();
        }
        updateHeader();
        if (focus) {
            window.scrollTo(0, 0);
            page.querySelector("h1").focus({ preventScroll: true });
        }
    }

    function go(route) {
        if (location.hash === `#${route}`) render(true);
        else location.hash = route;
    }

    function open(title, content, opener) {
        get("student-dialog-title").textContent = title;
        dialogBody.innerHTML = content;
        dialog.scrollTop = 0;
        if (dialog.open) dialog.querySelector("[data-dialog-close]").focus();
        else ui.showDialog(dialog, opener);
    }

    function showOrder(id, opener) {
        const entry = api.data.orders.find((item) => item.id === id);
        open(`Order ${entry.orderRef}`, views.orderDetails(entry), opener);
    }

    function showPlan(id, edit, opener) {
        const existing = api.data.plans.find((plan) => edit ? plan.id === id : plan.bookId === id);
        open(existing ? "Edit study plan" : "New study plan", views.planForm(existing || { bookId: id }), opener);
    }

    function setQuote(quote) {
        expectedItems = quote.items.map(({ book, ...item }) => item);
    }

    function retryCatalog() {
        const state = api.data;
        state.catalogState = "loading";
        catalogResults();
        get("book-search")?.focus();
        setTimeout(() => {
            if (state !== api.data || state.catalogState !== "loading") return;
            state.catalogState = "ready";
            catalogResults();
            ui.announce(get("student-announcement"), "Catalog loaded.");
        }, 240);
    }

    const actions = {
        samples() {
            api.reset("samples");
            filters = { query: "", available: "all", course: "" };
            orderFilter = "all";
            get("scenario-dialog").close();
            render();
            notify("Fictional scenario loaded.");
        },
        reset() {
            api.reset();
            filters = { query: "", available: "all", course: "" };
            orderFilter = "all";
            get("scenario-dialog").close();
            render();
            notify("Preview reset to the empty state.");
        },
        "catalog-error"() {
            api.data.catalogState = "error";
            get("scenario-dialog").close();
            go("catalog");
        },
        "retry-catalog": retryCatalog,
        "clear-filters"() {
            filters = { query: "", available: "all", course: "" };
            render();
            get("book-search").focus();
        },
        "book-details"(id, trigger) {
            const book = api.findBook(id);
            open(book.title, views.bookDetails(book), trigger);
        },
        "add-book"(id) {
            const line = api.cartQuote().items.find((item) => item.bookId === id);
            const result = api.setQuantity(id, (line?.quantity || 0) + 1);
            updateHeader();
            const message = result.error || "Book added to your sample cart.";
            if (dialog.open) {
                let feedback = get("book-feedback");
                if (!feedback) {
                    feedback = document.createElement("p");
                    feedback.id = "book-feedback";
                    feedback.setAttribute("role", "status");
                    dialogBody.appendChild(feedback);
                }
                feedback.className = result.error ? "inline-warning" : "inline-success";
                ui.announce(feedback, message);
            } else notify(message);
        },
        "remove-book"(id) {
            api.setQuantity(id, 0);
            render(true);
            notify("Book removed from your sample cart.");
        },
        checkout(_id, trigger) {
            const quote = api.cartQuote();
            setQuote(quote);
            priceChangeUsed = false;
            open("Review sample order", views.checkout(quote), trigger);
        },
        "price-change"(_id, trigger) {
            if (priceChangeUsed) return;
            api.previewPriceChange();
            priceChangeUsed = true;
            trigger.setAttribute("aria-disabled", "true");
            const feedback = get("checkout-feedback");
            feedback.hidden = false;
            ui.announce(feedback, "A sample catalog price changed. Confirm to check the quote.");
        },
        "place-order"() {
            const result = api.placeOrder(expectedItems);
            if (result.quote) {
                setQuote(result.quote);
                dialogBody.innerHTML = views.checkout(result.quote, result.error);
                dialogBody.querySelector('[data-action="price-change"]').hidden = true;
                dialogBody.querySelector('[data-action="place-order"]').focus();
                ui.announce(get("checkout-feedback"), result.error);
                render();
                return;
            }
            if (result.error) {
                const feedback = get("checkout-feedback");
                feedback.hidden = false;
                ui.announce(feedback, result.error);
                return;
            }
            dialog.close();
            orderFilter = "all";
            go("orders");
            notify("Sample order submitted. Stock is reserved after confirmation.");
        },
        "new-plan"(id, trigger) { showPlan(id, false, trigger); },
        "edit-plan"(id, trigger) { showPlan(id, true, trigger); },
        "remove-plan"(id, trigger) {
            open("Remove study plan?", `<p>This removes the deadline and recommendation from your preview.</p><div class="dialog-actions"><button class="button button-outline" type="button" data-dialog-close>Keep plan</button>${views.button("Remove plan", "confirm-remove-plan", id, "danger")}</div>`, trigger);
        },
        "confirm-remove-plan"(id) {
            api.removePlan(id);
            dialog.close();
            render(true);
            notify("Study plan removed from the preview.");
        },
        "order-filter"(_id, trigger) {
            orderFilter = trigger.dataset.filter;
            render();
            page.querySelector(`[data-filter="${orderFilter}"]`).focus();
        },
        "order-details": showOrder,
        "confirm-cancel"(id, trigger) {
            open("Cancel this sample order?", `<p>The order will stay in history and the amount due will become zero.</p><form class="student-form" data-form="cancel" data-id="${id}"><div class="field"><label for="cancel-reason">Reason (optional)</label><input id="cancel-reason" type="text" maxlength="240"></div><div class="dialog-actions">${views.button("Keep order", "order-details", id)}<button class="button button-danger" type="submit">Cancel order</button></div></form>`, trigger);
        },
        "read-notification"(id) {
            api.readNotification(id);
            updateHeader();
            get("notification-content").querySelector(id ? `[data-notification="${id}"]` : "[data-notification]")?.focus();
        },
    };

    const forms = {
        quantity(form) {
            const input = form.querySelector("input");
            const message = form.querySelector(".field-error");
            const count = input.valueAsNumber;
            const result = count >= 1 ? api.setQuantity(Number(form.dataset.id), count) : { error: "Enter at least one copy, or use Remove." };
            if (result.error) {
                message.textContent = result.error;
                ui.setFieldError(input, message, true);
                input.focus();
                return;
            }
            render();
            get(input.id).focus();
            notify("Cart quantity updated.");
        },
        plan(form) {
            if (!form.reportValidity()) return;
            const id = Number(form.dataset.id);
            const existing = api.data.plans.find((plan) => plan.id === id);
            const error = api.savePlan({ id, bookId: existing?.bookId || Number(get("plan-book").value),
                deadlineDate: get("plan-deadline").value, studyDays: get("plan-study").valueAsNumber,
                confirmedExtensionDays: get("plan-extension").valueAsNumber, extensionNote: get("plan-note").value.trim() });
            if (error) {
                ui.announce(form.querySelector("[data-form-error]"), error);
                get("plan-book")?.focus();
                return;
            }
            dialog.close();
            go("plans");
            notify("Study plan saved in the preview.");
        },
        cancel(form) {
            const id = Number(form.dataset.id);
            if (!api.cancel(id, get("cancel-reason").value.trim())) return;
            // Reopen the details in place with the terminal state and updated history.
            showOrder(id);
            render();
            ui.announce(get("student-announcement"), "Sample order cancelled. Its details remain in your order history.");
        },
        profile(form) {
            const values = {};
            for (const input of form.querySelectorAll("input:not([readonly])")) {
                if (!input.value.trim()) {
                    input.setCustomValidity("Enter a value for this field.");
                    input.reportValidity();
                    return;
                }
                values[input.id.slice("profile-".length)] = input.value.trim();
            }
            api.saveProfile(values);
            go("profile");
            notify("Fictional profile updated for this visit.");
        },
    };

    document.addEventListener("click", (event) => {
        const trigger = event.target.closest("[data-action]");
        if (trigger && trigger.getAttribute("aria-disabled") !== "true") actions[trigger.dataset.action](Number(trigger.dataset.id || 0), trigger);
        const nav = event.target.closest('a[href^="#"]');
        if (!nav || !Object.hasOwn(titles, nav.hash.slice(1)) || event.ctrlKey || event.metaKey || event.altKey || event.shiftKey || event.button !== 0) return;
        event.preventDefault();
        if (drawer.open) drawer.close();
        if (nav.dataset.notification) api.readNotification(Number(nav.dataset.notification));
        go(nav.hash.slice(1));
    });
    document.addEventListener("submit", (event) => {
        event.preventDefault();
        if (event.target.dataset.form) forms[event.target.dataset.form](event.target);
    });
    document.addEventListener("input", (event) => {
        if (event.target.id === "book-search") {
            filters.query = event.target.value;
            catalogResults();
        }
        if (event.target.matches(".student-form input")) event.target.setCustomValidity("");
    });
    document.addEventListener("change", (event) => {
        if (event.target.id === "availability" || event.target.id === "book-course") {
            filters.available = get("availability").value;
            filters.course = get("book-course").value;
            catalogResults();
        }
        if (event.target.name === "student-theme") window.BookTimerTheme.set(event.target.value);
    });

    get("appearance-dialog").querySelector(`input[value="${window.BookTimerTheme.preference}"]`).checked = true;
    // Refresh the cart if a simulated price update was applied before closing checkout.
    dialog.addEventListener("close", () => {
        if (priceChangeUsed && current === "cart") render();
        priceChangeUsed = false;
        if (document.activeElement === document.body) page.querySelector("h1").focus({ preventScroll: true });
    });
    window.matchMedia("(min-width: 64rem)").addEventListener("change", (event) => {
        if (event.matches && drawer.open) {
            drawer.close();
            document.querySelector('.sidebar [aria-current="page"]')?.focus();
        }
    });
    window.addEventListener("hashchange", () => {
        if (location.hash !== "#main") render(true);
    });
    render();
})();
