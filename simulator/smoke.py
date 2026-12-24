"""Exercise the built simulator in headless Chromium without a server or board."""
from base64 import b64encode
from importlib.metadata import version
from pathlib import Path
import time
from playwright.sync_api import sync_playwright

# Each Playwright version drives its own Chromium, so use the one CI installs
wanted = (Path(__file__).parent / "requirements.txt").read_text().strip()
if (found := f"playwright=={version('playwright')}") != wanted:
    raise SystemExit(f"The smoke test needs {wanted}, but {found} is installed (see README.md).")

dist = Path(__file__).resolve().parents[1] / "ui/simulator/dist"

# Returns a clip's length and how much its last frame looks like the panel now: the share of lit pixels
# they have in common, as compression shifts the colors. A recorded WebM file only knows its length after
# seeking to the end.
PLAY = """async clip => {
    const video = document.createElement('video')
    const event = name => new Promise((resolve, reject) => {
        video['on' + name] = resolve
        video.onerror = () => reject(new Error('Unplayable clip: ' + video.error.message))
    })
    video.muted = true
    video.src = 'data:video/webm;base64,' + clip
    await event('loadeddata')
    video.currentTime = 1e6
    await event('seeked')
    const panel = document.querySelector('canvas')
    const lit = source => {
        const canvas = new OffscreenCanvas(panel.width, panel.height)
        const ctx = canvas.getContext('2d')
        ctx.drawImage(source, 0, 0)
        const {data} = ctx.getImageData(0, 0, canvas.width, canvas.height)
        return Array.from({length: data.length / 4}, (_, i) => Math.max(...data.subarray(i * 4, i * 4 + 3)) > 80)
    }
    const [last, now] = [lit(video), lit(panel)]
    const count = match => last.filter((on, i) => match(on, now[i])).length
    return [video.duration, count((a, b) => a && b) / count((a, b) => a || b)]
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

    def changed(previous):
        page.wait_for_function("last => document.querySelector('canvas').toDataURL() !== last", arg=previous)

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
        length, likeness = page.evaluate(PLAY, b64encode(clip.value.path().read_bytes()).decode())
        print(f"{name}: {length:.2f}s clip of {expected:.2f}s, last frame {likeness:.0%} like the panel")
        assert abs(length - expected) < 0.5, name
        assert not still or likeness > 0.6, name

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
    record("stopped at once", lambda: None, still=False)
    page.evaluate("MediaRecorder.isTypeSupported = () => false")
    button("Record").click()
    page.get_by_role("alert").get_by_text("This browser can't record video.").wait_for()
    button("Record").wait_for()
    page.get_by_text("Text", exact=True).click()
    page.locator("textarea").fill("Test matrix")
    button("Save changes").click()
    button("Saved").wait_for()
    page.reload()
    page.get_by_text("Text", exact=True).click()
    assert page.locator("textarea").input_value() == "Test matrix"
    # Faults: a request in flight, one that fails, and a save that fails but still applies
    button("Apps").click()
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
    assert not errors, errors
    browser.close()
    print("Passed clock, weather, F1, scrolling text, clips, persistence and faults")
