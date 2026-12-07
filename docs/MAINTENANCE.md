# BookTimer maintenance guide

Use these procedures for the portable Windows package. Stop BookTimer with **Ctrl+C** and wait for its console to exit before maintaining or copying data. Close database viewers and any older BookTimer instance using the same files.

## Installation folders

| Item | Location relative to the extracted application |
|---|---|
| Database | data/booktimer.sqlite3 |
| SQLite working files | SQLite can add -wal, -shm, or -journal files beside the database |
| Private covers | data/covers/ID/cover.png, where BookTimer generates the ID |
| Backups and recovery copies | backups/ |
| Maintenance lock | .booktimer.lock, held by the running process |

Keep the installation and backups in local folders with restricted access. Use protected storage for a second copy. Backups contain account information, password hashes, orders, and private cover data. Keep them out of Git, public links, and screenshots.

## Create and verify a backup

1. Open **Maintenance.cmd** and choose **Create backup**. BookTimer prints its folder name in **backups**.
2. Choose **Verify backup** and enter that folder’s full path. Check for **Backup checks passed**. Verify again after copying the folder to protected storage.
3. Keep the entire folder together. It contains **manifest.txt**, **portable-config.txt**, and **data/**. The manifest records the format version, application version, database schema version, UTC time, and SHA-256 checksums. The configuration describes relative paths and the loopback setting. Account preferences are part of the database.

SQLite includes committed journal state in a self-contained snapshot. BookTimer checks SQLite integrity and foreign keys, then decodes and checks all referenced PNG covers, including covers for archived books. Unreferenced cover remnants are outside the verified snapshot. Backups are folders. Checksums detect corruption, so use copies from a trusted installation.

## Restore or recover

1. Verify the desired backup. Choose **Restore backup**, enter its full path, and type **RESTORE**.
2. BookTimer checks the incoming backup and its staged copy. If there is an existing database, it first creates a separate verified **recovery** backup. After a successful swap it also retains the original data directory in **backups/original-data-…**.
3. Start BookTimer. Check accounts, catalog and covers, study plans, orders, payment amounts, notifications, and the records you expected at the backup date.

Restoring rewinds account, session, and invitation state to the snapshot. Review password changes, staff revocations, and pending invitations made after that date before allowing normal use. Original expiry times still apply.

BookTimer blocks startup while **.booktimer-previous-data** marks an interrupted restore. Choose **Recover interrupted restore** and type **RECOVER**. This returns the previous data and retains any interrupted replacement under **backups/**. If recovery cannot move a folder, close tools holding it and keep the retained directories. If damaged current data cannot be backed up, preserve that installation and restore a verified backup into a separate clean copy.

Command-line equivalents are **booktimer.exe backup** and **booktimer.exe recover**. Set the process-local **BOOKTIMER_BACKUP_SOURCE** to the full backup folder for **booktimer.exe verify-backup** or **booktimer.exe restore**. The menu provides interactive confirmations.

## Upgrade using a separate installation

1. Stop the old server. Create and verify a backup and keep it with the old executables and DLLs. For a Phase 8B copy without Maintenance, retain the entire stopped installation. Copy its complete **data/** directory, including any SQLite sidecars, into a separate Phase 8C extraction and use that copy to create and verify a backup.
2. Extract the new release into a new folder. Restore the verified backup there before startup. Let the new version apply supported migrations on first start.
3. Check readiness at http://127.0.0.1:8080/api/ready. Sign in and verify accounts, books and covers, study plans, orders, collected amounts, stock, and notifications.
4. If startup or migration fails, stop the new copy. Return to the original installation or restore the pre-upgrade backup using compatible binaries. Older binaries may refuse a newer schema.

This build recognizes schema versions 1 through 4 and applies migrations in order through version 4. Updates are manual.

## Troubleshooting

- **Installation busy.** Stop the server, Owner setup, or other maintenance operation for this copy. Windows releases the lock when the process exits. The empty lock file can remain.
- **Port 8080 is occupied.** Stop the other process holding the port and retry.
- **Checksum, cover, or SQLite checks fail.** Preserve the suspect backup and try another verified copy.
- **Read or write error.** Check disk space, permissions, and whether another program is using the files. Restoration needs room for staging and recovery copies. Keep data on a writable local filesystem.
- **Missing library.** Extract the full release into a new folder and follow the upgrade procedure.
