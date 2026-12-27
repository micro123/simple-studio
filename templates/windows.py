from simple import Model, action


class App(Model):
    result = "任务状态    待处理"
    window = ""

    @action
    def details(self):
        self.window = "details"

    @action
    def dismiss(self):
        self.window = ""

    @action
    def finish(self):
        self.result = "任务状态    已完成"
