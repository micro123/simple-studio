"""Run a message-driven Studio test on a noninteractive Windows desktop.

Use PrintWindow captures. Physical input, global shortcuts, display composition
and foreground activation must be checked separately on an interactive desktop.
"""

import msvcrt
import os
import subprocess
import sys
import tempfile
from pathlib import Path

import win32con
import win32event
import win32process
import win32service

script, *args = sys.argv[1:]
name = f"StudioTest-{os.getpid()}"
desktop = win32service.CreateDesktop(name, 0, 0x01FF, None)
info = win32process.STARTUPINFO()
info.lpDesktop = name
command = [sys.executable, "-B", str(Path(script).resolve()), *args]
# Redirect only the child's streams. The test cannot use the interactive console.
with tempfile.TemporaryFile() as log, open(os.devnull, "rb") as stdin:
    info.dwFlags = win32con.STARTF_USESTDHANDLES
    info.hStdInput = msvcrt.get_osfhandle(stdin.fileno())
    info.hStdOutput = info.hStdError = msvcrt.get_osfhandle(log.fileno())
    for stream in (log, stdin):
        os.set_inheritable(stream.fileno(), True)
    process, thread, _, _ = win32process.CreateProcess(
        sys.executable,
        subprocess.list2cmdline(command),
        None,
        None,
        True,
        subprocess.CREATE_NO_WINDOW,
        dict(os.environ, STUDIO_ISOLATED_DESKTOP="1"),
        None,
        info,
    )
    win32event.WaitForSingleObject(process, win32event.INFINITE)
    log.seek(0)
    sys.stdout.buffer.write(log.read())
    sys.exit(win32process.GetExitCodeProcess(process))
