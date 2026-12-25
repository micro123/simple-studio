from simple_model import Model, action, descriptor


class Counter(Model):
    count: int = 0
    phase: str = "Starting"

    def on_start(self):
        self.after(600, self.on_ready)

    def on_ready(self, event):
        self.phase = "Ready"

    @action
    def increment(self):
        self.count += 1


descriptor = descriptor("studio.counter", Counter)
create = Counter
