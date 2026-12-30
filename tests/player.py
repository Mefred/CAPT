"""Optional playback check. Requires make player, Playwright and Chromium."""

import shutil
from pathlib import Path

from playwright.sync_api import sync_playwright


def check(page):
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.set_default_timeout(5000)
    page.set_content(
        (Path(__file__).resolve().parents[1] / "build/CAPT-listener.html").read_text(
            encoding="utf-8"
        )
    )
    assert page.evaluate("""clips.every(({tracks})=>{
        const levels=Object.values(tracks).map(t=>t.gain*t.rms);
        return Math.max(...levels)-Math.min(...levels)<1e-6;
    })""")
    assert page.evaluate("key()==='quality'")
    page.select_option("#mode", "benchmark")
    page.click("#a")
    assert page.evaluate("key()==='benchmark'")
    page.click("#prev")
    assert page.evaluate("mode==='quality' && key()==='balanced'")
    page.click("#next")
    page.select_option("#mode", "fast")
    page.click("#a")
    assert page.evaluate("key()==='fast'")
    page.click("#converted")
    assert page.evaluate("key()==='converted'")
    page.select_option("#mode", "quality")
    page.click("#play")
    page.wait_for_function("playing && position() > .16")
    page.keyboard.press("a")
    assert page.evaluate("playing && key() === 'balanced' && position() > .15")
    page.click("#loop")
    page.wait_for_function("loop && playing && startTime > 1")
    page.keyboard.press("Space")
    assert page.evaluate("loop && !playing")
    page.click("#blind")
    assert page.evaluate("blind && !offset")
    assert page.locator("#mode").is_disabled()
    assert page.locator("#second").is_hidden()
    page.keyboard.press("4")
    assert page.evaluate("active === 'a'")
    assert "Previous" not in page.locator(".group").first.inner_text()
    page.keyboard.press("b")
    pairing = page.evaluate("mapped")
    assert sorted(pairing) == ["balanced", "quality"]
    page.click("#blind")
    assert page.evaluate("!blind && key()") == pairing[1]
    page.set_viewport_size({"width": 375, "height": 850})
    assert page.evaluate("clips.length === 6")
    page.click("#prev")
    assert page.locator("#title").inner_text() == "Get down and dig in."
    for _ in range(3):
        page.click("#prev")
    page.select_option("#mode", "strong")
    page.click("#wave")
    assert page.evaluate("document.documentElement.scrollWidth === 375 && offset > 1")
    page.click("#original")
    assert page.evaluate("offset > 1")
    page.click("#target")
    assert page.evaluate("offset === 0")
    page.click("#play")
    for button, expected in [
        ("target", "target"),
        ("original", "original"),
        ("a", "previous"),
        ("b", "strong"),
    ]:
        page.click("#" + button)
        page.wait_for_function("playing && voice.node.buffer.length > 0")
        assert page.evaluate("key()") == expected
    page.keyboard.press("3")
    assert page.evaluate("key() === 'other' && playing")
    page.click("#wave")
    page.keyboard.press("4")
    assert page.evaluate("key() === 'alternate' && position()>1 && playing")
    page.click("#next")
    assert page.locator("#second").is_hidden()
    assert page.evaluate("sentence === 3 && playing && key()==='strong'")
    for _ in range(3):
        page.click("#next")
    page.select_option("#mode", "fidelity")
    page.click("#loop")
    page.wait_for_function("!playing && offset === 0")
    assert page.evaluate("key() === 'fidelity' && sentence === 0")
    assert not errors, errors


if __name__ == "__main__":
    with sync_playwright() as playwright:
        executable = shutil.which("google-chrome") or shutil.which("chromium")
        browser = playwright.chromium.launch(executable_path=executable)
        check(browser.new_page(viewport={"width": 1150, "height": 850}))
        browser.close()
        print("Offline player checks passed")
