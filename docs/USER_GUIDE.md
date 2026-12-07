# BookTimer user guide

BookTimer is a local book-ordering and study-planning application. The catalog and your order history reflect this installation. You pay at pickup. An order request does not reserve stock until it is confirmed.

## Quick start

1. Extract the full Windows x64 ZIP to a private local folder you can write to. Keep the executables and DLLs together.
2. On a fresh installation, run **Set Up Owner.cmd** and enter the Owner email, display name, and a password of 15–256 characters. The console hides the password as you type. This command provisions the first Owner.
3. Run **Start BookTimer.cmd**. Keep its console open. The default browser opens when BookTimer is ready at http://127.0.0.1:8080/.
4. To stop, press **Ctrl+C** in the BookTimer console and wait for it to finish.

Use the same extracted folder each time. If port 8080 is occupied, stop the service already using it before starting this copy. If the browser fails to open, enter the address yourself. For missing DLLs or permission errors, make sure you extracted the complete package into a folder you own. For recovery, see [Maintenance](MAINTENANCE.md).

## Students

1. Choose **Create a student account** on the sign-in page. Enter your name, Student ID, course, year level, section, email, and password. Then sign in with your email and password. Registration does not verify your school affiliation.
2. Open **Book catalog** to search titles, check stock, and view details. Add available books to the cart, adjust quantities, and review the order. If prices change, review the new total and explicitly accept it. If a submission has no response, use the retry prompt so BookTimer can recover the original order.
3. In **Study plans**, select a title and enter the deadline and required study days. An extension counts only when you already have confirmation outside BookTimer. Enter the original deadline and the total confirmed extension, or use zero extension days if your entered deadline already includes it.

| Recommendation | What to do |
|---|---|
| Buy now | The book is available and today is the latest buy date or later. If slack is negative, the preparation window has passed. |
| Buy by | The book is available. The displayed date is the latest day that leaves your required study time. |
| Wait for restock | A current estimate is on or before your latest buy date. Check stock again because estimates can change. |
| Use an alternative | No suitable stock or restock estimate is available, or the listing is archived. Consider borrowing or another authorized option. |

Check reservation guidance alongside the recommendation. Use an existing timely pickup. Pending orders are still awaiting confirmation. Contact the book counter if pickup is overdue or you need to cancel after preparation starts.

4. In **My orders**, open an order for the Manila pickup date and time, location, instructions, status history, and amount due. Pay at the counter when collecting the books. You can cancel Pending or Confirmed orders from their detail page. Cancelled and completed orders stay in your history.
5. Use the avatar menu for account settings and appearance. A password change requires sign-in again. The notification bell shows pickup, order, and account notices. Mark them read individually or together. Turn on optional restock alerts in account settings.

## Providers and Owners

- **Inventory** lets you add a title, author, PHP price, and physical stock. Covers are optional PNG images up to 5 MB and 2048 × 2048 pixels. Select a cover in the editor, preview it, and save. You can also replace or remove it. BookTimer shows a placeholder when a cover is unavailable.
- **Stock on hand** includes reserved copies. **Available** equals stock on hand minus reservations. Enter a reason when adjusting stock. An expected restock date leaves stock counts unchanged. Archiving hides a title from new purchases and retains order history. Existing reservations can still be fulfilled.
- **Orders** lets you confirm a request if every item has sufficient stock or reject it with a reason. Assign a Manila date, time, and location before marking it ready. Use **Preparing** when needed. Reschedule active pickups from their details. Missed pickups retain their reservations.
- **Complete** an order after taking payment and handing over all items. BookTimer records the original order total and updates physical and reserved stock together. Staff cancellations require a reason and release any reservation.
- **Reports** separates historical activity and collected revenue from current inventory and active queues. Use the **Students** directory for operational lookup and order history. Personal study plans stay in the Student portal.
- **Owners** manage invitations and staff access from profile settings. Issue an invitation for the intended Provider email, then share the one-time code privately and manually. The Provider chooses **Activate your account** from the sign-in page. Disabling or revoking access invalidates existing staff sessions.

Email delivery, institutional verification, verified password recovery, and public hosting remain deferred.
