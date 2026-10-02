# Configuration recovery safety patch

This patch applies **on top of** Chatter's Smart Chat Rules patch and Opponent Chat hotfix.
It changes startup configuration recovery; it does not change normal settings storage.

Normal settings are stored in `%APPDATA%\Chatter\config.json` and the rotating backup is
`%APPDATA%\Chatter\config.json.bak` (see `src/core/PathUtil.cpp`).

## Behaviour

- A valid `config.json` loads normally. Existing v1/v2 configs still load.
- On an actual first launch, with *neither* config nor backup present, defaults are
  created as before.
- If `config.json` exists but is malformed, unsupported, incomplete, too large,
  unreadable, or has invalid UTF-8, it is **not** moved, deleted, or overwritten.
  Chatter shows the file's path and the specific error.
- If `config.json` is missing but `.bak` exists, Chatter also stops and offers
  recovery rather than silently creating defaults.
- Only a parseable, structurally valid `.bak` can be offered for recovery.
- The recovery dialog defaults to **No**. No quits without changing the files.
- Yes copies a rejected original to `config.corrupt-<timestamp>.json`, copies
  the validated backup into a temporary file, checks it again, and atomically
  installs it as `config.json`. The existing `.bak` is retained as-is. If any
  required step fails, startup aborts and the original and backup are retained.
- If neither config nor backup can be read, Chatter shows the reasons and exits.
  It will not run from defaults and overwrite settings on exit.
- The ordinary full-backup import flow now checks each write, preserves the
  previous config first, and only changes in-memory settings after persistence
  actually succeeds.

## Running tests (on Windows with MinGW-w64)

Run the existing smoke test CMake target or compile using the command in `AGENTS.md`:

    cmake -S . -B build -G Ninja
    cmake --build build --target smoke_test
    build\smoke_test.exe

`TestConfigRecovery()` uses a dedicated temporary test directory, not the real
app configuration, and covers first launch, invalid JSON, read-only protection,
backup recovery, preserved original, backup retention, both files invalid,
truncated objects, missing main config and v1 compatibility.

If you already lost settings under an older build, this patch cannot restore
values that were genuinely overwritten. Check for older
`config.corrupt-*.json`, `config.json.bak`, `.pre-import-*.bak`, and any
exported full backups before replacing anything.

**Build limitation:** Windows toolchain and a running Rocket League client were
not available in the patch-authoring environment. Compile and run the smoke
suite on Windows before replacing your production executable.
