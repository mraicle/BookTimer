from pathlib import Path
import argparse
import os
import sqlite3
import subprocess
import time
import uuid
import re
from concurrent.futures import ThreadPoolExecutor

from windows_console import Terminal, check, close_handle, exit_code, wait, w
from ctypes import byref

ESC = '\x1b'
ENTER = '\r'
TAB = '\t'
CLEAR = '\x15'

parser = argparse.ArgumentParser(description='Verify an extracted BookTimer Windows package.')
parser.add_argument('installation', type=Path)
parser.add_argument('mouse_helper', type=Path)
args = parser.parse_args()
folder = args.installation.resolve()
exe = folder / 'booktimer-console.exe'
helper = args.mouse_helper.resolve()
windows = Path(os.environ['SystemRoot'])
os.environ['PATH'] = os.pathsep.join(map(str, [windows / 'System32', windows, windows / 'System32' / 'Wbem']))
os.environ.pop('NO_COLOR', None)
outside = folder.parent / ('Rehearsal working room ' + uuid.uuid4().hex[:8])
outside.mkdir()
run = 'demo-' + str(uuid.uuid4().int)[:24]
db = folder / 'console-data' / 'presentations' / (run + '.sqlite3')
flags = ('--open-demo', run)
prepared = subprocess.run([exe, '--prepare-demo', run], cwd=outside, check=True, capture_output=True, text=True)
provider_password = re.search(r'Provider password: ([0-9a-f]{32})', prepared.stdout).group(1)
student_password = re.search(r'Student password: +([0-9a-f]{32})', prepared.stdout).group(1)
assert provider_password != student_password
assert db.is_file() and not (outside / 'console-data').exists()
latency = []

def launch(*extra):
    return Terminal(118, 35, *flags, *extra, executable=exe, helper=helper, cwd=outside)


def mouse_at(app, x, y, code):
    driver = app.spawn(app.helper, str(x), str(y), str(code))
    assert wait(driver.process, 2000) == 0
    status = w.DWORD()
    check(exit_code(driver.process, byref(status)))
    assert status.value == 0
    close_handle(driver.process)


def click(app, caption, occurrence=0):
    x, y = app.locate(caption, occurrence)
    mouse_at(app, x, y, 1)
    mouse_at(app, x, y, 0)


def stock_click(app, sign):
    _, y = app.locate('Stock on hand')
    x = app.lines()[y].index(sign)
    mouse_at(app, x, y, 1)
    mouse_at(app, x, y, 0)


def field(app, hint, data):
    app.native_mouse(hint)
    app.send(CLEAR + data, 0.09)


def credentials(app, user, password):
    app.send(CLEAR + user, 0.08)
    app.send(TAB, 0.08)
    app.send(CLEAR + password, 0.09)
    assert password not in app.raw
    app.send(ENTER, 0.06)


def login(app, username, password, expected):
    app.expect('Sign in to BookTimer', 5)
    credentials(app, username, password)
    app.expect(expected)


def quit_app(app):
    app.send(ESC)
    app.expect('Sign in to BookTimer')
    app.send(ESC)
    app.expect('Close BookTimer?')
    app.send(TAB)
    app.send(ENTER)
    app.close(require_clean=True)


def measure(label, reader, visible, sql, expected, action):
    assert not visible(), label + ' already visible'
    committed = visible_at = None
    with sqlite3.connect(db, timeout=0.2) as observer, ThreadPoolExecutor(1) as driver:
        start = time.perf_counter()
        sent = driver.submit(action)
        while time.perf_counter() - start < 2.5:
            if sent.done():
                sent.result()
            now = time.perf_counter()
            if committed is None and observer.execute(sql).fetchone()[0] == expected:
                committed = now
            if visible_at is None and visible():
                visible_at = time.perf_counter()
            if committed is not None and visible_at is not None:
                delta = max(visible_at - committed, 0)
                latency.append((label, delta))
                print(f'{label}: commit observed to visible {delta * 1000:.0f} ms; '
                      f'action to visible {(visible_at - start) * 1000:.0f} ms')
                assert delta < 1, f'{label} took {delta:.3f} s'
                return
            time.sleep(0.010)
    raise AssertionError(f'{label} did not synchronize\n{reader.dump()}')


def includes(app, text):
    return lambda: text in app.dump()


def payment(app):
    return lambda: re.search(r'Payment +Recorded +PHP 325\.50', app.dump()) is not None


def expect_payment(app):
    end = time.monotonic() + 2
    while time.monotonic() < end:
        if payment(app)(): return
        time.sleep(0.02)
    raise AssertionError(app.dump())


