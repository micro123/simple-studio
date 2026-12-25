local Counter = simple.model { count = 0, phase = "Starting" }

function Counter:on_start()
  self:after(600, self.on_ready)
end

function Counter:on_ready()
  self.phase = "Timer ready"
end

function Counter.actions:increment()
  self.count = self.count + 1
end

return Counter
