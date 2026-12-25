from simple import Model, action


class Counter(Model):
    count: int = 0
    phase: str = "Starting"

    def on_start(self):
        self.after(600, self.on_ready)

    def on_ready(self):
        self.phase = "Timer ready"

    @action
    def increment(self):
        self.count += 1
