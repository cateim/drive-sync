---
paths:
  - "src/firstsetup.*"
  - "src/setupcontroller.*"
  - "src/fixcommand.*"
  - "src/SetupBanner.qml"
  - "src/SetupDialog.qml"
---

## First setup

- A refused run with no filters `.md5` and no listings has `causeKind`
  `firstSyncPending` (the refusal ends in `kFirstSyncPendingReason`): no base
  was ever made, so the window, a normal card and the bar say to press `F`,
  never "the filters changed". `drive-sync setup` writes
  `<appState>/first-setup.json` (what it wrote); `fix --cancel` with that
  mark and no base undoes the setup (timers off, its config and filters
  removed, its empty folders removed) and the window offers setup again. The
  base step removes the mark. Since step 5.1 setup writes `account1` in the
  accounts layout (`setupAccountPaths`: with no account listed, main hands
  it `newAccountPaths(roots, "account1")`): config and filters in
  `~/.config/drive-sync/accounts/account1/`, work dir and log in its state
  folder, `drive-sync-fix@account1.service` started and
  `drive-sync@account1.timer` turned on. It refuses when any account is
  listed (`DriveSync already runs drive-sync (<ids>)`), in legacy mode by the
  single config's name, and while `~/.config/drive-sync/filters.txt`
  exists. Those paths name an id the resolver does not list yet, so
  `accountPathsCurrent` takes a new account's paths (accounts layout, not
  managed) as current while the layout lists no account and no journal
  exists: an account that appears while setup waits on the lock sends it
  round again (75), where it refuses. The cancel leaves the state folder
  (it holds `fix.lock`, `identity.lock` and the dry run's log), but since
  step 5.3 removes what a sign in again may have left on the account
  meanwhile: `account.json` (only at the path the resolver computes for
  the id), `identity-hold.json`, `identity-read.json` and
  `notify-hold.json`, the record before the folders so they can go; a hold
  left there would refuse the next setup. A live `pending` hold (a sign-in
  under way) refuses the cancel first, touching nothing.
