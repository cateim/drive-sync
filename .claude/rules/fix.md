---
paths:
  - "src/fixstate.*"
  - "src/fixcommand.*"
  - "src/listingdiff.*"
  - "src/Fix*.qml"
---

## The fix

- A fix is a mark file too: `fix.json` is written before anything else and
  `run-condition` skips every tick while it exists, so the timer, `S`, `U` and
  the bar's sync wait for the whole fix (spec section 5). Its steps:
  `preparing` (wait for a run, dry run into `fix-dry-run.log`), `confirm`
  (the user), `base` (the resync, into the main log), `questions` (the
  user), `finishing` (answers, then a normal run through `runCommandPlan`),
  or `failed`. `fix-run` loops until a step waits for the user, fails or ends,
  and sends a card at once when it does (the watchdog repeats it hourly). It
  checks the machine's `runOnlyWhen` before every step, `fix --start` also
  refuses after a run that `--max-delete` stopped (`causeKind` `maxDelete`,
  spec 5b), and a final run that failed and took the listings with it sends
  the retry back to `base`.
- A fix shows as `fixing` (busy; the JSON's `resync` is true), `fixWaiting`
  (confirm or questions) or `fixFailed`. A working step with the account's
  fix unit inactive is interrupted (`causeKind`
  `fixInterrupted`), but only 60 s after `stepStarted`: `fix` writes the step
  before systemd starts the unit. The `systemctl show` call names the
  account's three units (`accountUnits`: service, timer, fix unit, from the
  resolver) with `-p Id,...`, and every reader maps the blocks by `Id`
  (`Backend::parseShowById`), never by position, and requires all three: a
  missing one is `unavailable`. `list-timers` names the account's timer and
  is read by its `unit`. No command, card or window line hardcodes a unit
  name; the texts take it as an argument (`Backend.serviceUnit`,
  `timerUnit`, `fixUnit`), and the interval drop-in is
  `intervalDropInPath(userUnits, timerUnit)`. The takeover keeps the plain
  names of the old units it reads.
- Runs refused for the filters' md5 have `causeKind` `filtersChanged` (the
  refusal text ends in `kFiltersChangedReason`): a normal card says "press F"
  instead of the critical "stopped syncing" one.
