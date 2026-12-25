local initial = {}
for i = 1, 32 do initial[i] = 3 end
local Scope = simple.model { wave = initial, stats = "Connecting to C++", action = "Start" }

function Scope:on_start()
  self.sequence = 0
  self:connect("counter.math", self.created)
end

function Scope:created(service)
  self.source = service
  self:toggle()
end

function Scope.actions:toggle()
  if not self.source then return end
  self.running = not self.running
  self.action = self.running and "Pause" or "Start"
  if self.running and not self.pending then self:sample() end
end

function Scope:sample()
  self.pending = nil
  if self.running then
    self.pending = self:call(self.source, "sample", self.sequence, self.received)
  end
end

function Scope:received(values)
  self.pending = nil
  if not self.running then return end
  local total, peak = 0, 0
  for _, value in ipairs(values) do
    total, peak = total + value, math.max(peak, value)
  end
  self.sequence = self.sequence + 1
  self:batch(function()
    self.wave = values
    self.stats = string.format("Frame %d     Peak %d     Mean %.1f", self.sequence, peak, total / #values)
  end)
  self.pending = self:after(120, self.sample)
end

function Scope:on_stop()
  self.running = false
  if self.source then self:release(self.source) end
end

return Scope
