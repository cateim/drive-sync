---
paths:
  - "src/blockeddeletes.*"
  - "src/controlcommands.*"
  - "src/fixcommand.*"
  - "src/notifier.*"
  - "src/Delete*.qml"
---

## Max-delete stops and confirmed deletions

- A run `--max-delete` stopped is `causeKind` `maxDelete` (spec 5b). Its
  deletions come from its own log lines (`blockedDeletes`, only when it is
  the newest run), so the headline, the card and `D` count both sides.
  `drive-sync deletes --allow <count>` (the count of that list, typed by the
  user) writes `allow-deletes.json`; the next `drive-sync run` (or the fix's
  final run, when that is what stopped) takes it, removes it, and dry-runs
  the plan with `--max-delete` raised to the largest of
  `ceil(100 * side deletions / that side's files in its .lst listing)`
  (the abort line's total when the listings cannot be read), never below
  the config's guard, into `allowed-dry-run.log`. The mark names the stopped
  run's start, and it is dropped unless that run is still the newest one;
  the real run gets the raised guard only when the dry run reached bisync
  (a whole "Synching Path1" line in its log), ended well, and every deletion
  it finds, by side and path, is in that run's list. Otherwise the config's
  own guard stops it again with the new list, and the "DriveSync kept
  --max-delete" note before it becomes `BlockedDeletes.keptReason` (the
  banner says why; the card comes at once). A mark older than 30 minutes is
  dropped. Never `--force`. `guardStopHolds` looks past open runs and
  records with no phase, which never reached bisync (a refusal), to the stop
  before them: the fix's refusal, the card, the headline, `FixBanner` and
  `F` use it, so filters edited after a stop say "undo the edit first",
  never "press F".
- The run that gets the raised guard also gets `--backup-dir2
  <appState>/allowed-backup/<stop's start>`, and `allowed-run.json` keeps
  its confirmed list: `drive-sync run` execs rclone, so `checkConfirmedRun`
  runs after it in `drive-sync notify` (and in the fix's final step, and
  when `fix-run` starts, for a fix unit killed during that run), only for
  the first run after the record, when it started within 5 minutes of it
  and reached "Applying changes" (a guard stop only lists what it would
  delete), even with later runs after it. A
  deletion not in the list gives a NOTICE line (never ERROR: after
  "Bisync successful" the parser would make it a failed run),
  `unconfirmed-deletes.json` (the banner, while that run is the newest) and
  a critical card. DriveSync never empties the backup folder.
- `D`, its banner and its dialog follow `Backend.deletesHeld`: a guard stop,
  the headline `failed` or `fixFailed` (no run under way), and no fix or
  `fixWaitsForDeletes` (fix.json failed at `finishing` with the stop still
  holding, never the error text), the rule `deletes --allow` uses too. The
  dialog closes when it goes false.
- A guard stop's card repeats hourly like any problem: each tick stops again
  with a new start, so a stop is new (card at once) only when its per-side
  counts differ from the last card's (`key` in `notify-run.json`) or it is
  the run that took a confirmation.
- **The max-delete guard, as rclone 1.75.2 does it** (tried 2026-11-12):
  each side is checked against its own count in the last listing, Path1
  first, after both sides' "File was deleted" lines are logged; the
  percentage is compared as a real number (11 of 21 stops at 52 and passes at
  53; 11 of 20 passes at 55); an abort leaves the listings as they were (no
  `-err`); a `--dry-run` writes the deletion lines as NOTICE and leaves the
  `.lst` files alone (it writes `-dry` ones). A name with `"` or `\` is
  written Go-quoted in those lines. `--backup-dir2 <dir outside Path2>` is
  accepted with local paths, also with `--dry-run` (tried 2026-11-14): every
  notebook file the run deletes (gone from the cloud) or overwrites (changed
  in the cloud) is moved there ("Moved into backup dir"); a file gone from
  the notebook is deleted in the cloud and never goes there.
