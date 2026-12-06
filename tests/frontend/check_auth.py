import base64
import json
from pathlib import Path
import subprocess
import time
import urllib.request

from browser import BrowserPage, edge_binary


root = Path.cwd()
out = root / 'frontend/build/auth-review'
out.mkdir(parents=True, exist_ok=True)
profile = out / f'browser-{int(time.time())}'
edge = edge_binary()
urls = {name: (root / f'frontend/auth/{name}.html').as_uri() for name in ('login', 'register')}

with (out / 'browser.log').open('w', encoding='utf-8') as log:
    browser = subprocess.Popen([str(edge), '--headless=new', '--disable-gpu', '--no-first-run',
                                '--disable-background-networking', '--remote-debugging-port=0',
                                f'--user-data-dir={profile}', 'about:blank'], stdout=log, stderr=log)
    try:
        for _ in range(150):
            endpoint = profile / 'DevToolsActivePort'
            if endpoint.is_file() and endpoint.stat().st_size:
                break
            assert browser.poll() is None, f'Browser exited. See {out / "browser.log"}'
            time.sleep(.13)
        port = endpoint.read_text().splitlines()[0]
        with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/list', timeout=10) as response:
            page = BrowserPage(next(tab['webSocketDebuggerUrl'] for tab in json.load(response) if tab['type'] == 'page'))
        page.call('Runtime.enable')
        page.call('Page.enable')
        page.media()

        def open_page(name):
            page.call('Page.navigate', url=urls[name])
            page.wait(f'location.pathname.endsWith("/{name}.html") && document.readyState === "complete" && !document.querySelector("#fill-sample").disabled')

        def screenshot(path):
            page.js('scrollTo(0,0)')
            time.sleep(.24)
            width, height = page.js('[innerWidth, Math.max(innerHeight, document.documentElement.scrollHeight)]')
            data = page.call('Page.captureScreenshot', format='png', captureBeyondViewport=True,
                             clip={'x': 0, 'y': 0, 'width': width, 'height': height, 'scale': 1})['data']
            path.write_bytes(base64.b64decode(data))

        for name in urls:
            open_page(name)
            for theme in ('light', 'dark'):
                page.js(f'BookTimerTheme.set("{theme}")')
                for width in (320, 375, 768, 1024, 1440):
                    page.width(width)
                    dimensions = page.js('''(() => {
                        const root = document.documentElement;
                        const art = document.querySelector('.auth-brand');
                        return [root.scrollWidth, root.clientWidth, getComputedStyle(art).display, innerWidth,
                            [...document.querySelectorAll('#auth-form input, button')]
                                .filter(e => e.clientHeight > 0).map(e => [e.id || e.className, e.getBoundingClientRect().height])];
                    })()''')
                    sw, cw, brand, actual_width, targets = dimensions
                    assert sw == cw and actual_width == width and (brand != 'none') == (width >= 1024) and all(size >= 43.99 for _, size in targets), (name, theme, width, dimensions)
                    if width in (375, 1440):
                        screenshot(out / f'{name}-{theme}-{width}.png')
                print(f'{name} {theme}: 320/375/768/1024/1440 fit; desktop split; controls at least 44px', flush=True)

        def fill(selector, value):
            page.js(f'document.querySelector({json.dumps(selector)}).select()')
            page.call('Input.insertText', text=value)

        def submit():
            page.click('.submit-button')

        def result(expected):
            page.wait(f'document.querySelector("#auth-status").dataset.result === "{expected}" && document.querySelector("#auth-form").getAttribute("aria-busy") !== "true"')

        page.width(375)
        open_page('login')
        page.key('Tab', 9)
        assert page.js('document.activeElement.classList.contains("skip-link")')
        page.key('Enter', 13)
        assert page.js('document.activeElement.id === "main"')
        page.click('.theme-trigger')
        page.click('input[value="system"]')
        page.key('Escape', 27)
        assert page.js('document.activeElement.classList.contains("theme-trigger")')
        page.media('dark', 'reduce')
        page.wait('document.documentElement.dataset.theme === "dark"')
        assert page.js('getComputedStyle(document.querySelector(".auth-content")).animationName === "none"')
        page.click('a[href="register.html"]')
        page.wait('location.pathname.endsWith("/register.html") && document.readyState === "complete"')
        assert page.js('BookTimerTheme.preference === "system" && document.documentElement.dataset.theme === "dark"')
        page.call('Page.reload')
        page.wait('document.readyState === "complete" && window.BookTimerTheme?.preference === "system"')
        print('Keyboard skip, appearance focus return, cross-page theme/reload, system dark and reduced motion passed', flush=True)

        submit()
        assert page.js('document.activeElement.id === "full-name" && getComputedStyle(document.activeElement).outlineWidth === "2px"')
        assert page.js('document.querySelectorAll("[aria-invalid=true]").length') == 8
        page.click('#fill-sample')
        fill('#student-id', 'demo@1042')
        submit()
        assert page.js('document.activeElement.id === "student-id" && !document.querySelector("#student-id-error").hidden')
        fill('#student-id', 'DEMO-1042')
        fill('#email', 'bad-email')
        submit()
        assert page.js('document.activeElement.id === "email" && !document.querySelector("#email-error").hidden')
        fill('#email', 'new-student@example.test')
        fill('#password', 'short')
        fill('#confirm-password', 'different')
        submit()
        assert page.js('!document.querySelector("#password-error").hidden && !document.querySelector("#confirm-password-error").hidden')
        page.click('[data-password-toggle="password"]')
        page.click('[data-password-toggle="confirm-password"]')
        assert page.js('document.querySelector("#password").type === "text" && document.querySelector("#confirm-password").type === "text"')
        page.click('#fill-sample')
        submit()
        assert page.js('document.querySelector("#auth-form").getAttribute("aria-busy") === "true" && !document.querySelector(".spinner").hidden')
        result('success')
        assert page.js('document.querySelector("#password").value === "" && document.querySelector("#confirm-password").value === ""')
        assert page.js('location.search === "" && !Object.keys(localStorage).some(key => key !== "booktimer.appearance") && sessionStorage.length === 0')
        page.call('Page.navigate', url=urls['login'])
        page.wait('location.pathname.endsWith("/login.html") && document.readyState === "complete"')

        page.click('.recovery summary')
        assert page.js('document.querySelector(".recovery").open && document.querySelector(".recovery p").textContent.includes("unavailable")')
        submit()
        assert page.js('document.activeElement.id === "email" && document.querySelector("#password").getAttribute("aria-invalid") === "true"')
        page.click('#fill-sample')
        fill('#password', 'incorrect-sample')
        submit()
        result('error')
        for role, destination in [('student','Student portal'), ('provider','Management portal.'), ('owner','Staff & Access Management')]:
            page.click('#fill-sample')
            fill('#email', f'{role}@example.test')
            submit()
            result('success')
            assert destination in page.js('document.querySelector("#auth-status").textContent')
            assert page.js('document.querySelector("#password").value === "" && location.pathname.endsWith("/login.html")')
        assert page.js('performance.getEntriesByType("resource").every(item => item.name.startsWith("file:"))')
        assert not page.exceptions, page.exceptions
        print('Registration and login validation, password visibility, busy/success/error, recovery, three destinations and local assets passed', flush=True)
    finally:
        browser.terminate()
        browser.wait(timeout=10)
