# Architecture

DriveSync is an Omarchy desktop app that owns and watches `drive-sync`, an
rclone bisync of a local folder (`~/Drive` for the first account) with Google
Drive. One binary, `/usr/bin/drive-sync`, is at once the Qt Quick window, a
headless command line for the bar and scripts, and the program the packaged
systemd user units run. It is a single-user, local-only system: no server, no
database, no network service of its own besides rclone talking to Google.

## Bird's eye view

```mermaid
flowchart LR
  timer["drive-sync@&lt;id&gt;.timer"] --> svc["drive-sync@&lt;id&gt;.service"]
  svc -- "run-condition / run / notify" --> bin["/usr/bin/drive-sync (headless)"]
  bin -- "exec" --> rclone["rclone bisync"]
  rclone --> log["drive-sync.log"]
  rclone <--> gdrive[("Google Drive")]
  win["window (QML)"] --> backend["Backend + buildSnapshot"]
  backend -- "reads" --> log
  backend -- "systemctl show" --> svc
  win -- "child process" --> bin
  bar["bar widget (plugin/)"] -- "status --json --all, sync, pause" --> bin
  watchdog["drive-sync-watchdog.timer"] --> bin
```

Every reader (window, `drive-sync status`, bar) builds the same state from
the same sources: the rclone log, `systemctl show` and `list-timers`, the
conflict copies in the synced folder, and DriveSync's own state files. Every
writer (sync, pause, fix, setup, settings, takeover) is a `drive-sync`
subcommand; the window and the bar start it as a child process.

## Components

### Entry and dispatch
- **What:** splits the binary into the headless commands (a `QCoreApplication`, no display) and the window (`QGuiApplication` plus `QQmlApplicationEngine`); resolves the accounts once and hands each command the account(s) it acts on.
- **Where:** `src/main.cpp`.
- **Key names:** `migrateFromLegacyNames`, `dispatchToAccounts`, `chooseAccounts`, `chooseOpenAccount`, `usageText`.
- **Talks to:** every command module below by direct call; QML through context properties (`backend`, `accountList`, `setupController`, `settingsController`, `takeoverSetup`, `pluginSetup`, `folderTree`, `localTree`, `filterEditor`, `theme`, `translator`, `clockFormat`).

### Account resolver
- **What:** the one place that decides legacy mode (single `config.json`) or accounts mode (`accounts/<id>/`), and builds every account's paths and unit names. Also the move of the single config to `account1`, with a journal and rollback.
- **Where:** `src/accounts.{h,cpp}`, `src/accountmove.{h,cpp}`, `src/accountrecord.{h,cpp}`, `src/accountlist.{h,cpp}`; `BackendPaths` is declared in `src/backend.h`.
- **Key names:** `resolveAccounts`, `AccountRoots`, `AccountSet`, `readAccountLayout`, `accountUnits`, `windowAccounts`, `moveToAccounts`, `plannedMoves`, `moveBlocker`, `migrationJournalPath`, `ensureAccountRecord`, `classifyRemote`, `AccountWriteLock`.
- **Talks to:** the filesystem under `~/.config/drive-sync` and `~/.local/state/drive-sync-app`; `systemctl --user` for the units.
- **Details:** `.claude/rules/accounts.md`, `.claude/rules/accounts-move.md`, `.claude/rules/locks.md`.

### State engine
- **What:** parses the rclone log into runs and decides the headline, its tone and the `status --json` contract (version 2 for one account, version 3 with `--all`).
- **Where:** `src/synclog.{h,cpp}`, `src/snapshot.{h,cpp}`, `src/backend.{h,cpp}`, `src/statuscommand.{h,cpp}`, `src/conflictcache.{h,cpp}`, `src/listingdiff.{h,cpp}`.
- **Key names:** `SyncLog::parse`, `SyncRun`, `buildSnapshot`, `SnapshotSources`, `snapshotToJson`, `accountToJson`, `toneFor`, `systemdShowArguments`, `listTimersArguments`, `Backend::summarize`, `runStatusCommand`.
- **Talks to:** the log file (`QFileSystemWatcher` in `Backend`), `systemctl show`, `find` for conflict copies (cached in `conflicts.json`).
- **Details:** `.claude/rules/state.md`.

