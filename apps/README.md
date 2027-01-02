# Apps

Each folder here is an app: C++ that is compiled to WebAssembly and packed into one file, which a controller
downloads, installs, updates and removes without new firmware. They run inside the firmware, on the board
itself. The clock isn't here: it's part of the firmware, so that there is always something that works.

| | |
|---|---|
| `text`, `countdown`, `weather`, `f1` | the official apps |
| `factory/` | the packages built into the firmware, see below |
| `dist/` | where `sdk/build.py` puts new packages (not in git) |

## Writing one

Copy `text/`, the smallest. An app has an `app.json` and C++ files with one class, declared with `MATRIX_APP`:

```cpp
#include "display/Text.h"
#include "matrix/MatrixApp.h"

class HelloApp final : public App {
public:
    const char* id() const override { return "hello"; }     // a-z, 0-9 and -, never changes
    const char* name() const override { return "Hello"; }

    void settings(AppSettings& settings) override { settings.text("who", "Who", _who, 20); }
    void render(IDisplay& display, uint32_t nowMs) override {
        drawTextCentered(display, 28, "Hello " + _who, Colors::Cyan);
    }

private:
    std::string _who = "world";
};

MATRIX_APP(HelloApp)
```

`app.json` has the `version` (like 1.2.3), a `description`, an `icon` (a name from `ui/src/lib/Icon.svelte`), a
`tint` (`#rrggbb`, which the web UI no longer shows) and what the app may reach on the network:

- `hosts`: exact names of https hosts, e.g. `["api.open-meteo.com"]`
- `lan`: the text setting that the user types a local address into. Plain http, to that address only

What an app can use is in `sdk/include/`:

| | |
|---|---|
| `apps/App.h`, `apps/AppSettings.h` | the app and its settings, from which the web UI makes a form |
| `display/` | text in two sizes of font, scrolling text, shapes and pixels. The panel has 128 × 64 |
| `matrix/Clock.h` | time, also local time. `time()`, `localtime()` and `mktime()` don't work |
| `matrix/Http.h`, `matrix/Json.h` | web requests. They never wait: the answer comes to a callback |
| `matrix/PeriodicJob.h` | fetching something again and again |

The C++ standard library works, exceptions and threads don't. `printf()` goes to the controller's debug log.

An app has 128 KB of memory that grows to 512 KB at most, and its package may have 256 KB. A call that runs
for too long, or does something invalid, stops the app; it's started again twice before the panel says so.
The limits are in `src/apps/WasmApp.cpp`: a fraction of a second, and drawing should take a few milliseconds.

## Trying it

```sh
python sdk/build.py apps/hello      # apps/dist/hello.tar. Needs Emscripten, see the main README
npm run simulator                   # builds and runs everything in apps/
```

To put it on a board: Apps → Get apps → Install from a file.

## Publishing

`.github/workflows/apps.yml` publishes `apps/` when it changes on `main`: to the `catalog` branch, as an
`index.json` and a package for every version. **Only a version that isn't there yet is published**, so raise it in
`app.json`. The five newest versions of an app stay, for controllers whose firmware can't run the newest.

Commits that only change apps take the scope `apps`, e.g. `feat(apps): show the wind direction`. They don't
release firmware.

### In a repository of your own

Any public GitHub repository with such a `catalog` branch works: people add it under Apps → Get apps. Check out
this repository next to your apps, and build and publish with it:

```sh
python MatrixController-S3/sdk/build.py apps/* --out dist
python MatrixController-S3/sdk/catalog.py dist catalog    # catalog: a checkout of your catalog branch
```

## Apps in the firmware

New boards should show more than a clock, also without internet, and boards that are updated from firmware
that still had these apps built in should keep them. So the firmware has the packages in `factory/`, and installs
each of them once. From then on they are updated and removed like any other: newer firmware doesn't change them.

They are kept in git so that building the firmware doesn't take Emscripten. They don't have to be the newest,
but after a change that needs other firmware they have to be built again:

```sh
python sdk/build.py --out apps/factory
```

## What keeps the controller safe

- An app can only call what `src/apps/WasmApp.cpp` offers, and only see its own memory. It can't read the WiFi
  password, files or other apps.
- Requests only go to the hosts it lists, which people see before they install it.
- Installing, updating and removing take the update password. Downloads come over HTTPS with a checked
  certificate, and have to match the SHA-256 in the index.
- The address an app may reach on the local network is exactly the one you typed.
- Settings aren't passed on to an app with the same id from another repository.
- If an app does crash the board, through a mistake in the firmware, it isn't started again after the second time,
  unless it ran for an hour in between or you show it again.
- Not covered: whoever controls a repository can publish a bad update there. Packages aren't signed. And the web
  UI is plain HTTP, so someone on your network could read the update password as it's sent.

## Changing the interface

`sdk/src/guest/Host.h` and `src/apps/WasmApp.cpp` are two sides of the same border. Something new raises
`MatrixApiMinor`, and an app that uses it then needs that firmware. Anything that would break published apps raises
`MatrixApiMajor`. The numbers are in `sdk/include/matrix/MatrixApp.h` and `include/apps/AppPackage.h`.
