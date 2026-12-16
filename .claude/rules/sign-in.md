---
paths:
  - "src/signin*"
  - "src/ownclient.*"
  - "src/oauthclient*"
  - "src/setupcontroller.*"
  - "src/SetupDialog.qml"
  - "src/OwnClientPage.qml"
---

## Google sign-in

- A run whose errors say Google refused the token (`isTokenError`:
  `invalid_grant`, `invalid_client`, `unauthorized_client`, `token expired`,
  any case) has `causeKind` `signIn` with no detail: the critical card says
  "Open DriveSync and sign in again", the window offers `I` when it runs
  drive-sync, and nothing repeats rclone's `rclone config reconnect`. A fix
  that failed on such an error is `fixFailed` with `causeKind` `signIn` too.
  `couldn't fetch token` alone is no sign-in: rclone 1.75.2 writes it for a
  refused connection or a 5xx too (tried 2026-11-14 with a token URL nobody
  answers).
- **Google sign-in goes through rclone, never through DriveSync** (tried with
  rclone 1.75.2 on 2026-11-14, scratch `RCLONE_CONFIG`, fake client, fake
  `xdg-open`). `rclone config create <name> drive client_id <id>
  client_secret <secret> scope drive` with stdin at EOF writes the section
  first, opens the browser through `xdg-open`, prints `Waiting for code...`
  and waits on port 53682; the token is written by rclone. `rclone config
  update <name> config_refresh_token true` runs the same flow on an existing
  remote (sign in again, with that remote's own client, and the config's
  `--config` when it has one). stderr carries "go to the following link:
  http://127.0.0.1:53682/auth?state=...", which `signin` relays (a
  `{"link"}` line with `--json`). `rclone config reconnect` needs a terminal (`Failed to read line: EOF`): never use it, and
  never show its advice from the log. A create killed while waiting leaves the
  section without a token, which `drive-sync signin --abandon` removes (only
  with no DriveSync config, and only DriveSync's own: type drive with the
  shipped client id). `signin` reuses such a remote (signed in again when
  lsjson refuses its token, made again when it has none) and never takes a
  `drive-sync` remote with another client. `bisync --resync --filters-file F` writes
  `F.md5`, so a new user's base run makes the md5 the normal runs need; until
  then `drive-sync run` refuses (cause `filtersChanged`, which offers `F`).
- **A new account signs in with the user's own client** (step 5.3, Task 9;
  Google blocks the shipped one for anyone but its project's owner).
  `signin --new --own-client` reads it from stdin only
  (`SignInTools::readStdin`, fd 0 in `defaults()`, at most 64 KiB + 1
  bytes; more is refused unparsed), as `{"clientId", "clientSecret"}` or
  Google's downloaded file (`installed`; `web` is refused), checked whole
  (`QRegularExpression::anchoredPattern`: a `$` alone lets a final line
  break through, which would end the INI line). In order: the refusals
  (legacy mode, writing nothing; the move's journal; any account listed:
  5.3 makes `account1` only; the takeover lock; `machine.json`'s guard;
  then the client); the signal handler; under the takeover lock the id,
  the new account's `identity.lock` (held to the end, so a second `--new`
  or an `--abandon` refuses; it makes the state folder, which a failure
  leaves, as first setup's cancel does) and `AccountWriteLock`; the config
  folder, which may be missing, empty or an unfinished add (removed, never
  reused: a working token would add whichever Google account it held) and
  holds nothing else, else refused naming the file; `accounts/` made, the
  account's folder made 0700 (`makePrivateFolder`); `account.json`
  (`madeByDriveSync`, `client` `own`, `remote` `drive-sync-account1`,
  `rcloneConfig` its file); `rclone.conf` with `type`, `client_id`,
  `client_secret`, `scope` and no token (`writeOwnClientConfig`, `NewOnly`
  with owner read and write: 0600 from its first byte, so no moment exists
  when others can read the secret). Then `{"account": "account1"}` (text:
  `account account1`), rclone's flow on that section (`config update
  drive-sync-account1 config_refresh_token true`, the page, `--config` the
  account's file; no client in argv, stderr scrubbed of the own client),
  `readDriveRootId` (its listing is the token's check) and the id stored
  under `AccountWriteLock`. Any failure, a SIGTERM included, removes the add
  under that lock by the computed paths (`accountRcloneConfigPath`, the
  record path) and its folder when empty, never `accounts/` (an empty one
  removed beside a stale `config.json` would flip the machine to legacy
  mode) and never a path a record names, so never the shared rclone.conf.
  rclone rewrites the file through a new inode and keeps its mode (0600
  stays 0600; checked 2026-11-21). A successful `--new` leaves an
  unfinished add (`isUnfinishedAdd`: a record DriveSync made, no
  `config.json`), which the resolver does not list; 5.4's setup takes it
  from there, and first setup in 5.3 does not know it (an open question of
  Task 9). Not verified, read from `watchConfig`: once such an account has
  its `config.json` (5.4), the window watches that folder, so every token
  write rclone makes beside it fires the config watch.
- **The page after Google is DriveSync's, through rclone** (tried with
  rclone 1.75.2 on 2026-11-20). `config create` and `config update ...
  config_refresh_token true` both take `config_template_file <file>`, and
  rclone serves that file at `http://127.0.0.1:53682/` when the browser comes
  back; the option is not written into `rclone.conf`. `signin` passes
  `signInPage()` (`src/signin-page.html`, its text through `tr()` in the
  Omarchy language, escaped with braces as `&#123;`, comments and the logo's
  `<desc>` stripped) from a 0600 `QTemporaryFile` that lives as long as the
  command; when it cannot be written the option is left out and rclone shows
  its own page. rclone renders it with Go's html/template, so what Google's
  error redirect carries comes out escaped: `.Name` is always rclone's
  "Auth Error", `.Description` is "No code returned by remote server:
  <error>: <error_description>" in rclone's English, and `.Code` and
  `.HelpURL` were empty.
  The page shows with `.OK` true as soon as Google returns a code, before
  rclone trades it for the token, so its text never says the sign-in
  worked: DriveSync shows that. A path that does not exist stops rclone
  before the browser opens, and a template that does not parse (a stray
  double brace, even inside an HTML comment) crashes rclone when the browser
  comes back. The real-rclone tests set `RCLONE_DRIVE_TOKEN_URL` to a closed
  local port (create honours it too), so no test reaches Google.
- **Cancelling a sign-in signals one pid.** `xdg-open` runs
  `omarchy-launch-browser`, and the browser can stay in rclone's process
  group, so a SIGTERM to the group would close it. `SetupController` sends
  SIGTERM to `drive-sync signin` alone; its handler (async-signal-safe: a
  flag and `kill()` of the rclone pid) stops rclone, and the command removes
  the half-made remote itself (Ctrl+C in a terminal too). The QProcess is
  unparented first, because deleting it would SIGKILL that cleanup.