### Run path
- **What:** what the units execute: the run condition (pause, fix or move under way, machine check), the run itself (filters check, then exec of rclone), and sync, pause and resume.
- **Where:** `src/controlcommands.{h,cpp}`, `src/syncconfig.{h,cpp}`, `src/pausestate.{h,cpp}`, `src/machineguard.{h,cpp}`, `src/blockeddeletes.{h,cpp}`.
- **Key names:** `runConditionCommand`, `runRunCommand`, `runSyncCommand`, `runPauseCommand`, `loadSyncConfig`, `rcloneRunArguments`, `filtersUsable`, `runDeletesCommand`.
- **Talks to:** rclone (exec), `paused.json` and `allow-deletes.json` in the account's state folder.

### Fix
- **What:** rebuilds the bisync base of both sides (dry run, base run with `--resync`, questions, final run) as a state machine run by the account's fix unit.
- **Where:** `src/fixcommand.{h,cpp}`, `src/fixstate.{h,cpp}`.
- **Key names:** `runFixCommand`, `runFixUnit`, `FixLock`, `fixUnitBusy`.
- **Talks to:** `drive-sync-fix@<id>.service` (started through `systemctl --user`), `fix.json`, rclone.

### Sign-in and identity
- **What:** rclone's browser sign-in (with DriveSync's page shown afterwards), the user's own Google client, and the check that an account still signs in as the same Google account (the identity hold).
- **Where:** `src/signin.{h,cpp}`, `src/signin-page.{html,qrc}`, `src/ownclient.{h,cpp}`, `src/oauthclient.{h,cpp}`, `src/identity.{h,cpp}`.
- **Key names:** `runSignInCommand`, `signInAgainChecked`, `parseOwnClient`, `writeOwnClientConfig`, `shippedOAuthClient`, `HAVE_LOCAL_OAUTH`, `readDriveRootId`, `IdentityLock`, `scrubbedOfSecrets`, `runIdentityCommand`.
- **Talks to:** rclone (`config`, `lsjson -vv`), the account's `rclone.conf`, `identity-hold.json`, `account.json`.

### Setup, settings and filters
- **What:** first setup on an unfinished add, Settings (interval, max-delete guard, folder, filters, selective sync), and the cloud and local folder trees.
- **Where:** `src/firstsetup.{h,cpp}`, `src/settingscommand.{h,cpp}`, `src/selectivesync.{h,cpp}`, `src/filterrules.{h,cpp}`, plus the window-side controllers `src/setupcontroller.{h,cpp}`, `src/settingscontroller.{h,cpp}`, `src/foldertree.{h,cpp}`, `src/localtree.{h,cpp}`, `src/filtereditor.{h,cpp}`.
- **Key names:** `runSetupCommand`, `addRefusal`, `newAccountConfig`, `startFix`, `runSettingsCommand`, `runFoldersCommand`, `defaultFilters`, `SetupController`, `SettingsController`, `FolderTree`.
- **Talks to:** the Fix (folder and filter changes go through it), rclone `lsjson --dirs-only`, the timer drop-in under `~/.config/systemd/user/drive-sync@<id>.timer.d/`.

### Takeover and legacy migration
- **What:** adopts a drive-sync made by the old `drive-sync.sh` scripts (moves their units aside to `~/.local/share/drive-sync/taken-over`, with undo), and renames the SyncWatch and drivesync folders to the current names.
- **Where:** `src/takeover.{h,cpp}`, `src/takeoversetup.{h,cpp}`, `src/legacymigration.{h,cpp}`.
- **Key names:** `runTakeoverCommand`, `checkPackagedUnits`, `takeoverLockHeld`, `TakeoverSetup`, `migrateFromLegacyNames`.
- **Talks to:** `~/.config/systemd/user`, `systemctl --user`.

