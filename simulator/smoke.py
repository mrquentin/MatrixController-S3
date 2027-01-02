"""Exercise the built simulator in headless Chromium without a server or board."""
from base64 import b64encode
from importlib.metadata import version
from pathlib import Path
import re
import time
from playwright.sync_api import sync_playwright

# Each Playwright version drives its own Chromium, so use the one CI installs
wanted = (Path(__file__).parent / "requirements.txt").read_text().strip()
if (found := f"playwright=={version('playwright')}") != wanted:
    raise SystemExit(f"The smoke test needs {wanted}, but {found} is installed (see README.md).")

root = Path(__file__).resolve().parents[1]
dist = root / "ui/simulator/dist"
encoder = Path(__file__).parent / "esp_qrcode"


def words(text):
    """A notice without its line breaks and comment signs."""
    return " ".join(re.sub(r"^\s*(//|/?\*)", "", text, flags=re.M).split())


# Returns a clip's length, how much its last frame looks like the panel now and like its own first frame:
# the share of lit pixels they have in common, as compression shifts the colors. A recorded WebM file only
# knows its length after seeking to the end.
PLAY = """async clip => {
    const video = document.createElement('video')
    const event = name => new Promise((resolve, reject) => {
        video['on' + name] = resolve
        video.onerror = () => reject(new Error('Unplayable clip: ' + video.error.message))
        setTimeout(() => reject(new Error('The clip does not play: no ' + name)), 5000)
    })
    video.muted = true
    video.src = 'data:video/webm;base64,' + clip
    await event('loadeddata')
    const panel = document.querySelector('canvas')
    const lit = source => {
        const canvas = new OffscreenCanvas(panel.width, panel.height)
        const ctx = canvas.getContext('2d')
        ctx.drawImage(source, 0, 0)
        const {data} = ctx.getImageData(0, 0, canvas.width, canvas.height)
        return Array.from({length: data.length / 4}, (_, i) => Math.max(...data.subarray(i * 4, i * 4 + 3)) > 80)
    }
    const seek = async time => {
        video.currentTime = time
        await event('seeked')
        // A busy browser may not have the picture ready yet, and then draws nothing
        const end = performance.now() + 2000
        let picture = lit(video)
        while (!picture.includes(true) && performance.now() < end) {
            await new Promise(resolve => setTimeout(resolve, 20))
            picture = lit(video)
        }
        return picture
    }
    const likeness = (one, other) => {
        const count = match => one.filter((on, i) => match(on, other[i])).length
        return count((a, b) => a && b) / (count((a, b) => a || b) || 1)
    }
    const last = await seek(1e6)
    const length = video.duration
    return [length, likeness(last, lit(panel)), likeness(last, await seek(0)), last.includes(true)]
}"""

# Remembers a picture, to tell whether the panel shows it. The same picture's colors can differ by one, as
# Chromium moves a canvas that is often read from the GPU to the CPU.
REMEMBER = """async picture => {
    const image = new Image()
    image.src = picture
    await image.decode()
    const pixels = source => {
        const ctx = new OffscreenCanvas(image.width, image.height).getContext('2d', {willReadFrequently: true})
        ctx.drawImage(source, 0, 0)
        return ctx.getImageData(0, 0, image.width, image.height).data
    }
    const remembered = pixels(image)
    window.isShown = () => {
        const panel = pixels(document.querySelector('canvas'))
        return remembered.every((value, i) => Math.abs(value - panel[i]) < 4)
    }
}"""

