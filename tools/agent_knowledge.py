"""Build the read-only, relocatable Studio SDK reference and search its public entries."""

import argparse
import json
import re
import sqlite3
import subprocess
from pathlib import Path


def words(text):
    for match in re.finditer(r"[A-Za-z0-9_]+|[\u3400-\u9fff]+", text):
        word = match[0]
        if word.isascii():
            yield word.lower()
        else:
            yield from (word[i : i + 2] for i in range(len(word) - 1))


def annotate(catalog, base):
    # Signatures come from annotated public Signal declarations. Only enrich
    # events also present in the actual registered SDK.
    for file in sorted(base.glob("*.hpp")):
        text = file.read_text(encoding="utf-8-sig")
        classes = list(
            re.finditer(
                r"((?:[ \t]*///[^\n]*\n)*)[ \t]*CLASS\(\s*LIBSIMPLE_NATIVE_GUI_API\s+(\w+),",
                text,
            )
        )
        for index, m in enumerate(classes):
            name = m[2]
            if name not in catalog:
                continue
            body = text[
                m.end() : classes[index + 1].start()
                if index + 1 < len(classes)
                else len(text)
            ]
            item = catalog[name]
            item["description"] = re.sub(r"\s*///\s*(?:@\w+)?", " ", m[1]).strip()
            for e in re.finditer(
                r'NATIVE_GUI_EVENT\("(\w+)"\)\s+Signal<([^\n;]*)>\s+\w+;[ \t]*(?:///<([^\n]*))?',
                body,
            ):
                if e[1] in item["events"]:
                    item["events"][e[1]] = {
                        "arguments": e[2],
                        "description": (e[3] or "").strip(),
                    }
            for prop in re.finditer(
                r"((?:[ \t]*///[^\n]*\n)+)\s*NATIVE_GUI_PROPERTY\s+static const [^;]+?\s+(\w+)Property;",
                body,
            ):
                if prop[2] in item["properties"]:
                    item["properties"][prop[2]]["description"] = re.sub(
                        r"\s*///\s*(?:@\w+)?", " ", prop[1]
                    ).strip()


def build(author, studio, sdk, destination, versions):
    raw = json.loads(subprocess.check_output([author], input=b'{"catalog":true}'))
    catalog = {}
    for full, item in raw.items():
        item["events"] = dict.fromkeys(item["events"])
        item["type"] = full
        catalog[full.split(".")[-1]] = item
    annotate(catalog, sdk / "include/libsimple/native_gui")
    temp = destination.with_suffix(".tmp")
    temp.unlink(missing_ok=True)
    db = sqlite3.connect(temp)
    db.executescript("""
        CREATE TABLE catalog(name TEXT PRIMARY KEY COLLATE NOCASE,data TEXT);
        CREATE TABLE versions(studio TEXT,sdk TEXT);
        CREATE VIRTUAL TABLE docs USING fts5(title,terms,kind UNINDEXED,location UNINDEXED,body UNINDEXED);
    """)
    db.execute("INSERT INTO versions VALUES(?,?)", versions)

    def add(kind, title, loc, body):
        db.execute(
            "INSERT INTO docs VALUES(?,?,?,?,?)",
            (title, " ".join(words(title + " " + body)), kind, loc, body),
        )

    for name, item in catalog.items():
        db.execute(
            "INSERT INTO catalog VALUES(?,?)",
            (name, json.dumps(item, ensure_ascii=False)),
        )
        add(
            "api",
            name,
            "SDK/" + name,
            item.get("description", "")
            + " 属性 "
            + " ".join(item["properties"])
            + " 事件 "
            + " ".join(item["events"]),
        )
    guides = sdk / "docs/guides"
    for file in sorted(guides.glob("native-gui*.md")) + [
        guides / "script-runtime.md",
        studio / "README.md",
        studio / "docs/assistant.md",
    ]:
        if not file.is_file():
            continue
        lines = file.read_text(encoding="utf-8-sig").splitlines()
        title = file.stem
        begin = 0
        size = 0
        for i, line in enumerate(lines):
            if line.startswith("#") or size > 1600:
                if i > begin:
                    add(
                        "guide",
                        title,
                        f"{file.name}:{begin + 1}",
                        "\n".join(lines[begin:i]),
                    )
                if line.startswith("#"):
                    title = line.lstrip("# ").strip()
                begin = i
                size = 0
            size += len(line)
        add("guide", title, f"{file.name}:{begin + 1}", "\n".join(lines[begin:]))
    for folder, base in (
        ("examples", studio / "examples"),
        ("templates", studio / "templates"),
        ("SDK", sdk / "examples/native_gui"),
    ):
        for file in sorted(base.rglob("*")):
            if file.suffix not in (".gui", ".lua", ".py", ".cpp") or not file.is_file():
                continue
            path = file.relative_to(base)
            if any(part.startswith((".", "build")) for part in path.parts):
                continue
            lines = file.read_text(encoding="utf-8-sig").splitlines()
            for first in range(0, len(lines), 28):
                add(
                    "example",
                    file.name,
                    f"{folder}/{path.as_posix()}:{first + 1}",
                    "\n".join(lines[first : first + 32]),
                )
    count = db.execute("SELECT COUNT(*) FROM docs").fetchone()[0]
    db.commit()
    db.close()
    temp.replace(destination)
    print(f"Studio knowledge: {len(catalog)} controls, {count} sections")


def lookup(db, op, args):
    if op == "gui_list_controls":
        return {
            "versions": db.execute("SELECT * FROM versions").fetchone(),
            "controls": [
                r[0]
                for r in db.execute("SELECT name FROM catalog ORDER BY name")
                if args["query"].lower() in r[0].lower()
            ],
        }
    if op == "gui_describe_control":
        row = db.execute(
            "SELECT data FROM catalog WHERE name=?", (args["control"].split(".")[-1],)
        ).fetchone()
        if not row:
            return {"error": "没有此 SDK 控件，请核对名称或查询工程组件"}
        item = json.loads(row[0])
        prop = args["member"]
        if prop:
            if prop in item["properties"]:
                return {"property": prop, **item["properties"][prop]}
            if prop in item["events"]:
                return {"event": prop, "signature": item["events"][prop]}
            return {"error": "该控件没有此属性或事件"}
        item["properties"] = list(item["properties"])
        return item
    if op == "docs_read":
        row = db.execute(
            "SELECT location,body FROM docs WHERE rowid=?", (args["id"],)
        ).fetchone()
        return dict(zip(("location", "body"), row)) if row else {"error": "没有此条目"}
    terms = list(dict.fromkeys(words(args["query"])))[:12]
    if not terms:
        return []
    query = " OR ".join('"' + term + '"' for term in terms)
    hits = db.execute(
        """SELECT rowid,kind,location,title,body FROM docs WHERE docs MATCH ?
                    AND (kind=? OR ?='all') ORDER BY bm25(docs,5,1) LIMIT 6""",
        (query, args["kind"], args["kind"]),
    )
    results = []
    for id_, kind, loc, title, body in hits:
        start = max(0, body.lower().find(terms[0]) - 110)
        results.append(
            {
                "id": id_,
                "kind": kind,
                "location": loc,
                "title": title,
                "excerpt": body[start : start + 480],
            }
        )
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("author", "studio", "sdk", "destination"):
        parser.add_argument(name, type=Path)
    parser.add_argument("versions", nargs=2)
    build(**vars(parser.parse_args()))
