---
paths:
  - "src/notifier.*"
  - "pkgbuild/units/drive-sync-watchdog.*"
---

## Watchdog and notifications

The watchdog (`runWatchdogCommand(roots, takeover, notifier, now,
identity)`, `drive-sync-watchdog.timer`, hourly) runs `moveToAccounts`
first (the move, or the rollback of an orphan journal), then resolves, then
runs the machine guard once (silent when it says no). With no journal it
watches each account (`watchAccount`: config error, an unreadable
`machine.json`, or `timerProblem` over the account's own units; the
identity hold, `watchHold`; the pause and fix reminders), each with its
`notify-watchdog.json` in the account's state folder, written and removed
under `AccountWriteLock`. `watchHold` (step 5.3, accounts mode only) first
checks a held account again (`retryIdentity`, with the tools `main` gives;
none in the tests of the other cards, and none while `machine.json` cannot
be read), then sends the hold's card from what the hold is afterwards:
"Drive sync is held" at once (critical; the `key` is the cause, so a change
of cause shows at once), "Drive sync is still held" hourly, "Drive sync is
no longer held" once it goes, kept in the account's `notify-hold.json`; a
live sign-in's hold sends nothing and leaves that file alone. Legacy mode
gets neither (it writes nothing of 5.3, and the move would not carry
`notify-hold.json`). While `migration.json` exists (a live
move, or one stuck) it checks no account and writes no account file: a
"timer off" card would be wrong, and a file at the old place would make the
rollback stuck. Cards about every account live in `notify-accounts.json`
by kind: `moveStuck` and `staleConfig` repeat hourly like any problem (the
latter is left alone while a journal exists, since the old config is then a
step of the move) and go silently once fixed; `oldDriveSync` stays one card
per list. The `moveStuck` card says to clear what the journal's
`stuckReason` names (it adds the reason, `migrationStuckReason`) and run
`drive-sync accounts --migrate`, which rolls back from the journal again;
the window's notice and `status`'s stderr say the same. `moveRolledBack`
comes from the outcome of the watchdog's own `moveToAccounts`: hourly
while it keeps ending in `rolledBack` (with the reason, an orphan journal's
rollback included), gone silently on `moved` or `notNeeded`, left alone on
`deferred` or `stuck`; the window's `startMove` child shows nothing, since
the next watchdog round tries again. `configGone`: with no account, no
journal and `singleConfigGone` (no `accounts/`, no `disconnected/`, no
`config.json`), a plain `drive-sync.timer` loaded from the package and
enabled or active means the single config vanished (the card pre-5.1
watchdogs gave, "config cannot be read"); a timer that is off (a new
machine) or a user unit of that name (an undone takeover) says nothing.
Since 5.2 every per-account card, and every title a close names, is
`<title> (<label>)` (`accountCardTitle`, through `tr("%1 (%2)")`: the
account's label, else its folder's base name): the first card, the
reminder, the recovery, the timer, the pause and fix reminders, the fix's
cards, the unconfirmed deletions and the hold's three (never among the 14
bare titles, since 5.1 never showed them). The cards about every account (an old
drive-sync, the move stuck or undone, a stale config, the config gone) keep
their bare titles. The 14 bare 5.1 titles (`accountCardBareTitles`) are
dismissed once, before the first labelled card, and only while the resolver
lists exactly one account: `notify` and `fix-run` (in `main`) and the
watchdog (after its resolve) set `NotifierPaths::bareTitlesMark` to
`<stateRoot>/notify-bare-titles.done` then, and `dismissBareTitlesOnce`
writes that mark first and dismisses only when the write succeeded, never
while the move's journal exists. With two accounts each bare title is part
of both accounts' labelled ones, so it is never dismissed.

- **`omarchy notification dismiss` matches any substring of a title on
  screen.** `/usr/bin/omarchy-notification-dismiss` passes its argument to
  `omarchy-shell -q notifications dismiss`, whose handler
  (`/usr/share/omarchy/shell/plugins/notifications/Service.qml`, checked
  2026-11-20) closes every toast whose summary contains it: case
  sensitive, plain substring, all at once. So a label always sits between
  fixed text (`<title> (<label>)`): put first, `Drive stopped syncing` would
  close `My Drive stopped syncing`. A new per-account title must not be a
  substring of another one (`cardTitlesNeverMatchAnotherAccount`).
