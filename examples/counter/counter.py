LIBSIMPLE_ABI = 1
descriptor = {
    "module_id": "studio.counter",
    "properties": [
        {"name": "count", "kind": "i64", "default": 0},
        {"name": "phase", "kind": "string", "default": "Starting"},
    ],
    "methods": [{"name": "increment", "callback": "increment", "result": "void"}],
}


class Counter:
    def __init__(self, host, args):
        self.host = host
        self.count = 0

    def on_start(self):
        self.host.timers.after(600, "on_ready")

    def on_ready(self, event):
        self.host.properties.set("phase", "Ready")

    def increment(self):
        self.count += 1
        self.host.properties.set("count", self.count)


create = Counter
