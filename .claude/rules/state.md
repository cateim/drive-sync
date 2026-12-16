---
paths:
  - "src/snapshot.*"
  - "src/synclog.*"
  - "src/backend.*"
  - "src/statuscommand.*"
  - "src/pausestate.*"
  - "src/conflictcache.*"
  - "src/StatusPanel.qml"
  - "src/RunsPage.qml"
  - "src/RunDetail.qml"
  - "src/ConflictsPage.qml"
---

## How the state is decided

`buildSnapshot()` (`src/snapshot.cpp`, pure, tested) is the only place: the
window's `Backend`, `drive-sync status` and, through its JSON, the bar widget
all show what it decides. It finds the running run, the last success, the
last run, `failingSince`, `canSyncNow` (false while `migration.json`
exists, `SnapshotSources::moving`, since `run-condition` skips every tick
then) and the `tone` (`ok`, `busy`, `warning`, `error`), and calls `Backend::summarize`, which picks one
headline, most urgent first:
`unavailable` (systemctl failed), `configError` (an account whose config
does not load, detail the loader's reason; never for a missing config, which a
takeover undone leaves), `notLoaded`, `accountHeld` (an identity hold,
below), `fixing`, `fixWaiting`, `fixFailed`,
`running`, `resync`, `paused`, `noLog`,
`failed`, `interrupted`, `skipped` (ExecCondition: emergency home; `causeKind`
`oldDriveSync` when an old drive-sync holds the account), `timerOff`,
`stale` (no success for three intervals, 45 min at the default 15; the
interval comes from the config through `BackendPaths::intervalSeconds`), `noDrive`, `noRuns` (a log with no run:
new or rotated), `conflicts`, `ok`. What the
headline leaves out goes to `warnings`: `timerOff`, `timerDisabled`,
`conflicts`, `oldDriveSync`.

- A run is "running" when systemd says the service is active, when the resync
  pause mark holds a live `drive-sync.sh` pid, or when the open run wrote to
  the log in the last 150 s (the log is watched, systemd is only polled).
- systemd's `Result` counts only when no log run started after the service's
  `ExecMainStartTimestamp`: `drive-sync.sh resync` runs rclone outside the unit.
  A skip (`exec-condition`) has no main start, so it is the headline only
  when no log run started after its `InactiveEnterTimestamp`: the fix's
  final run, outside the unit, comes after the ticks it held back.
- A resync (rclone 1.75.2) writes no "PathN: N changes" summary: its counts
  come from the "Copied (new)" and "Copied (replaced existing)" lines after
  "- PathN  Resync is copying files to  - PathM", which names the side.
- Failure causes match `drive-sync-aviso`: lost listings, out of sync, else the
  first error that is not the generic "Bisync aborted" line.
- The JSON (`snapshotToJson`, version 2) always has the same 20 keys (version
  1 plus `managed`, `paused`, `pausedUntil`); times are Unix seconds, `0` when
  unknown. The widget accepts one version only (version 3, through `--all`,
  since 5.2), so a change to the keys means a new version and a widget that
  reads it, installed together. With several
  accounts, `status` reads them all with one `show` and one `list-timers`
  (`gatherAccounts`), `--json` prints the worst one (`worstAccount`: error,
  warning, busy, ok, the first on a tie), and the text prints a block per
  account from two on, `<label> (<id>)` then the line indented by two
  spaces (one account, or the view with no account: the old single line,
  byte for byte). `--json --all` (`statusListToJson`, version 3; `--all`
  needs `--json`) has exactly `version`, `now`, `tone`, `worst` (the worst
  account's id), `canSyncNow` (any account's) and `accounts`, each built by
  `accountToJson`: the 18 keys version 2 has besides `version` and `now`,
  plus `id`, `label` and `folder`. Both build those 18 keys through one
  helper, so plain `--json` keeps version 2's bytes for an older widget
  (`versionTwoIsUnchanged`); the 5.2 widget reads `--all`. With no account,
  the view with no account is listed (empty `id`, `managed` false) unless
  its headline is `noLog`: then `accounts` is empty, `tone` `error` and
  `worst` empty. The resolver's notices (`staleConfig`, `moveStuck`) go to
  stderr only, so the bar never reads them.
- A pause is a mark file, not a stopped timer: `run-condition` skips each tick
  while it holds and clears it at the first tick after its end, so "paused"
  lasts until a run really starts and survives a reboot.
- Every reader of the log uses `SyncLog::readRecent`: the tail, extended back
  (at most 64 MB) until it holds a whole "Synching Path1" log line
  (`SyncLog::newestRunStart`, so a file named like one does not count),
  because a stop of tens of thousands of deletions writes more than the 3 MB
  tail, and its start would be cut off. Each step back reads only the bytes
  before what it has, and when the start lands near the cut, 64 KB more:
  the "DriveSync kept" note sits just above it.
- **Do not watch `~/.local/state` itself**: other programs write there all
  the time. The folder is watched only while the log does not exist.