### Notifier and watchdog
- **What:** desktop cards after each run (`ExecStopPost`), and an hourly check that runs still happen and that a held account is checked again; also runs the pending move to accounts.
- **Where:** `src/notifier.{h,cpp}`.
- **Key names:** `runNotifyCommand`, `runWatchdogCommand`, `NotifierPaths`.
- **Talks to:** `notify-send`, `gdbus` (`org.freedesktop.Notifications`), `omarchy notification dismiss`, `notify-hold.json`.

### Desktop integration
- **What:** follows the Omarchy accent, Hyprland rounding, language and bar clock format live; links and enables the shipped bar widget.
- **Where:** `src/theme.{h,cpp}`, `src/translator.{h,cpp}`, `src/clockformat.{h,cpp}`, `src/pluginsetup.{h,cpp}`, `src/i18n/*.json`.
- **Key names:** `Theme`, `Translator`, `ClockFormat`, `PluginSetup`, `kPluginId`.
- **Talks to:** `hyprctl`, `~/.config/omarchy/language`, `~/.config/omarchy/shell.json`, `omarchy plugin`, `omarchy-shell`.

### Window UI
- **What:** one window, keyboard first: headline, runs, conflicts, banners and dialogs for takeover, setup, fix, deletes and Settings.
- **Where:** `src/*.qml`, `src/format.js`, bundled by `src/resources.qrc`; entry `src/Main.qml`.
- **Talks to:** the C++ context properties only; it never runs a process itself.

### systemd user units
- **What:** the plain units (legacy mode) and the per-account templates.
- **Where:** `pkgbuild/units/`: `drive-sync@.service`, `drive-sync@.timer`, `drive-sync-fix@.service`, `drive-sync.service`, `drive-sync.timer`, `drive-sync-fix.service`, `drive-sync-watchdog.service`, `drive-sync-watchdog.timer`.
- **Talks to:** `/usr/bin/drive-sync` with `run-condition`, `run`, `notify`, `fix-run`, `watchdog`.

### Bar widget
- **What:** Omarchy bar plugin (id `drive-sync`) that polls the state and offers sync, pause, resume and opening the window.
- **Where:** `plugin/`, entry `plugin/DriveSync.qml`; logic in `plugin/DriveSyncModel.js`, processes in `plugin/DriveSyncService.qml`, `plugin/open-history.sh`.
- **Talks to:** `drive-sync status --json --all` and the control commands; `hyprctl` and `uwsm-app` to focus or open the window.

### Project page
- **What:** static page with privacy and terms (needed by the Google consent screen).
- **Where:** `site/`, published by `.github/workflows/pages.yml`.

### Tests and harness
- **What:** Qt Test suite run offscreen (some cases run real rclone on temp folders); an offscreen harness that renders `Main.qml` over made-up data to a PNG; `node:test` cases for the bar model.
- **Where:** `tests/drive-sync-tests.cpp`, `tools/harness/harness.cpp`, `plugin/tests/DriveSyncModel.test.mjs`.
- **Details:** `CLAUDE.md` > "Commands".

## Data flows

1. **Scheduled run.** `drive-sync@<id>.timer` starts `drive-sync@<id>.service`; `ExecCondition` runs `drive-sync run-condition --account <id>` (skips while paused, during a fix or the move, or when `runOnlyWhen` fails); `ExecStart` runs `drive-sync run --account <id>`, which checks `filtersUsable` and then execs `rclone bisync` with `rcloneRunArguments`; rclone appends to the account's `drive-sync.log`; `ExecStopPost` runs `drive-sync notify`, which reads `SERVICE_RESULT`, sends cards and records the account's identity.
2. **Showing the state.** `Backend` watches the log, calls `systemctl show` and `list-timers`, reads the conflict cache and state files, and `buildSnapshot` decides the headline; the bar gets the same through `drive-sync status --json --all`.
3. **Fix.** The window (or `drive-sync fix`) shows a dry run; once confirmed, `drive-sync-fix@<id>.service` runs `drive-sync fix-run`, which steps through `fix.json` until it needs the user, fails or ends.
4. **First setup.** `SetupController` pipes the user's client to `drive-sync signin --new --own-client` on stdin; rclone's browser flow writes the account's `rclone.conf`; `drive-sync setup --account <id> --folder` writes filters and `config.json` starts a fix (whose mark is written first, so no tick runs early) and turns the account's timers on.
5. **Takeover and move.** `drive-sync takeover` copies the old unit's rclone command into `config.json`, moves the old units aside and enables the packaged ones; the move to accounts (window, watchdog or `drive-sync accounts --migrate`) relocates the single config to `account1` under a journal.

