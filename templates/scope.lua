local initial = {}
for i = 1, 32 do initial[i] = 3 end
local properties = {
  {name = "wave", kind = "array", element = "i64", default = initial},
  {name = "stats", kind = "string", default = "Connecting to C++"},
  {name = "action", kind = "string", default = "Start"},
}
return {
  abi = 1,
  descriptor = {
    module_id = "studio.scope",
    properties = properties,
    methods = {{name = "toggle", callback = "toggle"}},
  },
  create = function(host)
    local self = { sequence = 0, running = false }
    function self:on_start()
      assert(host.native:create("counter.math", nil, "created"))
    end
    function self:created(id, outcome)
      assert(outcome.ok)
      self.source = outcome.value
      self:toggle()
    end
    function self:toggle()
      if not self.source then return end
      self.running = not self.running
      assert(host.properties:set("action", self.running and "Pause" or "Start"))
      if self.running and not self.pending then self:sample() end
    end
    function self:sample()
      self.pending = nil
      if not self.running then return end
      self.pending = assert(host.native:call(self.source, "sample", self.sequence, "received"))
    end
    function self:received(id, outcome)
      assert(outcome.ok)
      self.pending = nil
      if not self.running then return end
      local total, peak = 0, 0
      for i, value in ipairs(outcome.value) do
        total = total + value
        peak = math.max(peak, value)
      end
      assert(host.properties:set("wave", outcome.value))
      self.sequence = self.sequence + 1
      assert(host.properties:set("stats", string.format("Frame %d     Peak %d     Mean %.1f", self.sequence, peak, total / 32)))
      self.pending = assert(host.timers:after(120, "sample"))
    end
    function self:on_stop()
      self.running = false
      if self.source then host.native:release(self.source) end
    end
    return self
  end,
}
