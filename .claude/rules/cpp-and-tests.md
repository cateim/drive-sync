---
paths:
  - "src/*.cpp"
  - "src/*.h"
  - "tests/**"
  - "bin/test"
---

## Gotchas

- `unix` is a predefined macro with GCC on Linux: a variable or lambda named
  `unix` fails to compile.
- moc reads a `'` inside a raw string literal as a char literal: a test with
  `R"(q'uote)"` made moc generate nothing ("No relevant classes found") and
  the link fail on the vtable. Use a plain escaped string there. A `\"`
  inside a raw string, or a raw string followed by another literal
  (`R"(...)" "\n"`) inside a macro, breaks moc the same way ("missing ')' in
  macro usage" on a line far below).
- **The real-rclone sign-in cases need port 53682 free**
  (`signinServesTheTranslatedPage`, `signinPageEscapesWhatGoogleSends`,
  `signinNewRealRcloneSignsAWrittenSection`). rclone's browser flow listens
  there and exits at once when another process holds it, which used to
  fail a case with an empty page. Each now binds the port first as Go does
  (`SO_REUSEADDR`, so a TIME_WAIT left by an earlier case is no holder),
  waits up to 5 s for it, and fails with "port 53682 is in use by another
  process" (`waitForRclonePort`, `rclonePortCheckSeesABusyPort`); it never
  skips. A sign-in left open in DriveSync's window, or another rclone
  sign-in, holds it: `ss -ltnp 'sport = :53682'` names the process.
- **Never use local-time `QDateTime` in hot paths.** On this machine each
  local-time conversion or comparison costs about 0.2 ms (Qt resolves the
  zone every time). `QDateTime::fromString` per log line made opening the app
  take 14 s of CPU. `synclog.cpp` builds fixed-offset times by hand, and
  `Backend` compares against `currentDateTimeUtc()`. Parsing the 3 MB tail of
  the real log takes about 90 ms.
- `QString::arg` reads `%1000` as placeholder `%10`: build microsecond values
  as numbers, never by appending zeros after `%1`.
- clangd shows "file not found" for every Qt header because there is no
  `compile_commands.json`; the qmake build is the truth.
- **After the repository moves, `make -B` once in `build/tests`.** The test
  object compiled before the 2026-11-20 rename kept the old `SRCDIR`
  (`.../GitHub/drivesync/...`): qmake's new `DEFINES` do not make `make`
  rebuild it, so 8 cases failed on paths until
  `make -B -j"$(nproc)"` there. A failure naming the old folder is that.
- moc also breaks on JSON in raw string literals inside a test macro ("missing
  ')' in macro usage" at the end of the file): build test JSON with
  `QJsonObject`.
