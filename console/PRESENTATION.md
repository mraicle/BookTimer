# After Hours presentation rehearsal

## Start and reset

Extract the complete Windows ZIP into a writable local folder. Run **Start Demo.cmd**. The script provisions a new fictional database, prints both sets of credentials in its own prompt, and opens two independent application processes that share the displayed run ID. Sign into the Provider process as `demo-provider` and the Student process as `demo-student`. Each run generates separate random passwords. Keep the launcher prompt available for the rehearsal and omit it from screenshots.

The demonstration uses **December 10, 2026** as its calendar reference. It runs offline. A second click on **Start Demo.cmd** is the safe reset and opens a fresh rehearsal with a fresh run ID. The earlier rehearsal and the normal application database stay in their respective locations.

## Show the four recommendations

In the Student **Study Planner**, choose **Saved plans**. The generated student has these four plans. Each uses seven study days.

| Fictional title | Original deadline | Extension | Latest buy date | Result |
| --- | --- | ---: | --- | --- |
| Electrical Circuits Workshop | Dec 17 | 0 | Dec 10 | BUY NOW with zero slack. Its sample pickup on Dec 13 is flagged as late. |
| Engineering Materials Lab | Dec 22 | 2 | Dec 17 | BUY BY Dec 17 with seven days of slack. |
| Thermodynamics Problem Set | Dec 22 | 0 | Dec 15 | WAIT FOR RESTOCK. The estimate is Dec 12. |
| Structural Analysis Notes | Dec 22 | 0 | Dec 15 | USE AN ALTERNATIVE. Stock is zero and there is no estimate. |

Restock is an estimate. The time calculation continues to use the purchase cutoff even when a pickup warning is shown.

## Show both instances working

1. In Student **Books**, type the stub of a new title in Search. In Provider **Inventory**, add the matching engineering title with an author, two copies, and a clear price.
2. Watch the Student catalog show the new book automatically. Select it and choose **Create Study Plan**. Enter a deadline and day counts. Explain the adjusted deadline, latest buy date, and signed slack in the live recommendation. Save the plan.
3. Open Provider **Orders**. Return the Student to **Books**, order one copy, and approve the quote. Select the new pending order in the Provider queue as soon as it appears.
4. Confirm the new order in Provider. Student **Orders** shows the status change and Student **Books** shows one available copy.
5. Open Provider **Pickups** for that order. Set a date, local time, and location. Save, then show that the Student order displays the pickup. Mark it ready, then choose **Complete pickup** after the fictional collection and payment.
6. Show the recorded payment and completed history in both roles. Provider Inventory should show one on hand, zero reserved, and one available.
7. Close both applications. From the extracted folder, run `booktimer-console.exe --open-demo RUN-ID` twice with the displayed run ID. Sign in with the same run's credentials and show the saved plan, completed order, pickup, payment, and stock.

Use two terminal windows about 65 columns by 28 rows each. Tab, Shift+Tab, and Page Up/Page Down work in compact mode. With a confirmation dialog or calendar open, the same navigation and typing controls continue to work during a database refresh.
