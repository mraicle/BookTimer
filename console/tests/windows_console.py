import ctypes as c
from ctypes import wintypes as w
import codecs
import json
from pathlib import Path
import re
import subprocess
import threading
import time
import unicodedata


kernel = c.WinDLL('kernel32', use_last_error=True)
HANDLE = w.HANDLE
P = c.c_void_p


class Coord(c.Structure):
    _fields_ = [('x', c.c_short), ('y', c.c_short)]


class Startup(c.Structure):
    _fields_ = [
        ('cb', w.DWORD), ('reserved', P), ('desktop', P), ('title', P),
        *[(key, w.DWORD) for key in ('x','y','xs','ys','xc','yc','fill','flags')],
        ('show', w.WORD), ('reserved2_size', w.WORD), ('reserved2', P),
        ('stdin', HANDLE), ('stdout', HANDLE), ('stderr', HANDLE), ('attribute_list', P),
    ]


class Proc(c.Structure):
    _fields_ = [('process', HANDLE), ('thread', HANDLE), ('pid', w.DWORD), ('tid', w.DWORD)]


def api(name, result, *args):
    fn = getattr(kernel, name)
    fn.restype = result
    fn.argtypes = args
    return fn


pipe = api('CreatePipe', w.BOOL, c.POINTER(HANDLE), c.POINTER(HANDLE), P, w.DWORD)
create_pty = api('CreatePseudoConsole', c.c_long, Coord, HANDLE, HANDLE, w.DWORD, c.POINTER(HANDLE))
resize_pty = api('ResizePseudoConsole', c.c_long, HANDLE, Coord)
close_pty = api('ClosePseudoConsole', None, HANDLE)
close_handle = api('CloseHandle', w.BOOL, HANDLE)
init = api('InitializeProcThreadAttributeList', w.BOOL, P, w.DWORD, w.DWORD, c.POINTER(c.c_size_t))
update = api('UpdateProcThreadAttribute', w.BOOL, P, w.DWORD, c.c_size_t, P, c.c_size_t, P, P)
delete = api('DeleteProcThreadAttributeList', None, P)
create_process = api('CreateProcessW', w.BOOL, w.LPCWSTR, w.LPWSTR, P, P, w.BOOL, w.DWORD, P, w.LPCWSTR, P, c.POINTER(Proc))
read = api('ReadFile', w.BOOL, HANDLE, P, w.DWORD, c.POINTER(w.DWORD), P)
write = api('WriteFile', w.BOOL, HANDLE, P, w.DWORD, c.POINTER(w.DWORD), P)
wait = api('WaitForSingleObject', w.DWORD, HANDLE, w.DWORD)
exit_code = api('GetExitCodeProcess', w.BOOL, HANDLE, c.POINTER(w.DWORD))
get_times = api('GetProcessTimes', w.BOOL, HANDLE, *[c.POINTER(c.c_ulonglong)] * 4)


def check(value):
    if not value:
        raise c.WinError(c.get_last_error())


DEFAULT_FG = '#f1e6d5'
DEFAULT_BG = '#18151e'
PALETTE = ['#0c0c0c','#c50f1f','#13a10e','#c19c00','#0037da','#881798','#3a96dd','#cccccc',
           '#767676','#e74856','#16c60c','#f9f1a5','#3b78ff','#b4009e','#61d6d6','#f2f2f2']
CSI = re.compile(r'\x1b\[([0-?]*)([ -/]*)([@-~])')
CONTROL = re.compile(r'[\x00-\x1f\x7f\x1b]')


