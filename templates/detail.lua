local App = simple.model { result = "选择设备以查看详情" }

function App.actions:input_device()
  self.result = "采集卡    8 通道    48 kHz"
end

function App.actions:output_device()
  self.result = "信号源    正弦波    1 kHz"
end

return App
