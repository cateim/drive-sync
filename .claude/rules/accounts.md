---
paths:
  - "src/accounts.*"
  - "src/accountlist.*"
  - "src/machineguard.*"
  - "src/syncconfig.*"
  - "src/controlcommands.*"
  - "src/takeover*"
  - "src/Takeover*.qml"
  - "src/legacymigration.*"
  - "src/main.cpp"
  - "pkgbuild/units/**"
---

## Accounts, resolver and takeover

Which drive-sync is read comes first: `resolveAccounts()` (`src/accounts.cpp`)
is the only place that builds an account's paths or unit names (spec 12, step
5.1). Legacy mode (neither `~/.config/drive-sync/accounts/` nor `disconnected/`
exists, and `config.json` does) has one account, `account1`, with exactly the
old paths and the plain units. Accounts mode (everything else) lists the
`accounts/<id>/` folders named by a valid id (`account1` to `account99`) that
hold a `config.json`, each with its state in
`~/.local/state/drive-sync-app/accounts/<id>/`, no drive-sync.sh state folder
and the units `drive-sync@<id>.service`, `.timer` and `drive-sync-fix@<id>.service`;
there may be none, and an old `config.json` is then ignored and reported
(`staleConfig`), never moved. A config that does not load keeps its account.
`BackendPaths::defaults()` is the first account, else `noAccountPaths` (no
config, plain units, not managed). The takeover lock and the move's
`migration.json` live in the state root (`BackendPaths::globalState()`).
The resolver also names each account (`BackendPaths::label`, `accountLabel`
over the whole set with `AccountRoots::home`: the folder's base name, or its
path under the home when two folders share one), so the cards, the JSON, the
status text and the window read one label; `noAccountPaths` and
`newAccountPaths` take their folder's base name, and paths built by hand
have none. `windowAccounts(roots)` lists every account the window can show
(the view with no account alone when there is none), and
`chooseOpenAccount` reads `drive-sync open --account <id>`.

An old drive-sync next to accounts (spec 12; accounts mode only, since
before the move it is what a takeover moves aside): `findOldDriveSync`
(`src/takeover.cpp`) lists drive-sync.sh's units, scripts and the filters
its unit names, and a plain `drive-sync.service` or `.timer` systemd loads
from outside `/usr/lib/systemd/user`; `oldDriveSyncHolds` holds the account
whose folder the old unit names (equal, inside or containing,
`foldersOverlap`), and every account when an old `drive-sync.service` names
no folder it can read. Readers never look by themselves: `main` hands
`status` and the window an `OldDriveSyncCheck` over the real home, and the
plain units ride in their one `show` call; tests and the harness give none.
The hold skips in `run-condition` (after the move and fix checks), shows as
`skipped` with `causeKind` `oldDriveSync` (the detail lists what was found)
and the warning `oldDriveSync` (chip in the window, a line in the bar's
panel); the watchdog sends one card per new list, kept in
`~/.local/state/drive-sync-app/notify-accounts.json`. DriveSync never stops
or edits the old units.

- `runOnlyWhen` guards the machine, not an account (`src/machineguard.cpp`).
  Legacy mode reads the config's; accounts mode, and the view with no
  account (setup, a first sign-in), read `~/.config/drive-sync/machine.json`,
  `{"version": 1, "runOnlyWhen": "<shell command>"}`, and ignore any left in
  a config (Settings drops it at its next save there). A missing file or an
  empty command is no guard; a file that cannot be read holds (`run-condition`
  255, the others refuse naming it, the watchdog reports it). It runs as
  systemd reads an ExecCondition (0 passes, 255 or a crash fails, else no)
  and holds `run-condition`, `fix --start`, every `fix-run` step, `signin`
  (not `--abandon`) and `setup`; the watchdog says nothing while it says no.
- **"drive-sync" is a substring of the legacy script names** (`drive-sync.sh`,
  `drive-sync-aviso`, the units' command lines). Never match the app by
  `contains("drive-sync")`: `takeoverLockHeld` reads the exact name of
  `argv[0]`, and the legacy checks match by exact file name. The same holds
  for units since step 5.1: `drive-sync@account1.service`,
  `drive-sync@.timer` and `drive-sync-fix@account1.service` all contain
  `drive-sync`, as do the plain units and `drive-sync-watchdog.timer`. Name
  a unit exactly (`accountUnits(paths)`,
  `plainDriveSyncUnits()`), and map `systemctl show` answers by `Id`.
- **A user unit beats a packaged one of the same name.** The package ships
  `drive-sync.service` and `.timer`; they stay inert while the old ones exist in
  `~/.config/systemd/user`, which is why the takeover moves those aside and then
  checks `FragmentPath`. Rollback and undo disable one set before enabling the
  other, so there is never a second scheduler.
- **`--account <id>` is taken only as the first two arguments** after the
  command (`takeAccountOption`), so a cloud folder named `--account` stays a
  value. `main` resolves once and hands everything to `dispatchToAccounts`:
  `run-condition` skips (1) while `migration.json` exists, before any config
  is read; then `chooseAccounts` decides. `status`, `sync`, `pause` and
  `resume` act on every account (their `--json` keeps `ok` and `error`, the
  first account's that failed, and adds `accounts`; `resume` with several
  leaves an account that is not paused alone); `fix`, `deletes`,
  `settings`, `folders`, `signin` and `identity` act on the only one;
  `signin --new` takes no `--account` and always gets `noAccountPaths`
  (`chooseAccounts` reads the command's arguments for it), and `signin
  --account <id> --abandon` gets an unfinished add's paths and refuses a
  listed account, legacy mode's included. What
  the units call (`run-condition`, `run`, `notify`, `fix-run`) takes no
  `--account` in legacy mode and needs one in accounts mode, the mode checked before the
  id: legacy mode lists `account1` too, and an instance must never run the
  account the plain units run. One exception keeps the pre-5.1 rule: a
  plain `run-condition` with no account at all and `singleConfigGone`
  exits 255 with the loader's error, a failure systemd records, not a skip
  (`configGone` is its card). An instance whose account is not listed
  still skips (1). Since 5.2 every child the window runs names its account
  at index 1 (`sync --account account1 --json`): `Backend::control` (sync,
  pause, resume, fix, deletes), `SettingsController` (built when queued, so
  a queued change and the read after it keep their account; its `account`
  is set when Settings opens, and a read of another account fills nothing),
  `FolderTree` in Settings, `SetupController::signIn(account)` for a
  sign-in again (no `signin --abandon` after cancelling one) and the
  identity check a `Backend` starts on a held account. The view with
  no account (empty id) passes none, and `accounts --migrate`, `takeover`,
  `setup`, and the first setup's `signin`, `signin --abandon` and
  `folders --remote drive-sync:` never carry one.
