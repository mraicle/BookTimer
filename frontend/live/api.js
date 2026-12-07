(() => {
    let csrfToken = null;
    let refreshingSession = null;
    let boundAccount = null;
    let ended = false;

    class ApiError extends Error {
        constructor(status, error = {}) {
            super(error.message || (status ? "The request could not be completed." : "BookTimer could not be reached. Try again."));
            this.status = status;
            this.code = error.code || "";
            this.fields = error.fields || {};
            this.quote = error.quote;
            this.bookId = error.bookId;
        }
    }

    async function send(path, method, body, token, envelope = false) {
        const url = new URL(path, window.location.origin);
        if (url.origin !== window.location.origin || !url.pathname.startsWith("/api/")) {
            throw new ApiError(0, { message: "Use a BookTimer API path." });
        }
        if (ended) throw new ApiError(401, { code: "AUTH_REQUIRED" });
        const headers = { Accept: "application/json" };
        if (boundAccount !== null) headers["X-BookTimer-Account"] = String(boundAccount);
        const binary = body instanceof Blob;
        if (body !== undefined) headers["Content-Type"] = binary ? body.type : "application/json";
        if (token) headers["X-CSRF-Token"] = token;
        let response;
        try {
            response = await fetch(url, {
                method, headers, credentials: "same-origin", cache: "no-store", redirect: "error",
                signal: AbortSignal.timeout(12000),
                body: binary || body === undefined ? body : JSON.stringify(body),
            });
        } catch {
            throw new ApiError(0);
        }
        if (ended) throw new ApiError(401, { code: "AUTH_REQUIRED" });
        if (response.status === 204) return null;
        let result;
        try {
            result = await response.json();
        } catch {
            throw new ApiError(response.status);
        }
        if (!response.ok) throw new ApiError(response.status, result?.error || {});
        return envelope ? result : result.data;
    }

    function endSession(reason, destination = "/login") {
        if (ended) return;
        ended = true;
        csrfToken = null;
        window.dispatchEvent(new CustomEvent("booktimer:session-ended", { detail: reason }));
        window.location.replace(destination);
    }

    function expires(error) {
        if (error.code === "ACCOUNT_CHANGED") endSession("account-changed", "/");
        else if (error.status === 401 && error.code === "AUTH_REQUIRED") endSession("expired");
    }

    function acceptSession(data) {
        if (typeof data?.csrfToken !== "string" || !/^[0-9a-f]{64}$/.test(data.csrfToken)) throw new ApiError(200);
        if (boundAccount !== null && data.account?.id !== boundAccount) {
            throw new ApiError(401, { code: "ACCOUNT_CHANGED", message: "The signed-in account has changed." });
        }
        csrfToken = data.csrfToken;
        return data;
    }

    function session() {
        if (!refreshingSession) {
            refreshingSession = send("/api/auth/me", "GET").then(acceptSession).catch((error) => {
                expires(error);
                throw error;
            }).finally(() => { refreshingSession = null; });
        }
        return refreshingSession;
    }

    async function request(path, { method = "GET", body, authenticated = true, envelope = false } = {}) {
        const write = authenticated && !["GET", "HEAD"].includes(method);
        if (write && !csrfToken) await session();
        try {
            return await submit(csrfToken);
        } catch (error) {
            // The CSRF gate rejects the request before any mutation. Recover after cookie rotation.
            if (write && error.code === "CSRF_REJECTED") {
                await session();
                try {
                    return await submit(csrfToken);
                } catch (retryError) {
                    expires(retryError);
                    throw retryError;
                }
            }
            if (authenticated) expires(error);
            throw error;
        }

        async function submit(token) {
            const result = await send(path, method, body, write ? token : null, envelope);
            if (write && !ended && !path.startsWith("/api/notifications") && path !== "/api/orders/quote" &&
                path !== "/api/auth/logout" && path !== "/api/auth/change-password") {
                window.dispatchEvent(new Event("booktimer:mutation"));
            }
            return result;
        }
    }

    function destination(data) {
        if (data?.destination === "/student/" || data?.destination === "/provider/") return data.destination;
        throw new ApiError(200, { message: "BookTimer could not open the account portal." });
    }

    window.BookTimerApi = Object.freeze({
        request, session, destination,
        bindAccount(id) {
            boundAccount = id;
            const prefix = "booktimer.student.cart.";
            try {
                for (const key of Object.keys(sessionStorage)) {
                    if (key.startsWith(prefix) && key !== prefix + id) sessionStorage.removeItem(key);
                }
            } catch { /* Storage is optional. */ }
        },
        async signIn(body) {
            return acceptSession(await request("/api/auth/login", { method: "POST", body, authenticated: false }));
        },
        async signOut() {
            await request("/api/auth/logout", { method: "POST" });
            endSession("logout");
        },
        async changePassword(body) {
            await request("/api/auth/change-password", { method: "POST", body });
            endSession("password-changed");
        },
    });
})();
