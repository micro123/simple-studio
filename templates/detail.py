from simple import Model, action


class App(Model):
    result = "选择设备以查看详情"

    @action
    def input_device(self):
        self.result = "采集卡    8 通道    48 kHz"

    @action
    def output_device(self):
        self.result = "信号源    正弦波    1 kHz"
