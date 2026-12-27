local analyze = require("analysis")
local Scope =
  simple.model({ acquisition = "连接服务", stats = "Connecting to C++", action = "Start" })

local function render(analysis, values, sequence)
  local stats = analysis(table.unpack(values))
  assert(type(stats) == "string", "Invalid signal analysis")
  return string.format("Frame %d    %s", sequence, stats)
end

Scope.actions.reload_rules = {
  parameters = { { name = "source", kind = "string" } },
  run = function(self, source)
    local candidate = assert(load(source, "@analysis.lua", "t"))()
    local stats = render(candidate, self.last or { 0, 0, 32 }, self.sequence)
    self.analyze = candidate
    if self.last then
      self.stats = stats
    end
  end,
}

function Scope:on_start()
  self.sequence, self.analyze = 0, analyze
  self:connect("counter.math", self.created)
end

function Scope:created(service)
  self.source = service
  self:toggle()
end

function Scope.actions:toggle()
  if not self.source then
    return
  end
  self.running = not self.running
  self.acquisition = self.running and "采集中" or "已暂停"
  self.action = self.running and "Pause" or "Start"
  if self.running and not self.pending then
    self:sample()
  end
end

function Scope:sample()
  self.pending = nil
  if self.running then
    self.pending = self:call(self.source, "sample", self.sequence, self.received)
  end
end

function Scope:received(values)
  self.pending = nil
  if not self.running then
    return
  end
  self.sequence = self.sequence + 1
  self.last = values
  self.stats = render(self.analyze, values, self.sequence)
  self.pending = self:after(120, self.sample)
end

function Scope:on_stop()
  self.running = false
  if self.source then
    self:release(self.source)
  end
end

return Scope
