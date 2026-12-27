-- Session-only ledger. Use the Python template for SQLite and CSV support.
local initial = require("rules")
local Books = simple.model {
  account = "日常", window = "", editKey = "", preferences = "light", fileDialog = "", draft = "", message = "",
  summary = "", income = 0, expense = 0, prompt = "", revision = "0",
  paper = "#f4f7fb", card = "#ffffff", ink = "#18304a",
  rows = { {key = "1", title = "工资"} },
}
-- simple.model infers scalar arrays. Items in a keyed list are records.
for _, field in ipairs(Books.descriptor.properties) do
  if field.name == "rows" then
    field.element = {kind = "object", fields = {key = "string", title = "string"}}
  end
end

function Books:on_start()
  self.rules, self.nextId = initial, 3
  self.records = {{"工资", 3200, id="1"}, {"日用品", -78, id="2"}}
  self.other = {}
  self:publish("仅本次会话有效")
end

function Books:export_state()
  local state = {records={}, draft=self.draft, key=self.editKey, window=self.window}
  for i, row in ipairs(self.records) do state.records[i] = {row[1], row[2], id=row.id} end
  return state
end

Books.actions.reload_rules = {
  parameters = {{name="source", kind="string"}},
  run = function(self, source)
    local candidate = assert(load(source, "@rules.lua", "t"))()
    local state = self:export_state()
    local income, expense = candidate.restore(state)
    assert(type(candidate.validated) == "function" and type(candidate.totals) == "function"
           and math.type(income) == "integer" and math.type(expense) == "integer"
           and income >= 0 and expense >= 0, "规则不兼容")
    assert(#state.records == #self.records and state.key == self.editKey and
           state.window == self.window and state.draft == self.draft, "草稿恢复失败")
    for i, row in ipairs(self.records) do
      local restored = state.records[i]
      assert(restored.id == row.id and restored[1] == row[1] and restored[2] == row[2], "记录恢复失败")
    end
    self.rules, self.records = candidate, state.records
    self:publish(self.message, income, expense)
  end,
}

function Books:publish(message, income, expense)
  local rows = {}
  if not income then income, expense = self.rules.totals(self.records) end
  for i = #self.records, 1, -1 do
    local r = self.records[i]
    rows[#rows+1] = {key = r.id, title = string.format("%s     %+d", r[1], r[2])}
  end
  self:batch(function()
    self.rows = rows
    self.summary = string.format("收入   %d       支出   %d       结余   %d", income, expense, income - expense)
    self.income, self.expense = income, expense
    self.revision = tostring(tonumber(self.revision) + 1)
    self.message = message
  end)
end

function Books.actions:switch_account()
  if self.window ~= "" then
    self.message = "请先完成当前操作"
    return
  end
  self.account = self.account == "日常" and "储蓄" or "日常"
  self.other, self.records = self.records, self.other
  self:publish("当前账户    " .. self.account)
end

function Books.actions:theme()
  local dark = self.preferences == "light"
  self:batch(function()
    self.preferences = dark and "dark" or "light"
    self.card = dark and "#223752" or "#ffffff"
    self.paper = dark and "#152336" or "#f4f7fb"
    self.ink = dark and "#f1f6ff" or "#18304a"
  end)
end

function Books.actions:add()
  if self.window ~= "" then return end
  self.index, self.draft = #self.records + 1, "新分类, -1"
  self.message, self.window = "", "edit"
end

local function open_row(mode)
  return {
    parameters = {{name = "key", kind = "string"}},
    run = function(self, key)
      if self.window ~= "" then return end
      self.index = nil
      for i, record in ipairs(self.records) do
        if record.id == key then self.index = i end
      end
      if not self.index then return end
      self.editKey = key
      local row = self.records[self.index]
      self.draft = row[1] .. ", " .. row[2]
      self.prompt = "删除 " .. self.draft .. " ？"
      self.message, self.window = "", mode
    end,
  }
end
Books.actions.edit = open_row("edit")
Books.actions.remove = open_row("confirm")

function Books.actions:dismiss()
  self.editKey = ""
  self.window, self.message, self.draft = "", "", ""
end

function Books.actions:save()
  if self.window ~= "edit" then return end
  local category, amount = self.rules.validated(self.draft)
  if not category then self.message = amount; return end
  local id = self.editKey
  if id == "" then
    id = tostring(self.nextId)
    self.nextId = self.nextId + 1
  end
  self.records[self.index] = {category, amount, id=id}
  self:dismiss()
  self:publish("已保存")
end

function Books.actions:confirm()
  if self.window ~= "confirm" then return end
  table.remove(self.records, self.index)
  self:dismiss()
  self:publish("已删除")
end

function Books.actions:reconcile()
  local net = 0
  for _, row in ipairs(self.records) do net = net + row[2] end
  self.message = string.format("核对 %d 笔    结余 %d", #self.records, net)
end

return Books
