// Fictional fixtures for the offline review only. No session or account is created.
(() => {
    const samplePassword = "BookTimerDemo!";
    const destinations = new Map([
        ["student@example.test", "Student portal"],
        ["provider@example.test", "Management portal"],
        ["owner@example.test", "Management portal with Staff & Access Management"],
    ]);

    window.BookTimerAuthPreview = {
        samples: {
            login: { email: "student@example.test", password: samplePassword },
            register: {
                "full-name": "Jamie Sample", "student-id": "DEMO-1042", email: "new-student@example.test",
                course: "Information Technology", "year-level": "2", section: "A",
                password: "Fictional registration passphrase", "confirm-password": "Fictional registration passphrase",
            },
        },
        async submit(mode, { email, password }) {
            // Let the loading state render during this local simulation.
            await new Promise((resolve) => setTimeout(resolve, 220));
            if (mode === "register") {
                return { success: true, message: "Registration preview complete. Try the fictional account on the sign-in page." };
            }
            const destination = destinations.get(email.trim().toLowerCase());
            if (destination && password === samplePassword) {
                const role = email.trim().toLowerCase().split("@")[0];
                return { success: true, message: `Sample sign-in complete. Intended destination: ${destination}.`, studentPreview: role === "student", managementPreview: role === "student" ? "" : role };
            }
            return { success: false, message: "These details did not match a sample sign-in. Use Fill sample details to try again." };
        },
    };
})();
