# CLAUDE.md - drive-sync

Single source of truth for agents and humans working on this repository.
`AGENTS.md` only points here.

## Overview

DriveSync is an Omarchy desktop app (Qt 6, C++ and QML) that shows the state
of `drive-sync`, the rclone bisync of `~/Drive` with Google Drive that runs
from a user timer every 15 minutes (`drive-sync@account1.timer` since step
5.1, `drive-sync.timer` for the single config of older versions until the
move to accounts), in a window, on the
Omarchy bar (its widget ships in the package) and through
`drive-sync status --json`. It reads the rclone log, asks systemd, and looks
for conflict copies. It writes its own state (`~/.local/state/drive-sync-app/`),
the link to its bar widget, and, when the user accepts, the bar layout through
`omarchy plugin`. Since step 2 it can take over a drive-sync made by
`drive-sync.sh` (`drive-sync takeover`): its packaged user units then run the
same rclone command (since step 5.1 as `account1`: config and filters with
their `.md5` in `~/.config/drive-sync/accounts/account1/`, the old
`ExecCondition` in `machine.json`, `drive-sync@account1.timer` turned on;
`takeover --undo` only from a pre-accounts takeover, refused and touching
nothing once `accounts/` or `disconnected/` exists), and the window,
the bar and the command line can sync now, pause and resume. Since step 3 it
fixes a broken base (`F`, `drive-sync fix`): a resync with the folder in use,
run by the account's fix unit (`drive-sync-fix@<id>.service`, the plain
`drive-sync-fix.service` in legacy mode), which only starts after the user confirms a
dry run and touches single synced files only as the fix's comparison or the
user's answers say. It never starts a resync or touches a synced file
otherwise. Since step 5b, after `--max-delete` stopped a run, it lists what
that run would delete (`D`, `drive-sync deletes`) and lets one run through
with the guard raised once the user types how many files that is. Since
step 4a it sets up a drive-sync where none exists (`T`, `drive-sync signin`
then `drive-sync setup --folder`): rclone's own browser sign-in with the
DriveSync OAuth client, the default filters, the config, and a fix whose dry
run the user confirms; and a token Google no longer accepts is the cause
`signIn`, with `I` to sign in again. Since step 4b it has Settings (`,`,
`drive-sync settings`, `drive-sync folders`): the interval (a drop-in for
the packaged timer) and the max-delete guard at once; the folder, the
filters and selective sync (a marked block at the top of the filters)
through the fix, undone byte for byte when that fix is cancelled before its
base; "late" is three intervals. The plan for growing it into the
owner of drive-sync is `docs/superpowers/specs/2026-11-07-drive-sync-manager-design.md`; `docs/` is git-ignored,
so that file exists only in the maintainer's working copy. The `drive-sync` scripts themselves live
in the DIY repository (`assets/omarchy/home/.local/bin/drive-sync.sh` and
`drive-sync-aviso`), not here.

Built following the `omarchy-app` skill (`~/.claude/skills/omarchy-app/`):
one window, one job, keyboard first, follows the Omarchy theme and language.

**Names.** The product is shown as "DriveSync". Its machine names are
`drive-sync` (package, `/usr/bin/drive-sync`, `/usr/share/drive-sync`, the
`.desktop` file and Hyprland class, the bar widget id, `~/.config/drive-sync`,
`~/.local/share/drive-sync`) and `drive-sync-app` for the state folder, because
`drive-sync` is also what it manages: the units, `drive-sync.log` and the old
`drive-sync.sh` and `drive-sync-aviso`. The AUR has an unrelated `drivesync`, so
that name must never come back. The repository was `drivesync` until
2026-11-20 and is now `drive-sync` (`github.com/CaTeIM/drive-sync`, the page
at `drive-sync.selflabs.org` since 2026-11-20); what was named after it followed:
`drive-sync.pro`, `tests/drive-sync-tests.*`, `fakeDriveSync` and the bar's
`action.open` i18n key. `drivesync` stays only where it names the app's old
name (the legacy migration, the plugin swap, `takeoverLockHeld` and their tests).

System map (components, data flows, boundaries): see [ARCHITECTURE.md](./ARCHITECTURE.md).

## Stack