def check_artwork(app, scene_end):
    with app.lock:
        scene_start = min(x for x, cell in enumerate(app.cells[scene_end - 1]) if cell[2] == '#29202f')
    top = scene_end - 12
    mouse_at(app, scene_start + 6, top + 2, 2)
    time.sleep(0.35)
    with app.lock:
        assert app.cells[top + 2][scene_start + 6][2] == '#f1e6d5', 'star did not brighten'
    mouse_at(app, 1, 1, 2)
    time.sleep(0.35)
    with app.lock:
        assert app.cells[top + 2][scene_start + 6][2] != '#f1e6d5', 'star did not fade'

    def pot_lifted():
        with app.lock:
            return any('#ad7364' in app.cells[y][x][1:3]
                       for y in range(top + 5, top + 7) for x in range(scene_start + 35, scene_start + 39))

    def shooting_star():
        with app.lock:
            return any('#f1e6d5' in app.cells[y][x][1:3]
                       for y in range(top + 1, top + 5) for x in range(scene_start + 9, scene_start + 39))

    for target, effect in (((36, 7), pot_lifted), ((5, 3), shooting_star)):
        assert not effect()
        x, y = target
        mouse_at(app, scene_start + x, top + y, 1)
        mouse_at(app, scene_start + x, top + y, 0)
        end = time.monotonic() + 0.95
        while not effect() and time.monotonic() < end:
            time.sleep(0.02)
        assert effect(), f'Artwork click {target} did not animate'
        time.sleep(0.95)
        assert not effect(), f'Artwork click {target} did not return to idle'
    assert '›Home' in app.dump()


a = launch()
b = launch()
a_closed = b_closed = False
try:
    print(f'Windows-only PATH and outside working directory. Independent processes {a.proc.pid} and {b.proc.pid}.')
    login(a, 'demo-provider', provider_password, 'Keep the shelves moving.')
    login(b, 'demo-student', student_password, 'The Next Chapter.')
    b.expect('THE WINDOW SHELF')
    _, scene_end = b.locate('THE WINDOW SHELF')
    with b.lock:
        scene = [row[60:108] for row in b.cells[scene_end - 12 : scene_end]]
    idle_start = time.perf_counter()
    idle_cpu = b.cpu()
    time.sleep(3.0)
    usage = 100 * (b.cpu() - idle_cpu) / (time.perf_counter() - idle_start)
    with b.lock:
        assert scene != [row[60:108] for row in b.cells[scene_end - 12 : scene_end]]
    assert usage < 10
    print(f'After Hours animation remained active with live polling; idle Student CPU {usage:.2f}% of one logical core.')
    check_artwork(b, scene_end)
    print('Star hover/fade, plant bounce, shooting star and keyboard focus passed.')
    b.native_mouse('Books')
    field(b, 'Title, author, subject', 'Silver')
    a.native_mouse('Inventory')
    a.expect('ADD A TITLE')
    field(a, 'Book title', 'Silver Almanac')
    field(a, 'Author name', 'Fictional Author')
    field(a, '295.50', '325.50')
    a.native_mouse('Stock', dx=14)
    a.send(CLEAR + '2')
    measure('New book', b, includes(b, 'Silver Almanac'),
            "select count(*) from books where title='Silver Almanac'", 1, lambda: click(a, 'Add book'))
    b.expect('Search        Silver')
    a.expect('2 on hand')
    b.native_mouse('Silver Almanac')
    b.expect('2 available')

    b.native_mouse('Create Study Plan')
    b.expect('BUY BY Dec 15')
    b.native_mouse('2026-12-22', occurrence=0)
    b.send(CLEAR + '2026-12-23')
    b.expect('BUY BY Dec 16')
    b.native_mouse('Calendar')
    b.expect('Choose a deadline')
    stock_click(a, '+')
    a.expect('3 on hand')
    time.sleep(0.75)
    b.expect('Choose a deadline')
    b.send(ESC)
    b.expect('BUY BY Dec 16')
    b.expect('2026-12-23')
    b.native_mouse('Save plan')
    b.expect('Study plan saved.')
    stock_click(a, '-')
    a.expect('2 on hand')
    b.native_mouse('Books')
    b.expect('2 available')
    b.native_mouse('Order Book')
    b.expect('Place order?')
    stock_click(a, '+')
    a.expect('3 on hand')
    time.sleep(0.6)
    b.expect('Place order?')
    stock_click(a, '-')
    a.expect('2 on hand')
    a.native_mouse('Orders')
    a.expect('BT-1')
    b.send(TAB)
    measure('New order', a, includes(a, 'BT-2'),
            'select count(*) from orders where id=2', 1, lambda: b.send(ENTER, 0))
    b.expect('BT-2  /  Pending')

    a.native_mouse('BT-2')
    a.expect('Confirm order')
    a.native_mouse('Confirm order')
    a.expect('Confirm BT-2?')
    a.send(TAB)
    measure('Confirmation', b, includes(b, 'BT-2  /  Confirmed'),
            'select status from orders where id=2', 1, lambda: a.send(ENTER, 0))
    b.native_mouse('Books')
    b.expect('1 available')
    b.native_mouse('Orders')
    b.expect('BT-2  /  Confirmed')

    a.expect('Open pickup')
    a.native_mouse('Open pickup')
    a.expect('At the reading room')
    field(a, 'Pickup desk', 'Fictional Desk 2')
    measure('Pickup assignment', b, includes(b, 'Fictional Desk 2'),
            'select count(*) from pickups where order_id=2', 1, lambda: click(a, 'Save pickup'))
    b.expect('2026-12-11  15:30 Manila')
    a.native_mouse('Mark ready')
    b.expect('BT-2  /  Ready for pickup')
    a.native_mouse('Complete pickup')
    a.expect('Complete BT-2?')
    a.send(TAB)
    measure('Completion and payment', b, payment(b),
            'select count(*) from payments', 1, lambda: a.send(ENTER, 0))
    expect_payment(a)
    b.expect('BT-2  /  Completed')
    a.native_mouse('Inventory')
    a.expect('1 on hand  /  0 reserved  /  1 available')
    b.native_mouse('Books')
    b.expect('1 available')
    print('Both portals agreed on the remaining copy, and both displayed the recorded payment.')

    # A locked writer must not freeze input or expose SQLite error text.
    with sqlite3.connect(db) as lock:
        lock.execute('BEGIN IMMEDIATE')
        stock_click(a, '+')
        click(a, 'Overview')
        a.expect('Keep the shelves moving.')
        a.expect('database is busy')
        lock.rollback()
    a.native_mouse('Inventory')
    stock_click(a, '+')
    a.expect('2 on hand')
    stock_click(a, '-')
    a.expect('1 on hand')
    a.resize(65, 28)
    b.resize(65, 28)
    a.native_mouse('Overview')
    a.expect('Keep the shelves moving.')
    b.native_mouse('Orders')
    b.expect('Your order history')
    b.send(ESC + '[6~')
    b.expect('BT-2  /  Completed')
    a.resize(118, 35)
    b.resize(118, 35)
    print('Provider navigation stayed responsive during a writer lock; both compact windows supported navigation.')
    quit_app(a)
    a_closed = True
    quit_app(b)
    b_closed = True
