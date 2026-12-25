"""Run trusted Studio plans on a private X11 display and review versioned captures."""

import argparse
from html import escape
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess as sp
import sys
import tempfile
import time
import xml.etree.ElementTree as ET

from authoring import BUILD, dump


def name(value):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", value):
        raise ValueError(f"无效标识 {value}")
    return value


def cases(plan, targets):
    seen = set()
    for project, group in plan["projects"].items():
        for window, items in group.items():
            target = name(project) + "/" + name(window)
            if targets and target not in targets:
                continue
            seen.add(target)
            for case in items:
                for param in case.get("parameters", [""]):
                    key = (
                        target + "/" + name(case["id"] + ("-" + param if param else ""))
                    )
                    yield key, case, param
    if not seen or set(targets) - seen:
        raise ValueError("找不到指定项目窗口")


def execute(cmd, env, log, cwd, timeout):
    with log.open("wb") as stream:
        proc = sp.Popen(
            cmd,
            cwd=cwd,
            env=env,
            stdout=stream,
            stderr=sp.STDOUT,
            start_new_session=os.name != "nt",
        )
        try:
            code = proc.wait(timeout=timeout)
        except sp.TimeoutExpired:
            if os.name == "nt":
                sp.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)], check=False)
                proc.wait(timeout=4)
                raise
            os.killpg(proc.pid, signal.SIGTERM)
            try:
                proc.wait(timeout=4)
            except sp.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
                proc.wait()
            raise
    if code:
        raise RuntimeError(f"退出码 {code}\n" + log.read_text(errors="replace")[-1200:])


def run_case(root, key, case, param, out, base):
    folder = out / key
    folder.mkdir(parents=True)
    log = folder / "case.log"
    stage = case["stage"]
    result = dict(
        id=key,
        stage=stage,
        source=case.get("source", ""),
        status="pass",
        message="",
        samples=[],
    )
    start = time.monotonic()
    try:
        with tempfile.TemporaryDirectory(prefix="studio-ci-") as work:
            env = dict(
                os.environ,
                HOME=work,
                TMPDIR=work,
                XDG_RUNTIME_DIR=work,
                XDG_DATA_HOME=work,
                XDG_CONFIG_HOME=work,
                XDG_STATE_HOME=work,
                XDG_CACHE_HOME=work,
                XMODIFIERS="@im=none",
                STUDIO_ARTIFACTS=str(folder),
                STUDIO_BUILD=str(BUILD),
            )
            if os.name != "nt":
                env["LIBSIMPLE_PLATFORM_BACKEND"] = "x11"
            for k in ("WAYLAND_DISPLAY", "WAYLAND_SOCKET", "PYTHONOPTIMIZE"):
                env.pop(k, None)
            if stage not in ("visual", "model", "interaction"):
                raise ValueError("未知测试阶段 " + stage)
            if stage == "visual":
                plan = root / case["plan"]
                snap = folder / "snapshot"
                cmd = [
                    BUILD / "simple-studio",
                    "--snapshot-only",
                    "--preview",
                    plan,
                    "--snapshot",
                    snap,
                ]
                if base:
                    cmd += ["--baseline", base / key / "snapshot"]
            else:
                cmd = [
                    arg.format(python=sys.executable, param=param, build=BUILD)
                    for arg in case["command"]
                ]
            execute(cmd, env, log, root, case.get("timeout", 60))
            if stage == "visual":
                data = json.loads((snap / "report.json").read_text())
                result["source"] = str(Path(case["plan"]).parent / data["page"])
                if len(data["samples"]) != 8:
                    raise ValueError("视觉矩阵不完整")
                for r in data["samples"]:
                    state = r.get("comparison", "capture")
                    if not r["ready"] or (base and state != "same"):
                        result.update(
                            status="fail", message="视觉变化或基线条件不符，请复核截图"
                        )
                    row = dict(
                        preset=r["preset"],
                        state=state,
                        pixels=r.get("changed_pixels"),
                        structure=r.get("structure_changed"),
                        checks=r.get("checks_changed"),
                        image=r["image"],
                        diff=r.get("diff"),
                        ready=r["ready"],
                        locations=[
                            f"{c['file']}:{c['line']}"
                            for c in r["checks"]
                            if c.get("line")
                        ],
                    )
                    if base and state == "changed":
                        previous = folder / "previous" / r["image"]
                        previous.parent.mkdir(exist_ok=True)
                        shutil.copyfile(base / key / "snapshot" / r["image"], previous)
                        row["previous"] = r["image"]
                    result["samples"].append(row)
    except (OSError, ValueError, RuntimeError, KeyError, sp.TimeoutExpired) as error:
        result.update(status="error", message=str(error))
        if isinstance(error, RuntimeError) and stage in ("model", "interaction"):
            result["status"] = "fail"
    result["seconds"] = round(time.monotonic() - start, 3)
    return result


