"""In-memory ledger. Only the application host imports this module."""

LIBSIMPLE_ABI = 1
descriptor = {
    "module_id": "studio.ledger",
    "properties": [
        {"name": "rows", "kind": "array", "element": "any", "default": []},
        {
            "name": "amount",
            "kind": "string",
            "default": "0",
            "writable": True,
            "setter_callback": "save",
        },
        {"name": "message", "kind": "string", "default": ""},
        {"name": "loading", "kind": "bool", "default": False},
        {"name": "filter", "kind": "string", "default": ""},
    ],
    "methods": [
        {
            "name": name,
            "callback": name,
            "result": "void",
            "parameters": (
                [{"name": "key", "kind": "string"}]
                if name in ("edit", "remove", "save")
                else []
            ),
        }
        for name in (
            "add",
            "edit",
            "remove",
            "save",
            "filter_expenses",
            "query",
            "fail",
            "cancel",
        )
    ],
}


class Ledger:
    def __init__(self, host, args):
        self.host = host
        self.records = {"1": ("Salary", 3200), "2": ("Groceries", -78)}
        self.next_id = 3
        self.selected = "2"
        self.expenses = False
        self.pending = None

    def publish(self):
        rows = [
            {"key": key, "title": f"{name}    {amount:+d}"}
            for key, (name, amount) in self.records.items()
            if not self.expenses or amount < 0
        ]
        self.host.properties.set("rows", rows)
        self.host.properties.set(
            "filter", "All records" if self.expenses else "Expenses only"
        )

    def on_start(self):
        self.publish()
        self.edit(self.selected)

    def add(self):
        key = str(self.next_id)
        self.next_id += 1
        self.records[key] = ("New item", -1)
        self.publish()
        self.edit(key)

    def edit(self, key):
        self.selected = key
        name, amount = self.records[key]
        self.host.properties.set("amount", str(amount))
        self.host.properties.set("message", "Editing " + name)

    def remove(self, key):
        del self.records[key]
        if self.selected == key:
            self.selected = None
            self.host.properties.set("amount", "")
        self.publish()
        self.host.properties.set("message", "Record removed")

    def save(self, text):
        if not self.selected:
            self.host.properties.set("message", "Select a record")
            return
        if not text.removeprefix("-").isdecimal() or len(text) > 9:
            self.host.properties.set("message", "Enter a whole number")
            return
        name = self.records[self.selected][0]
        self.records[self.selected] = (name, int(text))
        self.host.properties.set("amount", str(int(text)))
        self.host.properties.set("message", "Saved " + name)
        self.publish()

    def filter_expenses(self):
        self.expenses = not self.expenses
        self.publish()

    def begin(self, callback):
        if self.pending is None:
            self.pending = self.host.timers.after(1200, callback)
            self.host.properties.set("loading", True)
            self.host.properties.set("message", "Loading...")

    def query(self):
        self.begin("loaded")

    def fail(self):
        self.begin("failed")

    def finish(self, message):
        self.pending = None
        self.host.properties.set("loading", False)
        self.host.properties.set("message", message)

    def loaded(self, event):
        self.publish()
        self.finish("Updated")

    def failed(self, event):
        self.finish("Query failed")

    def cancel(self):
        if self.pending is not None:
            self.host.timers.cancel(self.pending)
            self.finish("Cancelled")


create = Ledger
