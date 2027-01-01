---
name: validate-firmware
description: This skill should be used after changing the firmware of this repository (src/, include/, simulator/) and before calling the change done, to see and test it without a board. Also use it when asked to "test the firmware", "validate the change", "check it in the simulator/emulator", "show what the panel looks like", "take a screenshot of the panel", "compare before and after", or to reproduce a display, F1, weather, clock, text, WiFi setup or startup bug.
---

# Validate firmware changes in the simulator

The simulator compiles the firmware's own C++ to WebAssembly, and runs the app packages built from `apps/` in it: the apps, their settings and drawing, storage,
startup, WiFi setup and orientation. Weather, F1 and the network are made up, and time is simulated. Use it to
look at the panel and to run the tests. Never flash, update or contact a real board unless the user asks for it.

All commands run from the repository root.

## 1. Take pictures before changing anything

```sh
python simulator/build.py
node simulator/shot.mjs --app f1 --session q2 --at 5000,65000 --name q2 --out simulator/shots/before
```

This needs no npm packages. `shot.mjs` writes PNG files and prints their paths. **Open them and look**: the
count of lit LEDs says nothing about whether the picture is right. The same command always gives the same
files, so any difference later comes from the change. Start with empty folders, and give every command its own
`--name`: files with the same name and time are overwritten.

Pick the pictures from what the change can affect, and take more than the obvious one:

| Changed | Pictures to take |
|---|---|
| One app | `--app NAME`, with each setting involved in `--set` |
| Weather | each `--weather`, both units, and `--temperature=-25` and `=41`: long numbers break the layout first |
| F1 | a race and a session with a clock, both with `--state running`, `suspended` and `before-start`; `--flag`, `--pit-closed` |
| Fetching, errors, retries | `--reply`, `--latency`, and `--change` to fail and recover partway |
| Text, fonts, shapes, colours (`src/display/`) | every app, with long and short text |
| Startup, WiFi setup | `--boot --at 1000,3000,5500,9499,9500`; again with `--network wrong-password` and `not-found`, and there with `--phone` |
| Anything on a timer | several `--at` times, just before and after the moment it should change |

`node simulator/shot.mjs --help` lists every option, `--describe` every app's settings. Some examples:

```sh
# A flag that comes out is full screen for 5 seconds, then a band. One that is there from the start is a band
node simulator/shot.mjs --app f1 --change 1000:flag=yellow --at 500,2000,7000 --name yellow
# The server goes down after the first answers and comes back
node simulator/shot.mjs --app f1 --change 5000:reply=timeout --change 40000:reply=ok --at 4000,30000,60000 --name down
# Wrong WiFi password: the board restarts into WiFi setup
node simulator/shot.mjs --boot --network wrong-password --at 6000,12000 --name wrong
node simulator/shot.mjs --app text --set message=Hello --set "color=#FF0000" --at 2000 --name text
```

A new setting has no "before": take the pictures without it, and compare on with off afterwards.

### When the code has changed already

Take the "before" pictures in a temporary worktree of the commit it started from. Never stash or reset work that
isn't committed.

```sh
git worktree add --detach ../before-change COMMIT
cd ../before-change
python simulator/build.py
node simulator/shot.mjs ... --out ABSOLUTE_PATH_OF_THE_REPO/simulator/shots/before
cd -
git worktree remove --force ../before-change    # only this one, once it isn't needed for step 3
```

## 2. Compare after the change

Add new `.cpp` files to the lists in `simulator/build.py` first. Build after every C++ change. If the build
fails, fix that before anything else. Then take the same pictures into another folder, and list what changed:

```sh
python simulator/build.py
node simulator/shot.mjs --app f1 --session q2 --at 5000,65000 --name q2 --out simulator/shots/after
git diff --no-index --stat simulator/shots/before simulator/shots/after    # no output: all identical
```

- A picture that should have changed but didn't: the pictures miss it, or the change doesn't work. Try other
  times and states before deciding. A changed duration only shows right around the moment it ends.
- A picture that changed but shouldn't have: a regression. Look at both files.
- Check for text that is cut off at the edges (128 × 64), overlaps, or is off centre.

## 3. Run the tests

```sh
npm ci --prefix ui        # once per checkout
npm run simulator:test    # builds, then runs ui/simulator/*.test.ts
```

Some tests compare frames with `ui/simulator/frames/*.txt`, one character per LED. When they fail:

1. Read the diff in the output and decide whether the new picture is intended.
2. If it isn't, fix the firmware.
3. If it is, run `npm run simulator:update`, then review `git diff ui/simulator/frames` and commit it with the
   change. Never update frames only to make the tests pass.

Add a test for new behaviour or a fixed bug. Start from `ui/simulator/panel.ts` (`start()`, `frame()`,
`picture()`), and follow the nearest existing test: `simulator.test.ts` (apps), `f1.test.ts` (sessions,
recordings), `faults.test.ts` (network, storage), `packages.test.ts` (installing apps, and apps that misbehave), `board.test.ts` (startup, WiFi setup, orientation). `ms` alone
doesn't move the clock's time: use `frame({ms: 1000, epoch: EPOCH + 1000})`.

Check that the new test fails without the change: copy it into a worktree of the commit before the change (see
step 1) and run it there.

## 4. Check what the simulator can't

The simulator does not cover: the web server and its API, updates, the panel's brightness and timing, memory
use, real HTTP and TLS, tasks that really run at the same time, and flash wear or corruption. For those:

```sh
pio test -e native                          # unit tests in test/, needs g++
pio run -e adafruit_matrixportal_esp32s3    # the firmware compiles; prints flash and RAM use
```

The firmware contains the packages in `apps/factory/`, not `apps/` as it is now: see `apps/README.md`. Always run the firmware build: code can compile for the simulator and not for the board. After a change to the
web UI in `ui/src`, also run `npm --prefix ui run check` and `npm --prefix ui test`. After a change to the
simulator's page, run `npm run simulator:build` and then `python simulator/smoke.py` on its own, as it is
sensitive to timing.

## When the build fails

- **"Activate Emscripten first" or a version mismatch:** install the version in `simulator/emscripten-version`
  (see "Running without a board" in `README.md`). On Windows, `%LOCALAPPDATA%/MatrixEmSDK` is found by itself.
- **`undefined symbol`:** a new `.cpp` file is missing from the lists in `simulator/build.py`.
- **A missing header, or a board function that doesn't exist:** add the smallest stand-in to
  `simulator/include/`, or to `simulator/boot.cpp` for what only startup uses. Don't change firmware code only
  to please the simulator, and never put simulator code in `src/`, `include/` or `ui/src`: it would take up
  space on the board.
- **New data from a server:** extend the made-up answers in `fetchJson()` (`simulator/main.cpp`) or
  `simulator/F1Sessions.cpp`. Otherwise the app sees that field as missing. F1 answers contain only what the
  firmware's query asks for.
- **A new app:** a folder in `apps/` with an `app.json` is enough. If it asks a server for something, add made-up
  answers as above.
- **"The app uses what the controller doesn't offer":** apps can't use files, threads, `time()` or `mktime()`. See
  `sdk/include/matrix/`.

## Report

Tell the user:
- what was compared, with the "before" and "after" pictures of anything that changed;
- which tests and builds ran, and their results;
- what still needs a real board, from step 4. Passing here is not proof that it works on the board.
