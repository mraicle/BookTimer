import base64
import json
from pathlib import Path
import subprocess
import time
import urllib.request

from browser import BrowserPage, edge_binary


root = Path.cwd()
out = root / 'frontend/build/management-review'
out.mkdir(parents=True, exist_ok=True)
profile = out / f'browser-{int(time.time())}'
edge = edge_binary()
url = (root / 'frontend/provider/index.html').as_uri()
login = (root / 'frontend/auth/login.html').as_uri()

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
        page.wait('document.readyState === "complete" && !!document.querySelector("#management-view h1")')

        headings = {'overview': 'Management overview', 'orders': 'Orders', 'inventory': 'Inventory',
                    'pickups': 'Pickups', 'students': 'Students', 'reports': 'Reports',
                    'settings': 'Profile settings', 'staff': 'Staff & Access Management'}

        def route(name):
            page.js(f'location.hash = "{name}"')
            page.wait(f'location.hash === "#{name}" && document.querySelector("#management-view h1")?.textContent === {json.dumps(headings[name])}')

        def act(action, ident=None, target=None):
            selector = f'[data-action="{action}"]'
            if ident is not None:
                selector += f'[data-id="{ident}"]'
            if target is not None:
                selector += f'[data-target="{target}"]'
            if page.js(f'!!document.querySelector({json.dumps("dialog[open] " + selector)})'):
                selector = 'dialog[open] ' + selector
            page.click(selector)

        def dismiss():
            page.key('Escape', 27)

        def preview(action=None, role=None):
            page.click('[data-dialog-open="scenario-dialog"]')
            if role:
                page.click(f'input[name="preview-role"][value="{role}"]')
            if action:
                act(action)
                page.wait('!document.querySelector("#scenario-dialog").open')
                dismiss()
            else:
                dismiss()

        def value(selector, value):
            page.js(f'''(() => {{ const control = document.querySelector({json.dumps(selector)});
                control.value = {json.dumps(value)}; control.dispatchEvent(new Event(control.type === 'search' ? 'input' : 'change', {{bubbles:true}})); }})()''')

        def submit(kind):
            page.click(f'[data-form="{kind}"] button[type="submit"]')

        def screenshot(path):
            page.js('document.activeElement.blur(); scrollTo(0,0)')
            time.sleep(.19)
            width, height = page.js('[innerWidth, Math.max(innerHeight, document.documentElement.scrollHeight)]')
            data = page.call('Page.captureScreenshot', format='png', captureBeyondViewport=True,
                             clip={'x': 0, 'y': 0, 'width': width, 'height': height, 'scale': 1})['data']
            path.write_bytes(base64.b64decode(data))

        assert page.js('ManagementPreview.books.length + ManagementPreview.orders.length + ManagementPreview.students.length') == 0
        assert page.js('ManagementPreview.identity().role') == 'Provider'
        page.js('location.hash = "staff"')
        page.wait('document.querySelector("#management-view").textContent.includes("Staff access requires")')
        assert page.js('ManagementPreview.invite("tester@example.test").includes("Only the Owner") && ManagementPreview.staff().length === 0')
        preview(role='owner')

        for state in ('empty', 'samples'):
            if state == 'samples':
                preview('samples')
            for theme in ('light', 'dark'):
                page.js(f'BookTimerTheme.set("{theme}")')
                for name in headings:
                    route(name)
                    for width in (320, 375, 768, 1024, 1440):
                        page.width(width)
                        layout = page.js('''[innerWidth, document.documentElement.scrollWidth === document.documentElement.clientWidth,
                                            getComputedStyle(document.querySelector('.sidebar')).display !== 'none']''')
                        assert layout == [width, True, width >= 1024], (state, theme, name, layout)
                        if name in ('overview', 'inventory', 'orders', 'pickups', 'reports', 'staff') and width in (375, 1440):
                            screenshot(out / f'{name}-{state}-{theme}-{width}.png')
                print(f'{state}/{theme}: eight management views fit 320/375/768/1024/1440 px', flush=True)

        page.width(375)
        page.click('.nav-trigger')
        page.click('#management-navigation a[href="#inventory"]')
        page.wait('document.activeElement.textContent === "Inventory" && !document.querySelector("#management-navigation").open')
        page.click('#notification-trigger')
        act('read-activity')
        assert page.js('document.querySelector("#unread-dot").hidden')
        dismiss()
        assert page.js('document.activeElement.id') == 'notification-trigger'
        page.click('.avatar')
        page.click('[data-dialog-open="appearance-dialog"]')
        page.click('input[value="system"]')
        page.media('dark', 'reduce')
        page.wait('document.documentElement.dataset.theme === "dark"')
        assert page.js('getComputedStyle(document.querySelector("#appearance-dialog")).animationName === "none"')
        dismiss()
        assert page.js('document.activeElement.classList.contains("avatar")')
        print('Drawer, profile, notifications, escape focus, System and reduced motion passed', flush=True)

        act('add-book')
        value('#title', 'QA Preview Book')
        value('#author', 'Casey Example')
        value('#price', '127.35')
        value('#stockOnHand', '6')
        cover = out / 'inventory-samples-light-375.png'
        page.call('DOM.enable')
        document = page.call('DOM.getDocument')['root']['nodeId']
        node = page.call('DOM.querySelector', nodeId=document, selector='#cover-file')['nodeId']
        page.call('DOM.setFileInputFiles', nodeId=node, files=[str(cover)])
        page.wait('!!document.querySelector("#cover-preview img")')
        submit('book')
        assert page.js('ManagementPreview.bookById(6).priceCentavos === 12735 && ManagementPreview.bookById(6).coverUrl.startsWith("blob:")')
        dismiss()
        value('#inventory-query', 'QA Preview')
        assert page.js('document.querySelectorAll(".inventory-list > li").length') == 1
        value('#inventory-query', '')
        value('#inventory-state', 'out')
        assert page.js('document.querySelectorAll(".inventory-list > li").length') == 2
        value('#inventory-state', 'all')
        act('book', 1)
        act('edit-book', 1)
        value('#price', '499.99')
        submit('book')
        assert page.js('ManagementPreview.bookById(1).priceCentavos') == 49999
        act('stock', 1)
        value('#count', '0')
        value('#reason', 'Count verification')
        submit('stock')
        assert page.js('document.querySelector("#count").validity.rangeUnderflow && ManagementPreview.bookById(1).stockOnHand === 12')
        value('#count', '10')
        submit('stock')
        assert page.js('ManagementPreview.bookById(1).stockOnHand') == 10
        act('restock', 1)
        value('#date', '2026-12-09')
        submit('restock')
        assert page.js('ManagementPreview.bookById(1).restockDate === "2026-12-09" && ManagementPreview.bookById(1).stockOnHand === 10')
        act('archive', 1)
        value('#reason', 'Revision planned')
        submit('archive')
        assert page.js('ManagementPreview.bookById(1).archived')
        dismiss()

        route('orders')
        value('#orders-query', 'DEMO-1042')
        assert page.js('document.querySelectorAll(".order-list > li").length') == 3
        value('#orders-query', '')
        act('order', 207)
        act('transition', 207, 'CONFIRMED')
        submit('transition')
        assert page.js('document.querySelector("[data-form-error]").textContent.includes("archive status") && ManagementPreview.bookById(2).reservedStock === 1')
        dismiss()
        route('inventory')
        act('book', 1)
        act('archive', 1)
        submit('archive')
        assert page.js('!ManagementPreview.bookById(1).archived')
        dismiss()
        route('orders')
        act('order', 206)
        act('transition', 206, 'CONFIRMED')
        submit('transition')
        assert page.js('document.querySelector("[data-form-error]").textContent.includes("No copies were reserved") && ManagementPreview.bookById(1).reservedStock === 2 && ManagementPreview.orderById(206).status === "PENDING"')
        dismiss()
        act('order', 207)
        act('transition', 207, 'CONFIRMED')
        submit('transition')
        assert page.js('ManagementPreview.bookById(1).reservedStock === 4 && ManagementPreview.bookById(2).reservedStock === 2 && ManagementPreview.orderById(207).totalCentavos === 122000')
        act('transition', 207, 'PREPARING')
        submit('transition')
        act('transition', 207, 'READY_FOR_PICKUP')
        submit('transition')
        assert page.js('document.querySelector("[data-form-error]").textContent.includes("Assign a pickup")')
        dismiss()
        route('pickups')
        act('schedule', 207)
        value('#date', '2026-12-06')
        value('#time', '12:00')
        value('#location', 'Preview counter')
        value('#instructions', 'Bring order reference')
        submit('schedule')
        act('schedule', 207)
        value('#time', '12:15')
        submit('schedule')
        assert page.js('ManagementPreview.orderById(207).pickup.scheduledAt === "2026-12-06T04:15:00.000Z" && !!ManagementPreview.orderById(207).history.at(-1).beforePickup')
        act('transition', 207, 'READY_FOR_PICKUP')
        submit('transition')
        act('transition', 207, 'COMPLETED')
        submit('transition')
        assert page.js('ManagementPreview.orderById(207).status === "COMPLETED" && ManagementPreview.bookById(1).stockOnHand === 8 && ManagementPreview.bookById(1).reservedStock === 2 && !document.querySelector(\'[data-target="CANCELLED"]\')')
        dismiss()
        route('orders')
        act('order', 205)
        act('transition', 205, 'CANCELLED')
        value('#reason', 'Requested cancellation')
        submit('transition')
        assert page.js('ManagementPreview.bookById(1).reservedStock === 1 && ManagementPreview.bookById(1).stockOnHand === 8 && document.querySelector("#management-dialog").textContent.includes("₱0.00")')
        dismiss()
        act('order', 206)
        act('transition', 206, 'REJECTED')
        value('#reason', 'Unavailable title')
        submit('transition')
        assert page.js('ManagementPreview.orderById(206).history.at(-1).status === "REJECTED"')
        dismiss()
        route('reports')
        value('#reports-from', '2026-12-06')
        value('#reports-to', '2026-12-06')
        assert page.js('ManagementPreview.report("2026-12-06", "2026-12-06").revenue') == 188000
        assert page.js('document.querySelector("#filter-results").textContent.includes("₱1,880.00")')
        value('#reports-from', '2026-12-07')
        assert page.js('document.querySelector("#filter-results").textContent.includes("end date")')
        route('students')
        value('#students-query', 'DEMO-1042')
        act('student', 1)
        assert page.js('document.querySelector("#management-dialog").textContent.includes("BT-207")')
        dismiss()
        print('Inventory, cover, filters, atomic reservations, release, completion, pickup history, snapshot revenue and student lookup passed', flush=True)

        page.click('.avatar')
        page.click('#profile-menu a[href="#settings"]')
        page.wait('document.querySelector("#management-view h1").textContent === "Profile settings"')
        page.click('#management-view a[href="#staff"]')
        page.wait('document.querySelector("#management-view h1").textContent === "Staff & Access Management"')
        act('invite')
        value('#email', 'new-staff@example.test')
        submit('invite')
        page.wait('ManagementPreview.staff().some(person => person.email === "new-staff@example.test" && person.status === "INVITED")')
        dismiss()
        act('change-access', 2, 'DISABLED')
        value('#reason', 'Preview disable')
        submit('access')
        dismiss()
        act('change-access', 2, 'REVOKED')
        value('#reason', 'Preview revoke')
        submit('access')
        dismiss()
        assert page.js('ManagementPreview.staffById(2).status === "REVOKED" && ManagementPreview.accessHistory().length === 4')
        assert page.js('ManagementPreview.changeAccess(1, "DISABLED", "test").includes("last active Owner") && !document.querySelector(\'[data-action="change-access"][data-id="1"]\')')
        preview(role='provider')
        assert page.js('ManagementPreview.staff().length === 0 && ManagementPreview.accessHistory().length === 0 && !document.querySelector(\'[data-action="invite"]\') && document.querySelector("#management-view h1").textContent === "Preview account inactive"')
        preview('reset')
        assert page.js('ManagementPreview.books.length + ManagementPreview.orders.length + ManagementPreview.students.length') == 0

        for role in ('provider', 'owner'):
            page.call('Page.navigate', url=login)
            page.wait('location.pathname.endsWith("/login.html") && document.readyState === "complete" && !document.querySelector("#fill-sample").disabled')
            page.click('#fill-sample')
            value('#email', f'{role}@example.test')
            page.click('.submit-button')
            page.wait('!document.querySelector("#management-preview-link").hidden')
            assert page.js('document.querySelector("#student-preview-link").hidden')
            page.click('#management-preview-link a')
            page.wait(f'document.readyState === "complete" && window.ManagementPreview?.identity().role === "{role.title()}"')
            assert page.js('ManagementPreview.books.length === 0 && BookTimerTheme.preference === "system"')
        assert not page.exceptions, page.exceptions
        print('Owner-only UI and adapter guard, invite/disable/revoke, last Owner, reset, and both fictional sign-ins passed', flush=True)
    finally:
        browser.terminate()
        browser.wait(timeout=10)
