---
paths:
  - "src/identity.*"
  - "src/accountrecord.*"
  - "src/signin.*"
---

## Account record and Google identity

- Signing in again in accounts mode checks the identity (step 5.3, Task 7,
  `signInAgainChecked` in `src/signin.cpp`, for paths with a record path);
  legacy mode keeps 5.2's flow (the refresh, then `checkToken`) and writes
  no record, hold or lock file. After the refusals every sign-in makes (a
  fix at work, the takeover lock, the guard), in order: a first look at the
  service and the fix unit (`unitState`/`unitBusy`; busy refuses with
  `{"reason": "busy"}` before any rclone call, and a systemctl that fails
  refuses too); the section, from `config dump` with the account's
  `--config`: one with no identity (`identityUnsupportedReason`: missing,
  not Drive, `root_folder_id`, a non-empty `team_drive`) is refused with
  its reason before anything is held, written or locked; `identity.lock`,
  waited for up to `identityLockWaitMs` (60 s, then "DriveSync is checking
  this account; try again in a minute"; a SIGTERM while it waits ends the
  command with nothing written); the signal handler from there, so a
  SIGTERM stops rclone alone; `ensureAccountRecord`, and a record that
  names another remote or rclone.conf than the config refuses; under
  `AccountWriteLock` the hold file's bytes are kept in memory and `pending`
  is written with this pid and the old hold as `previous` (a `pending`
  found there is a sign-in that stopped: `unchecked`); the units again,
  since a run started before the hold could still refresh the token (busy
  puts the old bytes back); the token, read in memory from a dump; rclone's
  flow; the token again. The token compared in memory decides: unchanged
  with the flow cancelled, failed or stopped, the old bytes go back
  byte for byte (or the file goes when there was none) and the flow's error
  is answered, scrubbed of the shipped client and of the section's own
  client and tokens (`scrubbedOfSecrets`). Otherwise (the token changed, the
  dump after the flow does not read, or the flow ended well) the read
  decides under `AccountWriteLock`: no stored id stores it, the same id
  lifts the hold, another holds `otherAccount` ("the browser signed in to
  another Google account than the one this folder syncs with; sign in again
  with that account"), no answer holds `unchecked` with the read's reason
  ("DriveSync could not check which Google account the sign-in returned:
  <reason>"); `{"reason"}` names the cause. The read's listing is the
  token's check: no separate `lsjson`. A write that fails leaves `pending`,
  which reads as `unchecked` once the command is gone, as a SIGKILL leaves
  it; only a check of the account lifts it (a sign-in, or a retry). Every
  rclone call carries the account's `--config` and no other flag of the
  config; `create` and `abandon` (first setup, no config) pass none.
- A held account is checked again (step 5.3, Task 8, `retryIdentity` in
  `src/identity.cpp`): by the watchdog every hour after the machine guard
  passes (`watchHold`, above), by the window once when a `Backend` starts
  on a held account (`retryHeldIdentity`: one `drive-sync identity
  --account <id> --json` child, unparented, no timeout and its output to
  `/dev/null` like `startMove`'s, since a check killed halfway frees
  `identity.lock` while its rclone may still refresh the token; never for a
  live sign-in's hold or in legacy mode), and by `drive-sync identity`. In
  order: no hold reports what is stored (no rclone call, no file, not even
  `identity.lock`); a live `pending` skips; legacy mode skips (it keeps no
  identity); the move's journal skips; `identity.lock` without waiting (held
  skips at once); the hold read again under it, its bytes kept; the service
  and the fix unit (`unitState`/`unitBusy`, one look, since the hold keeps
  every run and fix step from starting; busy or a systemctl that fails
  skips); a config that does not load skips; `ensureAccountRecord`, and a record that names another remote or
  rclone.conf than the config skips; `readDriveRootId` with the `--config`
  pair alone. It settles under `AccountWriteLock`, only while the hold file
  still has the bytes read under the lock (a hold written or lifted
  meanwhile wins: "the hold changed while DriveSync checked the account"),
  as a sign-in does (no stored id stores it and lifts the hold, `stored`;
  the same id lifts it, `matched`; another holds `otherAccount`), except
  that a read with no answer keeps an `otherAccount` hold byte for byte
  (a failed check says nothing about the token) and holds anything else as
  `unchecked` with the read's reason, and that a hold it rewrites keeps the
  `since` it had (a file that did not read has none: now); a hold that
  already says the outcome keeps its bytes. `drive-sync identity [--json]`
  (`runIdentityCommand`, one account) asks the machine's `runOnlyWhen`
  first when there is a hold to check (the watchdog asks it once for the
  machine instead), prints `{"ok", "error", "identity", "held"}` (the
  outcome; whether the account is held afterwards; error why it still is,
  or the usage; ok when error is empty) or one line (`identityLine`, the
  text `drive-sync accounts` prints, or why it is still held on stderr),
  exits 0 when ok, and never prints the id.
- The account record and its first read (step 5.3, Task 6). The record
  (`<configRoot>/accounts/<id>/account.json`, accounts mode only, never in
  legacy mode or for paths built by hand) is written lazily, and
  `account1`'s first comes from `drive-sync notify` after a run whose
  `SERVICE_RESULT` is `success` (`identityAfterRun`, last in
  `runNotifyCommand`, only when `main` hands it `NotifyIdentityTools`):
  the service's `ExecStopPost`, so systemd starts no run of the account
  until it ends (a start asked meanwhile, by hand or by the timer, merges
  into the running job and is dropped; checked 2026-11-21), and the run
  just proved the token works. It does nothing while a fix, any identity
  hold (a live sign-in's included), `migration.json` or the takeover lock
  exists, or while another identity operation holds
  `<appState>/identity.lock` (taken without waiting, before the
  `AccountWriteLock`, never after); a record that holds a root id ends it
  with no rclone call. Otherwise, when the last try is at least an hour old
  (`kIdentityReadRetrySeconds`; a try ahead of now or one that does not
  read is due at once): `ensureAccountRecord`, then `readDriveRootId` on
  the config's remote with its `--config` alone (never the bisync flags),
  then under `AccountWriteLock` the id into the record's empty field (the
  try file removed) or `<appState>/identity-read.json`, `{"version": 1,
  "tried", "error"}`. A record that names another remote or rclone.conf
  than the config stores nothing. A failed read is "not stored yet":
  never a hold, never a card. The budget inside `notify`: 15 s for each
  config dump (the record's and the read's) and 40 s for the listing, 70 s
  at worst, inside the unit's 90 s (no `TimeoutStopSec`, systemd's
  default). `drive-sync accounts` adds to each account's line `identity
  stored`, `identity not stored yet (<error>, tried <yyyy/MM/dd HH:mm>)` or
  `identity not read yet` (legacy mode always the last), and to its JSON
  `identity` (`stored` or `missing`) and `identityError`; never the id.
- **The My Drive root id comes from one rclone `-vv` line** (tried with
  rclone 1.75.2 on 2026-11-21). `lsjson --stat` has no `ID`,
  `root_folder_id` is never written to the config, and `backend query`
  answers only when the root has children; `rclone -vv lsjson <name>:
  --max-depth 1 --dirs-only --low-level-retries 1` (plus the account's
  `--config`) logs `DEBUG : Google drive root '': 'root_folder_id = <id>' -
  save this in the config to speed up startup` from Drive's `files/root`,
  on a non-empty and an empty My Drive alike. `readDriveRootId`
  (`src/identity.cpp`) dumps the section first (a remote that is missing,
  not Google Drive, or sets `root_folder_id` or a non-empty `team_drive` is
  `unsupported`, with no listing; the empty `team_drive` rclone writes after
  a sign-in is fine), then lists with stdout dropped, stderr in memory only
  and `RCLONE_DUMP`, the log file, format and level variables and
  `JOURNAL_STREAM` out of the inherited environment (rclone logs to the
  journal, and nothing to stderr, when that variable names its own
  stderr). Only that line after rclone's date and time
  counts, with an id of 8 to 128 characters from `[A-Za-z0-9_-]`; two
  different ids, or any id on a run that did not end with 0, are no answer.
  A failure is a fixed text or `rclone failed: ` with the last CRITICAL or
  ERROR line (offline rclone writes only a CRITICAL one), its date and level
  dropped, the tools' client and the section's own client and tokens
  replaced first, control characters made spaces, each quoted or bare
  `http(s)://` address shortened to `<host>` (`<url>` with none), rclone's
  `rclone config reconnect` advice dropped (oauthutil's "maybe token
  expired? - try refreshing with ..." whole, any other `: ` part that names
  the command), then, past 200 characters, cut to `...` and its last 197:
  rclone wraps each error around the one below, so the cause comes last.
  Offline that keeps `dial tcp ...: connect: connection refused`, which
  the old cut of the 295-character line dropped. No `-vv` line and no id is ever
  printed. `rcloneBinaryHoldsTheRootIdLine` pins the format string in the
  installed binary, so an rclone that rewords it fails `bin/test` instead of
  holding every account. Offline, the default ten low-level retries take
  about 99 s, past the read's 40 s; one takes about 5 s. Never `--dump
  headers` or `--dump bodies`: they print the bearer token.
