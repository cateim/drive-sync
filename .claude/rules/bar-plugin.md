---
paths:
  - "plugin/**"
  - "src/pluginsetup.*"
  - "src/BarBanner.qml"
  - "src/main.cpp"
---

- **The bar widget depends on two names.** It runs `drive-sync status --json
  --all` from the PATH, and its `W` key (`plugin/open-history.sh`) focuses the
  window whose Hyprland class is exactly `drive-sync`, or starts it, with
  `drive-sync open --account <id>` when a click names an account. Renaming
  the binary, the `open` command or its `--account` option, or changing
  `setDesktopFileName` breaks it, so change the widget in the same commit.

### Bar plugin (`plugin/`)

- Omarchy loads third-party plugins only from `~/.config/omarchy/plugins/<id>/`
  (`PluginRegistry.qml` scans `"$dir"/*/`, which follows a symlink). A pacman
  package cannot install there, so `PluginSetup` links
  `~/.config/omarchy/plugins/drive-sync` to the package's copy and, after the
  user agrees (`B`), runs `omarchy plugin enable drive-sync`. A folder or a
  foreign link at that path is never touched.
  `N` says no and is remembered in `~/.local/state/drive-sync-app/bar-declined`:
  no offer and no new link afterwards, so a removal stays removed. `N` also
  hides the "blocked" notice (someone else's folder or link at that path)
  the same way. A failed `omarchy plugin list` before the user pressed `B`
  is state `unchecked`, with no banner; after `B` it is `failed`.
- A package upgrade reaches the bar only after a shell reload
  (`omarchy restart shell`): the plugin watcher's inotify does not follow the
  link into `/usr/share`.
- `omarchy plugin validate ~/.config/omarchy/plugins/drive-sync` rejects the
  link ("symlinks are not allowed inside a plugin folder"); validate
  `plugin/`, or the link with a trailing slash.
- Never link `plugin/` from the repo by hand before installing the matching
  binary: an older `drive-sync` has no `status` command and opens its window
  instead of answering, every poll, until the 45 s watchdog stops it.
- Any file written under `~/.config/omarchy/plugins/` hot-reloads the plugin;
  for a few seconds the icon shows the unknown state. Every reload also logs
  "ShellIpc ... another handler is registered"; IPC keeps answering.
- The IPC function cannot be named `sync`: it collides with the
  `DriveSyncService` id. It is `syncNow()`: it answers `started` when any
  account can sync now (`anyCanSync`) and runs one sync per such account.
- The widget polls `drive-sync status --json --all` and accepts version 3
  only (`parseStatus` in `DriveSyncModel.js`); plain `--json` stays version
  2 for an older widget still loaded until the shell reloads. The icon shows
  the account the JSON names `worst` (`shownAccount`); an empty list is
  `noLog`. With one account the panel is 5.1's; from two on, a `Repeater`
  lists each account with its own sync, pause or resume and folder, and a
  general row syncs every account that can, pauses all or resumes the paused
  ones, and opens the window. The cursor walks `panelTargets`; `S`, `P`, `O`
  and `W` act on the account under it (`cursorAccount`), else on all. The
  quick sync (right click, `S`, IPC `syncNow()`) runs one `drive-sync sync
  --account <id>` per account whose `canSyncNow` is true, in turn, because
  the plain `sync` stops at the first account that refuses.
- Untrusted JSON on its way to argv: every command comes from a builder in
  `DriveSyncModel.js` (`syncCommand`, `pauseCommand`, `resumeCommand`,
  `openArgs`...), which puts `--account <id>` right after the command word
  and returns null for an id that does not match `^account([1-9][0-9]?)$`;
  an entry with such an id is dropped whole by `parseAccount`. A folder is
  kept only when absolute with no control character, and the folder button,
  `O` and the middle click open the account's own `folder` from the JSON
  (`folderToOpen`): `$HOME/Drive` only when no account is known at all, and
  nothing for an account whose folder was refused. Labels (folder names) go
  into translated text through `fillText`, never chained `arg()`, which
  would fill a `%2` inside a label. A source-level test checks that every
  `command` in `DriveSyncService.qml` comes from those builders.
- `open-history.sh` takes one optional argument, the account to open the
  window on: only `^account[1-9][0-9]?$` passes, as one argument to
  `drive-sync open --account`; anything else starts the window with no
  account. An open window is only focused, whatever the argument. Its node
  test runs it with nothing but fakes on `PATH`, so a missing fake can never
  reach the real `uwsm-app` and open this machine's window.
- `drive-sync status --json --all` output is parsed in
  `StdioCollector.onStreamFinished`, never in `onExited`: the two have no
  fixed order. A binary that fails to start ends the process without ending
  the stream or emitting `exited`, so `onRunningChanged` applies an empty
  answer when nothing streamed, and a 45 s watchdog stops a poll that never
  ends: both show unknown, never the last good snapshot. Only a source-level
  test covers this; the live check is opening the panel with `drive-sync`
  missing.
- Every QML `Text` sets `textFormat: Text.PlainText` (a test enforces it):
  `causeDetail` comes from the log, which is untrusted, and `cleanText` caps
  it at 200 characters on one line.
- `open-history.sh` finds the window by exact class `drive-sync`, because
  `omarchy-launch-or-focus` also matches titles.
- A catalog key the installed widget reads never changes meaning: a new
  meaning is a new key. Until `omarchy restart shell` the running shell keeps
  the old widget, but Omarchy's `Translations.qml` reloads `plugin/i18n/*.json`
  as soon as the package replaces them, so a key whose text changed (`Open
  %1` where 5.1 read `Open ~/Drive`) shows a bare `%1` there. The node test
  `keys the installed widget reads keep their text` compares every key the
  widget at HEAD reads with its HEAD text in both catalogs.
