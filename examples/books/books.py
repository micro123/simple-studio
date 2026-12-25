"""A multi-window ledger with explicit draft, commit and import boundaries."""

import csv
import os
import sqlite3
from pathlib import Path

LIBSIMPLE_ABI = 1
fields = dict(
    preferences="",
    window="",
    fileDialog="",
    draft="",
    message="",
    summary="",
    bars="",
    card="#ffffff",
    paper="#f4f7fb",
    ink="#18304a",
    prompt="",
    revision="0",
)
descriptor = {
    "module_id": "studio.books",
    "properties": [dict(name=k, kind="string", default=v) for k, v in fields.items()]
    + [dict(name="rows", kind="array", element="any", default=[])],
    "methods": [
        dict(
            name=k,
            callback=k,
            result="void",
            parameters=(
                [dict(name="value", kind="string")]
                if k in ("edit", "remove", "save", "file_selected")
                else []
            ),
        )
        for k in (
            "add",
            "edit",
            "save",
            "dismiss",
            "remove",
            "confirm",
            "theme",
            "load_csv",
            "export_csv",
            "file_selected",
        )
    ],
}


def validated(category, amount):
    category = category.strip()
    if not category or len(category) > 48 or any(c in category for c in "\n\r\t,"):
        raise ValueError("请输入有效分类")
    if not amount.strip().removeprefix("-").isdecimal() or len(amount.strip()) > 9:
        raise ValueError("金额需要整数，最多 9 个字符")
    return category, int(amount)


class Books:
    def __init__(self, host, args):
        self.set = host.properties.set
        self.preferences = args
        self.mode = ""
        self.key = None
        self.pending = ""
        self.version = 0

    def on_start(self):
        folder = (
            Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local/share"))
            / "studio.books"
        )
        folder.mkdir(parents=True, exist_ok=True)
        self.db = sqlite3.connect(
            folder / "books.sqlite", timeout=1, check_same_thread=False
        )
        with self.db:
            self.db.execute(
                "create table if not exists records(id integer primary key,category text not null,amount integer not null)"
            )
            self.db.execute(
                "create table if not exists preferences(key text primary key,value text not null)"
            )
            if not self.db.execute(
                "select 1 from preferences where key='theme'"
            ).fetchone():
                self.db.execute("insert into preferences values('theme','light')")
                self.db.executemany(
                    "insert into records(category,amount) values(?,?)",
                    [("工资", 3200), ("日用品", -78)],
                )
        self.dark = (
            self.db.execute(
                "select value from preferences where key='theme'"
            ).fetchone()[0]
            == "dark"
        )
        if self.preferences in ("dark", "light"):
            self.dark = self.preferences == "dark"
        self.palette()
        self.publish("选择记录进行编辑")

    def palette(self):
        self.set("preferences", "dark" if self.dark else "light")
        self.set("card", "#223752" if self.dark else "#ffffff")
        self.set("paper", "#152336" if self.dark else "#f4f7fb")
        self.set("ink", "#f1f6ff" if self.dark else "#18304a")

    def theme(self):
        with self.db:
            self.db.execute(
                "update preferences set value=? where key='theme'",
                ("light" if self.dark else "dark",),
            )
        self.dark = not self.dark
        self.palette()

    def publish(self, message):
        rows = list(
            self.db.execute("select id,category,amount from records order by id desc")
        )
        self.set(
            "rows", [dict(key=str(i), title=f"{c}     {a:+,}") for i, c, a in rows]
        )
        income = sum(max(a, 0) for _, _, a in rows)
        expense = sum(max(-a, 0) for _, _, a in rows)
        width = round(20 * income / max(1, income + expense))
        self.set(
            "summary",
            f"收入   {income:,}       支出   {expense:,}       结余   {income - expense:,}",
        )
        self.set(
            "bars",
            "收入  " + "█" * width + "   支出  " + "█" * (20 - width if expense else 0),
        )
        self.version += 1
        self.set("revision", str(self.version))
        self.set("message", message)

    def navigate(self, mode, key=None):
        if self.mode:
            return
        self.key = key
        self.mode = mode
        self.set("message", "")
        self.set("window", mode)

    def add(self):
        if self.mode:
            return
        self.set("draft", "新分类, -1")
        self.navigate("edit")

    def edit(self, key):
        if self.mode:
            return
        category, amount = self.db.execute(
            "select category,amount from records where id=?", (key,)
        ).fetchone()
        self.set("draft", f"{category}, {amount}")
        self.navigate("edit", key)

    def dismiss(self):
        self.key = None
        self.mode = ""
        self.set("draft", "")
        self.set("window", "")
        self.set("message", "")

    def save(self, text):
        if self.mode != "edit":
            return
        try:
            category, _, amount = text.replace("，", ",").partition(",")
            values = validated(category, amount)
            with self.db:
                if self.key is None:
                    self.db.execute(
                        "insert into records(category,amount) values(?,?)", values
                    )
                else:
                    self.db.execute(
                        "update records set category=?,amount=? where id=?",
                        (*values, self.key),
                    )
        except (ValueError, sqlite3.Error) as error:
            self.set("message", str(error))
            return
        self.dismiss()
        self.publish("已保存")

    def remove(self, key):
        if self.mode:
            return
        category, amount = self.db.execute(
            "select category,amount from records where id=?", (key,)
        ).fetchone()
        self.set("prompt", f"删除 {category}   {amount:+,} ？")
        self.navigate("confirm", key)

    def confirm(self):
        if self.mode != "confirm":
            return
        with self.db:
            self.db.execute("delete from records where id=?", (self.key,))
        self.dismiss()
        self.publish("已删除")

    def load_csv(self):
        if not self.mode and not self.pending:
            self.pending = "open"
            self.set("fileDialog", self.pending)

    def export_csv(self):
        if not self.mode and not self.pending:
            self.pending = "save"
            self.set("fileDialog", self.pending)

    def file_selected(self, path):
        request, self.pending = self.pending, ""
        self.set("fileDialog", "")
        if not request:
            return
        if not path:
            self.set("message", "选取已取消或系统文件选择器不可用")
            return
        try:
            if request == "open":
                with open(path, encoding="utf-8-sig", newline="") as file:
                    reader = csv.reader(file, strict=True)
                    if next(reader, None) != ["category", "amount"]:
                        raise ValueError("需要 category,amount 表头")
                    records = []
                    for category, amount in reader:
                        records.append(validated(category, amount))
                with self.db:
                    self.db.executemany(
                        "insert into records(category,amount) values(?,?)", records
                    )
                self.publish(f"已导入 {len(records)} 条")
            else:
                with open(path, "w", encoding="utf-8-sig", newline="") as file:
                    writer = csv.writer(file)
                    writer.writerow(["category", "amount"])
                    writer.writerows(
                        self.db.execute(
                            "select category,amount from records order by id"
                        )
                    )
                self.set("message", "已导出 CSV")
        except (OSError, ValueError, sqlite3.Error, csv.Error) as error:
            self.set("message", str(error))

    def on_stop(self, *args):
        self.db.close()


create = Books
