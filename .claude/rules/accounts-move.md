---
paths:
  - "src/accountmove.*"
---

## The move to accounts

- **The move to accounts (step 5.1, `src/accountmove.cpp`).** `accounts/`
  under `~/.config/drive-sync` decides the mode, so `config.json` moves last
  and `<configRoot>/accounts/account1` is made just before it: until then
  the resolver stays in legacy mode. The order: every check with nothing
  touched (`moveBlocker`: legacy, guard, takeover lock, FixLock probed
  without creating the file, no target already there, `machine.json`
  absent, the three `account1` instances packaged with no drop-in, no
  foreign drop-in, no old drive-sync, plain service and fix unit idle);
  the takeover lock, then the FixLock (no wait), held to the end; the
  journal `<stateRoot>/migration.json` (every planned move, what was made,
  the plain timer's enabled and active); `disable --now drive-sync.timer`;
  the plain service and fix unit idle again (a tick in between defers);
  the renames (`renameat2` with `RENAME_NOREPLACE`, so nothing is ever
  overwritten); the moved JSON files rewritten through an exact map
  (each moved path and the config, never `<stateRoot>` as a prefix, so
  `<stateRoot>/bisync` stays), keeping their compact or indented layout;
  `machine.json`; the config; `daemon-reload` and `checkPackagedUnits` with
  the moved interval file allowed; the instance timer enabled and started
  as the plain one was; the old `conflicts.json` deleted only then; the
  journal removed. Each folder or file it makes goes into the journal
  before it is made. Any failure, and any journal found by a later trigger
  with no live drive-sync holding the takeover lock, goes through one
  rollback that reads only the journal: the instance timer off, each move
  back in reverse, the inverse rewrite, what it made removed (folders while
  empty), `daemon-reload` (a failure tolerated), the plain timer as
  recorded, the journal removed. It counts as done only when the resolver
  reads legacy mode again; otherwise (two copies of a file, a file gone)
  the journal stays with `"stuck": true`, no timer comes back, and the
  resolver reports `moveStuck`. The rollback of an orphan journal takes the
  takeover lock and then holds the FixLock as the move does, on `fix.lock`
  wherever it is now (the new place, else the old one), opened without
  creating anything (`OrphanFixLock`); a held one defers. `fix.lock` carries no data: one at both
  ends (a writer that waited on the old path made it again) loses the
  source copy, and an empty one already at the target is replaced. A
  plain timer that will not come back still ends the rollback (legacy
  mode, timer off, which the watchdog reports) rather than holding every
  tick behind a journal; what the timer was goes to
  `<stateRoot>/plain-timer.json` (outside the moved entries), which the
  next move ORs into its journal, so `drive-sync@account1.timer` comes on
  as `drive-sync.timer` was, and which a move that holds or a rollback that
  puts the timer back removes. `takeTakeoverLock` makes its check, the
  removal of a stale pid file and the new one a single step under an
  flock on the state root folder (no file of its own); the pid file is
  still the lock every reader and an older drive-sync check. Task 1 (2026-11-19) found that a started timer
  whose `OnBootSec` passed fires at once, and that a start `ExecCondition`
  skips still gives `OnUnitActiveSec` its base, so the move starts no
  extra run.