def reports(out, results, base):
    (out / "results.json").write_text(dump(dict(baseline=base, cases=results)))
    suite = ET.Element(
        "testsuite",
        name="Studio",
        tests=str(len(results)),
        failures=str(sum(r["status"] == "fail" for r in results)),
        errors=str(sum(r["status"] == "error" for r in results)),
    )
    html = [
        """<!doctype html><meta charset="utf-8"><title>Studio 回归审核</title>
<style>body{font:16px system-ui;background:#151d2b;color:#e7effb;margin:auto;max-width:1100px;padding:28px}
article{background:#222e42;padding:18px;margin:18px 0;border-radius:10px}figure{display:inline-block;max-width:31%;vertical-align:top;margin:12px 2% 0 0}img{max-width:100%}figcaption{color:#bcd1ee;margin-bottom:6px}
a{color:#9ccbff}.pass{color:#83e3ba}.fail,.error{color:#ffada7}pre{white-space:pre-wrap}summary{cursor:pointer;padding:8px}</style>
<h1>Studio 回归审核</h1>""",
        escape(base or "候选截图，尚未建立基线"),
    ]
    for r in results:
        key = r["id"]
        state = r["status"]
        case = ET.SubElement(
            suite,
            "testcase",
            classname=key.rsplit("/", 1)[0] + "." + r["stage"],
            name=key.split("/")[-1],
            time=str(r["seconds"]),
        )
        msg = r["source"] + "\n" + r["message"]
        if state != "pass":
            ET.SubElement(
                case, "failure" if state == "fail" else "error", type=r["stage"]
            ).text = re.sub(r"[\x00-\x08\x0b-\x1f]", "", msg)
        ET.SubElement(case, "system-out").text = f"{key}/case.log"
        html.append(
            f'<article><b class="{state}">{state.upper()}</b>　{escape(key)}　{escape(r["stage"])}　<a href="{key}/case.log">日志</a><pre>{escape(msg)}</pre>'
        )
        for shot in (out / key).glob("*.png"):
            html.append(f'<img src="{escape(str(shot.relative_to(out)))}">')
        for row in r["samples"]:
            caption = (
                f"{row['preset']}　{row['state']}　{row['pixels'] if row['pixels'] is not None else '—'} px　"
                + ", ".join(row["locations"])
            )
            html.append(
                "<details "
                + ("open" if row["state"] != "same" else "")
                + "><summary>"
                + escape(caption)
                + "</summary>"
            )
            for label, folder, image in [
                ("基线", "previous", row.get("previous")),
                ("本次", "snapshot", row["image"]),
                ("差异", "snapshot", row["diff"]),
            ]:
                if image:
                    src = f"{key}/{folder}/{escape(image)}"
                    html.append(
                        f'<figure><figcaption>{label}</figcaption><a href="{src}"><img alt="{label}" src="{src}"></a></figure>'
                    )
            html.append("</details>")
        html.append("</article>")
    ET.ElementTree(suite).write(
        out / "junit.xml", encoding="utf-8", xml_declaration=True
    )
    (out / "index.html").write_text("\n".join(html))


def approve(out, versions, version):
    rows = json.loads((out / "results.json").read_text())["cases"]
    if any(r["stage"] != "visual" and r["status"] != "pass" for r in rows):
        raise ValueError("语义检查失败，不可批准")
    visuals = [r for r in rows if r["stage"] == "visual"]
    if not visuals or any(
        r["status"] == "error"
        or len(r["samples"]) != 8
        or any(not s["ready"] or s["state"] == "review" for s in r["samples"])
        for r in visuals
    ):
        raise ValueError("缺少可审核的完整截图")
    versions.mkdir(parents=True, exist_ok=True)
    dest = versions / name(version)
    dest.mkdir()
    try:
        for r in visuals:
            key = "/".join(name(i) for i in r["id"].split("/"))
            shutil.copytree(out / key / "snapshot", dest / key / "snapshot")
        shutil.copyfile(out / "results.json", dest / "results.json")
    except Exception:
        shutil.rmtree(dest)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=["run", "approve"])
    parser.add_argument("plan", type=Path, nargs="?")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--versions", type=Path)
    parser.add_argument("--version")
    parser.add_argument("--target", action="append", default=[])
    a = parser.parse_args()
    out = a.out.resolve()
    if bool(a.version) != bool(a.versions):
        parser.error("--versions 和 --version 需要一起指定")
    if a.operation == "approve":
        if not a.version:
            parser.error("请指定新版本")
        approve(out, a.versions, a.version)
        return 0
    if not a.plan:
        parser.error("请指定测试计划")
    base = (a.versions / name(a.version)).resolve() if a.version else None
    if base and not (base / "results.json").is_file():
        raise ValueError("基线版本不存在")
    tasks = list(cases(json.loads(a.plan.read_text()), a.target))
    if not tasks or len({t[0] for t in tasks}) != len(tasks):
        raise ValueError("测试为空或重名")
    out.mkdir(parents=True)
    results = []
    for key, case, param in tasks:
        r = run_case(a.plan.resolve().parent, key, case, param, out, base)
        results.append(r)
        print(r["status"], key, flush=True)
    reports(out, results, a.version)
    return int(any(r["status"] != "pass" for r in results))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(error, file=sys.stderr)
        sys.exit(2)
