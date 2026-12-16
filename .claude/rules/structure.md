---
paths:
  - "drive-sync.pro"
  - "src/resources.qrc"
  - "tests/*.pro"
  - "tools/harness/*.pro"
  - "bin/*"
  - "pkgbuild/**"
  - "assets/**"
  - ".github/workflows/pages.yml"
---

## Structure

```text
drive-sync.pro          qmake project
bin/build               qmake6 + make into build/drive-sync
bin/test                builds and runs build/tests/drive-sync-tests offscreen
bin/install             bin/build, then makepkg -fsi with BUILDDIR/PKGDEST under build/
bin/harness             builds tools/harness into build/harness and runs it with the given options
src/accountlist.{h,cpp}  the window's accounts: one Backend per account the resolver lists (or the view with no account), the selection, in-place adoption with one; QML's "backend" is current()
src/accounts.{h,cpp}    the one resolver: legacy or accounts mode, every account's BackendPaths (paths and unit names), notices, labels; --account and chooseAccounts (which accounts a command acts on); accountRcloneConfigPath and isUnfinishedAdd (an account signin --new made, with no config.json yet)
src/accountmove.{h,cpp}  the move of the single config to account1: plannedMoves, moveBlocker, moveToAccounts with its journal and rollback; `drive-sync accounts [--migrate]`
src/accountrecord.{h,cpp}  the account record (accounts/<id>/account.json, accounts mode only, never a client or token): read, write, classifyRemote (shipped only for a remote named drive-sync with the shipped client, else other; own only from signin --new), ensureAccountRecord (config dump with the account's --config, written under AccountWriteLock, an existing record never replaced); dumpRcloneSections and rcloneConfigFile, shared with the identity read
src/identity.{h,cpp}    the account's Google identity: readDriveRootId (the section's checks, then the My Drive root id from rclone's -vv line, stderr in memory only, never printed), parseRootFolderId; the identity hold (<appState>/identity-hold.json: read, write, clear), kSignInTimeoutMs; identityHoldRefusal, the refusal of every command a hold holds; IdentityLock (<appState>/identity.lock; only a sign-in again waits for it, kSignInIdentityLockWaitMs); identityUnsupportedReason (a section with no identity); scrubbedOfSecrets (the client, the section's own client and tokens out of rclone's words); identityAfterRun, the first read after a run (<appState>/identity-read.json); identityStatus and identityLine for `drive-sync accounts`; retryIdentity, a held account checked again (the watchdog, the window, `drive-sync identity`), and runIdentityCommand
src/main.cpp            commands run headless (status, sync, pause, resume, takeover, fix, deletes, signin, setup, settings, folders, accounts, identity, and run-condition, run, notify, watchdog, fix-run for the units); otherwise the window
src/synclog.{h,cpp}     pure parser of the rclone bisync log into SyncRun records
src/snapshot.{h,cpp}    buildSnapshot(): the one place the state is decided; tone; the JSON contract
src/backend.{h,cpp}     the window's state: log watch, systemctl calls, conflict scan, headline rules (summarize); follows the resolver (setResolver), starts the move (startMove)
src/clockformat.{h,cpp}  12 or 24 hours, read from the Omarchy bar clock in shell.json
src/conflictcache.{h,cpp}  conflict count shared through <appState>/conflicts.json (the account's state folder: ~/.local/state/drive-sync-app/accounts/<id>/, or the state root in legacy mode)
src/statuscommand.{h,cpp}  `drive-sync status [--json]`: same sources, read once, synchronously
src/syncconfig.{h,cpp}  the config a takeover writes; rclone arguments; filtersUsable (the md5 check)
src/pausestate.{h,cpp}  the pause mark (<appState>/paused.json) and "next 08:00"
src/controlcommands.{h,cpp}  sync, pause, resume, run-condition, run (execs rclone); runProcess
src/fixstate.{h,cpp}    the fix's state machine in <appState>/fix.json (steps, questions)
src/fixcommand.{h,cpp}  `drive-sync fix` and `fix-run` (the account's fix unit, drive-sync-fix@<id>.service): dry run, base run, questions, final run; unitState and unitBusy (a unit at work), which signin uses too
src/listingdiff.{h,cpp}  reads bisync's .lst listings (Go %q names) and compares both sides, as drive-sync.sh did
src/machineguard.{h,cpp}  the runOnlyWhen check of the machine: the config's in legacy mode, machine.json in accounts mode
src/blockeddeletes.{h,cpp}  a max-delete stop: its deletions from the log, the one-run mark (allow-deletes.json), the raised guard, `drive-sync deletes`
src/legacymigration.{h,cpp}  moves the SyncWatch and drivesync folders to the drive-sync names (state to drive-sync-app); first thing main() does
src/notifier.{h,cpp}    notify (ExecStopPost) and watchdog: the port of drive-sync-aviso; the watchdog also checks a held account again and cards the hold (watchHold, <appState>/notify-hold.json)
src/takeover.{h,cpp}    detect, apply with rollback, undo; `drive-sync takeover`; checkPackagedUnits and foreignDropIns (packaged units and template instances, by Id); findOldDriveSync (an old drive-sync next to accounts)
src/oauthclient.{h,cpp}  shippedOAuthClient(): the Google client, compiled in only from the git-ignored src/oauthclient.local.h (template: src/oauthclient.local.h.example)
src/signin.{h,cpp}      `drive-sync signin [--abandon]`: rclone's browser flow creates the drive-sync remote, or refreshes the config's remote; in accounts mode with the identity check (signInAgainChecked); `signin --new --own-client` (signInNew, the first account with the user's own client) and `signin --account <id> --abandon` (an unfinished add)
src/ownclient.{h,cpp}   the user's own Google client: parseOwnClient (stdin, the two fields or Google's file, checked strictly, 64 KiB at most), writeOwnClientConfig (the account's rclone.conf, 0600 from its first byte), makePrivateFolder (0700)
src/signin-page.{html,qrc}  the page rclone shows after Google (a Go html/template with @MARKER@ text slots), compiled in with the logo; signInPage() fills it
src/firstsetup.{h,cpp}  `drive-sync setup --folder`: refusals, default filters, the new user's config, startFix, then the timers
src/setupcontroller.{h,cpp}  the window's side of signin and setup; Cancel sends SIGTERM to the signin child alone
src/settingscommand.{h,cpp}  `drive-sync settings`: show; interval (config + timer drop-in) and guard at once; folder, filters and --skip through startFix with the settings-change mark
src/selectivesync.{h,cpp}  the block of cloud folders left out (escape, parse, rewrite), the tick rules, `drive-sync folders` (rclone lsjson --dirs-only)
src/settingscontroller.{h,cpp}  the window's side of Settings: a queue of `drive-sync settings ... --json` children
src/foldertree.{h,cpp}  the cloud folder tree for Settings and first setup, a level at a time through `drive-sync folders`
src/filterrules.{h,cpp}  the filters as the screen builds them: groups, paths, rules by name, advanced text; read, write, import; defaultFilters()
src/filtereditor.{h,cpp}  the window's side of the filters screen (groups, rules by name, advanced, import); text() is the whole file
src/localtree.{h,cpp}  the synced folder on this computer as a tree with ticks (QDir, never follows a link)
src/takeoversetup.{h,cpp}  the window's side of a takeover, through a child process
src/pluginsetup.{h,cpp} links the shipped bar widget and enables it through `omarchy plugin`
src/theme.{h,cpp}       Omarchy accent and Hyprland rounding (from the skill template)
src/translator.{h,cpp}  Omarchy language, JSON catalogs (from the skill template)
src/Main.qml            window, shortcuts, layout
src/AccountSelector.qml one chip per account (dot in its tone, label) from two accounts on; a click, [ or ] shows another, never while a dialog or the help is open
src/StatusPanel.qml     headline, details, the resolver's notices, progress, warning chips
src/RunsPage.qml        run list; RunDetail.qml shows the picked run
src/ConflictsPage.qml   conflict copies
src/HelpOverlay.qml     "?" overlay
src/BarBanner.qml       offer to put the widget on the bar (B), or why it could not
src/ControlsRow.qml     sync now (S), pause (P), resume (U), open folder (O); Settings (,) on the right
src/PauseMenu.qml       the three pause lengths (1, 2, 3)
src/TakeoverBanner.qml  offer to take over (T), or what blocks it; TakeoverDialog.qml confirms
src/SetupBanner.qml     offer first setup (T) when there is no drive-sync at all
src/SetupDialog.qml     sign in, the folder, the cloud folders, start; with "again", only the sign-in (I), worded for a held account and by the answer's reason
src/SettingsDialog.qml  Settings (,): General, Cloud folders and Filters pages (Ctrl+1/2/3), Ctrl+S saves the page shown
src/FolderTreeView.qml  the tree with ticks, over folderTree or localTree; takes its own keys (arrows, J K, Space, Left, Right) while it has the focus
src/FiltersEditor.qml   what does not sync: groups, the local tree, rules by name, advanced and import; Settings' Filters page and setup's step 4 (Ctrl+E)
src/FixBanner.qml       offer to fix (F) after lost listings, out of sync or changed filters
src/FixDialog.qml       the fix's start, the dry run to confirm (Enter) and a stopped step (retry; X cancels)
src/FixQuestions.qml    the files that changed in the cloud during the base run: C cloud, L notebook, Enter sends
src/DeleteBanner.qml    offer to review the deletions (D) after a max-delete stop
src/DeleteDialog.qml    those deletions per side, and the typed count that lets one run through (Enter)
src/format.js           relative times, durations, sizes
src/i18n/*.json         en (plural forms only) and pt-BR
tests/                  Qt Test suite
tools/harness/          offscreen harness: the real Main.qml over a made-up drive-sync, saved as a PNG
plugin/                 Omarchy bar widget (id drive-sync), installed to /usr/share/drive-sync/omarchy-plugin; reads `drive-sync status --json --all` (version 3)
site/                   project page on GitHub Pages (drive-sync.selflabs.org): index.html, privacy.html, terms.html, style.css, i18n.js (pt-BR and the EN/PT switch)
.github/workflows/pages.yml  publishes site/, copying the icon and window-runs.png in from assets/
docs/superpowers/       git-ignored, local only: design (specs/) and step plans (plans/)
pkgbuild/               PKGBUILD, .desktop, units/ (/usr/lib/systemd/user: the plain drive-sync, drive-sync-watchdog and drive-sync-fix user units, and the templates drive-sync@.service, drive-sync@.timer and drive-sync-fix@.service, one instance per account)
assets/icons/           launcher icon, installed by the PKGBUILD, and the logo of the Google Cloud consent screen (no tile, dark outline; `google-cloud-logo-120.png` beside it is the 120 px upload, rendered with `rsvg-convert -w 120 -h 120 assets/icons/drive-sync.svg -o assets/icons/google-cloud-logo-120.png`, so redo it whenever the SVG changes)
assets/images/          README pictures: window-*.png from bin/harness over a made-up log; bar-*.png are real screens with no file names
```
