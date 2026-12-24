"""Exercise the built simulator in headless Chromium without a server or board."""
from importlib.metadata import version
from pathlib import Path
from playwright.sync_api import sync_playwright

# Each Playwright version drives its own Chromium, so use the one CI installs
wanted = (Path(__file__).parent / "requirements.txt").read_text().strip()
if (found := f"playwright=={version('playwright')}") != wanted:
    raise SystemExit(f"The smoke test needs {wanted}, but {found} is installed (see README.md).")

dist = Path(__file__).resolve().parents[1] / "ui/simulator/dist"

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
    button("Pause").click()
    assert page.locator("aside svg").first.bounding_box()["width"] < 40
    clock = frame()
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
    button("Show Text on the panel").click()
    button("Resume").click()
    button("Record").click()
    changed(frame())
    with page.expect_download() as clip:
        button("Stop & save").click()
    assert clip.value.path().stat().st_size > 0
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
    print("Passed clock, weather, F1, scrolling text, persistence and faults")
