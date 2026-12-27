from simple import Model, action


class App(Model):
    result = "字符数    0"

    @action
    def measure(self, value: str):
        self.result = f"字符数    {len(value)}"
