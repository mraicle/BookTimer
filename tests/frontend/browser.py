import base64
import json
import os
from pathlib import Path
import socket
import struct
import time
from urllib.parse import urlsplit


class BrowserPage:
    def __init__(self, endpoint):
        target = urlsplit(endpoint)
        self.socket = socket.create_connection((target.hostname, target.port), timeout=12)
        self.stream = self.socket.makefile('rb')
        key = base64.b64encode(os.urandom(16)).decode()
        self.socket.sendall((f'GET {target.path} HTTP/1.1\r\nHost: {target.netloc}\r\n'
                             f'Connection: Upgrade\r\nUpgrade: websocket\r\n'
                             f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n').encode())
        assert b'101' in self.stream.readline(), 'DevTools WebSocket handshake failed'
        while True:
            line = self.stream.readline()
            if line == b'\r\n':
                break
            if not line:
                raise ConnectionError("DevTools closed during its WebSocket handshake")
        self.request_id = 0
        self.exceptions = []

    def call(self, method, **params):
        self.request_id += 1
        message = json.dumps({'id': self.request_id, 'method': method, 'params': params}).encode()
        length = len(message)
        header = bytes((0x81, 0x80 | length)) if length < 126 else bytes((0x81, 0x80 | 126)) + struct.pack('!H', length)
        mask = os.urandom(4)
        self.socket.sendall(header + mask + bytes(value ^ mask[i % 4] for i, value in enumerate(message)))
        chunks = []
        while True:
            frame = self.stream.read(2)
            if len(frame) != 2 or frame[0] & 0x0f == 8:
                raise ConnectionError(f"DevTools connection closed during {method}")
            flag, size = frame
            size &= 0x7f
            if size == 126:
                size = struct.unpack('!H', self.stream.read(2))[0]
            elif size == 127:
                size = struct.unpack('!Q', self.stream.read(8))[0]
            chunks.append(self.stream.read(size))
            if not flag & 0x80:
                continue
            reply = json.loads(b''.join(chunks))
            chunks.clear()
            if reply.get('method') == 'Runtime.exceptionThrown':
                self.exceptions.append(reply['params'])
            if reply.get('id') == self.request_id:
                assert 'error' not in reply, reply
                return reply.get('result', {})

    def js(self, expr):
        result = self.call('Runtime.evaluate', expression=expr, returnByValue=True, awaitPromise=True)
        assert 'exceptionDetails' not in result, result
        return result['result'].get('value')

    def wait(self, expr):
        for _ in range(55):
            if self.js(expr):
                return
            time.sleep(.08)
        raise AssertionError(f'Timed out: {expr}. {self.state()}')

    def state(self):
        return self.js('''({path: location.pathname, visibility: document.visibilityState, focus: document.activeElement?.id,
            dialogs: [...document.querySelectorAll("dialog[open]")].map(dialog => dialog.id),
            notificationPanelOpen: document.getElementById("notifications")?.hidden === false})''')

    def key(self, key, code):
        for kind in ('rawKeyDown', 'keyUp'):
            self.call('Input.dispatchKeyEvent', type=kind, key=key, code=key, windowsVirtualKeyCode=code)

    def click(self, selector):
        position = None
        for _ in range(40):
            position = self.js(f'''(() => {{
          const button = document.querySelector({json.dumps(selector)});
          if (!button) return null;
          button.scrollIntoView({{block: 'center', inline: 'center', behavior: 'instant'}});
          const r = button.getBoundingClientRect();
          const x = r.x + r.width / 2, y = r.y + r.height / 2;
          return r.width && r.height && button.contains(document.elementFromPoint(x, y)) ? [x, y] : null;
        }})()''')
            if position:
                break
            time.sleep(.05)
        if not position:
            raise AssertionError(f'Unable to click {selector}. {self.state()}')
        x, y = position
        for state in ('mousePressed', 'mouseReleased'):
            self.call('Input.dispatchMouseEvent', type=state, button='left', x=x, y=y, clickCount=1)

    def width(self, width):
        self.call('Emulation.setDeviceMetricsOverride', width=width, height=1000, deviceScaleFactor=1, mobile=False)

    def media(self, scheme='light', motion='no-preference'):
        self.call('Emulation.setEmulatedMedia', features=[{'name': 'prefers-color-scheme', 'value': scheme}, {'name': 'prefers-reduced-motion', 'value': motion}])

    def screenshot(self, target):
        self.js('scrollTo(0, 0)')
        time.sleep(.22)
        target.write_bytes(base64.b64decode(self.call('Page.captureScreenshot', format='png')['data']))


def edge_binary():
    configured = os.environ.get("BOOKTIMER_EDGE_BINARY")
    if configured:
        return Path(configured).resolve(strict=True)
    for folder in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")):
        if not folder:
            continue
        candidate = Path(folder) / "Microsoft/Edge/Application/msedge.exe"
        if candidate.is_file():
            return candidate
        core = Path(folder) / "Microsoft/EdgeCore"
        if core.is_dir():
            candidates = sorted(core.glob("*/msedge.exe"), reverse=True)
            if candidates:
                return candidates[0]
    raise RuntimeError("Set BOOKTIMER_EDGE_BINARY to your Edge executable.")
