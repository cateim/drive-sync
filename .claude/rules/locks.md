---
paths:
  - "src/accounts.*"
  - "src/accountrecord.*"
  - "src/blockeddeletes.*"
  - "src/controlcommands.*"
  - "src/firstsetup.*"
  - "src/fixcommand.*"
  - "src/fixstate.*"
  - "src/identity.*"
  - "src/notifier.*"
  - "src/settingscommand.*"
  - "src/signin.*"
---

## Locks around an account's files

- Every writer of `fix.json` (the `fix` command, `fix-run`, the watchdog's
  reminder) takes `FixLock` (an flock on `fix.lock`) around its read and
  write, never across a long step. Its blocking flock goes on waiting
  after `EINTR`: signin's SIGTERM handler has no `SA_RESTART` (it must
  interrupt the wait for rclone), and giving up would leave `held()` false,
  which writers take for a lock file that cannot be opened and go on
  through (`locksSurviveASignalWhileTheyWait`; `IdentityLock` already
  retried, and the takeover lock refuses). The fix and the takeover find the bisync
  listings by `bisyncSessionName(remote, local)`, the name rclone gives them
  (checked against rclone 1.75.2), never "the only pair in the work dir".
- The writers of an account's state that run outside a unit (`fix`,
  `setup`, `settings`, `deletes --allow`, `pause`, `resume`, and the
  watchdog's reminders and its `notify-watchdog.json` for their write) take
  `AccountWriteLock`
  (`src/accounts.h`): the account's `FixLock` first, then, with it held, a
  refusal while `migration.json` exists ("DriveSync is moving to accounts;
  try again in a minute"), then `accountPathsCurrent`: when the paths it
  resolved before waiting are no longer the account's, it exits 75
  (`kAccountPathsMoved`) before printing anything, and `dispatchToAccounts`
  resolves again and runs it once more. Paths with no `configRoot` or
  `stateRoot` (built by hand, as in many tests) are always current. Never
  take one while holding a `FixLock` in the same process. `status`, the
  window's conflict scan and its answers file write nothing while the
  journal exists.
