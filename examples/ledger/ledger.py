"""In-memory ledger. Only the application host imports this module."""

from simple import Model, ObservableList, action


class Ledger(Model):
    rows = ObservableList()
    amount = "0"
    message = ""
    loading = False
    filter = ""

    def __init__(self, host, args):
        super().__init__(host, args)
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
        self.rows = rows
        self.filter = "All records" if self.expenses else "Expenses only"

    def on_start(self):
        self.publish()
        self.edit(self.selected)

    @action
    def add(self):
        key = str(self.next_id)
        self.next_id += 1
        self.records[key] = ("New item", -1)
        self.publish()
        self.edit(key)

    @action
    def edit(self, key: str):
        self.selected = key
        name, amount = self.records[key]
        self.amount = str(amount)
        self.message = "Editing " + name

    @action
    def remove(self, key: str):
        del self.records[key]
        if self.selected == key:
            self.selected = None
            self.amount = ""
        self.publish()
        self.message = "Record removed"

    @action
    def save(self, text: str):
        if not self.selected:
            self.message = "Select a record"
            return
        if not text.removeprefix("-").isdecimal() or len(text) > 9:
            self.message = "Enter a whole number"
            return
        name = self.records[self.selected][0]
        self.records[self.selected] = (name, int(text))
        self.amount = str(int(text))
        self.message = "Saved " + name
        self.publish()

    @action
    def filter_expenses(self):
        self.expenses = not self.expenses
        self.publish()

    def begin(self, callback):
        if self.pending is None:
            self.pending = self.after(1200, callback)
            self.loading = True
            self.message = "Loading..."

    @action
    def query(self):
        self.begin(self.loaded)

    @action
    def fail(self):
        self.begin(self.failed)

    def finish(self, message):
        self.pending = None
        self.loading = False
        self.message = message

    def loaded(self, event):
        self.publish()
        self.finish("Updated")

    def failed(self, event):
        self.finish("Query failed")

    @action
    def cancel(self):
        if self.pending is not None:
            self._host.timers.cancel(self.pending)
            self.finish("Cancelled")