- C++17, Qt 6 (core, gui, qml, quick, quickcontrols2, dbus), qmake.
- QML with the Material style, dark theme, Omarchy accent.
- Qt Test for tests, run offscreen.
- Packaged with a local `PKGBUILD` and `makepkg`. No other dependencies.

## Working rules per piece

The detail of each piece lives in `.claude/rules/`. Claude Code loads a file by itself when you
read anything under its paths. Before designing, planning or reviewing a piece without opening its
code, and in any other tool, read its file first. New detail goes to the piece's file, never here.

Until 2026-12-16 this text was in this file, so a plan or a comment that cites `CLAUDE.md` >
"How the state is decided", "Gotchas", "Structure" or "Bar plugin" means the file of that subject
below, and an "above" or "below" inside a rules file may point into another one.
When you add, rename or remove a source file, update `structure.md` too.

- **State, snapshot and log:** [`state.md`](./.claude/rules/state.md), for `src/snapshot.*`, `src/synclog.*`, `src/backend.*`, `src/statuscommand.*`, `src/pausestate.*`, `src/conflictcache.*`, `src/StatusPanel.qml`, `src/RunsPage.qml`, `src/RunDetail.qml`, `src/ConflictsPage.qml`.
- **Accounts, resolver and takeover:** [`accounts.md`](./.claude/rules/accounts.md), for `src/accounts.*`, `src/accountlist.*`, `src/machineguard.*`, `src/syncconfig.*`, `src/controlcommands.*`, `src/takeover*`, `src/Takeover*.qml`, `src/legacymigration.*`, `src/main.cpp`, `pkgbuild/units/**`.
- **The move to accounts:** [`accounts-move.md`](./.claude/rules/accounts-move.md), for `src/accountmove.*`.
- **Locks around an account's files:** [`locks.md`](./.claude/rules/locks.md), for `src/accounts.*`, `src/accountrecord.*`, `src/blockeddeletes.*`, `src/controlcommands.*`, `src/firstsetup.*`, `src/fixcommand.*`, `src/fixstate.*`, `src/identity.*`, `src/notifier.*`, `src/settingscommand.*`, `src/signin.*`.
- **Watchdog and notifications:** [`notifier.md`](./.claude/rules/notifier.md), for `src/notifier.*`, `pkgbuild/units/drive-sync-watchdog.*`.
- **The identity hold:** [`identity-hold.md`](./.claude/rules/identity-hold.md), for `src/identity.*`, `src/signin.*`, `src/snapshot.*`, `src/controlcommands.*`, `src/fixcommand.*`, `src/selectivesync.*`, `src/blockeddeletes.*`, `src/notifier.*`.
- **Account record and Google identity:** [`identity.md`](./.claude/rules/identity.md), for `src/identity.*`, `src/accountrecord.*`, `src/signin.*`.
- **Google sign-in:** [`sign-in.md`](./.claude/rules/sign-in.md), for `src/signin*`, `src/ownclient.*`, `src/oauthclient*`, `src/setupcontroller.*`, `src/SetupDialog.qml`, `src/OwnClientPage.qml`.
- **First setup:** [`first-setup.md`](./.claude/rules/first-setup.md), for `src/firstsetup.*`, `src/setupcontroller.*`, `src/fixcommand.*`, `src/SetupBanner.qml`, `src/SetupDialog.qml`.
- **The fix:** [`fix.md`](./.claude/rules/fix.md), for `src/fixstate.*`, `src/fixcommand.*`, `src/listingdiff.*`, `src/Fix*.qml`.
- **Max-delete stops and confirmed deletions:** [`deletes.md`](./.claude/rules/deletes.md), for `src/blockeddeletes.*`, `src/controlcommands.*`, `src/fixcommand.*`, `src/notifier.*`, `src/Delete*.qml`.
- **Settings:** [`settings.md`](./.claude/rules/settings.md), for `src/settingscommand.*`, `src/settingscontroller.*`, `src/SettingsDialog.qml`, `src/fixcommand.*`.
- **Filters and selective sync:** [`filters.md`](./.claude/rules/filters.md), for `src/filter*`, `src/selectivesync.*`, `src/foldertree.*`, `src/localtree.*`, `src/FiltersEditor.qml`, `src/FolderTreeView.qml`.
- **Window, QML and the offscreen harness:** [`window.md`](./.claude/rules/window.md), for `src/*.qml`, `src/format.js`, `src/i18n/**`, `src/resources.qrc`, `src/accountlist.*`, `src/backend.*`, `src/clockformat.*`, `src/theme.*`, `src/translator.*`, `src/main.cpp`, `tools/harness/**`, `bin/harness`.
- **Bar plugin:** [`bar-plugin.md`](./.claude/rules/bar-plugin.md), for `plugin/**`, `src/pluginsetup.*`, `src/BarBanner.qml`, `src/main.cpp`.
- **C++ and tests:** [`cpp-and-tests.md`](./.claude/rules/cpp-and-tests.md), for `src/*.cpp`, `src/*.h`, `tests/**`, `bin/test`.
- **Structure (what each file is):** [`structure.md`](./.claude/rules/structure.md), for `drive-sync.pro`, `src/resources.qrc`, `tests/*.pro`, `tools/harness/*.pro`, `bin/*`, `pkgbuild/**`, `assets/**`, `.github/workflows/pages.yml`.

