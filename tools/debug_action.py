"""Step through a trusted synchronous model action in a separate process."""

import bdb
import inspect
import json
import os
import importlib.util
import sys
import traceback
import re
from pathlib import Path
from types import SimpleNamespace

from authoring import INSTALLED, ROOT, local


def pause(reason, stack, values, watches):
    file, line, function = stack[0]
    row = dict(
        reason=reason,
        file=file,
        line=line,
        function=function,
        values=values,
        stack=stack,
        watches={key: values.get(key, "未定义") for key in watches},
        paused=True,
    )
    print("STUDIO_DEBUG " + json.dumps(row, ensure_ascii=False), flush=True)
    return sys.stdin.readline().strip()


class ActionDebugger(bdb.Bdb):
    def __init__(self, root, file, lines, watches):
        super().__init__()
        self.root = root
        self.file = self.canonic(str(file))
        self.watches = watches
        self.first = True
        self.lines = lines
        self.last_exception = None
        for line in lines:
            error = self.set_break(self.file, line)
            if error:
                raise ValueError(error)

    def stop_at(self, frame, reason):
        stack = []
        cursor = frame
        while cursor:
            path = Path(cursor.f_code.co_filename)
            if path.is_relative_to(self.root):
                stack.append(
                    [
                        path.relative_to(self.root).as_posix(),
                        cursor.f_lineno,
                        cursor.f_code.co_name,
                    ]
                )
            cursor = cursor.f_back
        values = dict(frame.f_locals)
        model = values.pop("self", None)
        if model is not None:
            for name in sorted(
                vars(model).keys() | getattr(model, "_fields", {}).keys()
            ):
                if not name.startswith("_"):
                    values["self." + name] = getattr(model, name)
        display = {
            k: repr(v)[:160]
            for k, v in values.items()
            if type(v) in (int, float, bool, str, type(None))
        }
        command = pause(reason, stack, display, self.watches)
        if command == "step":
            self.set_step()
        elif command == "next":
            self.set_next(frame)
        elif command == "continue":
            self.set_continue()
        else:
            self.set_quit()

    def user_line(self, frame):
        if not Path(frame.f_code.co_filename).is_relative_to(self.root):
            return
        if self.first:
            self.first = False
            if self.lines and (
                self.canonic(frame.f_code.co_filename) != self.file
                or frame.f_lineno not in self.lines
            ):
                self.set_continue()
                return
        self.stop_at(frame, "暂停")

    def user_exception(self, frame, exc_info):
        exc = exc_info[1]
        if (
            isinstance(exc, (StopIteration, GeneratorExit))
            or exc is self.last_exception
        ):
            return
        if Path(frame.f_code.co_filename).is_relative_to(self.root):
            self.last_exception = exc
            self.stop_at(frame, f"{type(exc).__name__}    {exc}")


def main():
    root = Path(sys.argv[1]).resolve()
    method = sys.argv[2]
    lines = {int(s) for s in sys.argv[3].split(",")} - {0}
    watches = sys.argv[5].split(",") if len(sys.argv) > 5 and sys.argv[5] else []
    if any(not re.fullmatch(r"(?:self\.)?[A-Za-z_]\w*", key) for key in watches):
        raise ValueError("监视支持变量名或 self.字段")
    args = json.loads(sys.argv[4])
    entry = json.loads((root / "app.json").read_bytes())["script"]["entry"]
    file = local(root, entry)
    if file.suffix == ".lua":
        from debug_lua import run

        return run(root, entry, method, lines, args, watches, pause)
    if file.suffix != ".py":
        raise ValueError("动作调试需要 Python 模型")
    if not INSTALLED:
        lib = Path(os.environ.get("STUDIO_LIBSIMPLE", ROOT.parent / "libsimple"))
        sys.path.insert(0, str(lib / "extras/script_python"))
    from simple import Model

    spec = importlib.util.spec_from_file_location(
        "_studio_debug", file, submodule_search_locations=[str(file.parent)]
    )
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    namespace = vars(module)
    (cls,) = [
        c
        for c in namespace.values()
        if isinstance(c, type) and issubclass(c, Model) and c is not Model
    ]
    if not getattr(getattr(cls, method, None), "__simple_action__", False):
        raise ValueError("请选择 @action 方法")
    if inspect.iscoroutinefunction(getattr(cls, method)):
        raise ValueError("请选择同步动作，异步动作请通过应用宿主运行")
    target = cls(
        SimpleNamespace(properties=SimpleNamespace(set=lambda *args: None)), None
    )
    debug = ActionDebugger(root, file, lines, watches)
    try:
        debug.runcall(getattr(target, method), *args)
    except Exception as exc:
        frames = [
            f
            for f, _ in traceback.walk_tb(exc.__traceback__)
            if debug.canonic(f.f_code.co_filename) == debug.file
        ]
        if not frames:
            raise
        if exc is not debug.last_exception:
            debug.stop_at(frames[-1], f"{type(exc).__name__}    {exc}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
