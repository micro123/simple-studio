import time
import win32con
import win32gui
import win32process


def open_picker(main, process, wait, x):
    main.click(x, 467)
    dialogs = []
    edits = []

    def opened(_):
        hwnd = 0
        while hwnd := win32gui.FindWindowEx(0, hwnd, "#32770", None):
            if (
                not win32gui.IsWindowVisible(hwnd)
                or win32process.GetWindowThreadProcessId(hwnd)[1] != process.pid
            ):
                continue

            def edit(child, _):
                if (
                    win32gui.IsWindowVisible(child)
                    and win32gui.GetClassName(child) == "Edit"
                ):
                    edits.append(child)

            win32gui.EnumChildWindows(hwnd, edit, None)
            if edits:
                dialogs.append(hwnd)
                return True
        return False

    wait(opened)
    dialog = dialogs[0]
    time.sleep(0.35)
    return dialog, edits[0]


def choose_file(main, process, wait, x, path=None):
    dialog, edit = open_picker(main, process, wait, x)
    if path:
        win32gui.SendMessage(edit, win32con.WM_SETTEXT, 0, str(path))
    win32gui.PostMessage(
        dialog,
        win32con.WM_COMMAND,
        win32con.IDOK if path else win32con.IDCANCEL,
        0,
    )
    wait(lambda _: not win32gui.IsWindow(dialog))
    time.sleep(0.35)
