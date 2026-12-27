"""One isolated LSP query for the Studio source editor. No project imports."""

import json
import os
import subprocess
import sys
import threading
from pathlib import Path
from urllib.parse import urlsplit
from urllib.request import url2pathname


def query(server, root, file, language, source, caret, method):
    def send(**body):
        data = json.dumps(dict(jsonrpc="2.0", **body), ensure_ascii=False).encode()
        server.stdin.write(f"Content-Length: {len(data)}\r\n\r\n".encode() + data)
        server.stdin.flush()

    def request(number=None, method=None, **params):
        if number is not None:
            send(id=number, method=method, params=params)
        while True:
            size = 0
            while (line := server.stdout.readline()) not in (b"\r\n", b"\n"):
                if not line:
                    raise ValueError("Language server closed the pipe")
                name, value = line.split(b":", 1)
                if name.lower() == b"content-length":
                    size = int(value)
            msg = json.loads(server.stdout.read(size))
            if (
                number is None
                and msg.get("method") == "textDocument/publishDiagnostics"
            ):
                data = msg["params"]
                if urlsplit(data["uri"]).path.lower().replace("%3a", ":") == urlsplit(
                    file.as_uri()
                ).path.lower().replace("%3a", ":"):
                    return dict(
                        issues=[
                            dict(
                                line=item["range"]["start"]["line"] + 1,
                                message=item["message"],
                            )
                            for item in data["diagnostics"]
                        ]
                    )
            if "id" not in msg:
                continue
            if "method" in msg:
                send(
                    id=msg["id"], error=dict(code=-32601, message="Unsupported request")
                )
                continue
            if msg["id"] == number:
                if "error" in msg:
                    raise ValueError(msg["error"]["message"])
                return msg["result"]

    request(
        1, "initialize", processId=os.getpid(), rootUri=root.as_uri(), capabilities={}
    )
    send(method="initialized", params={})
    doc = dict(uri=file.as_uri())
    send(
        method="textDocument/didOpen",
        params=dict(
            textDocument=dict(
                **doc, languageId=language, version=1, text=source.decode()
            )
        ),
    )
    before = source[:caret].decode()
    tail = before.rsplit("\n", 1)[-1]
    position = dict(
        line=before.count("\n"), character=len(tail.encode("utf-16-le")) // 2
    )
    if method == "diagnostics":
        return request()
    jump = method == "definition"
    if language in ("cpp", "lua") and not jump:
        # Wait for headers and imported Lua modules to be indexed.
        request(2, "textDocument/documentSymbol", textDocument=doc)
    result = request(3, "textDocument/" + method, textDocument=doc, position=position)
    if not result:
        return dict(error="No " + method)
    if not jump:
        items = result if isinstance(result, list) else result["items"]
        names = {}
        for item in items:
            name = item.get("filterText", item["label"]).strip()
            if name.isidentifier():
                names[name] = None
        return dict(names=list(names)[:256])

    target = result[0] if isinstance(result, list) else result
    uri = urlsplit(target["uri"])
    if uri.scheme != "file" or uri.netloc:
        raise ValueError("Expected a local definition")
    raw = uri.path
    if os.name == "nt" and raw[2:5].lower() == "%3a":
        raw = raw[:2] + ":" + raw[5:]
    path = Path(url2pathname(raw)).resolve()
    if not path.is_relative_to(root):
        raise ValueError("Definition outside the project")
    text = source.decode() if file == path else path.read_text(encoding="utf-8-sig")
    start = target["range"]["start"]
    lines = text.split("\n")
    row = start["line"]
    column = (
        lines[row].encode("utf-16-le")[: start["character"] * 2].decode("utf-16-le")
    )
    offset = sum(len(line.encode()) + 1 for line in lines[:row]) + len(column.encode())
    return dict(path=str(path), offset=offset, same=file == path, line=row + 1)


def run():
    file = Path(sys.argv[1]).resolve()
    root = Path(os.environ["STUDIO_ROOT"]).resolve()
    if not file.is_relative_to(root):
        raise ValueError("Source outside the project")
    language, variable, *args = {
        ".py": ("python", "STUDIO_PYRIGHT", "--stdio"),
        ".lua": ("lua", "STUDIO_LUA_LS"),
    }.get(
        file.suffix,
        ("cpp", "STUDIO_CLANGD", "--background-index=false", "--enable-config=false"),
    )
    source = sys.stdin.buffer.read()
    method = sys.argv[3]
    if method == "format":
        variable, *args = {
            "python": ("STUDIO_RUFF", "format", "-"),
            "lua": ("STUDIO_STYLUA", "-"),
            "cpp": ("STUDIO_CLANG_FORMAT", "--assume-filename=" + str(file)),
        }[language]
    program = Path(os.environ[variable])
    if not program.is_absolute() or not program.is_file():
        raise ValueError("Check " + variable)
    if method == "format":
        result = subprocess.run(
            [program, *args], input=source, capture_output=True, cwd=root, timeout=7
        )
        if result.returncode:
            raise ValueError(result.stderr.decode(errors="replace")[:600])
        return dict(text=result.stdout.decode().replace("\r\n", "\n"))
    with subprocess.Popen(
        [program, *args],
        cwd=root,
        env={
            k: v for k, v in os.environ.items() if k not in ("PYTHONHOME", "PYTHONPATH")
        },
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
    ) as server:
        timer = threading.Timer(8, server.kill)
        timer.start()
        try:
            return query(
                server,
                root,
                file,
                language,
                source,
                int(sys.argv[2]),
                method,
            )
        finally:
            timer.cancel()
            server.kill()


if __name__ == "__main__":
    try:
        print(json.dumps(run()))
    except (
        OSError,
        ValueError,
        KeyError,
        IndexError,
        subprocess.TimeoutExpired,
    ) as error:
        print(json.dumps(dict(error=str(error))))