with sync_playwright() as playwright:
    browser = playwright.chromium.launch()
    page = browser.new_page()
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    # Standalone means standalone: not even an attempt at a request
    page.on("request", lambda request: request.url.startswith(("file:", "blob:", "data:")) or errors.append(request.url))
    page.context.set_offline(True)
    page.set_default_timeout(5000)
    page.goto((dist / "index.html").as_uri())
    def button(label):
        return page.get_by_role("button", name=label, exact=True)

    def frame():
        return page.locator("canvas").evaluate("c => c.toDataURL()")

    # The waiting function mustn't be async: Playwright would take its promise for a yes
    def changed(previous):
        page.evaluate(REMEMBER, previous)
        page.wait_for_function("!isShown()")

    def shows(picture, **options):
        page.evaluate(REMEMBER, picture)
        page.wait_for_function("isShown()", **options)

    page.get_by_text("This browser, not a board").wait_for()
    assert not page.get_by_text("Live view").count()
    def record(name, during=lambda: page.wait_for_timeout(1200), still=True):
        button("Record").click()
        start = time.monotonic()
        during()
        with page.expect_download() as clip:
            button("Stop & save").click()
            expected = time.monotonic() - start
        assert clip.value.suggested_filename == "matrix-clip.webm"
        length, likeness, unmoved, lit = page.evaluate(PLAY, b64encode(clip.value.path().read_bytes()).decode())
        print(f"{name}: {length:.2f}s clip of {expected:.2f}s, last frame {likeness:.0%} like the panel")
        assert abs(length - expected) < 0.5 and length > 0.1, name
        assert lit and (likeness > 0.6 if still else unmoved < 0.6), name

    button("Pause").click()
    assert page.locator("aside svg").first.bounding_box()["width"] < 40
    clock = frame()
    record("paused")
    button("Flip").click()
    changed(clock)
    button("Flip").click()
    with page.expect_download() as png:
        button("Save PNG").click()
    assert png.value.path().stat().st_size > 1000
    button("Show Weather on the panel").click()
    changed(clock)
    sunny = frame()
    page.get_by_label("Sample weather").select_option(label="Snow")
    changed(sunny)
    button("Show F1 on the panel").click()
    page.get_by_label("Sample race").wait_for()
    race = frame()
    page.get_by_label("Sample race").select_option(label="Red")
    changed(race)
    page.get_by_label("Sample session").select_option(label="Qualifying Q1")
    # The red flag hides the session for 5 seconds
    page.get_by_label("Playback speed").select_option(label="10×")
    button("Resume").click()
    before = frame()
    changed(before)
    recording = page.get_by_label("F1 recording")
    recording.set_input_files({"name": "bad.jsonl", "mimeType": "", "buffer": b"{}"})
    page.get_by_text("bad.jsonl: Line 1 has no time").wait_for()
    recording.set_input_files(root / "simulator/recordings/synthetic-qualifying.jsonl")
    race_controls = [page.get_by_label("Sample race"), button("Cycle flags"), page.get_by_label("Pit lane closed")]
    assert all(control.is_enabled() for control in race_controls)
    button("Play").click()
    button("Back to samples").wait_for()
    assert all(control.is_disabled() for control in race_controls)
    page.get_by_text("1:12 / 1:12 · Ended").wait_for(timeout=15000)
    button("Replay").click()
    page.get_by_text("· Ended").wait_for(state="detached")
    button("Back to samples").click()
    button("Back to samples").wait_for(state="detached")
    assert all(control.is_enabled() for control in race_controls)
    page.get_by_label("Playback speed").select_option(label="1×")
    button("Pause").click()
    # Running, but with a picture that doesn't change
    red = frame()
    button("Show Weather on the panel").click()
    changed(red)
    button("Resume").click()
    still = frame()
    record("still picture")
    assert frame() == still

    def pressed_halfway(label):
        page.wait_for_timeout(800)
        button(label).click()
        page.wait_for_timeout(800)

    button("Show Text on the panel").click()
    changed(still)
    record("running", still=False)
    record("paused halfway", lambda: pressed_halfway("Pause"))
    record("resumed halfway", lambda: pressed_halfway("Resume"), still=False)
    button("Pause").click()
    record("stopped at once", lambda: None)
    button("Resume").click()
    # A browser that never delivers a frame: a canvas nobody paints on
    page.evaluate("""() => {
        const blank = document.createElement('canvas')
        blank.getContext('2d')
        HTMLCanvasElement.prototype.captureStream = new Proxy(HTMLCanvasElement.prototype.captureStream,
            {apply: (capture, _, args) => Reflect.apply(capture, blank, args)})
    }""")
    button("Record").click()
    button("Stop & save").click()
    page.get_by_role("alert").get_by_text("The browser captured no picture.").wait_for()
    page.evaluate("MediaRecorder.isTypeSupported = () => false")
    button("Record").click()
    page.get_by_role("alert").get_by_text("This browser can't record video.").wait_for()
    button("Record").wait_for()
    page.get_by_text("Text", exact=True).click()
    page.locator("textarea").fill("Test matrix")
    button("Save changes").click()
    button("Saved").wait_for()
    # Reloading keeps the open page
    page.reload()
    assert page.locator("textarea").input_value() == "Test matrix"
    # Faults: a request in flight, one that fails, and a save that fails but still applies
    button("Apps").click()
    # Two apps take turns, also after the page is opened again, until one is shown
    button("Edit the rotation").click()
    button("Add Text").click()
    button("Add Weather").click()
    page.get_by_label("Time for Text").select_option(label="5 s")
    page.get_by_label("Time for Weather").select_option(label="10 s")
    button("Start rotation").click()
    button("Stop rotation").wait_for()
    page.reload()
    button("Stop rotation").wait_for()
    button("Apps").click()
    page.get_by_text("Text, Weather").wait_for()
    page.get_by_label("Playback speed").select_option(label="10×")
    button("Show Text on the panel").wait_for()
    button("Show Weather on the panel").wait_for()
    button("Show Text on the panel").wait_for()
    button("Stop the rotation").click()
    button("Start the rotation").wait_for()
    page.get_by_label("Playback speed").select_option(label="1×")
    if button("Show Text on the panel").count():
        button("Show Text on the panel").click()
    page.get_by_text("Network and storage").click()
    page.get_by_label("Network delay (ms)").fill("60000")
    page.get_by_label("Playback speed").select_option(label="10×")
    # Paused, so that the request can't time out before its screen is captured
    button("Pause").click()
    text = frame()
    button("Show F1 on the panel").click()
    changed(text)
    connecting = frame()
    button("Resume").click()
    changed(connecting)  # MultiViewer's 3 s timeout, well before the delay
    page.get_by_label("Saving settings").select_option(label="Can't open the file")
    button("Show Weather on the panel").click()
    page.get_by_text("Applied, but couldn't be saved").wait_for()
    page.get_by_label("Sample weather").wait_for()
    page.reload()
    page.get_by_label("Sample race").wait_for()
    button("Show Weather on the panel").click()
    page.get_by_label("Sample weather").wait_for()
    page.get_by_label("Panel hangs").select_option(label="Upside down")
    page.get_by_text("Drawn upside down").wait_for()
    # The weather stands still, so its picture tells when the panel is upright again and when the apps are back
    weather = frame()
    # Paused, so that the firmware can't follow before the change is seen
    button("Pause").click()
    page.get_by_label("Panel hangs").select_option(label="Upright")
    changed(weather)
    button("Resume").click()
    shows(weather)

    def restart():
        page.wait_for_timeout(500)  # So that the clip starts with the weather
        button("Restart").click()
        page.wait_for_timeout(1000)

    def memory():
        return float(re.search(r"([\d.]+) MB of WebAssembly", page.locator("body").inner_text())[1])

    page_alone = memory()
    record("across a restart", restart, still=False)
    # The restarted board has its own, and the figures are a second old at most
    page.wait_for_timeout(1500)
    assert memory() > page_alone * 1.5, f"{memory()} MB with a restarted board, {page_alone} MB without"
    button("Pause").click()
    running = frame()
    button("Restart").click()
    changed(running)  # A setting chosen before the restarted board has loaded applies from its start
    page.get_by_label("Orientation").select_option(label="Upright")
    page.get_by_text("once the apps are running").wait_for()
    page.get_by_label("Orientation").select_option(label="Auto")
    button("Resume").click()
    page.get_by_label("Playback speed").select_option(label="10×")
    page.get_by_label("WiFi").select_option(label="Wrong password")
    button("Restart").click()
    # Only there once the setup screen is
    phone = page.get_by_label("Phone on setup network")
    phone.wait_for(timeout=30000)
    button("Flip").click()
    page.get_by_text("once the apps are running").wait_for()
    button("Flip").click()
    alone = frame()
    phone.check()
    changed(alone)
    phone.uncheck()
    shows(alone)
    page.get_by_label("WiFi").select_option(label="Joins")
    button("Restart").click()
    shows(weather, timeout=30000)
    # The file contains the QR encoder, so it has to come with the notices in the encoder's sources
    page.get_by_text("Licences", exact=True).click()
    shown = words(page.get_by_text("Project Nayuki").inner_text())
    for source, start, end in (("LICENSE-APACHE.txt", "Apache License", "limitations under the License."),
                               ("esp_qrcode_main.c", "Espressif", "limitations under the License."),
                               ("qrcodegen.c", "QR Code generator", "dealings in the Software.")):
        text = words((encoder / source).read_text(encoding="utf-8"))
        assert text[text.index(start):text.index(end) + len(end)] in shown, f"The page lacks the notice in {source}"
    # As in an editor's file viewer, where the page may not use the browser's storage
    viewer = browser.new_page()
    viewer.on("pageerror", lambda error: errors.append(str(error)))
    viewer.set_content('<iframe sandbox="allow-scripts"></iframe>')
    viewer.locator("iframe").evaluate("(frame, html) => frame.srcdoc = html", (dist / "index.html").read_text(encoding="utf-8"))
    boxed = viewer.frame_locator("iframe")
    boxed.get_by_text("this viewer blocks storage").wait_for()
    boxed.get_by_role("button", name="Show Weather on the panel", exact=True).click(timeout=5000)
    boxed.get_by_label("Sample weather").wait_for(timeout=5000)
    assert not errors, errors
    browser.close()
    print("Passed clock, weather, F1 sessions and playback, scrolling text, clips, persistence, rotation, faults, orientation, restarts, setup mode and licences")
