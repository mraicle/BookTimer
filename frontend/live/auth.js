(() => {
    const ui = window.BookTimerComponents;
    const api = window.BookTimerApi;
    const form = document.getElementById("auth-form");
    const fields = [...form.querySelectorAll("input")];
    const controls = document.getElementById("auth-controls");
    const status = document.getElementById("auth-status");
    const submit = form.querySelector("[type=submit]");
    const label = submit.querySelector("[data-submit-label]");
    const spinner = submit.querySelector(".spinner");
    const defaultLabel = label.textContent;
    const mode = form.dataset.mode;
    const password = document.getElementById("password");
    const confirmation = document.getElementById("confirm-password");
    const secret = document.getElementById("secret");
    const payloadFields = {
        email: "email", password: "password", "full-name": "fullName", "student-id": "studentId",
        course: "course", "year-level": "yearLevel", section: "section", secret: "secret",
    };
    const textLimits = { email: 254, "full-name": 120, "student-id": 64, course: 120, "year-level": 32, section: 64 };
    let busy = false;
    let completed = false;

    function report(message, result) {
        status.dataset.result = result;
        ui.announce(status, message);
    }

    function fieldValue(field) {
        return field === password || field === confirmation ? field.value : ui.trimText(field.value);
    }

    function fieldError(field) {
        const value = fieldValue(field);
        if (!value) return "This field is required.";
        if (field.validity.typeMismatch) return "Enter a valid email address.";
        const maximum = textLimits[field.id];
        if (maximum && Array.from(value).length > maximum) return "Shorten this value.";
        if (maximum && ui.invalidText(value)) return "Enter valid text without unsupported control characters.";
        if (field.id === "student-id" && value.includes("@")) return "Enter a student ID without an @ sign.";
        if (field === secret && !/^[0-9a-f]{64}$/.test(value)) return "Enter the 64-character activation code.";
        if (field === password && mode !== "login") {
            const length = Array.from(value).length;
            if (length < 15 || length > 256 || ui.invalidText(value)) {
                return "Use 15 to 256 characters without control characters.";
            }
        }
        if (field === confirmation && value !== password.value) return "Enter the same password in both fields.";
        return "";
    }

    function showFieldError(field, error) {
        const message = document.getElementById(field.id + "-error");
        message.textContent = error;
        ui.setFieldError(field, message, Boolean(error));
    }

    function validate(field) {
        const error = fieldError(field);
        showFieldError(field, error);
        return !error;
    }

    function clearSecrets() {
        for (const field of [password, confirmation, secret]) {
            if (!field) continue;
            if (field.type === "text") form.querySelector('[data-password-toggle="' + field.id + '"]')?.click();
            field.value = "";
        }
    }

    for (const field of fields) {
        field.addEventListener("input", () => {
            if (!busy && !completed) {
                status.textContent = "";
                delete status.dataset.result;
            }
            if (field.hasAttribute("aria-invalid")) validate(field);
            if (field === password && confirmation?.hasAttribute("aria-invalid")) validate(confirmation);
        });
    }

    function setBusy(value) {
        busy = value;
        form.setAttribute("aria-busy", String(value));
        submit.setAttribute("aria-disabled", String(value));
        fields.forEach((field) => { field.readOnly = value; });
        spinner.hidden = !value;
        label.textContent = value ? (mode === "login" ? "Signing in…" : mode === "activate" ? "Activating…" : "Registering…") : defaultLabel;
    }

    function finish(message) {
        completed = true;
        form.hidden = true;
        report(message, "success");
        const link = document.createElement("a");
        link.className = "button button-primary";
        link.href = "/login";
        link.textContent = "Continue to sign in";
        status.after(link);
        link.focus();
    }

    form.addEventListener("submit", async (event) => {
        event.preventDefault();
        if (busy || completed) return;
        const invalid = fields.filter((field) => !validate(field));
        if (invalid.length) {
            report("Review the highlighted fields.", "error");
            invalid[0].focus();
            return;
        }
        const body = {};
        for (const field of fields) {
            const key = payloadFields[field.id];
            if (key) body[key] = fieldValue(field);
        }

        setBusy(true);
        report(label.textContent, "info");
        try {
            if (mode === "login") {
                const session = await api.signIn(body);
                window.location.replace(api.destination(session));
            } else {
                const path = mode === "activate" ? "/api/auth/staff/activate" : "/api/auth/register";
                await api.request(path, { method: "POST", body, authenticated: false });
                finish(mode === "activate" ? "Your Provider account is active." : "Your student account is ready.");
            }
        } catch (error) {
            report(error.message || "The request could not be completed.", "error");
            const invalidFields = fields.filter((field) => typeof error.fields?.[payloadFields[field.id]] === "string");
            for (const field of invalidFields) showFieldError(field, error.fields[payloadFields[field.id]]);
            (invalidFields[0] || (error.code === "INVITATION_INVALID" ? secret : password))?.focus();
        } finally {
            clearSecrets();
            setBusy(false);
        }
    });

    window.addEventListener("pagehide", clearSecrets);
    setBusy(false);
    controls.disabled = false;
})();