finally:
    if not a_closed:
        print('Provider view at interruption:\n' + a.dump())
        a.close()
    if not b_closed:
        print('Student view at interruption:\n' + b.dump())
        b.close()

a = launch('--reduced-motion')
b = launch('--reduced-motion', '--ascii')
a_closed = b_closed = False
try:
    login(a, 'demo-provider', provider_password, 'Keep the shelves moving.')
    login(b, 'demo-student', student_password, 'The Next Chapter.')
    a.native_mouse('Inventory')
    a.native_mouse('Silver Almanac')
    a.expect('1 on hand  /  0 reserved  /  1 available')
    b.native_mouse('Study Planner')
    b.expect('BUY NOW')
    b.expect('Earliest scheduled pickup is Dec 13')
    b.expect('latest buy date.')
    for title, recommendation in (
        ('Engineering Materials Lab', 'BUY BY Dec 17'),
        ('Thermodynamics Problem Set', 'WAIT FOR RESTOCK'),
        ('Structural Analysis Notes', 'USE AN ALTERNATIVE'),
        ('Silver Almanac', 'BUY BY Dec 16'),
    ):
        b.native_mouse('Saved plans')
        b.expect('Saved study plans')
        b.native_mouse(title)
        b.expect(recommendation)
    b.expect('BUY BY Dec 16')
    b.expect('2026-12-23')
    b.native_mouse('Orders')
    b.expect('BT-2  /  Completed')
    expect_payment(b)
    b.expect('Fictional Desk 2')
    a.native_mouse('Orders')
    expect_payment(a)
    with sqlite3.connect(db) as proof:
        assert proof.execute("PRAGMA journal_mode").fetchone()[0] == 'wal'
        assert proof.execute('select amount from payments').fetchall() == [(32550,)]
        assert proof.execute('select count(*) from accounts where password_hash like ?', ('$argon2id$%',)).fetchone()[0] == 2
        assert all(provider_password not in value and student_password not in value
                   for value, in proof.execute('select password_hash from accounts'))
    assert not (folder / 'console-data' / 'booktimer-console.sqlite3').exists()
    fresh = run + '-2'
    subprocess.run([exe, '--prepare-demo', fresh], cwd=outside, check=True, capture_output=True, text=True)
    with sqlite3.connect(folder / 'console-data' / 'presentations' / (fresh + '.sqlite3')) as reset:
        assert reset.execute('select count(*) from books').fetchone() == (4,)
        assert reset.execute('select count(*) from payments').fetchone() == (0,)
    with sqlite3.connect(db) as preserved:
        assert preserved.execute('select count(*) from payments').fetchone() == (1,)
    print(f'Restarted both processes. Persisted plan, order, pickup, payment, and stock; four recommendations and late pickup verified. Max latency {1000*max(x for _, x in latency):.0f} ms.')
    quit_app(a)
    a_closed = True
    quit_app(b)
    b_closed = True
finally:
    if not a_closed:
        print('Provider view at interruption:\n' + a.dump())
        a.close()
    if not b_closed:
        print('Student view at interruption:\n' + b.dump())
        b.close()
