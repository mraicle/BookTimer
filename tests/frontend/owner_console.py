"""Drive BookTimer's Windows-only review setup with a hidden, real console.

The invoking test supplies fictional credentials on stdin. Console output and
passwords stay in process memory.
"""

import ctypes as ctypes
from ctypes import wintypes
import json
import msvcrt
import os
import subprocess
import sys
from threading import Condition, Thread


kernel = ctypes.WinDLL("kernel32", use_last_error=True)
user32 = ctypes.WinDLL("user32", use_last_error=True)


def checked(value):
    if not value:
        raise ctypes.WinError(ctypes.get_last_error())
    return value


class Key(ctypes.Structure):
    _fields_ = [
        ("down", wintypes.BOOL), ("count", wintypes.WORD), ("key", wintypes.WORD),
        ("scan", wintypes.WORD), ("character", wintypes.WCHAR), ("controls", wintypes.DWORD),
    ]


class InputRecord(ctypes.Structure):
    _fields_ = [("event", wintypes.WORD), ("key", Key)]


def open_console():
    kernel.FreeConsole()
    checked(kernel.AllocConsole())
    kernel.GetConsoleWindow.restype = wintypes.HWND
    user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
    window = kernel.GetConsoleWindow()
    if window:
        user32.ShowWindow(window, 0)
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                  wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    kernel.CreateFileW.restype = wintypes.HANDLE
    console = kernel.CreateFileW("CONIN$", 0xC0000000, 3, None, 3, 0, None)
    assert console != ctypes.c_void_p(-1).value, "Could not open test console"
    kernel.GetConsoleMode.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    checked(kernel.GetConsoleMode(console, ctypes.byref(wintypes.DWORD())))
    os.set_handle_inheritable(console, True)
    return console


def send(console, line):
    # Send UTF-16 text packets instead of synthesizing layout-dependent Shift
    # states. ReadConsoleW processes the key-down records and the final Enter.
    encoded = line.encode("utf-16-le")
    units = [chr(int.from_bytes(encoded[i:i + 2], "little")) for i in range(0, len(encoded), 2)]
    events = [InputRecord(1, Key(1, 1, 0xE7, 0, unit, 0)) for unit in units]
    events.append(InputRecord(1, Key(1, 1, 0x0D, 0x1C, "\r", 0)))
    records = (InputRecord * len(events))(*events)
    count = wintypes.DWORD()
    kernel.WriteConsoleInputW.argtypes = [
        wintypes.HANDLE, ctypes.POINTER(InputRecord), wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
    ]
    checked(kernel.WriteConsoleInputW(console, records, len(records), ctypes.byref(count)))
    assert count.value == len(records), "Incomplete test console input"


def provision(executable, database, email, password):
    console = open_console()
    fd = msvcrt.open_osfhandle(console, os.O_BINARY | os.O_RDONLY)
    env = {**os.environ, "BOOKTIMER_DB_PATH": database, "BOOKTIMER_PORT": "8081"}
    with os.fdopen(fd, "rb", buffering=0) as console_in:
        with subprocess.Popen([executable, "provision-owner"], env=env, stdin=console_in,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as process:
            output = bytearray()
            changed = Condition()
            finished = False

            def capture():
                nonlocal finished
                while chunk := process.stdout.read1(4096):
                    with changed:
                        output.extend(chunk)
                        changed.notify_all()
                with changed:
                    finished = True
                    changed.notify_all()

            reader = Thread(target=capture, daemon=True)
            reader.start()
            try:
                prompts = (
                    (b"Owner email:", email), (b"Owner name:", "Fictional Owner"),
                    (b"Password (15 to 256 characters):", password), (b"Confirm password:", password),
                )
                for index, (label, value) in enumerate(prompts):
                    with changed:
                        changed.wait_for(lambda: label in output or finished, timeout=8)
                    assert label in output, (f"Missing provisioning prompt {label.decode()!r}, "
                                             f"exit={process.poll()}, console error="
                                             f"{b'local interactive console' in output}")
                    # The application sets console mode before flushing the prompt.
                    mode = wintypes.DWORD()
                    checked(kernel.GetConsoleMode(console, ctypes.byref(mode)))
                    if index >= 2:
                        assert not mode.value & 0x04, "Console password echo is enabled"
                    send(console, value)
                status = process.wait(timeout=15)
                if status:
                    reader.join(timeout=2)
                    messages = (b"Passwords must match", b"local interactive console", b"database", b"already exists")
                    reason = next((message.decode() for message in messages if message in output), "unrecognized error")
                    raise RuntimeError(f"Owner provisioning failed (exit={status}, diagnostic={reason})")
            finally:
                if process.poll() is None:
                    process.kill()
                process.wait(timeout=5)
                reader.join(timeout=2)
            assert password.encode() not in output, "The hidden password was echoed"


if __name__ == "__main__":
    provision(*json.load(sys.stdin))
