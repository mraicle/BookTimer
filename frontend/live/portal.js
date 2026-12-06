(() => {
    const api = window.BookTimerApi;
    const theme = window.BookTimerTheme;
    const content = document.getElementById("account-content");
    const actions = document.getElementById("account-actions");
    const status = document.getElementById("portal-status");
    const signOut = document.getElementById("sign-out");
    const studentPortal = document.body.dataset.portal === "student";
    const themeChoices = document.getElementById("portal-theme");
    let checking = false;
    let endingSession = false;

    function displayStatus(message) {
        window.BookTimerComponents.announce(status, message);
    }

    function hideAccount() {
        content.hidden = true;
        actions.hidden = true;
    }

    async function refreshAccount(syncAppearance = false) {
        if (checking || endingSession) return;
        checking = true;
        try {
            const session = await api.session();
            if (studentPortal !== (session.account.role === "student")) {
                hideAccount();
                window.location.replace(api.destination(session));
                return;
            }
            const { fullName, role, appearance } = session.account;
            document.getElementById("account-greeting").textContent = "Welcome, " + fullName;
            document.getElementById("account-menu-name").textContent = fullName;
            document.getElementById("account-role").textContent = role[0].toUpperCase() + role.slice(1);
            document.getElementById("account-initials").textContent = fullName.split(/\s+/).slice(0, 2)
                .map((part) => Array.from(part)[0] || "").join("").toUpperCase();
            document.getElementById("portal-availability").textContent = studentPortal
                ? "Catalog, study plans and orders will open when their live pages are connected."
                : "Inventory, orders, pickups and staff tools will open when their live pages are connected.";
            if (syncAppearance) theme.set(appearance);
            content.hidden = false;
            actions.hidden = false;
            displayStatus("");
        } catch (error) {
            hideAccount();
            displayStatus(error.message + " Reload this page to try again.");
        } finally {
            checking = false;
        }
    }

    signOut.addEventListener("click", async () => {
        if (endingSession) return;
        endingSession = true;
        signOut.setAttribute("aria-disabled", "true");
        displayStatus("Signing out…");
        try {
            await api.signOut();
            hideAccount();
        } catch (error) {
            displayStatus(error.message);
        } finally {
            endingSession = false;
            signOut.removeAttribute("aria-disabled");
        }
    });

    themeChoices.addEventListener("change", async (event) => {
        if (!event.target.matches("input[type=radio]")) return;
        const appearance = event.target.value;
        themeChoices.disabled = true;
        try {
            await api.request("/api/profile/appearance", { method: "PATCH", body: { appearance } });
            displayStatus("");
        } catch (error) {
            displayStatus("Appearance could not be saved. " + error.message);
        } finally {
            themeChoices.disabled = false;
        }
    });

    window.addEventListener("pagehide", hideAccount);
    window.addEventListener("pageshow", (event) => { if (event.persisted) refreshAccount(true); });
    document.addEventListener("visibilitychange", () => {
        if (!document.hidden) refreshAccount();
    });
    refreshAccount(true);
})();
