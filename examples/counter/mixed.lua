local Counter = simple.model { count = 0, phase = "Starting" }

function Counter:on_start()
  self:connect("counter.math", self.created)
end

function Counter:created(service)
  self.math = service
  self.phase = "C++ ready"
end

function Counter.actions:increment()
  self:call(self.math, "increment", self.count, self.updated)
end

function Counter:updated(value)
  self:batch(function()
    self.count = value
    self.phase = "C++ result"
  end)
end

function Counter:on_stop()
  if self.math then self:release(self.math) end
end

return Counter
