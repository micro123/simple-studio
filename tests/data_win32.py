import ctypes, shutil, sys, tempfile, time
from pathlib import Path
import win32con as key
import win32gui
from project_navigation_win32 import View, capture, launch

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
    root = shutil.copytree(
        Path(__file__).resolve().parents[1] / "examples/ledger", Path(tmp) / "ledger"
    )
    original = {f: f.read_bytes() for f in root.iterdir() if f.is_file()}
    with launch(
        exe.parent / "data.log",
        [exe, "--project", root, "--entry", "Main.gui", "--verbose"],
    ) as (p, wait):
        wait("file=Main.gui")
        v = View(p, "Simple Studio - Project")
        for i, label in enumerate(
            ["空列表", "超长文本", "滚动列表", "加载中", "读取失败", "恢复项目样本"]
        ):
            time.sleep(0.45)
            v.click(26, 601)
            wait("设计数据")
            if not i:
                time.sleep(0.45)
                capture(v).save(exe.parent / "data.png")
            for c in label:
                win32gui.PostMessage(v.window, key.WM_CHAR, ord(c), 1)
            time.sleep(0.3)
            v.press(key.VK_RETURN)
            wait(label)
            time.sleep(0.55)
            capture(v).save(exe.parent / f"data-{i}.png")
        v.close()
        assert p.wait(6) == 0
        assert all(f.read_bytes() == data for f, data in original.items())