## Commands

```sh
bin/build            # about 30 s from clean
bin/test             # 526 cases, about 58 s (sixteen run real rclone on temp folders, three of them on port 53682; one reads its binary)
bin/install          # needs sudo (pacman -U); run it in a real terminal
bin/harness --scenario running --clock "h:mm AP" --out build/shot.png   # the window offscreen, made-up data; options atop tools/harness/harness.cpp
makepkg -f           # from pkgbuild/, with BUILDDIR and PKGDEST set as in bin/install, to check packaging without sudo
build/drive-sync status --json --all   # the state as the bar sees it, every account, version 3 (0.13 s with a fresh conflict cache)
build/drive-sync status --account account1 --json   # one account; --account <id> comes first, on every command but setup, takeover, watchdog, accounts and signin --new
drive-sync open --account account2   # the window on that account (an id not listed: exit 1, chooseAccounts' message); the bar's rows run it
(cd plugin && node --test tests/*.test.mjs)   # bar widget, 52 cases; the glob is required on Node 22
build/drive-sync takeover --check              # read-only: what a takeover would move, or what blocks it
drive-sync accounts [--json]                   # read-only: mode, accounts, and whether the move to account1 can go (installed binary only; --migrate moves)
drive-sync signin --new --own-client --json < client_secret.json   # the first account with the user's own client (stdin: Google's file or {"clientId", "clientSecret"}); only in a scratch HOME before 5.4
drive-sync signin --account account1 --abandon  # removes the unfinished add signin --new left (account.json, its rclone.conf), never an account with a config.json
drive-sync identity [--account <id>] [--json]  # a held account checked again (rclone, then the hold lifted or kept); with no hold, only what is stored (installed binary only)
bin/harness --scenario setup-offer --keys o --out build/shot.png   # first setup; also setup-signing-in, setup-folder, signin-needed
bin/harness --managed --keys ",w^2w>w" --out build/shot.png   # Settings, Cloud folders page; ^3 Filters, ~X types an X
bin/harness --scenario two-accounts --keys "]" --out build/shot.png   # the selector, account2 shown; [ the previous, --select <id> before the keys
bin/harness --scenario account-held --hold unchecked --keys I --out build/shot.png   # a held account (--hold otherAccount by default) and its sign-in dialog; --signin otherAccount|unchecked|busy answers at once (keys Irw)
omarchy plugin validate plugin                # needs the folder path, not the plugin id
```

## Conventions

- C++ owns logic and anything that can fail; QML owns layout and keys. Every
  shortcut is a `Shortcut` with `Qt.ApplicationShortcut`.
- No key is printed beside a button or in a footer, nor named in a sentence
  ("Use Fix… to rebuild it", never "Press F") (Omarchy's apps do the
  same): `?` lists every key (`HelpOverlay.qml` and the README table, kept
  together), and each button names its key in a `ToolTip` on hover.
- Every visible string goes through `qsTr()`/`tr()` with `%1` placeholders and
  `%n`/`%Ln` plurals; add each new one to `src/i18n/pt-BR.json` (and to
  `en.json` when it is plural). Bindings that format times read
  `translator.language`.
