(() => {
    let openDisclosure;
    const toastReturnFocus = new WeakMap();

    function disclosureParts(disclosure) {
        const trigger = disclosure.querySelector("[data-disclosure-trigger]");
        return { trigger, panel: document.getElementById(trigger.getAttribute("aria-controls")) };
    }

    function closeDisclosure(restoreFocus = false) {
        if (!openDisclosure) return;
        const { trigger, panel } = disclosureParts(openDisclosure);
        openDisclosure = undefined;
        panel.hidden = true;
        trigger.setAttribute("aria-expanded", "false");
        if (restoreFocus) trigger.focus();
    }

    function showDisclosure(disclosure) {
        closeDisclosure();
        openDisclosure = disclosure;
        const { trigger, panel } = disclosureParts(disclosure);
        panel.hidden = false;
        trigger.setAttribute("aria-expanded", "true");
        const firstControl = panel.querySelector(":checked") || panel.querySelector("button, a[href], input");
        firstControl?.focus();
    }

    function closeOutsideDisclosure(event) {
        if (openDisclosure && !openDisclosure.contains(event.target)) closeDisclosure();
    }

    document.querySelectorAll("[data-disclosure]").forEach((disclosure) => {
        const { trigger } = disclosureParts(disclosure);
        trigger.addEventListener("click", () => {
            if (openDisclosure === disclosure) closeDisclosure(true);
            else showDisclosure(disclosure);
        });
    });
    document.addEventListener("pointerdown", closeOutsideDisclosure);
    document.addEventListener("focusin", closeOutsideDisclosure);
    document.addEventListener("keydown", (event) => {
        if (event.key !== "Escape" || event.defaultPrevented) return;
        if (openDisclosure) {
            event.preventDefault();
            closeDisclosure(true);
            return;
        }
        const toast = document.querySelector("[data-toast]:not([hidden])");
        if (toast && !document.querySelector("dialog[open]")) dismissToast(toast);
    });

    function showDialog(dialog, opener = document.activeElement) {
        if (dialog.open) return;
        dialog.showModal();
        dialog.addEventListener("close", () => {
            // Leave focus alone if an action explicitly moved it elsewhere.
            if (document.activeElement === document.body || dialog.contains(document.activeElement)) {
                opener?.focus();
            }
        }, { once: true });
    }

    document.addEventListener("click", (event) => {
        const opener = event.target.closest("[data-dialog-open]");
        if (opener) {
            const disclosure = opener.closest("[data-disclosure]");
            const returnTarget = disclosure ? disclosureParts(disclosure).trigger : opener;
            if (disclosure) closeDisclosure(true);
            showDialog(document.getElementById(opener.dataset.dialogOpen), returnTarget);
        }

        if (event.target.closest("[data-dialog-close]")) event.target.closest("dialog").close();

        const toggle = event.target.closest("[data-password-toggle]");
        if (toggle) {
            const input = document.getElementById(toggle.dataset.passwordToggle);
            const reveal = input.type === "password";
            input.type = reveal ? "text" : "password";
            toggle.textContent = reveal ? "Hide" : "Show";
            const label = input.labels[0]?.textContent.trim().toLowerCase() || "password";
            toggle.setAttribute("aria-label", `${toggle.textContent} ${label}`);
        }
    });

    function setFieldError(input, message, invalid) {
        if (invalid) input.setAttribute("aria-invalid", "true");
        else input.removeAttribute("aria-invalid");
        message.hidden = !invalid;
    }

    function announce(region, message) {
        region.replaceChildren(document.createTextNode(message));
    }

    function showToast(toast, message, opener = document.activeElement) {
        toast.querySelector("[data-toast-message]").textContent = message;
        toastReturnFocus.set(toast, opener);
        toast.hidden = false;
    }

    function dismissToast(toast) {
        const focusInside = toast.contains(document.activeElement);
        toast.hidden = true;
        if (focusInside) toastReturnFocus.get(toast)?.focus();
        toastReturnFocus.delete(toast);
    }

    document.querySelectorAll("[data-toast-dismiss]").forEach((button) => {
        button.addEventListener("click", () => dismissToast(button.closest("[data-toast]")));
    });

    window.BookTimerComponents = { showDisclosure, showDialog, setFieldError, announce, showToast };
})();
