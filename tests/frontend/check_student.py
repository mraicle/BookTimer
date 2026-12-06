import base64
import json
from pathlib import Path
import subprocess
import time
import urllib.request

from browser import BrowserPage, edge_binary


root = Path.cwd()
out = root / 'frontend/build/student-review'
out.mkdir(parents=True, exist_ok=True)
profile = out / f'browser-{int(time.time())}'
edge = edge_binary()
url = (root / 'frontend/student/index.html').as_uri()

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
        page.call('Page.navigate', url=url)
        page.wait('document.readyState === "complete" && !!window.StudentViews && !!document.querySelector("#student-view h1")')

        def click_action(action, ident=None):
            selector = f'[data-action="{action}"]'
            if ident is not None:
                selector += f'[data-id="{ident}"]'
            page.click(selector)

        def scenario(action):
            page.click('[data-dialog-open="scenario-dialog"]')
            click_action(action)
            page.wait('!document.querySelector("#scenario-dialog").open')

        def route(name):
            page.js(f'location.hash = "{name}"')
            # Payload changes are handled on hashchange before the frame is painted.
            page.wait(f'location.hash === "#{name}" && document.querySelector("#student-view h1")?.textContent.includes("{headings[name]}")')

        def fill(selector, value):
            page.js(f'''(() => {{ const input = document.querySelector({json.dumps(selector)}); input.value = {json.dumps(value)}; input.dispatchEvent(new Event('input', {{bubbles:true}})); }})()''')

        def select(selector, value):
            page.js(f'''(() => {{ const input = document.querySelector({json.dumps(selector)}); input.value = {json.dumps(value)}; input.dispatchEvent(new Event('change', {{bubbles:true}})); }})()''')

        def screenshot(path):
            page.js('document.activeElement.blur(); scrollTo(0,0)')
            time.sleep(.18)
            width, height = page.js('[innerWidth, Math.max(innerHeight, document.documentElement.scrollHeight)]')
            data = page.call('Page.captureScreenshot', format='png', captureBeyondViewport=True,
                             clip={'x': 0, 'y': 0, 'width': width, 'height': height, 'scale': 1})['data']
            path.write_bytes(base64.b64decode(data))

        headings = {'overview': 'Welcome', 'catalog': 'Book catalog', 'plans': 'Study plans', 'orders': 'My orders', 'cart': 'Your cart', 'profile': 'Student profile', 'account': 'Account settings'}
        assert page.js('StudentPreview.data.books.length === 0 && StudentPreview.data.plans.length === 0 && StudentPreview.data.orders.length === 0')
        assert page.js('document.querySelector("#notification-content").textContent.includes("caught up")')

        for state in ('empty', 'samples'):
            if state == 'samples':
                scenario('samples')
                page.key('Escape', 27)
            for theme in ('light', 'dark'):
                page.js(f'BookTimerTheme.set("{theme}")')
                for name in headings:
                    route(name)
                    for width in (320, 375, 768, 1024, 1440):
                        page.width(width)
                        layout = page.js('''[innerWidth, document.documentElement.scrollWidth === document.documentElement.clientWidth,
                                            getComputedStyle(document.querySelector('.sidebar')).display !== 'none']''')
                        if layout != [width, True, width >= 1024]:
                            print(page.js('''[...document.querySelectorAll('body *')].filter(e => e.getBoundingClientRect().right > document.documentElement.clientWidth).map(e => [e.tagName, e.className, e.getBoundingClientRect().right])'''), flush=True)
                        assert layout == [width, True, width >= 1024], (state, theme, name, layout)
                        if name in ('overview', 'catalog', 'plans', 'orders') and width in (375, 1440):
                            screenshot(out / f'{name}-{state}-{theme}-{width}.png')
                print(f'{state}/{theme}: all seven views fit at 320, 375, 768, 1024 and 1440 px', flush=True)

        page.width(375)
        page.click('.nav-trigger')
        page.click('#student-navigation a[href="#catalog"]')
        page.wait('!document.querySelector("#student-navigation").open && document.activeElement.textContent === "Book catalog"')
        page.click('#notification-trigger')
        assert page.js('document.querySelector("#notification-trigger").getAttribute("aria-label").includes("4 unread")')
        click_action('read-notification', 4)
        assert page.js('document.querySelector("#notification-trigger").getAttribute("aria-label").includes("3 unread")')
        page.key('Escape', 27)
        assert page.js('document.activeElement.id === "notification-trigger"')
        page.click('.avatar')
        page.click('[data-dialog-open="appearance-dialog"]')
        page.click('input[value="system"]')
        page.media('light', 'reduce')
        page.wait('document.documentElement.dataset.theme === "light"')
        assert page.js('getComputedStyle(document.querySelector("#appearance-dialog")).animationName === "none"')
        page.media('dark', 'reduce')
        page.wait('document.documentElement.dataset.theme === "dark"')
        page.key('Escape', 27)
        assert page.js('document.activeElement.matches(".avatar")')
        print('Drawer, unread updates, profile menu, Escape focus return, System and reduced motion passed', flush=True)

        scenario('catalog-error')
        page.wait('document.querySelector("#catalog-results").textContent.includes("couldn’t load")')
        click_action('retry-catalog')
        assert page.js('document.querySelector("#catalog-results").getAttribute("aria-busy") === "true"')
        page.wait('document.querySelectorAll(".book-card").length === 4')
        fill('#book-search', 'Santos')
        assert page.js('document.querySelectorAll(".book-card").length') == 1
        select('#availability', 'out')
        assert page.js('document.querySelector("#catalog-results").textContent.includes("No matching books")')
        click_action('clear-filters')
        select('#book-course', 'Mathematics')
        assert page.js('document.querySelectorAll(".book-card").length') == 2
        select('#book-course', '')
        assert page.js('document.querySelector(\'[data-action="add-book"][data-id="3"]\').disabled')
        click_action('book-details', 3)
        assert page.js('document.querySelector("#student-dialog").textContent.includes("Expected restock")')
        page.key('Escape', 27)
        click_action('add-book', 1)
        click_action('add-book', 2)
        page.key('Escape', 27)
        click_action('add-book', 2)
        page.key('Escape', 27)
        route('cart')
        click_action('remove-book', 2)
        assert page.js('StudentPreview.cartQuote().items.length === 1')
        page.key('Escape', 27)
        route('catalog')
        click_action('add-book', 2)
        page.key('Escape', 27)
        route('cart')
        fill('#quantity-1', '20')
        page.click('[data-form="quantity"][data-id="1"] button[type="submit"]')
        assert page.js('document.activeElement.id === "quantity-1" && !document.querySelector("#quantity-error-1").hidden')
        fill('#quantity-1', '2')
        page.click('[data-form="quantity"][data-id="1"] button[type="submit"]')
        assert page.js('StudentPreview.cartQuote().totalCentavos') == 122000
        page.key('Escape', 27)
        screenshot(out / 'cart-samples-dark-375.png')
        click_action('checkout')
        click_action('price-change')
        click_action('place-order')
        assert page.js('document.querySelector("#checkout-feedback").textContent.includes("Prices changed") && StudentPreview.data.orders.length === 7')
        click_action('place-order')
        page.wait('location.hash === "#orders" && !!document.querySelector(\'[data-action="order-details"][data-id="108"]\')')
        assert page.js('StudentPreview.data.orders[0].totalCentavos === 127000 && StudentPreview.data.orders[0].status === "PENDING"')
        page.key('Escape', 27)
        click_action('order-details', 108)
        click_action('confirm-cancel', 108)
        fill('#cancel-reason', 'Changed study schedule')
        page.click('[data-form="cancel"] button[type="submit"]')
        assert page.js('document.querySelector("#student-dialog").textContent.includes("Changed study schedule") && document.querySelector("#student-dialog").textContent.includes("₱0.00")')
        page.key('Escape', 27)
        page.click('[data-filter="cancelled"]')
        assert page.js('document.querySelector("#order-results").textContent.includes("BT-108")')
        page.click('[data-filter="all"]')
        click_action('order-details', 107)
        assert page.js('document.querySelector("#student-dialog").textContent.includes("Campus book counter") && !document.querySelector(\'[data-action="confirm-cancel"]\')')
        page.key('Escape', 27)
        print('Catalog error/loading, filters, unavailable controls, cart quantity/prices, price reconfirmation, checkout, order details/cancellation passed', flush=True)

        route('plans')
        assert page.js('new Set(StudentPreview.plans().map(plan => plan.action)).size') == 4
        assert page.js('StudentPreview.plans().some(plan => plan.slackDays < 0 && plan.latePickup)')
        click_action('edit-plan', 2)
        fill('#plan-extension', '2')
        page.click('[data-form="plan"] button[type="submit"]')
        assert page.js('StudentPreview.plans().find(plan => plan.id === 2).effectiveDeadline === "2026-12-18"')
        page.key('Escape', 27)
        click_action('remove-plan', 2)
        click_action('confirm-remove-plan', 2)
        assert page.js('StudentPreview.plans().length') == 3
        page.key('Escape', 27)
        click_action('new-plan')
        select('#plan-book', '2')
        fill('#plan-deadline', '2026-12-18')
        fill('#plan-study', '5')
        page.click('[data-form="plan"] button[type="submit"]')
        assert page.js('StudentPreview.plans().find(plan => plan.bookId === 2).latestBuy === "2026-12-13"')
        page.key('Escape', 27)
        page.click('.avatar')
        page.click('#student-menu a[href="#account"]')
        page.wait('document.activeElement.textContent === "Account settings"')
        fill('#profile-fullName', 'Riley Sample')
        page.click('[data-form="profile"] button[type="submit"]')
        page.wait('document.querySelector("#student-view").textContent.includes("Riley Sample")')
        page.key('Escape', 27)
        scenario('reset')
        assert page.js('StudentPreview.data.books.length === 0 && StudentPreview.data.plans.length === 0 && StudentPreview.data.orders.length === 0')
        page.call('Page.reload')
        page.wait('document.readyState === "complete" && BookTimerTheme.preference === "system"')
        assert page.js('StudentPreview.data.books.length === 0 && document.documentElement.dataset.theme === "dark" && Object.keys(localStorage).every(key => key === "booktimer.appearance")')
        print('Four recommendations, deadline math, plan CRUD, profile, empty reset and theme persistence passed', flush=True)

        login = (root / 'frontend/auth/login.html').as_uri()
        page.call('Page.navigate', url=login)
        page.wait('document.readyState === "complete" && !document.querySelector("#fill-sample")?.disabled')
        page.click('#fill-sample')
        page.click('.submit-button')
        page.wait('!document.querySelector("#student-preview-link").hidden')
        page.click('#student-preview-link a')
        page.wait('document.readyState === "complete" && document.querySelector("#student-view h1")?.textContent === "Welcome, Jamie"')
        assert not page.exceptions, page.exceptions
        print('Fictional sign-in link opens the empty student portal; no JavaScript exceptions', flush=True)
    finally:
        browser.terminate()
        browser.wait(timeout=10)
