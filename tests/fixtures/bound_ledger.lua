-- Session data for the same generated form, keyed list and chart as the Python test.
local Ledger = simple.model {
  amount = "-78", selected = "2", canEdit = true, filter = "Expenses only",
  rows = {{key = "1", title = "Salary"}}, series = "", summary = ""
}
for _, field in ipairs(Ledger.descriptor.properties) do
  if field.name == "rows" then
    field.element = {kind = "object", fields = {key = "string", title = "string"}}
  end
end

function Ledger:on_start()
  self.records = {3200, -78}
  self:publish()
end

function Ledger:publish()
  local rows, income, expense = {}, 0, 0
  for i, amount in ipairs(self.records) do
    if not self.expenses or amount < 0 then
      income = income + math.max(0, amount)
      expense = expense - math.min(0, amount)
      rows[#rows+1] = {key = tostring(i), title = string.format("Item %d    %+d", i, amount)}
    end
  end
  self:batch(function()
    self.rows = rows
    self.summary = string.format("共 %d 笔 · 结余 %d", #rows, income - expense)
    self.series = string.format('[[1,"收入","Bar","#357aea",[%d,0]],[2,"支出","Bar","#df7823",[0,%d]]]', income, expense)
  end)
end

function Ledger.actions:add()
  self.records[#self.records+1] = -1
  self.selected, self.amount = tostring(#self.records), "-1"
  self:publish()
end

function Ledger.actions:filter_expenses()
  self.expenses = not self.expenses
  self.filter = self.expenses and "All records" or "Expenses only"
  self:publish()
end

Ledger.actions.edit = {
  parameters = {{name = "key", kind = "string"}},
  run = function(self, key)
    self.selected, self.amount = key, tostring(self.records[tonumber(key)])
  end
}
Ledger.actions.save = {
  parameters = {{name = "value", kind = "string"}},
  run = function(self, value)
    self.amount = value
    self.records[tonumber(self.selected)] = assert(tonumber(value))
    self:publish()
  end
}
Ledger.actions.remove = {
  parameters = {{name = "key", kind = "string"}},
  run = function(self, key)
    table.remove(self.records, tonumber(key))
    self.selected, self.amount = "", ""
    self:publish()
  end
}

return Ledger
