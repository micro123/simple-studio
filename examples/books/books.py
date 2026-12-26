"""A multi-window ledger with explicit draft, commit and import boundaries."""

import csv
import os
import sqlite3
from time import perf_counter_ns
from pathlib import Path

from simple import Model, ObservableList, action


def validated(category, amount):
    category = category.strip()
    if not category or len(category) > 48 or any(c in category for c in "\n\r\t,"):
        raise ValueError("请输入有效分类")
    if not amount.strip().removeprefix("-").isdecimal() or len(amount.strip()) > 9:
        raise ValueError("金额需要整数，最多 9 个字符")
    return category, int(amount)


class Books(Model):
    preferences = ""
    window = ""
    fileDialog = ""
    draft = ""
    message = ""
    summary = ""
    income = 0
    expense = 0
    card = "#ffffff"
    paper = "#f4f7fb"
    ink = "#18304a"
    prompt = ""
    revision = "0"
    rows = ObservableList()

    def __init__(self, host, args):
        super().__init__(host, args)
        self.mode = ""
        self.key = None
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
        if self.args in ("dark", "light"):
            self.dark = self.args == "dark"
        self.palette()
        self.publish("选择记录进行编辑")

    def palette(self):
        self.preferences = "dark" if self.dark else "light"
        self.card = "#223752" if self.dark else "#ffffff"
        self.paper = "#152336" if self.dark else "#f4f7fb"
        self.ink = "#f1f6ff" if self.dark else "#18304a"

    @action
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
        with self.update():
            self.rows = [dict(key=str(i), title=f"{c}     {a:+,}") for i, c, a in rows]
            income = sum(max(a, 0) for _, _, a in rows)
            expense = sum(max(-a, 0) for _, _, a in rows)
            self.summary = f"收入   {income:,}       支出   {expense:,}       结余   {income - expense:,}"
            self.income = income
            self.expense = expense
            self.version += 1
            self.revision = str(self.version)
            self.message = message

    def navigate(self, mode, key=None):
        if self.mode:
            return
        self.key = key
        self.mode = mode
        self.message = ""
        self.window = mode

    @action
    def add(self):
        if self.mode:
            return
        self.draft = "新分类, -1"
        self.navigate("edit")

    @action
    def edit(self, key: str):
        if self.mode:
            return
        category, amount = self.db.execute(
            "select category,amount from records where id=?", (key,)
        ).fetchone()
        self.draft = f"{category}, {amount}"
        self.navigate("edit", key)

    @action
    def dismiss(self):
        self.key = None
        self.mode = ""
        self.draft = ""
        self.window = ""
        self.message = ""

    @action
    def save(self):
        if self.mode != "edit":
            return
        try:
            category, _, amount = self.draft.replace("，", ",").partition(",")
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
            self.message = str(error)
            return
        self.dismiss()
        self.publish("已保存")

    @action
    def remove(self, key: str):
        if self.mode:
            return
        category, amount = self.db.execute(
            "select category,amount from records where id=?", (key,)
        ).fetchone()
        self.prompt = f"删除 {category}   {amount:+,} ？"
        self.navigate("confirm", key)

    @action
    def confirm(self):
        if self.mode != "confirm":
            return
        with self.db:
            self.db.execute("delete from records where id=?", (self.key,))
        self.dismiss()
        self.publish("已删除")

    @action
    async def load_csv(self):
        if not self.mode:
            self.transfer("open", await self.files.open())

    @action
    async def export_csv(self):
        if not self.mode:
            self.transfer("save", await self.files.save())

    def transfer(self, request, path):
        if not path:
            self.message = "选取已取消或系统文件选择器不可用"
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
                self.message = "已导出 CSV"
        except (OSError, ValueError, sqlite3.Error, csv.Error) as error:
            self.message = str(error)

    async def balance(self, amounts):
        return sum(amounts)

    @action
    async def reconcile(self):
        version = self.version
        amounts = [
            a for (a,) in self.db.execute("select amount from records order by id")
        ]
        started = perf_counter_ns()
        net = await self.balance(amounts)
        elapsed = (perf_counter_ns() - started) / 1_000_000
        if version == self.version and not self.mode:
            self.message = (
                f"核对 {len(amounts)} 笔    结余 {net:,}    耗时 {elapsed:.3f} ms"
            )

    def on_stop(self, *args):
        self.db.close()