class Terminal:
    def __init__(self, cols, rows, *args, executable, helper, cwd=None):
        self.cols, self.rows = cols, rows
        self.x = self.y = 0
        self.fg, self.bg, self.bold, self.dim = DEFAULT_FG, DEFAULT_BG, False, False
        self.saved = (0, 0)
        self.alt = False
        self.data = ''
        self.raw = ''
        self.lock = threading.Lock()
        self.epoch = 0
        self.helper = Path(helper).resolve()
        self.cwd = str(cwd) if cwd else None
        self.clear()
        self.hpc = HANDLE()
        self.stdout, self.stdin = HANDLE(), HANDLE()
        app_in, app_out = HANDLE(), HANDLE()
        check(pipe(c.byref(app_in), c.byref(self.stdin), None, 0))
        check(pipe(c.byref(self.stdout), c.byref(app_out), None, 0))
        assert create_pty(Coord(cols, rows), app_in, app_out, 0, c.byref(self.hpc)) == 0
        close_handle(app_in)
        close_handle(app_out)
        self.proc = self.spawn(Path(executable).resolve(), *args)
        self.reader = threading.Thread(target=self.drain, daemon=True)
        self.reader.start()

    def spawn(self, executable, *args):
        size = c.c_size_t()
        init(None, 1, 0, c.byref(size))
        attributes = c.create_string_buffer(size.value)
        check(init(attributes, 1, 0, c.byref(size)))
        check(update(attributes, 0, 0x00020016, self.hpc, c.sizeof(HANDLE), None, None))
        start = Startup()
        start.cb = c.sizeof(Startup)
        start.flags = 0x100
        start.attribute_list = c.cast(attributes, P)
        process = Proc()
        command = [str(executable), *args]
        check(create_process(None, c.create_unicode_buffer(subprocess.list2cmdline(command)), None, None, False,
                             0x00080000, None, self.cwd, c.byref(start), c.byref(process)))
        delete(attributes)
        close_handle(process.thread)
        return process

    def clear(self):
        self.cells = [[(' ', self.fg, self.bg, False, False)] * self.cols for _ in range(self.rows)]

    def drain(self):
        data = c.create_string_buffer(65536)
        count = w.DWORD()
        decode = codecs.getincrementaldecoder('utf-8')('replace')
        while read(self.stdout, data, len(data), c.byref(count), None) and count.value:
            chunk = decode.decode(data.raw[:count.value])
            with self.lock:
                self.raw += chunk
                self.feed(chunk)

    def feed(self, chunk):
        self.data += chunk
        pos = 0
        while pos < len(self.data):
            found = CONTROL.search(self.data, pos)
            end = found.start() if found else len(self.data)
            for ch in self.data[pos:end]:
                self.cell(ch)
            if not found:
                pos = end
                break
            ch = found.group()
            pos = end
            if ch == '\x1b':
                if pos + 1 == len(self.data):
                    break
                code = self.data[pos + 1]
                if code == '[':
                    m = CSI.match(self.data, pos)
                    if not m: break
                    self.sequence(*m.groups())
                    pos = m.end()
                elif code in (']', 'P', '_'):
                    m = re.search(r'\x07|\x1b\\', self.data[pos + 2:])
                    if not m: break
                    pos += 2 + m.end()
                else:
                    pos += 2
            else:
                if ch == '\r': self.x = 0
                if ch == '\n': self.y = min(self.rows - 1, self.y + 1)
                if ch == '\b': self.x = max(0, self.x - 1)
                pos += 1
        self.data = self.data[pos:]

    def cell(self, ch):
        if unicodedata.combining(ch):
            if self.x > 0:
                x = min(self.cols - 1, self.x - 1)
                old = self.cells[self.y][x]
                self.cells[self.y][x] = (old[0] + ch, *old[1:])
            return
        if self.x >= self.cols:
            self.x = 0
            self.y = min(self.rows - 1, self.y + 1)
        self.cells[self.y][self.x] = (ch, self.fg, self.bg, self.bold, self.dim)
        self.x += 1
        if unicodedata.east_asian_width(ch) in ('W', 'F') and self.x < self.cols:
            self.cells[self.y][self.x] = ('', self.fg, self.bg, self.bold, self.dim)
            self.x += 1

    def sequence(self, param, intermediates, final):
        if param.startswith('?'):
            codes = param[1:].split(';')
            if '1049' in codes:
                self.alt = final == 'h'
                self.clear()
                self.x = self.y = 0
            if final == 'l' and '25' in codes:
                self.epoch += 1
            return
        if intermediates or (param and not all(ch.isdigit() or ch in ';:' for ch in param)):
            return
        values = [int(n) if n else 0 for n in re.split('[;:]', param)]
        n = values[0]
        if final in ('H', 'f'):
            self.y, self.x = [(num or 1) - 1 for num in (values + [0])[:2]]
        elif final == 'A': self.y -= n or 1
        elif final == 'B': self.y += n or 1
        elif final == 'C': self.x += n or 1
        elif final == 'D': self.x -= n or 1
        elif final == 'E': self.y, self.x = self.y + (n or 1), 0
        elif final == 'F': self.y, self.x = self.y - (n or 1), 0
        elif final in ('G', '`'): self.x = (n or 1) - 1
        elif final == 'd': self.y = (n or 1) - 1
        elif final == 'J':
            if n in (2, 3): self.clear()
            elif n == 0:
                self.erase(self.y, self.x, self.cols)
                for y in range(self.y + 1, self.rows): self.erase(y, 0, self.cols)
        elif final == 'K':
            if n == 0: self.erase(self.y, self.x, self.cols)
            if n == 1: self.erase(self.y, 0, self.x + 1)
            if n == 2: self.erase(self.y, 0, self.cols)
        elif final == 'X': self.erase(self.y, self.x, min(self.cols, self.x + (n or 1)))
        elif final == 's': self.saved = (self.x, self.y)
        elif final == 'u': self.x, self.y = self.saved
        elif final == 'm': self.sgr(values)
        self.x = max(0, min(self.x, self.cols - 1))
        self.y = max(0, min(self.y, self.rows - 1))

    def erase(self, y, start, end):
        self.cells[y][start:end] = [(' ', self.fg, self.bg, self.bold, self.dim)] * max(0, end - start)

    def sgr(self, values):
        while values:
            n, *values = values
            if n == 0: self.fg, self.bg, self.bold, self.dim = DEFAULT_FG, DEFAULT_BG, False, False
            elif n == 1: self.bold = True
            elif n == 2: self.dim = True
            elif n == 22: self.bold = self.dim = False
            elif n == 39: self.fg = DEFAULT_FG
            elif n == 49: self.bg = DEFAULT_BG
            elif 30 <= n <= 37: self.fg = PALETTE[n-30]
            elif 40 <= n <= 47: self.bg = PALETTE[n-40]
            elif 90 <= n <= 97: self.fg = PALETTE[n-82]
            elif 100 <= n <= 107: self.bg = PALETTE[n-92]
            elif n in (38, 48) and values:
                mode, *values = values
                if mode == 2 and len(values) >= 3:
                    color = '#%02x%02x%02x' % tuple(values[:3])
                    values = values[3:]
                elif mode == 5 and values:
                    index, *values = values
                    color = PALETTE[index] if index < 16 else (
                        '#%02x%02x%02x' % tuple([8 + (index - 232) * 10] * 3) if index >= 232 else
                        '#%02x%02x%02x' % tuple([0 if i == 0 else 55 + i * 40 for i in
                            ((index - 16) // 36, ((index - 16) // 6) % 6, (index - 16) % 6)]))
                else: continue
                if n == 38: self.fg = color
                else: self.bg = color

    def send(self, keys, pause=0.22):
        data = keys.encode('utf-8')
        count = w.DWORD()
        check(write(self.stdin, data, len(data), c.byref(count), None))
        time.sleep(pause)

    def resize(self, cols, rows):
        with self.lock:
            self.cols, self.rows = cols, rows
            self.clear()
            self.x = self.y = 0
            assert resize_pty(self.hpc, Coord(cols, rows)) == 0
        time.sleep(0.55)

    def lines(self):
        with self.lock:
            return [''.join(ch or ' ' for ch, *_ in row).rstrip() for row in self.cells]

    def dump(self):
        return '\n'.join(self.lines())

    def expect(self, text, timeout=2):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if text in self.dump(): return
            time.sleep(0.06)
        raise AssertionError(f'Missing {text!r}:\n{self.dump()}')

    def locate(self, text, occurrence=0):
        matches = [(line.index(text), y) for y, line in enumerate(self.lines()) if text in line]
        if len(matches) <= occurrence:
            raise AssertionError(f'Cannot find {text!r}:\n{self.dump()}')
        return matches[occurrence]

    def mouse(self, text, code=0, occurrence=0):
        x, y = self.locate(text, occurrence)
        self.send(f'\x1b[<{code};{x+1};{y+1}M')
        if code == 0: self.send(f'\x1b[<0;{x+1};{y+1}m', 0.07)

    def native_mouse(self, text, action=1, occurrence=0, dx=0, dy=0, pause=0.32):
        self.expect(text)
        x, y = self.locate(text, occurrence)
        coords = [str(x + dx), str(y + dy)]
        for code in ([1, 0] if action == 1 else [action]):
            proc = self.spawn(self.helper, *coords, str(code))
            assert wait(proc.process, 2000) == 0
            status = w.DWORD()
            check(exit_code(proc.process, c.byref(status)))
            assert status.value == 0, status.value
            close_handle(proc.process)
            time.sleep(0.07)
        time.sleep(pause)

    def cpu(self):
        values = [c.c_ulonglong() for _ in range(4)]
        check(get_times(self.proc.process, *(c.byref(v) for v in values)))
        return (values[2].value + values[3].value) / 10000000

    def capture(self, name):
        with self.lock:
            Path(__file__).with_name(name + '.json').write_text(json.dumps(self.cells), encoding='utf-8')

    def close(self, require_clean=False):
        if require_clean:
            assert wait(self.proc.process, 3000) == 0, 'app did not exit'
            status = w.DWORD()
            check(exit_code(self.proc.process, c.byref(status)))
            assert status.value == 0, status.value
            time.sleep(0.18)
            assert not self.alt, 'alternate screen was not restored'
        close_handle(self.stdin)
        close_pty(self.hpc)
        close_handle(self.stdout)
        close_handle(self.proc.process)
