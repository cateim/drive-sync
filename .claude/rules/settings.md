---
paths:
  - "src/settingscommand.*"
  - "src/settingscontroller.*"
  - "src/SettingsDialog.qml"
  - "src/fixcommand.*"
---

## Settings

- **Settings changes that need a resync (step 4b).** `drive-sync settings`
  writes nothing of the user's: `startFix(paths, apply, undo)` writes
  `fix.json` (every tick held from here), then `apply` writes
  `<appState>/settings-change.json` with the old and the new bytes
  (previousConfig/newConfig, previousFilters/newFilters, base64, only what
  changes), "fix" (fix.json's start; a mark serves that fix only, and
  `fix --start` clears one left behind) and "applied". The fix's preparing
  step writes the new bytes (`applySettingsChange`) only after its loop that
  waits for the account's service to be idle: a run that passed run-condition
  before the mark would otherwise read new filters against the old `.md5`,
  abort and take the base with it. `fix --cancel` at `preparing`, `confirm`,
  or `failed` from `preparing` writes the old bytes back when "applied",
  which keeps the base: tried with rclone 1.75.2 on 2026-11-15,
  `bisync --resync --dry-run` leaves the listings and the filters `.md5`
  alone (it writes `-dry` listings). From the base on the new bytes stay, and
  the unit drops the mark. New filters are checked with
  `rclone lsf <empty dir> --filter-from <file>` first ("malformed rule ..."),
  and bytes equal to the file's start nothing. The window sends the editor's
  bytes on stdin (`--filters -`). After a folder change, `takeover --undo` is
  refused until the folder is set back (the manifest records "localPath").
- **Option values are taken as they are** in `settings`, `setup` and
  `folders` (a cloud folder may be called `--json`); `folders` takes its path
  after `--`, and the window always passes it so.
- **The interval drop-in.** `intervalDropInPath(userUnits, timerUnit)`:
  `~/.config/systemd/user/drive-sync@<id>.timer.d/drive-sync-interval.conf`
  for an account in accounts mode (the move carries it there), and
  `drive-sync.timer.d/` for the single config of legacy mode. It resets the timer list with an empty `OnUnitActiveSec=` (systemd.timer(5):
  that resets every timer, so it repeats `OnBootSec=5min`), then sets the new
  value. At 15 minutes there is no drop-in at all, because the takeover
  refuses any drop-in on the units (`dropIn` blocker, `checkPackagedUnits`),
  and `undoTakeover` removes ours before anything moves (a removal that
  fails stops the undo; a later refusal writes it back). The config
  keeps `intervalMinutes` (optional in config version 1, 15 when absent);
  "late" reads it from there, never from systemd. Not verified on a live
  timer: whether daemon-reload alone re-arms it (the command also runs
  `try-restart` on the account's timer).
