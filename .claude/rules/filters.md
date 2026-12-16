---
paths:
  - "src/filter*"
  - "src/selectivesync.*"
  - "src/foldertree.*"
  - "src/localtree.*"
  - "src/FiltersEditor.qml"
  - "src/FolderTreeView.qml"
---

## Filters and selective sync

- **Selective sync rules** (tried with rclone 1.75.2): the block sits at the
  top because filter rules are first-match; each line is
  `- /<folder>/**` with `\ * ? [ ] { }` escaped by a backslash; a name with a
  line break cannot be left out. A folder left out after it was synced keeps
  its local copy (bisync ignores it on both sides from then on); ticking it
  again is a union, so its local copy goes back up, files deleted in the cloud
  meanwhile included. A block line the code never writes (a `+` rule) makes
  the block "edited by hand", and the tree refuses to change it. A block keeps
  its line ends (CRLF too) and its blank line, or lack of one, after `# END`.
  The tree keeps only listing entries right below the folder listed: one
  named after the folder itself would nest the tree in itself (a crash seen
  with a wrong fake). `drive-sync folders` passes SIGTERM to its rclone and
  sets PR_SET_PDEATHSIG on it; the window stops a listing with SIGTERM.
- **The filters screen (step 4c) owns three blocks at the end of the
  filters file**: `# BEGIN DriveSync: ready-made groups` (a `# group: <id>`
  line before each group's exact rules), `paths on this computer` and
  `rules by name`, written in that order after every other byte. rclone
  takes the first match, so text written by hand (the advanced part, the
  cloud-folders block at the top included) keeps winning over them. A block
  with a line the screen never writes is read as advanced text, whole, so
  nothing is dropped. An import moves a plain line into the screen only
  when the text has no `+` or `!` rule, since moving an exclude below an
  include could change what matches first. `defaultFilters()` is the
  default groups' block under a short header. The blocks are read only when
  nothing but blank lines follows them; text after one (a hand edit) makes
  the whole file advanced text, so nothing moves. The Filters page saves
  only when `FilterEditor::edited()` (by meaning, never by bytes) says so,
  since a save starts a resync. Values are never trimmed except where they
  are typed: a tree path may begin or end with a space. rclone 1.75.2 drops
  the spaces at the end of a rule line, escaped or not (tried 2026-11-17),
  so a final space is written as `[ ]`; a name with a line break cannot be
  a rule, and the local tree shows it always synced.