## External integrations

- **rclone and Google Drive:** the only network path. Owned by the run path, Fix, sign-in and selective sync. Config: the account's `rclone.conf` under `~/.config/drive-sync/accounts/<id>/` (never rclone's shared config); `RCLONE_CONFIG` is read by first setup.
- **Google OAuth client:** compiled in from the git-ignored `src/oauthclient.local.h` (template `src/oauthclient.local.h.example`); without it `HAVE_LOCAL_OAUTH` is unset and only the user's own client works.
- **systemd (user):** units, timers and drop-ins through `systemctl --user`; owned by the resolver, takeover, settings and fix.
- **Omarchy and Hyprland:** theme, language, clock, notifications and plugins (see Desktop integration); env vars `OMARCHY_PATH`, `HYPRLAND_INSTANCE_SIGNATURE`.
- **Desktop notifications:** `notify-send` and `gdbus`, owned by the notifier.

## Invariants and boundaries

- `buildSnapshot` is the one place the state is decided; the window, `status` and the bar never decide it on their own.
- Nothing starts rclone for a run unless `filtersUsable` passes (a missing or stale `.md5` would cost the bisync base).
- A resync only happens inside the Fix, after the user confirmed its dry run.
- Headless commands never create a `QGuiApplication`, so units and the bar never touch Wayland.
- The window and the bar change nothing directly: every write is a `drive-sync` subcommand run as a child (`QCoreApplication::applicationFilePath()` for the window).
- `systemctl show` answers are mapped by `Id`, never by position (`parseShowById`).
- `migrateFromLegacyNames` runs before anything creates a folder.
- No OAuth secret or token is printed or stored outside the account's `rclone.conf`; rclone's words pass through `scrubbedOfSecrets`.

## Cross-cutting concerns

- **Config:** `config.json` keys `version`, `remote`, `localPath`, `workDir`, `filtersFile`, `logFile`, `rcloneFlags`, `runOnlyWhen`, `intervalMinutes` (`src/syncconfig.cpp`); machine check in `machine.json` in accounts mode.
- **State:** `~/.local/state/drive-sync-app/` (per account under `accounts/<id>/`): `paused.json`, `fix.json`, `conflicts.json`, `allow-deletes.json`, `identity-hold.json`, `notify-hold.json`, `migration.json`.
- **Locks:** `AccountWriteLock`, `IdentityLock`, `FixLock`, the takeover lock.
- **i18n:** `src/i18n/*.json` and `plugin/i18n/*.json` (en and pt-BR), following the Omarchy language.
- **Env vars read:** `OMARCHY_PATH`, `SERVICE_RESULT`, `RCLONE_CONFIG`, `HYPRLAND_INSTANCE_SIGNATURE`.

## Deploy topology

Everything runs on the user's machine. `bin/install` builds with qmake and
installs a local pacman package from `pkgbuild/PKGBUILD`: the binary in
`/usr/bin`, the units in `/usr/lib/systemd/user`, the bar widget in
`/usr/share/drive-sync/omarchy-plugin` (linked into `~/.config/omarchy/plugins`
by the app). The project page is the only thing deployed elsewhere: GitHub
Pages, from `site/` on pushes to `master`. Details: `CLAUDE.md` > "Deploy".

## Code map

```text
src/            C++ modules, QML window, i18n catalogs, sign-in page
plugin/         Omarchy bar widget and its node tests
pkgbuild/       PKGBUILD, .desktop entry, systemd user units (units/)
tests/          Qt Test suite
tools/harness/  offscreen screenshot harness
bin/            build, test, install, harness scripts
site/           GitHub Pages project page
assets/         icons and README images
```

The per-file list is in `.claude/rules/structure.md`; the working rules of each
piece are in `.claude/rules/`, indexed in `CLAUDE.md` > "Working rules per piece".
