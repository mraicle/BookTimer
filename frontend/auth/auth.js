(() => {
    const ui = window.BookTimerComponents;
    const preview = window.BookTimerAuthPreview;
    const form = document.getElementById("auth-form");
    const fields = [...form.querySelectorAll("input")];
    const status = document.getElementById("auth-status");
    const studentPreviewLink = document.getElementById("student-preview-link");
    const managementPreviewLink = document.getElementById("management-preview-link");
    const fill = document.getElementById("fill-sample");
    const submit = form.querySelector("[type=submit]");
    const label = submit.querySelector("[data-submit-label]");
    const spinner = submit.querySelector(".spinner");
    const originalLabel = label.textContent;
    const mode = form.dataset.mode;
    const password = document.getElementById("password");
    const confirmation = document.getElementById("confirm-password");
    let submitting = false;

    function report(message, result) {
        if (studentPreviewLink) studentPreviewLink.hidden = true;
        if (managementPreviewLink) managementPreviewLink.hidden = true;
        status.dataset.result = result;
        ui.announce(status, message);
    }

    function clearStatus() {
        if (studentPreviewLink) studentPreviewLink.hidden = true;
        if (managementPreviewLink) managementPreviewLink.hidden = true;
        status.textContent = "";
        delete status.dataset.result;
    }

    function fieldError(input) {
        const name = input.labels[0].textContent.trim().toLowerCase();
        const value = input === password || input === confirmation ? input.value : input.value.trim();
        if (!value) return `Enter your ${name}.`;
        if (input.validity.typeMismatch) return "Enter an email address in the format name@example.com.";
        if (input.id === "student-id" && input.value.includes("@")) return "Enter a student ID without an @ sign.";
        if (input === password && password.minLength > 0) {
            const length = Array.from(input.value).length;
            if (length < password.minLength || length > 256 || /[\u0000-\u001f\u007f-\u009f]/.test(input.value)) {
                return "Use 15 to 256 characters without control characters.";
            }
        }
        if (input === confirmation && input.value !== password.value) return "Enter the same password in both fields.";
        return "";
    }

    function validate(input) {
        const error = fieldError(input);
        const message = document.getElementById(`${input.id}-error`);
        message.textContent = error;
        ui.setFieldError(input, message, Boolean(error));
        return !error;
    }

    function resetPasswords() {
        fields.filter((field) => field.autocomplete.endsWith("password")).forEach((field) => {
            const toggle = form.querySelector(`[data-password-toggle="${field.id}"]`);
            if (field.type === "text") toggle.click();
            field.value = "";
        });
    }

    fields.forEach((input) => {
        input.addEventListener("input", () => {
            if (!submitting) clearStatus();
            if (input.hasAttribute("aria-invalid")) validate(input);
            if (input === password && confirmation?.hasAttribute("aria-invalid")) validate(confirmation);
        });
    });

    fill.addEventListener("click", () => {
        if (submitting) return;
        const sample = preview.samples[mode];
        resetPasswords();
        fields.forEach((input) => {
            input.value = sample[input.id];
            validate(input);
        });
        report("Fictional details filled. Review and submit the form.", "info");
        fields[0].focus();
    });

    function setBusy(busy) {
        submitting = busy;
        form.setAttribute("aria-busy", String(busy));
        [fill, submit].forEach((button) => button.setAttribute("aria-disabled", String(busy)));
        fields.forEach((input) => { input.readOnly = busy; });
        spinner.hidden = !busy;
        label.textContent = busy ? (mode === "login" ? "Signing in…" : "Checking details…") : originalLabel;
    }

    form.addEventListener("submit", async (event) => {
        event.preventDefault();
        if (submitting) return;
        const invalid = fields.filter((field) => !validate(field));
        if (invalid.length) {
            report("Review the highlighted fields.", "error");
            invalid[0].focus();
            return;
        }

        setBusy(true);
        report(mode === "login" ? "Checking sample sign-in." : "Checking the registration preview.", "info");
        try {
            const result = await preview.submit(mode, { email: document.getElementById("email").value, password: password.value });
            resetPasswords();
            report(result.message, result.success ? "success" : "error");
            if (studentPreviewLink && result.studentPreview) studentPreviewLink.hidden = false;
            if (managementPreviewLink && result.managementPreview) {
                managementPreviewLink.querySelector("a").href = `../provider/index.html?preview=${result.managementPreview}`;
                managementPreviewLink.hidden = false;
            }
        } catch {
            resetPasswords();
            report("The preview couldn’t finish. Try again with the sample details.", "error");
        } finally {
            setBusy(false);
        }
    });

    document.getElementById("auth-controls").disabled = false;
    fill.disabled = false;
})();
