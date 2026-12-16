---
paths:
  - "src/identity.*"
  - "src/signin.*"
  - "src/snapshot.*"
  - "src/controlcommands.*"
  - "src/fixcommand.*"
  - "src/selectivesync.*"
  - "src/blockeddeletes.*"
  - "src/notifier.*"
---

## The identity hold

- An identity hold is a mark file too (step 5.3, `src/identity.cpp`):
  `<appState>/identity-hold.json`, `{"version": 1, "cause", "since"}` (Unix
  seconds), plus `pid` and `previous` (`{"cause", "reason"}`, the hold it
  replaced, absent when none) for `pending`, and `reason` for `unchecked`.
  Causes: `pending` (a sign-in again is under way), `otherAccount` (the
  browser returned another Google account) and `unchecked` (DriveSync could
  not tell). `readIdentityHold` takes a `pending` hold as live only while
  `<proc>/<pid>/cmdline` is `drive-sync signin` (argv[0]'s exact base name,
  then argv[1]; the old app names never count) and its `since` is no more
  than the sign-in timeout plus 2 minutes old (`kSignInTimeoutMs`, which
  `SignInTools` uses, plus `kPendingHoldGraceSeconds`; a `since` ahead of
  now or missing is not live); otherwise it reads as `unchecked`, "the
  sign-in stopped before DriveSync could check the account". A file that
  does not read (not JSON, another version, an unknown cause, an
  `unchecked` with no reason, a `previous` that does not read, a folder or
  a dangling link in its place) holds too, `unchecked` with "<file> cannot
  be read: <why>", as a pause that does not read still pauses. No reader
  writes or removes it; `writeIdentityHold` refuses a hold it would not read
  back as written and takes no lock, since its callers hold
  `AccountWriteLock` (which refuses during the move; the move carries the
  file, `stateEntries`). Any hold makes `canSyncNow` false, a live one
  included; one that is not live is the headline `accountHeld` (error tone,
  `causeKind` `otherAccount` with no detail, or `unchecked` with its reason),
  right after `notLoaded` and before the fix states, while a live one keeps
  whatever headline it finds (the window's dialog shows the sign-in). The
  window reads it with its other state files, covered by the watch on its
  state folder, after it takes the time it decides by; `status` in
  `readAccountFiles`. `accountHeld` is a new value of `status`, so both
  JSON versions keep their keys.
  What a hold holds is everything that reaches the remote, live `pending`
  included (`identityHoldRefusal`: one sentence per cause, "a sign-in is
  under way" for a live one; any mode, as the headline reads it).
  `run-condition` skips (1) right after the move's check, before the fix,
  the old drive-sync, the machine guard (never asked) and the pause (one
  that ended stays for the first tick after the hold). `run` refuses
  before it takes `allow-deletes.json` or looks for rclone, through its
  usual refusal (stderr and a CRITICAL log line). `sync` refuses after the
  takeover check, ahead of a fix and a pause. `resume` clears the pause and
  starts no run, as during a fix. `startFix` refuses after the takeover
  check, so `fix --start`, the Settings changes that need a resync
  (`--folder`, `--filters`, `--skip`) and setup's fix write nothing; the
  interval and the guard still save, and `fix --cancel`, `--confirm`,
  `--retry` and `--answers` are not held. `fix-run` checks it before every
  step, after the machine guard, and stops the fix as `failed` with the
  refusal before any rclone call. `folders` refuses after its usage check,
  `deletes --allow` under its `AccountWriteLock`, before the mark. `pause`,
  `status`, `accounts`, `deletes --list`, `signin` and `identity` are never
  held (`signinIsNotHeld` checks which source files call the refusal, and
  `identityIsNotHeld` that `identity` checks every hold but a live one); in
  accounts mode `signin` writes and resolves the hold itself (below), and
  `identity` checks it again (the retries, below).