- Clock times show 12 or 24 hours like the clock on the Omarchy bar, never
  by the language: the `omarchy.clock` entry of `~/.config/omarchy/shell.json`
  (`format`, or `verticalFormat` on a side bar), with Omarchy's defaults file
  when the user's has no layout and the system locale when the bar has no
  clock. The window watches the file (`ClockFormat`, passed to `format.js` as
  `clockFormat.timeFormat`), the notifications read it once, and the widget
  reads it with a `FileView`. The rule exists twice, `src/clockformat.cpp` and
  `plugin/DriveSyncModel.js`: change both together.
- Corners use `theme.radius`; small elements `Math.min(4, theme.radius)`.
- Comments explain why, in full sentences, in English.
- No em or en dashes anywhere (house rule of the owner).

## Hard rules

They protect the synced files or a secret, so they hold whatever file is open. Others of the kind
sit with their piece: rclone's `--dump` (`identity.md`), filter changes (`settings.md`), raising
the max-delete guard (`deletes.md`).

- **The app was SyncWatch until 2026-11-11 and drivesync until 2026-11-14.**
  `main()` first calls `migrateFromLegacyNames()`, which renames
  `~/.config/{drivesync,syncwatch}` and `~/.local/share/{drivesync,syncwatch}`
  to `drive-sync`, and `~/.local/state/{drivesync,syncwatch}` to
  `drive-sync-app`, and rewrites the paths inside `config.json` and every
  `taken-over/*/manifest.json`. The newer old name wins when both exist.
  So running `build/drive-sync` with any argument migrates the real home:
  never do it while the installed binary is still the old `drivesync`, which
  would then lose its config (test in a copied HOME instead: copy the three
  folders into a temp dir, rewrite the home in the copied JSON, run with
  `HOME=<dir>`). Since step 5.1 a copied HOME is not enough for `watchdog`
  and `accounts --migrate`: they change user units, and `systemctl --user`
  reaches the real user manager whatever HOME says. The move takes
  `systemctl` from its paths, which the tests fake; by hand it is tried
  only through the installed package. Opening the window counts too:
  `build/drive-sync` with no argument starts `accounts --migrate` on a
  legacy home (or one with a journal), run by itself (`build/drive-sync`);
  look at the window with `bin/harness` instead. `PluginSetup` swaps the `drivesync` widget for `drive-sync`
  on the bar by itself (`enable drive-sync --after drivesync`, then `disable
  drivesync`, then it removes the dangling link). The PKGBUILD
  `conflicts`/`replaces` `syncwatch` only: `drivesync` was dropped on
  2026-11-18, because that name belongs to another project in the AUR.
  Keep the old names only in those places, in `takeoverLockHeld` and in the
  tests of them.
- **`~/.local/state/drive-sync` is the old drive-sync.sh's**, not the app's: it
  holds the resync pause mark (`BackendPaths::stateDir`), and a takeover moves
  it aside whole. The app's own state therefore lives in
  `~/.local/state/drive-sync-app`; never put app files in the other one.
- **A bisync run with the filters' `.md5` missing or stale destroys its base.**
  Tried with rclone 1.75 on 2026-11-08: the run stops with a critical error and
  renames the listings to `-err`, and from then on even the right filters fail
  until a resync. So `drive-sync run` checks `filtersUsable` before it execs
  rclone, the takeover copies the filters with their `.md5`, and no byte of the
  filters (comments included) may change outside a flow that resyncs. The fix
  is that flow: edit `filters.txt`, then `F`; runs are refused until it ends.
