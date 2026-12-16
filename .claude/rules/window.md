---
paths:
  - "src/*.qml"
  - "src/format.js"
  - "src/i18n/**"
  - "src/resources.qrc"
  - "src/accountlist.*"
  - "src/backend.*"
  - "src/clockformat.*"
  - "src/theme.*"
  - "src/translator.*"
  - "src/main.cpp"
  - "tools/harness/**"
  - "bin/harness"
---

## Window, QML and the offscreen harness

The window holds one `Backend` per account through `AccountList`
(`src/accountlist.cpp`, step 5.2) over `windowAccounts(roots)` (every
account, else `noAccountPaths`, and the notices). QML reads the account
shown as the context property `backend`, which `main` (and the harness)
sets again to `accountList.current()` on `selectedChanged`, connected
before the load so it runs before QML's handlers (Task 1 of 5.2 checked
that bindings and `Connections` follow the swap); `Main.qml` then takes the
new account's fix step as seen, so a waiting fix shows its banner and never
opens its dialog by itself. `drive-sync open --account <id>` selects that
account at start (an id not listed exits 1 before the window exists).
From two accounts on (`accountList.several`), `AccountSelector` shows one
chip per account over `accountList.accounts` (rebuilt on every `Backend`'s
`changed`, so each dot follows its own account); a click, `[` or `]` (both
wrap) changes the selection, and all three are off while a dialog or the
help overlay is open, so a typed count, a fix confirmation or a Settings
save stays with the account it was opened for. Settings' title then names
`accountList.currentLabel` (its own `currentLabelChanged`). With one
account none of it shows.
Each `Backend` gets a resolver from the list that resolves the whole set,
returns its own entry (by id; with one `Backend` and one entry, that entry
whatever the id, so a first setup, a takeover, a cancelled setup and the
move keep the same object) and queues one coalesced `reconcile()`, which
makes a `Backend` for an account that appeared (through a factory: `main`
gives each the old drive-sync check), drops the one of an account that
went (selecting the first and emitting `selectedChanged` before
`deleteLater`), stores each label and waits like the `Backend` during a
live move. A `Backend`'s resolver, asked by `reloadConfig` first: another id,
config, state folder or unit means the window drops every watch (log,
state folder, config folder) and adopts the new paths, so a first setup, a
takeover, a cancelled first setup and the move need no restart. Besides the
config's folder it watches the config root (`~/.config/drive-sync`), where
`accounts/` appears and the old `config.json` leaves; each recompute (the
30 s poll) looks for one that appeared since (a setup or a takeover run from
a terminal on a home with no `~/.config/drive-sync`) and asks the resolver
once when it adds a watch. While a move is live
(`migration.json` and no `moveStuck` notice) it keeps what it shows and
asks again each second: between `mkdir accounts/account1` and the config's
rename the resolver sees no account at all. A systemd answer, or a `find`,
started for the paths it left is dropped and asked again. `notices`
(`{kind, path}`) are lines in `StatusPanel`. When the layout is legacy or a
journal exists, `main` calls `startMove()` once, on the selected `Backend`
(never per `Backend`): a child `drive-sync accounts
--migrate --json` with no parent, no timeout and its output to
`/dev/null`, since a move killed halfway waits for the next trigger to
roll back; then `reloadConfig`. Its exit code is never shown: a stuck move
shows through the notice. Every other command the window runs names the
account it shows (`Backend.accountId`) right after the command word.

- **QML follows a swapped context property.** The window switches accounts
  by setting `backend` again to another `Backend` (`setContextProperty` on
  `selectedChanged`): every binding and `Connections` in every QML file
  then reads the new object and stops hearing the old one (checked on Qt
  6.12 by `contextPropertySwapRebinds`, and in `qrc:/Main.qml` through the
  harness's `--select`). That connection is made before `engine.load`, so
  it runs before QML's own `onSelectedChanged` handlers, which therefore
  already see the new `backend`. Never delete the old `Backend` before the
  swap: `AccountList` emits `selectedChanged` first, then `deleteLater`.
- Looking at the window without touching the desktop: `bin/harness` loads
  `qrc:/Main.qml` offscreen with fake `BackendPaths` (a made-up log, Drive,
  state dir, a fake `systemctl`), a fake `omarchy`, a fake `drive-sync` for
  the takeover check and a fake shell.json clock, presses `--keys`, and
  saves `window->grabWindow()`; QML warnings go to stderr. It is how the
  README window pictures are made, so it must never read this machine:
  `--real` exists for local checks only. Its takeover answer defaults to
  `managed`; `--takeover none` (and the `setup-*` scenarios) is a machine
  with no drive-sync at all, which shows the setup banner. A new context property in
  `main.cpp` needs the same line in `tools/harness/harness.cpp`, and a new
  source file the window uses needs `tools/harness/harness.pro`. Like
  `main`, it builds an `AccountList` (context property `accountList`, and
  `backend` moved to `current()` on `selectedChanged`) over made-up roots
  in its temp folder (`config/`, `app/`, `units/`, the fake paths as the
  base, `home` the temp folder it exports as `HOME`): an account the roots
  hold wins (`config-error`, `stale-config`, `move-stuck`, `two-accounts`,
  `account-held`, whose hold it writes in account1's state folder first),
  and with none the fake paths stand in, so the older scenarios (a managed
  drive-sync with no config file) look as they did. `--select <id>` selects
  that account after the load and the first wait, through the same swap a
  click or `]` makes (`--keys` sends `[` and `]` too); the status line
  prints the shown account's headline and `account=<id> accounts=<count>`.
  The harness has no pointer, so a chip's click and its tooltip are seen
  only in the real window. Its fake `drive-sync` logs each call as
  made, then drops `--account <id>` after the command before it answers;
  its `settings --json` answer is the same made-up folder for every
  account, and its `identity` answer checks nothing (`skipped`, still
  held), so a held scenario keeps its hold. With `--real` the paths'
  `self` is the harness binary itself, so the identity check a `Backend`
  starts on a held account (like every key's command there) runs the
  harness, never drive-sync.
  It calls `startMove()` once, as `main` does, and the fake `drive-sync` answers
  `accounts --migrate --json` (`stuck` for `move-stuck`, else
  `notNeeded`); never with `--real`, where `self` would move this machine.
- The Material `Button` background (an elevation effect) does not render in
  the offscreen harness; `BarBanner.qml` draws its button's background itself.
- **The harness sets HOME to its temp folder** (unless `--real`), with a
  made-up synced folder and a link in it: the filters screen lists the
  folder in the setup field, and `~/Drive` must never be this machine's.
