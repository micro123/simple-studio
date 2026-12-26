"""Check the property table in a real window, including empty values and enum rows."""

import ctypes
import sys
import tempfile
import time
from pathlib import Path

import win32con as key
from project_navigation_win32 import View, capture, launch
from project_properties_win32 import check_row_alignment
from project_selection_win32 import type_text


def exercise(exe, root, light, field):
    doc = root / "Main.gui"
    original = (
        Path(__file__).resolve().parents[1] / "examples/selection/Main.gui"
    ).read_bytes()
    # An unset height uses the same Auto placeholder as the two maximums.
    original = original.replace(b"Height: 40;", b"")
    doc.write_bytes(original)
    theme = "light" if light else "dark"
    args = [exe, "--project", root, "--entry", "Main.gui", "--verbose"]
    if light:
        args.append("--light")
    with launch(root / "table.log", args) as (process, wait):
        wait("file=Main.gui")
        v = View(process, "Simple Studio - Project")

        def shot(name):
            time.sleep(0.35)
            capture(v).save(exe.parent / f"table-{theme}-{name}.png")

        time.sleep(0.35)
        v.click(27, 330)
        wait("design=1")
        time.sleep(0.3)
        v.click(110, 178)
        wait("design=2")
        time.sleep(0.3)
        v.click(958, 458)
        type_text(v, field)
        time.sleep(0.45)
        if field == "Visibility":
            v.click(1054, 568)
            shot("enum")
            wait("panel=Visibility   ·")
            for label, y in [("Visible", 598), ("Hidden", 626), ("Collapsed", 654)]:
                check_row_alignment(v, [(label, 930, 1028, y)])
            v.press(key.VK_ESCAPE)
            time.sleep(0.3)
            v.click(1054, 568)
            time.sleep(0.35)
            v.click(992, 626)
            expected = b'Visibility: "Hidden";'
        else:
            cells = [(field, 770, 870, 516), ("Auto", 901, 959, 516)]
            if field == "Max":
                cells.extend([("MaxWidth", 770, 870, 542), ("Auto", 901, 959, 542)])
            check_row_alignment(v, cells)
            shot(field)
            v.click(940, 516)
            type_text(v, "75")
            shot(field + "-edit")
            check_row_alignment(v, cells)
            v.press(key.VK_ESCAPE)
            time.sleep(0.3)
            type_text(v, "85")
            time.sleep(0.35)
            if field == "Max":
                v.click(830, 542)
                expected = b"MaxHeight: 85;"
            else:
                v.press(key.VK_RETURN)
                expected = b"Height: 85;"
        wait("dirty=1")
        shot(field + "-committed")
        if field == "Visibility":
            check_row_alignment(
                v, [("Visibility", 770, 850, 584), ("Hidden", 884, 959, 584)]
            )
        v.command("save")
        wait("已保存")
        assert doc.read_bytes().count(expected) == 1, doc.read_bytes()
        v.command("undo")
        time.sleep(0.4)
        v.command("save")
        wait("已保存")
        assert doc.read_bytes() == original
        v.close()
        assert process.wait(6) == 0


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=exe.parent) as temp:
        for light in (False, True):
            for field in ("Height", "Max", "Visibility"):
                exercise(exe, Path(temp), light, field)
    print(
        "Property placeholders, Enter, Escape, blur, compact choice rows and undo passed"
    )
