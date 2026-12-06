(() => {
    let csrfToken = null;
    let refreshingSession = null;

    class ApiError extends Error {
        constructor(status, error = {}) {
            super(error.message || (status ? "The request could not be completed." : "BookTimer could not be reached. Try again."));
            this.status = status;
            this.code = error.code || "";
            this.fields = error.fields || {};
        }
    }

    async function send(path, method, body, token) {
        const url = new URL(path, window.location.origin);
        if (url.origin !== window.location.origin || !url.pathname.startsWith("/api/")) {
            throw new ApiError(0, { message: "Use a BookTimer API path." });
        }
        const headers = { Accept: "application/json" };
        if (body !== undefined) headers["Content-Type"] = "application/json";
        if (token) headers["X-CSRF-Token"] = token;
        let response;
        try {
            response = await fetch(url, {
                method, headers, credentials: "same-origin", cache: "no-store", redirect: "error",
                body: body === undefined ? undefined : JSON.stringify(body),
            });
        } catch {
            throw new ApiError(0);
        }
        if (response.status === 204) return null;
        let result;
        try {
            result = await response.json();
        } catch {
            throw new ApiError(response.status);
        }
        if (!response.ok) throw new ApiError(response.status, result?.error || {});
        return result.data;
    }

    function expires(error) {
        if (error.status !== 401 || error.code !== "AUTH_REQUIRED") return;
        csrfToken = null;
        window.location.replace("/login");
    }

    function acceptSession(data) {
        if (typeof data?.csrfToken !== "string" || !/^[0-9a-f]{64}$/.test(data.csrfToken)) throw new ApiError(200);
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

    async function request(path, { method = "GET", body, authenticated = true } = {}) {
        const write = authenticated && !["GET", "HEAD"].includes(method);
        if (write && !csrfToken) await session();
        try {
            return await send(path, method, body, write ? csrfToken : null);
        } catch (error) {
            // The CSRF gate rejects the request before any mutation. Recover after cookie rotation.
            if (write && error.code === "CSRF_REJECTED") {
                await session();
                try {
                    return await send(path, method, body, csrfToken);
                } catch (retryError) {
                    expires(retryError);
                    throw retryError;
                }
            }
            if (authenticated) expires(error);
            throw error;
        }
    }

    function destination(data) {
        if (data?.destination === "/student/" || data?.destination === "/provider/") return data.destination;
        throw new ApiError(200, { message: "BookTimer could not open the account portal." });
    }

    window.BookTimerApi = Object.freeze({
        request, session, destination,
        async signIn(body) {
            return acceptSession(await request("/api/auth/login", { method: "POST", body, authenticated: false }));
        },
        async signOut() {
            await request("/api/auth/logout", { method: "POST" });
            csrfToken = null;
            window.location.replace("/login");
        },
    });
})();
