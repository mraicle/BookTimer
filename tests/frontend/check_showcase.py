import base64
import json
from pathlib import Path
import subprocess
import time
import urllib.request

from browser import BrowserPage, edge_binary


root = Path.cwd()
out = root / 'frontend/build'
out.mkdir(parents=True, exist_ok=True)
profile = out / f'edge-test-{int(time.time())}'
edge = edge_binary()
preview = (root / 'frontend/showcase/index.html').as_uri()
with (out / 'browser.log').open('w') as log:
    browser = subprocess.Popen([str(edge), '--headless=new', '--disable-gpu', '--no-first-run',
                                '--disable-background-networking', '--remote-debugging-port=0',
                                f'--user-data-dir={profile}', 'about:blank'], stdout=log, stderr=log)
    try:
        for _ in range(150):
            endpoint_file = profile / 'DevToolsActivePort'
            if endpoint_file.is_file() and endpoint_file.stat().st_size:
                break
            assert browser.poll() is None, 'Browser exited during launch. See frontend/build/browser.log.'
            time.sleep(.13)
        port = endpoint_file.read_text().splitlines()[0]
        with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/list', timeout=10) as response:
            page = BrowserPage(next(tab['webSocketDebuggerUrl'] for tab in json.load(response) if tab['type'] == 'page'))
        page.call('Runtime.enable')
        page.call('Page.enable')
        page.media()
        page.width(1440)
        page.call('Page.navigate', url=preview)
        page.wait('!!window.BookTimerComponents && document.readyState === "complete"')
        assert page.js('document.documentElement.dataset.theme') == 'light'
        assert page.js('performance.getEntriesByType("resource").every(r => r.name.startsWith("file:"))')

        for theme in ('light', 'dark'):
            page.js(f'BookTimerTheme.set({json.dumps(theme)})')
            time.sleep(.2)
            contrast = page.js('''(() => {
                const style = getComputedStyle(document.documentElement);
                const luminance = (token) => style.getPropertyValue('--' + token).trim().slice(1)
                    .match(/../g).map((channel) => parseInt(channel, 16) / 255)
                    .map((channel) => channel <= .04045 ? channel / 12.92 : ((channel + .055) / 1.055) ** 2.4)
                    .reduce((sum, channel, index) => sum + channel * [.2126, .7152, .0722][index], 0);
                const ratio = ([foreground, background]) => {
                    const levels = [luminance(foreground), luminance(background)].sort((a, b) => b - a);
                    return (levels[0] + .05) / (levels[1] + .05);
                };
                const text = [
                    ...['canvas', 'surface', 'sidebar', 'hero', 'neutral'].map((surface) => ['text', surface]),
                    ['muted', 'surface'], ['muted', 'canvas'], ['muted-on-tint', 'hero'],
                    ['muted-on-tint', 'neutral'], ['rose-ink', 'hero'], ['danger-ink', 'surface'],
                    ...['rose', 'butter', 'sage', 'blue', 'lavender'].map((tint) => [`${tint}-ink`, tint]),
                    ['danger-ink', 'danger-tint'], ...['accent', 'accent-hover', 'danger', 'danger-hover'].map((fill) => ['on-accent', fill]),
                ];
                const controls = [
                    ...['surface', 'canvas', 'hero', 'sidebar', 'rose', 'neutral'].flatMap((fill) => [['focus', fill], ['control-border', fill]]),
                    ['accent-edge', 'surface'], ['accent-edge', 'hero'], ['danger-edge', 'surface'],
                ];
                return [Math.min(...text.map(ratio)), Math.min(...controls.map(ratio))];
            })()''')
            assert contrast[0] >= 4.5 and contrast[1] >= 3, (theme, contrast)
            print(f'{theme} contrast: checked text >= {contrast[0]:.2f}:1; checked control edges/focus >= {contrast[1]:.2f}:1', flush=True)
            for width in (320, 375, 768, 1024, 1440):
                page.width(width)
                state = page.js('''(() => {
                    const $ = (x) => document.querySelector(x);
                    const root = document.documentElement;
                    const table = $('.table-scroll');
                    return [innerWidth, root.scrollWidth === root.clientWidth, getComputedStyle($('.sidebar')).display,
                            table.scrollWidth > table.clientWidth, getComputedStyle($('.nav-trigger')).display];
                })()''')
                assert state[:2] == [width, True], state
                assert (state[2] != 'none') == (width >= 1024), state
                assert (state[4] != 'none') == (width < 1024), state
                assert state[3] == (width <= 375), state
                print(f'{theme} {width}px: no page overflow; table scroll={state[3]}; sidebar={state[2] != "none"}', flush=True)
                if width in (375, 768, 1440):
                    page.screenshot(out / f'showcase-{theme}-{width}.png')

        page.width(320)
        for selector, panel in [('.theme-trigger', 'appearance-panel'), ('.avatar', 'profile-panel')]:
            page.click(selector)
            box = page.js(f'''(() => {{ const r = document.getElementById('{panel}').getBoundingClientRect(); return [r.left, r.right, r.width]; }})()''')
            assert box[0] >= 0 and box[1] <= 320 and box[2] > 0, box
            focus = page.js(f'''document.getElementById('{panel}').contains(document.activeElement)''')
            assert focus
            page.key('Escape', 27)
            assert page.js(f'document.activeElement.matches("{selector}")')
        page.click('.nav-trigger')
        assert page.js('document.querySelector("#mobile-navigation").open')
        page.click('#mobile-navigation a[href="#data"]')
        assert page.js('location.hash === "#data" && document.activeElement.id === "data" && !document.querySelector("#mobile-navigation").open')
        page.click('.nav-trigger')
        page.width(1440)
        page.wait('!document.querySelector("#mobile-navigation").open')
        page.call('Emulation.setPageScaleFactor', pageScaleFactor=2)
        assert page.js('visualViewport.scale === 2')
        page.call('Emulation.setPageScaleFactor', pageScaleFactor=1)
        print('Navigation: mobile drawer, desktop resize, Escape, fragment focus, zoom smoke passed', flush=True)

        page.click('.theme-trigger')
        page.click('input[value="system"]')
        assert page.js('document.documentElement.dataset.theme') == 'light'
        page.media('dark', 'reduce')
        page.wait('document.documentElement.dataset.theme === "dark"')
        assert page.js('getComputedStyle(document.body).transitionDuration.startsWith("0s") && getComputedStyle(document.querySelector(".spinner")).animationName === "none"')
        page.call('Page.reload')
        page.wait('document.readyState === "complete" && document.querySelector("[data-theme-label]").textContent === "System"')
        assert page.js('document.documentElement.dataset.theme') == 'dark'
        page.click('.theme-trigger')
        page.click('input[value="light"]')
        page.key('Escape', 27)
        assert page.js('document.documentElement.dataset.theme') == 'light'
        page.click('.avatar')
        page.click('#profile-appearance')
        assert page.js('document.activeElement.value === "light" && !document.getElementById("appearance-panel").hidden')
        page.key('Escape', 27)
        page.click('.avatar')
        page.click('[data-dialog-open="profile-dialog"]')
        assert page.js('document.querySelector("#profile-dialog").open')
        page.key('Escape', 27)
        assert page.js('document.activeElement.matches(".avatar")')
        print('Appearance: radio selection, default, system changes, persistence, reduced motion, profile shortcuts passed', flush=True)

        page.click('[data-dialog-open="preview-dialog"]')
        assert page.js('document.activeElement.matches("#preview-dialog [autofocus]")')
        page.key('Tab', 9)
        assert page.js('!document.activeElement.closest("main")')
        page.key('Escape', 27)
        assert page.js('document.activeElement.matches(\'[data-dialog-open="preview-dialog"]\')')
        page.click('#archive-trigger')
        assert page.js('document.activeElement.textContent === "Keep sample"')
        page.key('Escape', 27)
        assert page.js('document.querySelector("#sample-card-status").textContent') == 'Active'
        page.click('#archive-trigger')
        page.click('#confirm-archive')
        assert page.js('document.querySelector("#sample-card-status").textContent') == 'Archived'
        page.click('#toast-dismiss')
        assert page.js('document.activeElement.id === "archive-trigger"')
        page.click('#archive-trigger')
        page.click('#confirm-archive')
        assert page.js('document.querySelector("#sample-card-status").textContent') == 'Active'
        page.click('#toast-dismiss')
        page.click('#bookmark')
        assert page.js('document.querySelector("#bookmark").getAttribute("aria-pressed")') == 'true'
        page.click('#show-toast')
        assert page.js('!document.querySelector("#toast").hidden')
        page.key('Escape', 27)
        assert page.js('document.querySelector("#toast").hidden && document.activeElement.id === "show-toast"')
        page.click('#show-toast')
        page.click('#toast-dismiss')
        page.click('[data-order-preview="BT-002"]')
        assert page.js('document.querySelector("#preview-dialog").open && document.querySelector("#preview-title").textContent.includes("BT-002")')
        page.key('Escape', 27)
        print('Controls: preview, modal focus and Escape, archive cancel/confirm/restore, bookmark, table detail, toast passed', flush=True)

        page.click('#example-form button[type=submit]')
        assert page.js('document.activeElement.id === "sample-title" && document.activeElement.getAttribute("aria-invalid") === "true"')
        assert page.js('getComputedStyle(document.activeElement).outlineWidth') == '2px'
        page.call('Input.insertText', text='Review copy')
        assert page.js('document.querySelector("#title-error").hidden')
        page.click('#sample-password')
        page.call('Input.insertText', text='test')
        page.click('[data-password-toggle]')
        assert page.js('document.querySelector("#sample-password").type') == 'text'
        page.click('#example-form button[type=submit]')
        assert page.js('document.activeElement.id === "sample-password" && !document.querySelector("#password-error").hidden')
        page.call('Input.insertText', text='12345')
        page.click('[data-password-toggle]')
        assert page.js('document.querySelector("#sample-password").type') == 'password'
        page.click('#include-note')
        assert page.js('!document.querySelector("#note-field").hidden')
        page.click('#sample-subject')
        page.key('ArrowDown', 40)
        page.key('Enter', 13)
        assert page.js('document.querySelector("#sample-subject").value') == 'Literature'
        page.click('#example-form button[type=submit]')
        assert page.js('document.querySelector("#toast-message").textContent') == 'The example passes validation.'
        page.click('#toast-dismiss')
        page.click('#load-preview')
        assert page.js('!document.querySelector("#loading-state").hidden && document.querySelector("#loading-demo").getAttribute("aria-busy") === "true"')
        page.wait('!document.querySelector("#loaded-state").hidden')
        page.click('#retry')
        page.wait('!document.querySelector("#loaded-state").hidden')
        print('Forms: validation/recovery, visibility, checkbox, successful submit, busy state and retry passed', flush=True)

        page.js('document.activeElement.blur(); scrollTo(0,0)')
        page.call('Page.navigate', url=preview)
        page.wait('document.readyState === "complete" && !location.hash')
        page.key('Tab', 9)
        assert page.js('document.activeElement.className') == 'skip-link'
        page.key('Enter', 13)
        assert page.js('document.activeElement.id') == 'main'
        assert not page.exceptions, page.exceptions
        print('Keyboard skip link, local assets, and no runtime exceptions passed', flush=True)
    finally:
        browser.terminate()
        browser.wait(timeout=10)
