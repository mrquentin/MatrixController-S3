# Commands

Run from the repository root.

- Install: `npm ci --prefix ui`, once per checkout or worktree
- All tests and type checks at once (about 40 s): `python scripts/agents/run_tests.py --force`. A hook also runs it when
  you finish, and sends you back if anything fails
- One firmware test: `pio test -e native -f test_version`. Needs `g++`: on Windows CLion has one in `bin/mingw/bin`
- One UI test: `npm --prefix ui test -- tests/order.test.ts`
- One simulator test: `python simulator/build.py` after C++ changes, then
  `npm --prefix ui run simulator:test -- rotation.test.ts`
- UI type check: `npm --prefix ui run check`
- Firmware build, which the hook doesn't run: `pio run -e adafruit_matrixportal_esp32s3`. Run it after firmware changes:
  code can compile for the tests and the simulator but not for the board

After changing what the panel shows or does, follow the `validate-firmware` skill.

# When a board restarts or misbehaves

- `/api/system/report` on the board has its last restarts, with the memory, app, log and call stack before each, and
  the log since. `python scripts/decode_crash.py ADDRESS_OR_FILE` shows it with the lines of code. Ask before you
  contact a board, or ask for the saved report (web UI: Status → Logs and restarts)
- The log can be read by anyone on the network: never log a password

# Never without being asked

- Flash, update or send requests to a real board (`-t upload`, `-e ota`, `matrixcontroller.local`)
- Merge to `main`: a `feat` or `fix` is released to users' boards right away

# Conventions

- Pull requests are squash-merged and their title decides the release, see "Releases" in `README.md`. Changes only in
  `apps/` take the scope `apps`, e.g. `fix(apps): ...`, or they release firmware for nothing
- An app change is only published if `version` in its `app.json` is raised. Never edit the firmware's version
- PlatformIO versions are pinned on purpose: a newer `espressif32` brings Arduino core 3, which breaks the network code

# Gotchas

- A new `.cpp` file has to be added to the lists in `simulator/build.py`, and to `build_src_filter` of `env:native` in
  `platformio.ini` if it has unit tests
- The firmware contains the built packages in `apps/factory/`, not the sources in `apps/`. When they have to be rebuilt,
  and when to raise `MatrixApiMinor` or `MatrixApiMajor`: see `apps/README.md`
- `include/ui/`, `include/factory/` and `include/FirmwareVersion.h` are generated. Change `ui/src/`, `apps/` or
  `version.py` instead
