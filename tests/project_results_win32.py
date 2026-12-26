"""Compare D5 evidence alongside a real candidate failure on Windows."""

import ctypes
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

import win32con as key
import win32gui

from project_navigation_win32 import View, capture, launch


def exercise(studio, profile, output, root, light):
    theme = "day" if light else "night"
    examples = Path(__file__).resolve().parents[1] / "examples"
    page = root / "quality.gui"
    plan = root / "quality.json"
    script = root / "case.py"
    baseline = root / "baseline"
    config = json.loads(profile.read_bytes())
    original = Path(config["test"]).read_bytes()
    config["test"] = script.as_posix()
    config["visual"] = {"plan": plan.name, "baseline": baseline.name}
    candidate = root / "run.json"
    candidate.write_text(json.dumps(config), encoding="utf8")
    script.write_bytes(original.replace(b'"45"', b'"40"'))
    shutil.copy(examples / plan.name, plan)
    shutil.copy(examples / page.name, page)
    command = [studio, "--preview", plan, "--snapshot", baseline, "--snapshot-only"]
    subprocess.run(command, check=True, timeout=20)
    before = {f.name: f.read_bytes() for f in baseline.iterdir()}
    assert len(before) == 9
    again = subprocess.run(command, capture_output=True, timeout=20)
    assert again.returncode != 0 and "未覆盖".encode() in again.stderr
    page.write_bytes(page.read_bytes().replace(b"#568bca", b"#ab3c55"))
    args = [
        studio,
        "--project",
        examples / "run-project",
        "--entry",
        "Main.gui",
        "--candidate",
        candidate,
        "--verbose",
    ]
    if light:
        args.append("--light")
    log = root / "results.log"
    with launch(log, args) as (process, wait):
        wait("panels=")
        view = View(process, "Simple Studio - Project")

        def shot(name):
            time.sleep(0.35)
            capture(view).save(output / f"s10-{theme}-{name}.png")

        time.sleep(0.25)
        view.click(205, 72)
        time.sleep(0.14)
        view.press(key.VK_END)
        view.press(key.VK_UP)
        view.press(key.VK_RETURN)
        wait("一致 0    差异 8    待复核 0")
        wait("差异图")
        work = (
            Path(config["build"])
            / re.search(r"studio-visual-[a-f0-9-]+", log.read_text(encoding="utf8"))[0]
        )
        data = json.loads((work / "report.json").read_bytes())
        assert all(
            row["changed_pixels"] > 0
            and (work / row["diff"]).is_file()
            and not row["structure_changed"]
            for row in data["samples"]
        )
        shot("diff")
        view.click(748, 566)
        wait("2/8")
        view.click(686, 566)
        wait("1/8")
        view.press(key.VK_F2)
        wait("第 5 步失败    Gain  assert_range    预期 40    实际 45")
        wait("Mixer.gui:5:9")
        shot("failure")
        view.command("stop_run")
        wait("候选已停止")
        last = log.read_text(encoding="utf8").splitlines()[-1]
        assert all(
            text in last
            for text in ("第 5 步失败", "case.py", "应用 ", "SDK ", "资源 ", "差异图")
        )
        script.write_bytes(original)
        view.click(437, 566)
        wait("回归通过    5 步", "已读取 1 个窗口")
        time.sleep(0.3)
        view.command("stop_run")
        wait("候选已停止")
        shutil.copy(examples / page.name, page)
        view.click(573, 566)
        wait("一致 8    差异 0    待复核 0")
        wait("当前帧")
        shot("fixed")
        spec = json.loads(plan.read_bytes())
        spec["font_size"] += 1
        plan.write_text(json.dumps(spec), encoding="utf8")
        view.click(573, 566)
        wait("一致 0    差异 0    待复核 8")
        wait("条件不一致")
        win32gui.SetWindowPos(
            view.window,
            0,
            0,
            0,
            round(920 * view.scale),
            round(560 * view.scale),
            key.SWP_NOMOVE | key.SWP_NOZORDER | key.SWP_NOACTIVATE,
        )
        shot("compact")
        view.close()
        assert process.wait(timeout=6) == 0
    assert before == {f.name: f.read_bytes() for f in baseline.iterdir()}


if __name__ == "__main__":
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))
    studio, profile, output = (Path(x).resolve() for x in sys.argv[1:])
    output.mkdir(parents=True, exist_ok=True)
    for light in (False, True):
        with tempfile.TemporaryDirectory(dir=output, prefix="视觉 用例 ") as folder:
            exercise(studio, profile, output, Path(folder), light)
    print(
        "Semantic retry, pixel differences, baseline protection and incomparable samples passed"
    )
