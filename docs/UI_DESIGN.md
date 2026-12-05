# BookTimer — UI design specification v1.0

## Identity
Soft academic minimalism: warm cream, gentle pastel EARIST-inspired maroon and gold, a touch of cute book-themed illustration. Friendly, legible, fast, not overly corporate, childish or generic AI dashboard. Retain the approved prototype's clear information hierarchy: recommendations before decoration. EARIST seal supplied by owner for institutional context; use an approved local asset unchanged in proportions, subtle size, avoid implying official endorsement. Custom BookTimer book icon and wordmark. Tagline optional: Your little academic companion.

## Shared tokens
| Token | Light | Dark (proposed) |
|---|---|---|
| Canvas | #F9F5EB | #1E191A |
| Surface | #FFFCF7 | #2A2325 |
| Primary action | #914D55 | #914D55 |
| Primary text | #493B38 | #F4E9E3 |
| Muted text | #786B65 | #C6B5B3 |
| Rose accent | #DFC1C4 | #473035 |
| Butter accent | #F3E3AE | #483C29 |
| Sage accent | #E3EADD | #303E32 |
| Border | #E9DDD2 | #4C3D40 |
| Link/focus | #914D55 | #F1B8C1 |

Pastels are surfaces, not low-contrast body text. Use readable status text + icon + label, not color alone. Suggested light status pairs: pending #F3E3AE / #684A1D; confirmed #E8E3F4 / #50436D; preparing #E1E8F0 / #344C66; ready/completed #E3EADD / #3E5D37; cancelled/rejected #F2D9D8 / #80343C. Create corresponding accessible dark variants. Aim WCAG AA contrast for normal text and meaningful UI; test colors in both modes. Do not rely on colors alone. Font: DM Sans or Nunito Sans if licensed local files available, otherwise system sans; no mandatory CDN. Base 15–16px, heading sizes modest, 1.5 line spacing, clear hierarchy, tabular figures for prices. Spacing scale 4/8/12/16/24/32px. Radius 8–16px, restrained subtle shadows and borders; consistent controls. Keep buttons comfortably tappable (~44px), visible focus, labels not just placeholders.

## Layout and themes
- One responsive site with shared header, nav, tokens, components and layouts. Desktop >=1024px sidebar/main, mobile <=767px compact header and navigation (student bottom nav or drawer; provider drawer with essential actions). Tablet fluid. Breakpoints are defaults, tune by content. No horizontal page overflow at 320/375px. Provider tables adapt to stacked cards or explicitly scrollable table regions with action access. Forms stack and dialogs fit viewport on mobile. Auth pages prioritize the form on mobile and use a split form and book-themed branding layout on desktop. Use the BookTimer wordmark until an approved seal asset is supplied. Test widths 320, 375, 768, 1024, 1440 and keyboard/zoom.
- Profile/avatar dropdown for profile, account settings, appearance, help, logout; no standalone settings entry in primary navigation. Auth screens have an accessible theme control before login.
- Light default, dark and system preference; retain non-sensitive preference locally, default light on first visit unless user picks system. Respect OS changes in system mode. Set initial theme before render to avoid flash. Dark mode designed rather than inverted; accessible status variants and readable tables.
- All routes include clear title/navigation, loading/empty/error/success states and retry where appropriate. Use skeletons only if genuinely loading. No persistent demo numbers in real mode. Never use lorem ipsum in final app.

## Components and interactions
Shared buttons, inputs, password visibility, form validation, dialogs, toasts, status labels, book tiles, data table/cards, pagination, empty state, responsive nav, profile dropdown, notifications, theme toggle. Native controls when appropriate. Focus management for dialogs and dropdowns, Escape dismissal, return focus, sensible screen reader names, error text near input and summary where useful. Use explicit confirmation for cancellation/archive, show reason and consequences. Disable duplicate submission while in-flight; success only after backend confirms. Forms retain valid values after recoverable error. Display PHP totals clearly (₱350.00); show dates and pickup times in Asia/Manila. Distinguish on-hand/reserved/available in provider views, only available in student catalog.

## Motion
Default micro-interaction duration 120–250ms; subtle opacity/transform for dropdowns, dialogs, toasts, button press and optional page transitions. Avoid animating layout on every card, autoplay, parallax, glitter, bouncy effects, heavy JS animation dependencies and long blocking transitions. Honor prefers-reduced-motion by suppressing nonessential motion; preserve focus and functionality. Loading indicator communicates state, not artificial delays. Theme changes short and no flash. Avoid layout shift.

## Page priorities
- Auth: one sign-in form for Student, Provider, and Owner accounts using email and password, with a visibility toggle, appearance selector, and student registration link. Use the same form for all accounts. Include guidance that password recovery is unavailable in the prototype. Registration groups student details and password confirmation, and provides a link back to sign-in. Label any fictional interactions clearly. The server decides portal access after authentication.
- Student dashboard: greeting and small illustration optional, actionable buying recommendations and deadlines first, counts and active orders. Catalog empty state: “Nothing on the shelves yet” plus explanation. Listing shows title, author, price, availability/restock, details and eligible order action. Book plan shows inputs and explanation. Checkout review shows line totals, amount due and pickup payment method. Order detail includes status timeline, cancellation control if eligible and pickup instructions. Terminal orders stay in history. Notifications/read status and profile.
- Management (Provider and Owner): same aesthetic with denser tables and clearer operational hierarchy. Dashboard metrics from data; primary add-book and review-order actions. Add/edit book form required title/author/price/stock and optional metadata. Inventory shows counts and restock, archive, price editing. Orders show ID, student, total, status, item breakdown, actions; status transitions are explicit buttons rather than arbitrary dropdown. Pickup date/time/location/instructions and reschedule history. Reports only genuine data; no pie chart for empty dataset. Student lookup and relevant operational details only. A later Owner-only Staff & Access Management section lives under management profile settings.
- Mobile auth/student/provider all usable; provider can add books, confirm, cancel and schedule pickup on a phone. Avoid desktop-only hover actions.

## Prototype rules
Develop auth, student and shared management screens as modules in the same repo with shared CSS/JS. Mock state must be clearly labeled and isolated until backend integration; actual app initial database remains empty. Include empty catalog as default preview with optional explicitly labeled sample state for demonstrating layouts. Never imply prototype auth is secure. Keep approved screenshots/visual references if available; no reconstruction claimed pixel-identical if not available. Review both themes and desktop/mobile before moving to next module.
