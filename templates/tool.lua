local App = simple.model { result = "字符数    0" }

App.actions.measure = {
  parameters = { { name = "value", kind = "string" } },
  run = function(self, value)
    self.result = "字符数    " .. utf8.len(value)
  end,
}

return App
