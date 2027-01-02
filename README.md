# Matrix Controller

Firmware and web UI for a HUB75 LED matrix driven by an [Adafruit MatrixPortal S3](https://www.adafruit.com/product/5778):
a clock, a New Year countdown, weather, live F1 timing (from MultiViewer) and scrolling text, set up from a phone.

- `src/`, `include/`: the firmware (PlatformIO, Arduino framework)
- `apps/`: the apps, which are installed and updated on their own. **[How to write one](apps/README.md)**
- `sdk/`: what apps are built with and on
- `lib/wamr/`: the WebAssembly runtime that runs them on the board
- `ui/`: the web UI (Svelte), built into the firmware as `include/ui/*.h`
- `android/`: a small Android app that shows the web UI full screen (see below)
- `test/`: firmware unit tests, run on the computer
- `simulator/`, `ui/simulator/`: browser simulator for the firmware apps

## Running without a board

With Node.js 22+, Python 3, PlatformIO and an active [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html),
run these commands from the repository root. The SDK has to be the version in `simulator/emscripten-version`.

```sh
npm ci --prefix ui
npm run simulator
```

The simulator opens in your browser. Choose **Show** to switch apps or select an app's name
to edit its settings. Changes are stored locally in that browser. The panel can be flipped,
paused, sped up, shown fullscreen, saved as a PNG or recorded in browsers with MediaRecorder.
Keep the tab visible while recording: browsers stop drawing hidden tabs, so the clip freezes until you return.
**Restart** shows what the panel does before the apps, see below. A recording carries on through it.
Vite reloads UI edits automatically. Restart the command after changing C++.

For a portable demo, run `npm run simulator:build` and open `ui/simulator/dist/index.html`
in a browser. The file includes the WebAssembly and UI and works offline. As it also contains the QR
encoder in `simulator/esp_qrcode/`, the page shows that library's notices under **Licences**.

The simulator compiles AppManager and the clock from `src/`, and runs the same app packages as a board, built
from `apps/`, in the same WebAssembly runtime. The build puts `simulator/include/` first on the include path to substitute browser
adapters for board dependencies. Clock uses browser time. Weather and F1 use local sample
responses, so changing the city or MultiViewer address makes no network requests.
Choose weather conditions, switch race flags, cycle through a sample sequence or close the pit lane.
F1 also has sample practice, qualifying, sprint and testing sessions, before the start, running, stopped
and over. Their clock runs on the simulated time, so it follows the pause button and playback speed.

**Network and storage** makes things go wrong. The network delay applies to each request, in the
panel's time, so pausing or speeding up the panel does the same to a request on its way. Both services can
answer with an error, time out (after the firmware's own timeout, which a longer delay also runs
into) or be unreachable, which means refused at once: for a PC that is switched off, use the timeout.
The weather service can also not find the city or have no forecast, and
MultiViewer can have no session. As on the board, a failed refresh leaves the last weather up, so
change the city to see the error screens.

Saving settings can fail because the file can't be opened or because the storage is full. The firmware's own
`Storage.cpp` runs here: it applies the change, reports that it wasn't saved, and keeps the file it had.
Reloading the page restores what was really saved, so such a change is then gone.
**Restart** doesn't: the page's apps keep running with their settings, faults, F1 session or recording, while
the board starts.
Starting makes no requests. The orientation setting never shows a failed save, and is Auto again after reloading.

OTA, the web server, electrical brightness and HUB75 timing require a board. The frame rate,
render time and memory below the picture are this browser's, and say nothing about a board's.

To see a real panel next to the simulated one, give the development server the board's address. It
passes on the picture and nothing else, so the simulator can't change the board:

```sh
VITE_BOARD=http://matrixcontroller.local npm run simulator
```

In PowerShell, run `$env:VITE_BOARD = 'http://matrixcontroller.local'` first. The standalone file has
no live view and makes no network requests.

### Starting, WiFi and orientation

**Restart** takes the board through its test pattern, connecting and address screens to the apps. With
**WiFi** set to a wrong password or a missing network, it shows "No WiFi", restarts into setup mode and
shows the QR code of a setup network. **Phone on setup network** shows it with a phone connected.

This runs the firmware's own `setup()` and `loop()` from `src/main.cpp`, with `WifiSetup`, `WifiStore`,
`QrCode`, `Hub75Display`, `Config` and `SystemManager`, so the screens, their order, delays and timeouts
are the board's. Its `delay()` waits for the simulator's time, so pausing and speeding up work here too.

**Panel hangs** sets what the accelerometer reads. `AutoOrientation` and `Orientation` decide what to do
about it, as on the board: they follow once the panel has been turned over for 400 ms, and keep the last
orientation when it's on its side, flat or without a sensor. The board only looks for the sensor when it
starts. The line below shows the readings and orientation the firmware reports.

**Orientation** is the web UI's setting, and **Flip** the same as its Flipped mode, which ignores the
sensor. The apps turn at once. While the board is starting, a new setting waits until its address screen,
and in setup mode until the next restart. The simulator says so when a setting is waiting.

Imitated, in `simulator/boot.cpp` and `simulator/include/`:

- The radio: joining, or being turned down, always takes 2.5 seconds. A real radio may report a wrong
  password as a lost connection instead, and the board then only gives up after 15 seconds.
- The accelerometer chip: steady readings, available at once. The view stays level when the panel is on
  its side.
- The networks, passwords and the address shown. The setup network is made up too: a phone can scan its
  code, but not join.
- The HUB75 driver: it keeps the picture the firmware sends, without the panel's timing or brightness.
- A restart takes no time. While the browser is loading the board's program, its clock stands still.
- After the address screen, the apps the page was already running take over. They don't start afresh.
- The setup screen has all its colours. The board shows fewer there, to refresh faster for cameras.

`simulator/build.py` refuses another Emscripten version and fetches the ArduinoJson version pinned in
`platformio.ini`. The apps are compiled against the real headers in `include/`, so a changed
declaration that the simulator doesn't follow fails to build.

The apps' requests are made by the firmware's own `AppNetwork.cpp`, on the few FreeRTOS calls in
`simulator/Tasks.cpp`. A job that waits for the network is suspended with Emscripten's Asyncify. Only
the functions listed in `simulator/build.py`, and the ones calling a wait directly, can be suspended:
if a job ever reaches the network through another function pointer or virtual call, add that caller there.

### F1 recordings

**Open recording** in the F1 app plays back recorded MultiViewer replies on the simulated clock. The file is
read in the browser and never leaves the page. Try `simulator/recordings/synthetic-qualifying.jsonl`, which
is made up, not real timing data. To record your own session, name the PC that runs MultiViewer:

```sh
python simulator/record.py 192.168.1.20 session.jsonl    # until Ctrl+C
```

Or make one of a past race, with data from [OpenF1](https://openf1.org) (free, no account):

```sh
python simulator/openf1.py 11436 race.jsonl    # the number is OpenF1's session_key
node simulator/shot.mjs --app f1 --recording race.jsonl --at 600000,1500000
```

A recording is a text file with one JSON object per line (up to 512 MB, where the recorder stops, and 8 MB per
line). A last line that was cut off is ignored:

```json
{"t": 946728000000, "response": {"data": {"f1LiveTimingState": {}, "f1LiveTimingClock": {}}}}
```

`t` is when the reply arrived, in ms, and never goes back. Use the same clock as the reply's `systemTime`
(Unix time), or the session clock is off. `response` is the GraphQL reply as MultiViewer sent it. Other fields
are ignored. Each poll gets the newest reply at that time, reduced to what the firmware's query and
filter ask for, so a field that the firmware forgets to request is missing here too. The sample race,
session and status controls are off meanwhile, but the faults in **Network and storage** apply.
The recording starts with the first reply that gets through and runs on while others don't, so the position shown is
that of the last reply the app got.

### Pictures from the command line

`simulator/shot.mjs` saves what the panel shows at chosen moments as PNG files, without a browser. The same
command always gives the same pictures, so they can be compared before and after a change:

```sh
python simulator/build.py
node simulator/shot.mjs --app f1 --session q2 --at 5000,65000    # into simulator/shots/
node simulator/shot.mjs --help
```

AI coding agents find how to check a firmware change with it in `.claude/skills/validate-firmware/SKILL.md`.

### Simulator tests

```sh
npm run simulator:test
```

This builds the WebAssembly and runs the tests in `ui/simulator/`. They draw frames at chosen
times with chosen sample data, so they don't depend on the computer's clock or time zone. A few
frames are compared with the pictures in `ui/simulator/frames/`, text files with one character per
LED. When a change to the drawing is intended, redraw them and review their diff:

```sh
npm run simulator:update
```

To check the page itself in Chromium after `npm run simulator:build`:

```sh
python -m pip install -r simulator/requirements.txt
python -m playwright install chromium
python simulator/smoke.py
```

`python simulator/test_record.py` tests the recorder against a fake MultiViewer on this computer.

CI runs all of this. When a test fails, its `simulator-frames` artifact has the redrawn frames.

## F1 app

During a session the panel shows live timing from [MultiViewer](https://multiviewer.app) on a PC in the same network:
the order with gaps, places gained and tyres in a race, best laps in practice and qualifying, flags, and full-screen
overtakes and battles in the top 10. The timing follows MultiViewer's video, so it doesn't give anything away.

Between sessions, or without MultiViewer, it rotates through a countdown with the weather at the track,
facts about the next track (not before testing), the standings and the last result. Those come from
[OpenF1](https://openf1.org), [Jolpica](https://github.com/jolpica/jolpica-f1) and
[Open-Meteo](https://open-meteo.com), which need no account. Team colours and names, driver countries and
circuits (position, length, laps and lap record, the last three from formula1.com) are in
`apps/f1/F1Look.cpp`: check them when a new season starts, and the lap record after a race that broke it.

## Building and flashing

```sh
npm ci --prefix ui            # once: the firmware build also builds the UI
pio run -t upload             # build and flash over USB
pio run -e ota -t upload      # or over WiFi, with MATRIX_UPDATE_PASSWORD set
```

On first start the panel shows a QR code for its setup network to pick a WiFi network. The web UI is then at
http://matrixcontroller.local. Firmware updates can be installed from its Settings → Firmware page,
either a `firmware.bin` or the latest GitHub release; they need the update password set on that page.
The controller looks for new releases by itself twice a day and flags them there.

There is no login: anyone on your network can change the settings. Pages of other sites can't do it by
themselves, as the controller refuses changes whose `Origin` header doesn't match `Host` (scripts and curl
send no `Origin`). That doesn't stop DNS rebinding, or a site that shows the web UI in a frame and tricks
you into clicking it.
A reverse proxy in front of it must therefore pass `Host` on unchanged, including the port.

The picture follows the board's accelerometer, so the panel can hang either way up (landscape only).
Settings → Panel → Orientation can fix it upright or flipped instead; Status → Orientation shows the
sensor's readings.

## Installing apps

Apps → Get apps lists the official apps and those of any GitHub repository you add, and installs them from there
or from a file. An app's own page updates it, goes back to the version before, or removes it. All of this takes the
update password. The board downloads apps itself and keeps them on its storage, so they run without internet, and
firmware updates leave them alone. `pio run -t uploadfs` replaces them, along with the settings.

After an update, an app that keeps failing within its first minute goes back to the previous version by itself.
In the first 30 seconds of new firmware only the clock runs: an app that crashed then would undo the update.

Up to 16 apps fit, as long as half a megabyte stays free. The board keeps the ones shown last in memory, so they come
back with the data they had; one that was shown long ago may have to load it again. Going back to firmware from before this keeps the apps, but
changing a setting there drops the settings of the apps it doesn't know.

## Rotating apps

Apps → Rotate apps lets apps take turns on the panel: choose them, their order, and how long each stays, from 5
seconds to an hour. The rotation goes on after a restart. Showing an app yourself stops it, and that app then stays. An app
that has stopped is skipped. With many apps in the rotation some may have to be loaded again for every turn, which
pauses the picture for a moment.

## Watching the panel from the web UI

The Apps page shows what the panel shows now, about five times a second. Nothing is requested on the other
pages or while the browser tab is hidden.

- The picture is `GET /api/system/panel`: width and height (16-bit, little-endian), then red, green and
  blue bytes row by row, 24,580 bytes in all. It's read-only. Without a picture to give, the answer is 503
  with the reason as JSON.
- Each viewer uses about 1 Mbit/s of WiFi. Three can be sent a picture at the same moment; a further one
  is asked to try again, which the page does by itself.
- The panel driver can't give its pixels back, so the firmware draws them a second time while somebody
  watches: 49 to 74 KB of PSRAM with one viewer, 123 KB at most with slow ones, freed once nobody has
  asked for 3 seconds. Each picture on its way also takes about 10 KB of internal memory for the network.
  Without enough memory the page says so instead of showing an old picture, and the panel carries on.
- The picture is always the right way up and in full colour, whatever the panel's orientation and brightness.
  The light theme swaps its bright and dark colours, so white LEDs are black there.
- Update progress and "Update failed" show like any other screen, but pictures come slower while the
  board writes to its flash. "Restarting..." stays until the board goes away; the page then dims the last
  picture, as it does after 2 seconds without a new one, and picks up again when the board is back on
  the network, usually at the screen with its address.
- A screen drawn only once ("Restarting...", "Update failed") can't be shown if the page was opened
  after it: the page waits for the next picture.
- The test pattern, the WiFi connection screens and setup mode are never mirrored: the web UI isn't
  running then. So the setup network's password can't be read this way.

The Status page also shows the frame rate and the longest time between two frames, measured
over 5 seconds at a time, next to the memory figures. The apps are drawn 62 times a second at most.

## Settings storage

The panel and app settings are kept as JSON files on a LittleFS partition, next to the installed apps. The first start creates it,
so `pio run -t uploadfs` isn't needed: that replaces all saved settings with the files in `data/`.
The WiFi network and the update password are kept elsewhere (NVS) and survive it.

The Status page tells when the storage has a problem (`storage` in `GET /api/system/status`). While it's
`damaged` or `unavailable`, nothing can be saved: changes are lost at the next restart, after which
settings that can't be read are back to their defaults.

| `storage`     | Meaning and what to do |
|---------------|------------------------|
| `ok`          | Working |
| `badFile`     | A settings file couldn't be read at start-up, so its settings are back to their defaults. The file is kept with `.bad` added to its name, until the next bad one. Set them again; shown until the restart |
| `damaged`     | The file system can't be mounted, or is gone although this board has had one (NVS remembers), as after a files upload cut off early or after running other firmware. It's never formatted by itself, since its files may be recoverable: `esptool.py read_flash 0x450000 0x3B0000 storage.bin` copies it to a computer. If a restart doesn't help, `pio run -t uploadfs` (USB) or `pio run -e ota -t uploadfs` (WiFi) replaces it |
| `unavailable` | The partition or a file on it can't be read, or formatting failed. Restart. If that doesn't help, copy the partition as for `damaged` if you need the files, then replace it with `pio run -t uploadfs` (USB) or `pio run -e ota -t uploadfs` (WiFi). If it still can't be read, the partition table may be another one: `pio run -t upload` over USB writes the right one |
| `incomplete`  | A files upload over WiFi stopped part way. It still works, but saved settings may be gone after the next restart: upload again, or change and save one setting under Settings and one in an app |
| `replacing`   | A files upload is running, or done and waiting for the restart. Nothing can be saved meanwhile |

## Android app

Chrome only installs a real app for HTTPS sites and the board serves plain HTTP, so `android/` wraps
the web UI in a full-screen WebView instead (about 30 KB, no libraries). Every release has it as
`MatrixController.apk`; the latest one is always at
https://github.com/mrquentin/MatrixController-S3/releases/latest/download/MatrixController.apk.
Installing a newer one over it keeps its settings. To build it yourself:

```sh
cd android
./gradlew assembleRelease     # app/build/outputs/apk/release/app-release.apk, signed with the debug key
adb install -r app/build/outputs/apk/release/app-release.apk
```

It opens http://matrixcontroller.local (the board's mDNS name). If nothing answers there it offers to
retry; long-press the app icon → Change address to point it somewhere else.

## When the board restarts by itself

**Status → Logs and restarts** in the web UI shows the log as it's written (the last 32 KB) and the last 10 restarts:
why, after how long, with how much memory left and which app on the panel. After a crash there's also the log from
just before and where in the code it happened. **Save report** puts it all in a text file, which is also at
http://matrixcontroller.local/api/system/report. This turns the addresses in it into lines of code:

```sh
python scripts/decode_crash.py http://matrixcontroller.local/api/system/report    # or a saved file
```

It needs the `firmware.elf` of the build that crashed. Releases have it, and it's downloaded with the `gh` command;
give your own build's with `--elf`.

What happened before a restart is kept in memory that a power cut clears, so after one only "Power on" is known.
"Brownout" means that the supply couldn't keep up. Like the rest of the status, the log can be read by everyone on
your network. It has the WiFi network's name and the addresses that apps ask, but no passwords. The setting **Log to
USB** sends it to the USB port as well.

## Tests

```sh
pio test -e native            # firmware unit tests (needs a host C++ compiler)
npm test --prefix ui          # UI tests
npm run check --prefix ui     # UI type checks
```

AI coding agents can't finish while tests fail: when Claude Code (`.claude/settings.json`) or Codex
(`.codex/hooks.json`) wants to stop, a hook runs `scripts/agents/run_tests.py`. It runs the firmware, UI,
simulator and script tests and the UI type check at the same time if anything but documentation changed since
they last passed, and exits with code 2 if any fail, which sends the output back to the agent. Codex only runs
the hook once you trust it with `/hooks`. To run it by hand: `python scripts/agents/run_tests.py --force`.

What agents should know about this repository is in `AGENTS.md`, which `CLAUDE.md` imports. Keep it to what they
can't find out from the code. Claude Code asks before flashing a board, and can't edit generated headers.

## Releases

Every pull request runs the UI checks, the firmware tests and build, the simulator's tests and the
Android build
(`.github/workflows/ci.yml`). Merging to `main` releases automatically
(`.github/workflows/release.yml`): [semantic-release](https://semantic-release.gitbook.io/) picks the
next version from the commits since the last release, builds the firmware with it and publishes a
GitHub release with `firmware.bin` and the Android app (`MatrixController.apk`, same version). Nobody
edits version numbers.

Release APKs are signed with a fixed key so each installs over the last, kept in the repository's
Actions secrets: `ANDROID_KEYSTORE_BASE64` (the keystore, base64), `ANDROID_KEYSTORE_PASSWORD`,
`ANDROID_KEY_ALIAS` and `ANDROID_KEY_PASSWORD`. Losing it means uninstalling the app once to move to
a new key.

Pull requests are squash-merged, so their title becomes the commit message and must follow
[Conventional Commits](https://www.conventionalcommits.org/):

| Title                                  | Release                |
|----------------------------------------|------------------------|
| `fix: clock skips a second`            | patch, 1.2.0 → 1.2.1   |
| `feat: add a countdown app`            | minor, 1.2.0 → 1.3.0   |
| `feat!: drop 32 px tall panels`        | major, 1.2.0 → 2.0.0   |
| `feat(apps): ...`, `fix(apps): ...`    | none: only changes `apps/`, which are published on their own |
| `docs:`, `chore:`, `ci:`, `test:`, `refactor:` | none (ships with the next release) |
