return {
  abi = 1,
  descriptor = {
    module_id = "studio.counter",
    properties = {
      {name = "count", kind = "i64", default = 0},
      {name = "phase", kind = "string", default = "Starting"},
    },
    methods = {{name = "increment", callback = "increment"}},
  },
  create = function(host)
    local self = { count = 0 }
    function self:on_start()
      assert(host.timers:after(600, "on_ready"))
    end
    function self:on_ready()
      assert(host.properties:set("phase", "Ready"))
    end
    function self:increment()
      self.count = self.count + 1
      assert(host.properties:set("count", self.count))
    end
    return self
  end,
}
