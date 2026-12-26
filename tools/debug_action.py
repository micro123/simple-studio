"""Step through an explicitly invoked Python model action in a separate process."""

import bdb
import inspect
import json
import os
import importlib.util
import sys
import traceback
from pathlib import Path
from types import SimpleNamespace

from authoring import INSTALLED, ROOT, local


class ActionDebugger(bdb.Bdb):
    def __init__(self, file, line):
        super().__init__()
        self.file = self.canonic(str(file))
        self.first = True
        self.line = line

    def user_line(self, frame):
        if self.canonic(frame.f_code.co_filename) != self.file:
            return
        if self.first:
            self.first = False
            if self.line:
                error = self.set_break(self.file, self.line)
                if error:
                    raise ValueError(error)
                if frame.f_lineno != self.line:
                    self.set_continue()
                    return
        send(frame, "暂停")
        command = sys.stdin.readline().strip()
        if command == "step":
            self.set_step()
        elif command == "continue":
            self.set_continue()
        else:
            self.set_quit()


def send(frame, reason):
    values = dict(frame.f_locals)
    model = values.pop("self", None)
    if model is not None:
        for key in getattr(model, "_fields", {}):
            values["self." + key] = getattr(model, key)
    row = dict(
        reason=reason,
        line=frame.f_lineno,
        function=frame.f_code.co_name,
        values={
            k: repr(v)[:160]
            for k, v in values.items()
            if type(v) in (int, float, bool, str, type(None))
        },
    )
    print("STUDIO_DEBUG " + json.dumps(row), flush=True)


def main():
    root = Path(sys.argv[1]).resolve()
    method = sys.argv[2]
    line = int(sys.argv[3])
    entry = json.loads((root / "app.json").read_bytes())["script"]["entry"]
    file = local(root, entry)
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
    debug = ActionDebugger(file, line)
    try:
        debug.runcall(getattr(target, method), *json.loads(sys.argv[4]))
    except Exception as exc:
        frames = [
            f
            for f, _ in traceback.walk_tb(exc.__traceback__)
            if debug.canonic(f.f_code.co_filename) == debug.file
        ]
        if not frames:
            raise
        send(frames[-1], f"{type(exc).__name__}    {exc}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
