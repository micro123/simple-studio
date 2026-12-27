local App = simple.model { result = "任务状态    待处理", window = "" }

function App.actions:details()
  self.window = "details"
end

function App.actions:dismiss()
  self.window = ""
end

function App.actions:finish()
  self.result = "任务状态    已完成"
end

return App