- **A bisync lock written without `--max-lock` never expires.** Tried with
  rclone 1.75.2 on 2026-11-11: a base run killed with SIGKILL and no
  `--max-lock` leaves `Expires at 0001-01-01`, so every later run fails with
  "prior lock file found". The fix's dry run and base run pass
  `--max-lock 2m` (the final run keeps the config's own), and a lock
  line in what a run just wrote (never an older line of the log) is waited
  out once, 130 s.
- **The OAuth client is never printed.** It reaches the code only through
  `shippedOAuthClient()`; `signin` replaces it in rclone's errors with
  `<client id>` and `<client secret>`, keeps rclone's stdout (which can hold
  the section and the token) in memory, and the tests use a made-up client.
  `src/oauthclient.local.h` is git-ignored and filled by the maintainer by
  hand; `drive-sync.pro` and the test project define `HAVE_LOCAL_OAUTH` only
  when it exists, and qmake must run again after it appears (`bin/build`
  does). The build prints nothing when it is missing, and since step 5.3
  such a build must never be installed: the first `notify` after a success
  writes `account1`'s record with `client` `other` and `madeByDriveSync`
  false (no shipped client to compare with), and a record that exists is
  never classified again (`ensureAccountRecord`). That matters only for a
  remote named `drive-sync` (first setup's): any other name, a takeover's
  `gdrive` with the shipped client included, is `other` whatever the build
  carries (review fix 1).
- **Every test reaches rclone in a sandbox.** `initTestCase` points
  `RCLONE_CONFIG` at a temp file and puts a fake `xdg-open` first on `PATH`
  for the whole binary. An rclone `alias` remote names bisync's listings after
  its target, not after the alias, so the end-to-end tests point
  `config.remote` at a local folder instead.
- **The repo lives under `~/Drive`**, mirrored by drive-sync. Its filters skip
  `/GitHub/**/build/**`, so every build output (qmake, tests, makepkg) goes
  under `build/`. Do not let makepkg write `pkgbuild/src` or `pkgbuild/pkg`.

## Deploy

Local only: `bin/install` installs the package with pacman, which puts
`/usr/bin/drive-sync`, the `.desktop` entry, the icon and the bar widget in
place, so it shows up in the Omarchy launcher. The DIY repository records it in
`docs/omarchy.md` (packages built from a local repository). Bump `pkgver` in
`pkgbuild/PKGBUILD` and `app.setApplicationVersion` in `src/main.cpp`
(both calls) together, after closing the changelog.

**Versions** (decided 2026-11-21). Until then everything sat in
`[Unreleased]` at `0.1.0`. The first version closes when step 5.5
(disconnecting an account) is done, and only then is it pushed and tagged; from that one on, every set of
fixes or improvements that reaches `master` closes a version. Numbers are
CalVer `YYYY.M.R` (the `calver-bump` skill), the first one
`2026.11.1` if it closes in November (pacman orders it above `0.1.0`). Each
version gets an annotated tag `vYYYY.M.R`, pushed with the commit that
closes it.

The first install of step 5.1 moves the maintainer's single drive-sync to
`account1` (the watchdog, the window at start, or `drive-sync accounts
--migrate`): it turns `drive-sync.timer` off and `drive-sync@account1.timer`
on, and moves the interval drop-in. That is a notebook customization, so
the DIY repository follows in the same session (its `docs/omarchy.md`
drive-sync row and Parte 5, its `[Unreleased]`); the plan of step 5.1 keeps
the drafts and the checks to run by hand (its Task 16).

The project page publishes itself: a push to `master` that touches `site/`,
`assets/icons/`, `assets/images/` or the workflow runs `pages.yml` (the repo's
Pages source is "GitHub Actions"). To preview it locally, copy the icon to
`site/favicon.svg` and `window-runs.png` to `site/images/` (both git-ignored)
and open the HTML file; delete the copies afterwards, since `site/` syncs to Drive.

- **`site/privacy.html` and `site/terms.html` are what Google's sign-in
  screen links to.** The Branding of the DriveSync Google Cloud project
  points at `https://drive-sync.selflabs.org/`, `.../privacy.html` and
  `.../terms.html`, with `selflabs.org` as the authorized domain (the
  brand was never approved on `cateim.github.io`, so on 2026-11-20 the page
  moved to its own subdomain). The page is GitHub Pages with a custom
  domain: the repo's Pages `cname` is `drive-sync.selflabs.org` (set
  through the API, no CNAME file, since the workflow publishes), Cloudflare
  has a DNS-only CNAME to `cateim.github.io` (never proxied, or GitHub's
  certificate fails), and `selflabs.org` is a verified Pages domain of the
  CaTeIM account (TXT `_github-pages-challenge-cateim`), which keeps anyone
  else from taking the subdomain. `cateim.github.io/drive-sync/` redirects
  there. A change in what the app reads, stores or sends changes the
  privacy page, its date and its pt-BR text in `site/i18n.js` in the same
  commit. Renaming either page moves the URL with no redirect, so it means
  updating the Branding links the same day.
- Every element with `data-i18n` (or `-content`, `-alt`) needs its pt-BR
  line in `site/i18n.js`; a missing one stays English and warns in the
  console.
