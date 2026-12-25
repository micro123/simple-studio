return {
  abi = 1,
  descriptor = {
    module_id = "studio.mixed",
    properties = {
      {name = "count", kind = "i64", default = 0},
      {name = "phase", kind = "string", default = "Starting"},
    },
    methods = {{name = "increment", callback = "increment"}},
  },
  create = function(host)
    local self = { count = 0 }
    function self:on_start()
      assert(host.native:create("counter.math", nil, "created"))
    end
    function self:created(id, outcome)
      assert(outcome.ok)
      self.math = outcome.value
      assert(host.properties:set("phase", "C++ ready"))
    end
    function self:increment()
      assert(host.native:call(self.math, "increment", self.count, "updated"))
    end
    function self:updated(id, outcome)
      assert(outcome.ok)
      self.count = outcome.value
      assert(host.properties:set("count", self.count))
      assert(host.properties:set("phase", "C++ result"))
    end
    return self
  end,
}
