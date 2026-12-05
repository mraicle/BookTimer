# BookTimer — repository instructions for Codex

Version 1.0 · 2026-12-05 · Planning baseline

## Read before changing code
- Read `docs/PROJECT_SPEC.md`, `docs/UI_DESIGN.md`, `docs/DATABASE_SCHEMA.md`, `docs/API_SPEC.md` and `docs/ROADMAP.md` before implementation. They are one coordinated specification. If they conflict, flag the conflict rather than inventing behavior. The project owner approves scope and visual changes.
- Phase 0 was verified on Windows: MSYS2 GCC 16.2.0, CMake, Ninja, standalone Asio, Crow v1.3.5 and SQLite; the three smoke-test routes returned 200. Checkpoint `de0eb67` was pushed. Preserve the isolated `setup-test/` and its README instructions. Do not assume this tested persistent storage or authentication.
- These documents do not authorize application implementation. Work only on the phase explicitly requested. For Phase 1, create/review documents only.

## Engineering rules
- C++17 or later is the primary programming language. Crow serves HTTP, APIs and local static frontend; SQLite persists data. Plain HTML/CSS/JS is the frontend. No Firebase, Flask, WebAssembly, extra server or framework unless approved.
- Keep one repo, shared backend and database; keep the student portal and the shared Provider/Owner management portal in the same app. Prefer small readable modules, explicit names, simple comments and beginner-explainable code over complex abstractions.
- Match the existing MSYS2 compiler/architecture. Reuse the verified CMake configuration and pinned Crow release where possible. Pin other dependencies; request approval for new packages or system configuration. Never add a custom cryptographic implementation.
- UI: use shared tokens/components, cream/pastel aesthetic and warm dark mode. No remote CDN/fonts/assets needed at runtime. Respect responsive layouts and reduced motion. Do not redesign approved pages without permission.
- Normal database starts with zero books and zero orders; no fake live listings. Prototype data must be clearly labeled and isolated. Demo fixtures must be opt-in, separate from real data.
- Enforce auth, account status, roles, access permissions, ownership, validation, server prices and state transitions in C++ (not merely in JS). Use prepared SQLite statements, transactions for stock/order writes, foreign keys on each connection. Fail safely; do not expose internal errors or secrets.
- Use secure library-backed password hashing (Argon2id preferred); opaque random session tokens, stored hashed, expiry, logout/revocation, HTTP-only cookie, CSRF defenses, rate limits. Do not store passwords, tokens or credentials in Git, browser localStorage or logs. Public deployment requires HTTPS and review.
- Never delete existing order history as part of cancellation or book archiving. Do not silently mutate quoted order prices. Avoid destructive migrations; preserve data and document backups.
- Do not auto-commit/push, force-push, delete user files, modify system directories, expose ports publicly, or deploy without owner authorization. Do not read or alter SSH private keys. Build/test inside the repo only.

## Workflow per task
1. Inspect working tree and relevant docs; identify current phase and files to change.
2. Implement only the approved scope; reuse existing components. Keep unrelated changes untouched.
3. Build/test relevant behavior; report exact commands, pass/fail and untested cases. Use isolated test databases and fake accounts.
4. Explain changed files and important C++ concepts in beginner-friendly language. Provide manual verification steps, and a suggested Git commit message. Leave committing/pushing to the owner unless explicitly authorized.
5. Update docs only to reflect approved changes; keep a record of assumptions and blockers. Stop at the phase checkpoint; do not automatically start the next phase.
