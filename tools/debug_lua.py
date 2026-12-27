"""Bridge the Local Lua Debugger command stream to Studio action events."""

import json
import os
from pathlib import Path
import subprocess
import sys

from authoring import ROOT, INSTALLED


def worker():
    if os.environ.get("STUDIO_LUPA"):
        sys.path.insert(0, os.environ["STUDIO_LUPA"])
    from lupa.lua54 import LuaRuntime

    lua = LuaRuntime(unpack_returned_tuples=True)
    model = (
        ROOT / "tools/simple.lua"
        if INSTALLED
        else Path(os.environ.get("STUDIO_LIBSIMPLE", ROOT.parent / "libsimple"))
        / "extras/script_lua/simple.lua"
    )
    entry, method, arguments = sys.argv[1:]
    lua.execute(
        """
        local debugger, bootstrap, entry, method, args = ...
        local dbg = dofile(debugger)
        simple = assert(loadfile(bootstrap))(entry, function(n) return math.type(n) == "integer" end)
        local model = dofile(entry)
        local target = model.create({properties = {set = function() return true end}})
        local declared = false
        for _, action in ipairs(model.descriptor.methods) do
            if action.name == method then declared = true end
        end
        assert(declared, "unknown model action")
        if target.on_start then target:on_start() end
        dbg.call(target[method], true, target, table.unpack(args))
    """,
        os.environ["STUDIO_LLDEBUGGER"],
        str(model),
        entry,
        method,
        lua.table_from(json.loads(arguments), recursive=True),
    )


def run(root, entry, method, lines, args, watches, pause):
    if not Path(os.getenv("STUDIO_LLDEBUGGER", "")).is_file():
        raise ValueError("请配置 STUDIO_LLDEBUGGER 和 Lua 5.4 的 Lupa 环境")
    with subprocess.Popen(
        [sys.executable, "-B", __file__, entry, method, json.dumps(args)],
        cwd=root,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
    ) as child:
        if os.name == "nt":
            from release_panel import process_job

            job = process_job(f"studio-lua-{child.pid}", child)

        def request(command=None):
            if command:
                child.stdin.write((command + "\n").encode())
                child.stdin.flush()
            pending = bytearray()
            while chunk := child.stdout.read1(8192):
                pending.extend(chunk)
                if pending.endswith(b"|lldbg@"):
                    return json.loads(pending.rsplit(b"@lldbg|", 1)[1][:-7])
            return None

        try:
            event = request()
            first = True
            while event:
                if event["type"] != "debugBreak":
                    raise ValueError(event.get("error", "调试器未暂停"))
                frames = request("stack")["frames"]
                stack = []
                for number, frame in enumerate(frames, 1):
                    path = (root / frame["source"]).resolve()
                    if (
                        frame["line"] > 0
                        and path.is_relative_to(root)
                        and path.is_file()
                    ):
                        if not stack:
                            project_frame = number
                        name = frame.get("func", "")
                        stack.append(
                            [
                                path.relative_to(root).as_posix(),
                                frame["line"],
                                method if name.startswith("function:") else name,
                            ]
                        )
                failed = event["breakType"] == "error"
                if first:
                    for line in lines:
                        result = request(f"break set {entry}:{line}")
                        if result["type"] == "error":
                            raise ValueError(result["error"])
                    first = False
                    if lines and not failed and (not stack or stack[0][1] not in lines):
                        event = request("continue")
                        continue
                if not stack:
                    event = request("stepout")
                    continue
                if project_frame > 1:
                    if not failed:
                        event = request("stepout")
                        continue
                    request(f"frame {project_frame}")
                values = {
                    v["name"]: v["value"][:160]
                    for v in request("locals")["variables"]
                    if v["type"] not in ("table", "function")
                }
                for key in watches:
                    if key.startswith("self."):
                        results = request("eval " + key).get("results")
                        if results:
                            values[key] = results[0]["value"][:160]
                command = pause(
                    "LuaError    " + event["message"] if failed else "暂停",
                    stack,
                    values,
                    watches,
                )
                if not command:
                    return 1
                event = request(
                    {"next": "step", "step": "stepin", "continue": "continue"}[command]
                )
            return child.wait()
        finally:
            if child.poll() is None:
                child.kill()
            if os.name == "nt":
                job.Close()


if __name__ == "__main__":
    worker()
