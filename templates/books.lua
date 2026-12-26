-- Session-only ledger. Use the Python template for SQLite and CSV support.
local Books = simple.model {
  window = "", preferences = "light", fileDialog = "", draft = "", message = "",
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
  self.records = {{"工资", 3200}, {"日用品", -78}}
  self:publish("仅本次会话有效")
end

function Books:publish(message)
  local rows, income, expense = {}, 0, 0
  for i = #self.records, 1, -1 do
    local r = self.records[i]
    rows[#rows+1] = {key = tostring(i), title = string.format("%s     %+d", r[1], r[2])}
    if r[2] > 0 then income = income + r[2] else expense = expense - r[2] end
  end
  self:batch(function()
    self.rows = rows
    self.summary = string.format("收入   %d       支出   %d       结余   %d", income, expense, income - expense)
    self.income, self.expense = income, expense
    self.revision = tostring(tonumber(self.revision) + 1)
    self.message = message
  end)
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
      self.index = tonumber(key)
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
  self.window, self.message, self.draft = "", "", ""
end

function Books.actions:save()
  if self.window ~= "edit" then return end
  local category, amount = self.draft:gsub("，", ","):match("^%s*([^,]-)%s*,%s*(.-)%s*$")
  if not category or category == "" or category:find("[\n\r\t]") or utf8.len(category) > 48 then
    self.message = "请输入有效分类"
    return
  end
  if not amount:match("^%-?%d+$") or #amount > 9 then
    self.message = "金额需要整数，最多 9 个字符"
    return
  end
  self.records[self.index] = {category, tonumber(amount)}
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
